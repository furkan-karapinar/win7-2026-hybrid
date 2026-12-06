/*
 * dwmap7.dll - Win7 dwmapi ordinal compatibility forwarder (N16n). Claude, 2026-11-29.
 * Win7 modules import private dwmapi exports by ordinal; 19041 dwmapi gave those ordinals to other functions
 * (tools\ordscan.py + ordmap.py), so the import binds silently to the wrong code: userinit #115 would call
 * DllGetClassObject, themeui #120 DwmEnableMMCSS, ddraw #129/#130 DwmGetGraphicsStream.../DwmGetTransportAttributes.
 * Patched importers load "dwmap7.dll" (same length as "dwmapi.dll"): every 19041 export forwards (by name; at its
 * own ordinal unless Win7 used that ordinal), the Win7 private ordinals are defined here:
 *   #115 DwmpStartupViaUserInit      S_OK  (the 19041 DWM is started by the session, not by userinit)
 *   #120 DwmpSetAssessmentUsage      S_OK  (WinSAT assessment hint)
 *   #125/#126 DwmpDxBind/UnbindSwapChain  E_NOTIMPL (Win7 d3d9 only; 19041 d3d9 is staged instead)
 *   #129/#130 DwmpDxgiDisable/EnableRedirection  S_OK (Win7 ddraw: redirection toggles have no 19041 equivalent)
 */
#include "dwmap7_exports.h"
#ifndef _M_IX86
#pragma comment(linker, "/EXPORT:DwmpStartupViaUserInit=DwmOk,@115,NONAME")
#pragma comment(linker, "/EXPORT:DwmpSetAssessmentUsage=DwmOk,@120,NONAME")
#pragma comment(linker, "/EXPORT:DwmpDxBindSwapChain=DwmNotImpl,@125,NONAME")
#pragma comment(linker, "/EXPORT:DwmpDxUnbindSwapChain=DwmNotImpl,@126,NONAME")
#pragma comment(linker, "/EXPORT:DwmpDxgiDisableRedirection=DwmOk,@129,NONAME")
#pragma comment(linker, "/EXPORT:DwmpDxgiEnableRedirection=DwmOk,@130,NONAME")
__declspec(noinline) long DwmOk(void) { return 0; }
__declspec(noinline) long DwmNotImpl(void) { return (long)0x80004001; }

/* N18 E.8 (2026-12-05, laptop boot-20261205-022747): Win7 ExplorerFrame (CabinetWClass: Explorer, Control Panel)
 * re-applies the same glass margins from its layout/paint path; through the 19041 dwmapi -> DWMTR7 -> Win7 dwmredir
 * each call makes the Win7 DWM redo the frame, which brings ExplorerFrame back into the same path: ~25 calls/s,
 * ~500 DWM messages per call, the UI thread never returns to its message loop (HUNG, window contents stop
 * painting). ExplorerFrame's dwmapi import is re-pointed here (patchlist.txt); a call with the margins already
 * applied to that window in the last 2 s returns S_OK without reaching the DWM. Changed margins, other windows and
 * a refresh every 2 s still go through. Log prefix "DWMAP7:" (dbwin). */
#include <windows.h>
typedef struct { int l, r, t, b; } MAR7;
typedef long (WINAPI *PFNEXT)(HWND, const MAR7 *);
static SRWLOCK g_lk;
static struct { HWND h; MAR7 m; DWORD tick; } g_c[64];
static LONG g_skip, g_pass;
static PFNEXT g_ext;

static void dlog(const char *fmt, ULONG_PTR a, int b, int c, int d, int e, LONG f)
{
    char s[200];
    wsprintfA(s, fmt, a, b, c, d, e, f);
    OutputDebugStringA(s);
}

#pragma comment(linker, "/EXPORT:DwmExtendFrameIntoClientArea=DwmExtendFrame7")
long WINAPI DwmExtendFrame7(HWND h, const MAR7 *m)
{
    DWORD now = GetTickCount();
    int i, fr = -1, hit = 0;
    long hr;
    if (!g_ext) {
        HMODULE dm = LoadLibraryExW(L"dwmapi.dll", NULL, 0x800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
        g_ext = dm ? (PFNEXT)GetProcAddress(dm, "DwmExtendFrameIntoClientArea") : NULL;
        if (!g_ext) return (long)0x80004005;
    }
    if (m && IsWindow(h)) {
        AcquireSRWLockShared(&g_lk);
        for (i = 0; i < 64; i++)
            if (g_c[i].h == h) {
                hit = g_c[i].m.l == m->l && g_c[i].m.r == m->r && g_c[i].m.t == m->t && g_c[i].m.b == m->b &&
                      now - g_c[i].tick < 2000;
                break;
            }
        ReleaseSRWLockShared(&g_lk);
        if (hit) {
            LONG n = InterlockedIncrement(&g_skip);
            if (n <= 5 || n % 1000 == 0)
                dlog("DWMAP7: ExtendFrame hwnd %08x same margins %d,%d,%d,%d - skipped (#%d)\n", (ULONG_PTR)h,
                     m->l, m->r, m->t, m->b, n);
            return 0;
        }
    }
    hr = g_ext(h, m);
    if (InterlockedIncrement(&g_pass) <= 30 && m)
        dlog("DWMAP7: ExtendFrame hwnd %08x margins %d,%d,%d,%d -> %08x\n", (ULONG_PTR)h, m->l, m->r, m->t, m->b, hr);
    if (hr >= 0 && m) {
        AcquireSRWLockExclusive(&g_lk);
        for (i = 0; i < 64; i++) {
            if (g_c[i].h == h) { fr = i; break; }
            if (fr < 0 && (!g_c[i].h || !IsWindow(g_c[i].h))) fr = i;
        }
        if (fr < 0) fr = (int)(now % 64);
        g_c[fr].h = h; g_c[fr].m = *m; g_c[fr].tick = now;
        ReleaseSRWLockExclusive(&g_lk);
    }
    return hr;
}
#else
/* N18 Faz C.19 (WOW64): x86 stdcall, argument bytes from the Win7 x86 dwmapi (_scratch\wow7): #115 4, #120 8, #125 0xc,
   #126 8, #129 4, #130 0. */
typedef int I;
#pragma comment(linker, "/EXPORT:DwmpStartupViaUserInit=_DwmOk4@4,@115,NONAME")
#pragma comment(linker, "/EXPORT:DwmpSetAssessmentUsage=_DwmOk8@8,@120,NONAME")
#pragma comment(linker, "/EXPORT:DwmpDxBindSwapChain=_DwmNotImpl12@12,@125,NONAME")
#pragma comment(linker, "/EXPORT:DwmpDxUnbindSwapChain=_DwmNotImpl8@8,@126,NONAME")
#pragma comment(linker, "/EXPORT:DwmpDxgiDisableRedirection=_DwmOk4@4,@129,NONAME")
#pragma comment(linker, "/EXPORT:DwmpDxgiEnableRedirection=_DwmOk0@0,@130,NONAME")
__declspec(noinline) long __stdcall DwmOk0(void) { return 0; }
__declspec(noinline) long __stdcall DwmOk4(I a) { (void)a; return 0; }
__declspec(noinline) long __stdcall DwmOk8(I a, I b) { (void)a; (void)b; return 0; }
__declspec(noinline) long __stdcall DwmNotImpl8(I a, I b) { (void)a; (void)b; return (long)0x80004001; }
__declspec(noinline) long __stdcall DwmNotImpl12(I a, I b, I c) { (void)a; (void)b; (void)c; return (long)0x80004001; }
#endif
