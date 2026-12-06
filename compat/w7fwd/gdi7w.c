/*
 * gdi7w.dll - Win7 DWM stack -> 19041 gdi32 (N18 Faz A). Claude, 2026-11-30.
 * Patched Win7 dwmcore/dwmredir/dwmapi/uDWM/dwm.exe import "gdi7w.dll" (same length as "GDI32.dll"). Every 19041
 * gdi32 export forwards at its own ordinal (fwd.py). reports\dwmport: 19041 gdi32 #1000-#1010 are the very same
 * private DWM functions as Win7 (DwmHLSurf*, DwmGetSurfaceData, DwmGetRedirectionStyle, DwmQueryCompositionId,
 * DrvQueryAdapterPopulationUniqueness reads the same GdiSharedMemory+0x1800A0), so they pass through unchanged.
 * Only #1011 differs: Win7 NONAME NtGdiSfmGetNotificationTokens (win32k stub 0x126f), 19041 named AbortDoc.
 * 19041 win32u has no such service (kernel GreSfmGetNotificationTokens only).
 * N18 Faz C (2026-12-02): #1011 must return TRUE with 0 tokens - Win7 dwmcore CMilSurfaceManager::GetPresentHistory
 * treats FALSE as failure (GetLastError -> 0x800705AD, line 313). #1000-#1010 are logging pass-through thunks
 * ("DWM7G:" first calls per ordinal, DwmGetSurfaceData output dumped) to see how dwmcore opens redirection surfaces.
 */
#include "gdi7w_exports.h"
#include <windows.h>

/* N18 Faz C.5 (2026-12-02): DX shared redirection surfaces. DwmGetSurfaceData type 2 (19041 layout = Win7 layout:
 * +0x18 qword, +0x20 adapter LUID, +0x28 shared handle) becomes a Win7 dwmcore "device bitmap" sprite
 * (CMilGdiSpriteBitmap type 3 -> CBitmapOfDeviceBitmaps). Its content counts as valid only for the rects that
 * GDI present history tokens report (CMilGdiSpriteBitmap::ProcessPresentHistoryToken -> AddUpdateRect ->
 * DeviceBitmapInfo::AddValidRect); Win7 win32k produced those, the 19041 kernel produces none for this consumer
 * (and 19041 has no NtGdiSfmGetNotificationTokens) -> the textures hold GDI's pixels but are drawn black.
 * Synthesized here, D3DKMT_PRESENTHISTORYTOKEN model 1 (REDIRECTED_GDI): +0 Model, +4 TokenSize, +8 hLogicalSurface
 * (= HLSURF, CLogicalSurfaceHandleMap key from CMilGdiSpriteBitmap::ProcessUpdate), +0x10 hSurface (= shared handle,
 * DeviceBitmapInfo key), +0x18 NumRects, +0x1C RECT[]. CMilSurfaceManager::GetPresentHistory counts our tokens as
 * 32-byte slots (count << 5) while CPresentHistory::ProcessPresentHistory walks them by TokenSize, so each 0x30 GDI
 * token is followed by a 0x10 filler (model 0: CSurfaceManager::ProcessPresentHistoryToken ignores it) = 2 slots.
 * ProcessPresentHistory calls again until 0 tokens come back -> a surface is reported only when #1007 saw it dirty
 * or 1 s passed, and then not again in the same pass. A wrong hSurface would SubtractValidRect the real entry, so the
 * table is refreshed on every GetSurfaceData (resize -> new shared handle). */
/* N18 F.5 (2026-12-06, laptop log boot-20261206-022950): the table had 32 slots and an entry was freed only when the
 * surface turned into a section surface - never when its window went away (no #1009/#1010 call either). Every
 * tooltip, menu and window took a slot; after slot 31 (+144 s) new surfaces got no present-history token -> their
 * content was never validated -> black windows, tooltips and context menus for the rest of the session.
 * Now: NDX slots, `use` = last activity (GetSurfaceData / successful #1007), a surface whose #1007 fails is dropped,
 * and when the table is full the least recently used slot is reused. */
#ifndef NDX
#define NDX 256                                       /* (cl /DNDX=6 for the eviction test build) */
#endif
typedef struct { ULONG_PTR hl; ULONG64 sh; DWORD w, h, last, use; LONG dirty; } DXS;
static DXS g_dxs[NDX];
static CRITICAL_SECTION g_dxcs;
static LONG g_dxinit;

static void dx_lock(void)
{
    if (InterlockedCompareExchange(&g_dxinit, 1, 0) == 0) { InitializeCriticalSection(&g_dxcs); InterlockedExchange(&g_dxinit, 2); }
    while (InterlockedCompareExchange(&g_dxinit, 2, 2) != 2) Sleep(0);
    EnterCriticalSection(&g_dxcs);
}

static void dx_note(ULONG_PTR hl, const DWORD *p)
{
    int k, fr = -1, lru = 0;
    DWORD now = GetTickCount() | 1;
    dx_lock();
    for (k = 0; k < NDX; k++) {
        if (g_dxs[k].hl == hl) break;
        if (!g_dxs[k].hl && fr < 0) fr = k;
        if (now - g_dxs[k].use > now - g_dxs[lru].use) lru = k;
    }
    if (p[0] == 2) {
        if (k == NDX) k = fr;
        if (k < 0) {                                  /* full: reuse the least recently used slot */
            char s[160];
            wsprintfA(s, "DWM7G: DX table full - slot %d (%p, idle %lu ms) reused\n", lru, (void *)g_dxs[lru].hl,
                      now - g_dxs[lru].use);
            OutputDebugStringA(s);
            k = lru;
        }
        if (g_dxs[k].hl != hl || g_dxs[k].sh != *(const ULONG64 *)(p + 10)) {
            char s[200];
            wsprintfA(s, "DWM7G: DX surface %p shared=%08lx %lux%lu -> present history slot %d\n",
                      (void *)hl, (DWORD)*(const ULONG64 *)(p + 10), p[1], p[2], k);
            OutputDebugStringA(s);
        }
        g_dxs[k].hl = hl; g_dxs[k].sh = *(const ULONG64 *)(p + 10);
        g_dxs[k].w = p[1]; g_dxs[k].h = p[2]; g_dxs[k].dirty = 1; g_dxs[k].last = 0; g_dxs[k].use = now;
    } else if (k < NDX) {
        g_dxs[k].hl = 0;                              /* became a section surface */
    }
    LeaveCriticalSection(&g_dxcs);
}

static void dx_dirty(ULONG_PTR hl, BOOL ok)
{
    int k;
    if (g_dxinit != 2) return;
    dx_lock();
    for (k = 0; k < NDX; k++)
        if (g_dxs[k].hl == hl) {
            if (ok) { g_dxs[k].dirty = 1; g_dxs[k].use = GetTickCount() | 1; }
            else g_dxs[k].hl = 0;                     /* #1007 failed: the surface is gone */
            break;
        }
    LeaveCriticalSection(&g_dxcs);
}

#pragma comment(linker, "/EXPORT:NtGdiSfmGetNotificationTokens=W7SfmGetNotificationTokens,@1011,NONAME")
BOOL WINAPI W7SfmGetNotificationTokens(UINT cb, UINT *pcTokens, void *buf)
{
    static LONG once, logged;
    UINT n = 0, k;
    BYTE *o = (BYTE *)buf;
    DWORD now = GetTickCount();
    if (!InterlockedExchange(&once, 1))
        OutputDebugStringA("DWM7G: NtGdiSfmGetNotificationTokens -> TRUE (synthetic GDI present history for DX surfaces)\n");
    if (g_dxinit && o && pcTokens) {
        dx_lock();
        for (k = 0; k < NDX && cb >= (n + 2) * 32; k++) {
            DXS *d = &g_dxs[k];
            BYTE *t = o + n * 32;
            if (!d->hl || !d->w || !d->h) continue;
            if (!d->dirty && now - d->last < 1000) continue;
            d->dirty = 0; d->last = now ? now : 1;
            SecureZeroMemory(t, 0x40);
            *(DWORD *)(t + 0x00) = 1;                 /* D3DKMT_PM_REDIRECTED_GDI */
            *(DWORD *)(t + 0x04) = 0x30;
            *(ULONG64 *)(t + 0x08) = d->hl;
            *(ULONG64 *)(t + 0x10) = d->sh;
            *(DWORD *)(t + 0x18) = 1;
            *(LONG *)(t + 0x1c) = 0; *(LONG *)(t + 0x20) = 0;
            *(LONG *)(t + 0x24) = (LONG)d->w; *(LONG *)(t + 0x28) = (LONG)d->h;
            *(DWORD *)(t + 0x30) = 0;                 /* filler token, model 0 */
            *(DWORD *)(t + 0x34) = 0x10;
            n += 2;
            if (logged < 12) {
                char s[160];
                logged++;
                wsprintfA(s, "DWM7G: #1011 token hl=%p sh=%08lx rect=%lux%lu\n", (void *)d->hl, (DWORD)d->sh, d->w, d->h);
                OutputDebugStringA(s);
            }
        }
        LeaveCriticalSection(&g_dxcs);
    }
    if (pcTokens) *pcTokens = n;
    return TRUE;
}

typedef ULONG_PTR (WINAPI *PF6)(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR);
static PF6 g_fn[11];
static LONG g_cnt[11];
static const char *const g_nm[11] = { "HLSurfSetSignalOnDirty", "HLsurfSetPresentFlags", "HLsurfSetUpdatedId",
    "GetSurfaceData", "DrvQueryAdapterPopulationUniqueness", "QueryCompositionId", "GetRedirectionStyle",
    "HLSurfGetDirtyRgn", "GetDirtyRgn", "HLSurfOpenCompositorRef", "HLSurfCloseCompositorRef" };

static ULONG_PTR thunk(int i, ULONG_PTR a, ULONG_PTR b, ULONG_PTR c, ULONG_PTR d, ULONG_PTR e, ULONG_PTR f)
{
    ULONG_PTR r;
    LONG n;
    char s[400];
    if (!g_fn[i]) {
        HMODULE h = GetModuleHandleA("gdi32.dll");
        if (!h) h = LoadLibraryA("gdi32.dll");
        g_fn[i] = (PF6)GetProcAddress(h, MAKEINTRESOURCEA(1000 + i));
        if (!g_fn[i]) { SetLastError(ERROR_PROC_NOT_FOUND); return 0; }
    }
    r = g_fn[i](a, b, c, d, e, f);
    if (i == 3 && r && b) dx_note(a, (const DWORD *)b);
    n = InterlockedIncrement(&g_cnt[i]);
    if (i == 4 || n > 8) return r;                        /* DrvQueryAdapterPopulationUniqueness: polled, quiet */
    if (i == 3 && b) {
        const DWORD *p = (const DWORD *)b;
        wsprintfA(s, "DWM7G: #%d %s(%p) -> %p gle=%lu data=%08lx %08lx %08lx %08lx %08lx %08lx | %08lx%08lx %08lx%08lx %08lx%08lx\n",
                  1000 + i, g_nm[i], (void *)a, (void *)r, r ? 0 : GetLastError(),
                  p[0], p[1], p[2], p[3], p[4], p[5], p[7], p[6], p[9], p[8], p[11], p[10]);
    } else {
        wsprintfA(s, "DWM7G: #%d %s(%p,%p,%p,%p) -> %p gle=%lu\n", 1000 + i, g_nm[i],
                  (void *)a, (void *)b, (void *)c, (void *)d, (void *)r, r ? 0 : GetLastError());
    }
    OutputDebugStringA(s);
    return r;
}

#define T(i) \
    __pragma(comment(linker, "/EXPORT:W7Gdi" #i "=W7Gdi" #i ",@" #i ",NONAME")) \
    ULONG_PTR WINAPI W7Gdi##i(ULONG_PTR a, ULONG_PTR b, ULONG_PTR c, ULONG_PTR d, ULONG_PTR e, ULONG_PTR f) \
    { return thunk(i - 1000, a, b, c, d, e, f); }
T(1000) T(1001) T(1002) T(1003) T(1004) T(1005) T(1006) T(1008) T(1009) T(1010)

/* N18 Faz C.4 (dwm7af): #1007 DwmHLSurfGetDirtyRgn differs.
 *   Win7 : (HLSURF, ULONG_PTR in, HRGN *rgn1, HRGN *rgn2, DWORD *upd)        NtGdiHLSurfGetInformation class 4, 0x20
 *   19041: (HLSURF, ULONG_PTR in, HRGN *rgn1, HRGN *rgn2, ULONG64 *upd, ULONG64 *x6, ULONG64 *x7, DWORD *x8,
 *           DWORD *x9) - class 9 instead of 4 when x6 != NULL, buffer 0x38, out +0x18 qword (Win7: dword).
 * The Win7 dwmcore's stack garbage became x6..x9 -> AV writing x6 in gdi32full (Win7 DWM died). Adapter: x6..x9
 * NULL (class 4, the Win7 query), +0x18 narrowed to the Win7 DWORD. */
typedef ULONG_PTR (WINAPI *PF9)(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG64 *, void *, void *, void *, void *);
#pragma comment(linker, "/EXPORT:W7Gdi1007=W7Gdi1007,@1007,NONAME")
ULONG_PTR WINAPI W7Gdi1007(ULONG_PTR a, ULONG_PTR b, ULONG_PTR c, ULONG_PTR d, DWORD *e)
{
    static PF9 fn;
    ULONG64 upd = 0, x6 = 0, x7 = 0;
    DWORD x8 = 0, x9 = 0;
    ULONG_PTR r;
    LONG n;
    if (!fn) {
        HMODULE h = GetModuleHandleA("gdi32.dll");
        if (!h) h = LoadLibraryA("gdi32.dll");
        fn = (PF9)GetProcAddress(h, MAKEINTRESOURCEA(1007));
        if (!fn) { SetLastError(ERROR_PROC_NOT_FOUND); return 0; }
    }
    /* dwm7aj: class 4 (x6 NULL) left the DX shared redirection textures black. The 19041 dwmcore always passes
     * x6..x9 (class 9) - try that query, it may be what makes win32k flush GDI's sysmem bits into the texture. */
    r = fn(a, b, c, d, &upd, &x6, &x7, &x8, &x9);
    if (e) *e = (DWORD)upd;
    dx_dirty(a, r != 0);
    /* dwm7ag: the 19041 kernel accumulates no dirty region for this (legacy) consumer - rgn1 stays NULL, and Win7
     * dwmcore NotifyDirty then adds no dirty rect, so the redirection bitmap is never re-uploaded (black clients).
     * A NULL dirty region becomes "whole surface" (CMilGdiSpriteBitmap::AddDirtyRect clips to the bitmap size;
     * the caller owns and deletes the HRGN, as with a kernel-returned one). */
    {
        static HRGN (WINAPI *crr)(int, int, int, int);
        if (r && c && !*(HRGN *)c) {
            if (!crr) crr = (HRGN (WINAPI *)(int, int, int, int))GetProcAddress(GetModuleHandleA("gdi32.dll"), "CreateRectRgn");
            if (crr) *(HRGN *)c = crr(0, 0, 0x7fff, 0x7fff);
        }
    }
    {   /* log the first 3 calls per distinct surface (32 surfaces) */
        static ULONG_PTR seen[32]; static LONG seenN[32];
        int k;
        n = 99;
        for (k = 0; k < 32; k++) {
            if (seen[k] == a) { n = InterlockedIncrement(&seenN[k]); break; }
            if (!seen[k] && !InterlockedCompareExchangePointer((void **)&seen[k], (void *)a, NULL)) { n = InterlockedIncrement(&seenN[k]); break; }
        }
        InterlockedIncrement(&g_cnt[7]);
    }
    if (n <= 3) {
        char s[300];
        wsprintfA(s, "DWM7G: #1007 HLSurfGetDirtyRgn(%p,%p) -> %p gle=%lu rgn1=%p rgn2=%p upd=%08lx x6=%08lx%08lx x7=%08lx%08lx x8=%lx x9=%lx\n",
                  (void *)a, (void *)b, (void *)r, r ? 0 : GetLastError(), c ? *(void **)c : NULL, d ? *(void **)d : NULL,
                  (DWORD)upd, (DWORD)(x6 >> 32), (DWORD)x6, (DWORD)(x7 >> 32), (DWORD)x7, x8, x9);
        OutputDebugStringA(s);
    }
    return r;
}
