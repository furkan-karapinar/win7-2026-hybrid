/*
 * dwmtrans.dll - win32k -> DWM protocol layer in front of the Win7 dwmredir (N18 Faz A: log only). Claude, 2026-11-30.
 * Win7 dwm.exe receives every kernel (win32k) and client message on its LPC port and hands it to
 * dwmredir!DwmRedirectionManagerDispatchMessage(IPortMessage *, REMOTE_PORT_VIEW const *). The patched Win7 dwm.exe
 * imports "dwmtrans.dll" instead of "dwmredir.dll" (same length); all other dwmredir exports forward unchanged to
 * the Win7 dwmredir.dll beside it (%windir%\dwm7). The 19041 kernel speaks the same protocol family with renumbered
 * message ids and larger payloads (reports\dwmport\dwmproto.tsv) - Faz B translates here. Faz A only logs:
 *   IPortMessage vtable slot 2 returns the PORT_MESSAGE (Win7 dwmredir does the same): u1 DataLength/TotalLength,
 *   u2 Type (0x8000 = from the kernel), then the DWM command DWORD at +0x28.
 * Per distinct (Type, command) the first 3 messages are logged with the first payload DWORDs, then every 500th;
 * a summary line every 2000 messages. Prefix "DWMTR7:" (kd).
 */
#include <windows.h>

#pragma comment(linker, "/EXPORT:DwmInitializeTransport=TrDwmInitializeTransport")   /* N18 Faz B: logged */
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerEnableMMCSS=TrDwmRedirectionManagerEnableMMCSS")   /* N18 Faz B: logged */
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerFailMessage=dwmredir.DwmRedirectionManagerFailMessage")
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerInitialize=TrDwmRedirectionManagerInitialize")   /* N18 Faz B: logged */
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerLockMemoryAllocations=TrDwmRedirectionManagerLockMemoryAllocations")   /* N18 Faz B: logged */
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerPlayingVideo=dwmredir.DwmRedirectionManagerPlayingVideo")
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerSetClientChannel=dwmredir.DwmRedirectionManagerSetClientChannel")
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerSetClientRenderTarget=dwmredir.DwmRedirectionManagerSetClientRenderTarget")
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerShouldRemainOnHibernate=dwmredir.DwmRedirectionManagerShouldRemainOnHibernate")
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerShutdown=TrDwmRedirectionManagerShutdown")   /* N18 Faz B: logged */
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerWaitForMultipleObjects=TrWaitForMultipleObjects")   /* N18 F.4 */
#pragma comment(linker, "/EXPORT:DwmShutdownTransport=TrDwmShutdownTransport")   /* N18 Faz B: logged */
#pragma comment(linker, "/EXPORT:DwmVersionCheck=TrDwmVersionCheck")   /* N18 Faz B: logged */
#pragma comment(linker, "/EXPORT:DwmRedirectionManagerDispatchMessage=TrDispatchMessage")

typedef struct IPortMessage IPortMessage;
typedef struct { void *qi, *addref; unsigned char *(__stdcall *GetMessage)(IPortMessage *); } IPortMessageVtbl;
struct IPortMessage { const IPortMessageVtbl *v; };
typedef LONG (__cdecl *PFN_DISPATCH)(IPortMessage *, const void *);

static PFN_DISPATCH g_real;
static LONG g_total;
#define NKEY 160
static DWORD g_key[NKEY];
static LONG g_cnt[NKEY];
static LONG g_nkeys;
static SRWLOCK g_lock = SRWLOCK_INIT;

static void out(const char *f, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e, DWORD g, DWORD h)
{
    char m[256];
    wsprintfA(m, f, a, b, c, d, e, g, h);
    OutputDebugStringA(m);
}

static LONG bump(DWORD key)
{
    LONG i, n;
    AcquireSRWLockExclusive(&g_lock);
    for (i = 0; i < g_nkeys && g_key[i] != key; i++) {}
    if (i == g_nkeys && g_nkeys < NKEY) { g_key[g_nkeys++] = key; }
    n = i < NKEY ? ++g_cnt[i] : 1;
    ReleaseSRWLockExclusive(&g_lock);
    return n;
}

static void log_msg(unsigned char *pm, LONG hr)
{
    WORD dlen = *(WORD *)pm, tlen = *(WORD *)(pm + 2), type = *(WORD *)(pm + 4);
    DWORD cmd = dlen >= 4 ? *(DWORD *)(pm + 0x28) : 0;
    DWORD key = ((DWORD)(type & 0x7fff) << 24) ^ cmd;
    LONG n = bump(key), t = InterlockedIncrement(&g_total);
    if (n <= 3 || n % 500 == 0) {
        DWORD p1 = dlen >= 8 ? *(DWORD *)(pm + 0x2c) : 0, p2 = dlen >= 12 ? *(DWORD *)(pm + 0x30) : 0;
        out("DWMTR7: type=%04x cmd=%08x len=%u/%u p=%08x %08x hr=%08x\n", type, cmd, dlen, tlen, p1, p2, (DWORD)hr);
        if (n <= 3) out("DWMTR7:   #%u of this kind, %u distinct kinds, %u total%c%c%c%c\n", (DWORD)n, (DWORD)g_nkeys,
                        (DWORD)t, ' ', ' ', ' ', ' ');
    }
    if (t % 2000 == 0) out("DWMTR7: summary %u messages, %u kinds%c%c%c%c%c\n", (DWORD)t, (DWORD)g_nkeys,
                           ' ', ' ', ' ', ' ', ' ');
}

/* N18 Faz C (dwm7r): 19041 win32k -> Win7 dwmredir kernel-only async messages, translated in place (every Win7
 * form is shorter). Layouts from the two dispatchers + handlers (offsets from the command DWORD at PORT_MESSAGE+0x28):
 *   19041 dwmredir CWindowManager::ProcessKernelOnlyAsyncLpc   Win7 dwmredir DwmProcessKernelOnlyAsyncMessage
 *   02 CreateSprite   0xb4: +4 hwnd +c parent +14 RECT +24 fl,    02 0x54: same through +28; S+20/S+24 equal,
 *                     S=+28: S+20,S+24,S+28(extra),S+2c bool         S+28 bool  <- 19041 S+2c
 *   06 UpdateSprite   0xc4: +4..+3c equal (flags, hasRect, rects,  06 0x5c: +3c <- +9c (0xc), +48 <- +a8 (surface),
 *                     style), +9c info, +a8 surf, +b0 fmt,+b4 cx,+b8 cy  +50/54/58 <- +b0/b4/b8
 *   11 ChildCreate    0x70: +4..+30 equal                          10 0x34 (+30 flag = 0)
 *   12 ChildLink      0x20: +4 +c +14, +1c extra                   11 0x1c
 *   13 ChildUnlink 0x14 -> 12;  14 ChildDestroy 0xc -> 13;  15 RectsChange 0x40 -> 14 MoveSize;
 *   16 StyleChange 0x14 -> 15;  35 OwnerChange 0x14 -> 37;  3a DxBindSwapChain 0x14 -> 3f
 *   03/04/05/07/0c unchanged.  19041-only ids that are other Win7 commands are dropped (S_OK). */
static LONG g_drop[8];

/* N18 Faz C.4 (dwm7z): Win7 CMilWindowContext::UpdateSprite opens/recreates the window's GDI redirection surface
 * only when flags bit 0x10 ("surface changed", flags = command+0xc) is set; the Win7 win32k set it on a new HLSURF.
 * The 19041 win32k sends the HLSURF (+0xa8) in every UpdateSprite and its dwmredir compares it itself, so 0x10 is
 * not reliably set (conhost sprite: fl=0xb, surface never opened -> black client area). Track the last surface per
 * sprite (+4, 8 bytes) and set 0x10 when it changes. */
#define NSPR 512
static ULONG64 g_spr[NSPR], g_sur[NSPR];
/* N18 Faz C.17: size of the surface the Win7 DWM last got 0x10 for. Tooltips/balloons get their redirection
 * surface while still 0x0 (cx=0) and keep the same surface handle when it grows; the Win7 DWM bound the 0x0
 * bitmap and never re-read it (no HLSurfGetDirtyRgn: empty, frameless tooltip; its SysShadow, created at full
 * size, showed). A size change now also sets 0x10 so the Win7 DWM re-opens the surface. */
static ULONG64 g_ssz[NSPR];
static LONG g_nspr, g_nsurlog;
/* N18 C.10 diag: last sprite info (+0x9c: flags, BLENDFUNCTION) per sprite, logged when it changes */
static ULONG64 g_ispr[64], g_iinf[64];
static LONG g_ninf, g_ninflog;
static void info_log(unsigned char *d)
{
    ULONG64 spr = *(ULONG64 *)(d + 4), inf = *(ULONG64 *)(d + 0x9c);
    LONG i, chg = 0;
    AcquireSRWLockExclusive(&g_lock);
    for (i = 0; i < g_ninf && g_ispr[i] != spr; i++) {}
    if (i == g_ninf) { i = g_ninf < 64 ? g_ninf++ : (LONG)(spr % 64); g_ispr[i] = spr; g_iinf[i] = inf; chg = 1; }
    else if (g_iinf[i] != inf) { g_iinf[i] = inf; chg = 1; }
    ReleaseSRWLockExclusive(&g_lock);
    if (chg && InterlockedIncrement(&g_ninflog) <= 120)
        out("DWMTR7: sprite %08x info %08x %08x %08x fl %08x cx=%d surf=%08x\n", (DWORD)spr, *(DWORD *)(d + 0x9c),
            *(DWORD *)(d + 0xa0), *(DWORD *)(d + 0xa4), *(DWORD *)(d + 0xc), *(DWORD *)(d + 0xb4), *(DWORD *)(d + 0xa8));
}
static void surf_flag(unsigned char *d)
{
    ULONG64 spr = *(ULONG64 *)(d + 4), sur = *(ULONG64 *)(d + 0xa8);
    ULONG64 sz = *(ULONG64 *)(d + 0xb4);   /* cx, cy */
    DWORD fl = *(DWORD *)(d + 0xc);
    LONG i, chg = 0;
    info_log(d);
    if (!sur) return;
    AcquireSRWLockExclusive(&g_lock);
    for (i = 0; i < g_nspr && g_spr[i] != spr; i++) {}
    if (i == g_nspr) {
        if (g_nspr < NSPR) { g_ssz[g_nspr] = sz; g_spr[g_nspr] = spr; g_sur[g_nspr++] = sur; chg = 1; }
        else { i = (LONG)(spr % NSPR); g_spr[i] = spr; g_sur[i] = sur; g_ssz[i] = sz; chg = 1; }   /* full: overwrite */
    } else if (g_sur[i] != sur) { g_sur[i] = sur; g_ssz[i] = sz; chg = 1; }
    else if (g_ssz[i] != sz) { g_ssz[i] = sz; chg = 2; }
    ReleaseSRWLockExclusive(&g_lock);
    if (chg && !(fl & 0x10)) {
        *(DWORD *)(d + 0xc) = fl | 0x10;
        if (*(DWORD *)(d + 0xb4) >= 300) {   /* N18 C.10 diag: full 19041 UpdateSprite of big new surfaces */
            static LONG nd;
            LONG k;
            if (InterlockedIncrement(&nd) <= 12)
                for (k = 0; k < 0xc4 / 4; k += 5)
                    out("DWMTR7: us %08x+%02x: %08x %08x %08x %08x %08x\n", (DWORD)spr, k * 4,
                        ((DWORD *)d)[k], k + 1 < 0x31 ? ((DWORD *)d)[k + 1] : 0, k + 2 < 0x31 ? ((DWORD *)d)[k + 2] : 0,
                        k + 3 < 0x31 ? ((DWORD *)d)[k + 3] : 0, k + 4 < 0x31 ? ((DWORD *)d)[k + 4] : 0);
        }
        if (chg == 2) {
            static LONG nr;
            if (InterlockedIncrement(&nr) <= 40)
                out("DWMTR7: sprite %08x surf %08x resized %dx%d -> +0x10 (C.17)\n", (DWORD)spr, (DWORD)sur,
                    *(DWORD *)(d + 0xb4), *(DWORD *)(d + 0xb8), 0, 0, 0);
        } else if (InterlockedIncrement(&g_nsurlog) <= 40)
            out("DWMTR7: sprite %08x new surf %08x fl %08x -> +0x10 cx=%d info=%08x %08x %08x\n", (DWORD)spr,
                (DWORD)sur, fl, *(DWORD *)(d + 0xb4), *(DWORD *)(d + 0x9c), *(DWORD *)(d + 0xa0), *(DWORD *)(d + 0xa4));
    }
}

/* N18 Faz C.8 (dwm7bf): desktop switch (UAC secure desktop, Ctrl+Alt+Del, SwitchDesktop). The 19041 win32k sends
 * the sprites of every desktop of the session and tells the DWM which one to show with the sync message
 * DwmSyncDesktopSwitch (type 0x8001, cmd 0x4000000f, len 0x10: +8 desktop index; Default 4, Winlogon 2, new desktops
 * 5..; the same index is the low DWORD of CreateSprite +0x58). The Win7 DWM has no desktop notion (its dwmredir
 * answers 0x4000000f with E_NOTIMPL, harmless). So every window sprite now reaches the Win7 DWM, but one whose
 * desktop is not the shown one is kept hidden: its kernel ShowSprite (0x07, +4 HSPRITE, +c state, same layout in
 * both) is remembered and forwarded as "hidden"; on a switch synthetic ShowSprites hide the old desktop's sprites
 * and restore the remembered state of the new desktop's. Window-less sprites (cursor) are not managed. Until the
 * first switch the shown desktop is the DWM's own (Default): learned from the first sprite of a window whose parent
 * is GetDesktopWindow(). CreateSprite fl bit0 = initially visible (cursor 1, console 3, tray 5, tooltips 0/4). */
static ULONG64 g_dspr[NSPR];
static DWORD g_ddesk[NSPR];
static BYTE g_dk[NSPR], g_dv[NSPR];         /* kernel state, state told to the Win7 DWM */
static LONG g_nd;
static DWORD g_active;                       /* 0: not known yet */
static ULONG64 g_pendHide;                   /* created on an inactive desktop: hide after the create */
/* N18 Faz C.12: with -Lui7 the Win7 DWM starts before logon, while the input desktop is Winlogon (LogonUI). Then the
 * shown desktop is not the DWM's own one: learn it from the first sprite of a window on another desktop instead, and
 * hide sprites of the DWM's own desktop created before that (g_resync -> desk_switch after the create). */
static int g_inputOther = -1;                /* -1 not checked, 1 input desktop != the DWM's own */
static int g_resync;

static int input_is_other(void)
{
    WCHAR a[64], b[64];
    char m[200];
    DWORD n;
    HDESK in = OpenInputDesktop(0, FALSE, 0);
    int r;
    if (!in) { out("DWMTR7: OpenInputDesktop failed %u -> input desktop taken as another (Winlogon)%c%c%c%c%c%c\n",
                   GetLastError(), ' ', ' ', ' ', ' ', ' ', ' '); return 1; }
    a[0] = b[0] = 0;
    GetUserObjectInformationW(in, UOI_NAME, a, sizeof(a), &n);
    GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, b, sizeof(b), &n);
    CloseDesktop(in);
    r = lstrcmpiW(a, b) != 0;
    wsprintfA(m, "DWMTR7: input desktop %S, own %S -> other=%d\n", a, b, r);
    OutputDebugStringA(m);
    return r;
}

static LONG desk_find(ULONG64 spr) { LONG i; for (i = 0; i < g_nd; i++) if (g_dspr[i] == spr) return i; return -1; }

static void desk_create(unsigned char *d, int foreign)
{
    ULONG64 spr = *(ULONG64 *)(d + 4);
    DWORD desk = *(DWORD *)(d + 0x58), fl = *(DWORD *)(d + 0x24);
    LONG i;
    if (!*(ULONG64 *)(d + 0xc) || !desk) return;
    AcquireSRWLockExclusive(&g_lock);
    if (g_inputOther < 0) g_inputOther = input_is_other();
    if (!g_active && foreign == g_inputOther) {
        g_active = desk;
        if (foreign) g_resync = 1;
        out("DWMTR7: desktop %u shown first (foreign=%u)%c%c%c%c%c\n", desk, (DWORD)foreign, ' ', ' ', ' ', ' ', ' ');
    }
    i = desk_find(spr);
    if (i < 0 && g_nd < NSPR) i = g_nd++;
    if (i >= 0) {
        g_dspr[i] = spr; g_ddesk[i] = desk; g_dk[i] = (BYTE)(fl & 1);
        g_dv[i] = (BYTE)(g_active ? desk == g_active : !foreign) ? g_dk[i] : 0;
        if (g_dk[i] && !g_dv[i]) g_pendHide = spr;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

static int desk_show(unsigned char *d)    /* kernel ShowSprite: 1 = keep it hidden */
{
    ULONG64 spr = *(ULONG64 *)(d + 4);
    LONG i;
    int hide = 0;
    AcquireSRWLockExclusive(&g_lock);
    if ((i = desk_find(spr)) >= 0) {
        g_dk[i] = *(DWORD *)(d + 0xc) != 0;
        hide = g_active && g_ddesk[i] != g_active;
        g_dv[i] = hide ? 0 : g_dk[i];
    }
    ReleaseSRWLockExclusive(&g_lock);
    return hide;
}

static void desk_gone(ULONG64 spr)
{
    LONG i;
    AcquireSRWLockExclusive(&g_lock);
    if ((i = desk_find(spr)) >= 0) {
        g_nd--;
        g_dspr[i] = g_dspr[g_nd]; g_ddesk[i] = g_ddesk[g_nd]; g_dk[i] = g_dk[g_nd]; g_dv[i] = g_dv[g_nd];
    }
    ReleaseSRWLockExclusive(&g_lock);
}

static int xlate(unsigned char *pm)   /* 0 dispatch, 1 drop */
{
    unsigned char *d = pm + 0x28, t[0xc4];
    WORD dl = *(WORD *)pm;
    DWORD cmd, nc = 0;
    WORD nl = 0;
    int i;
    if (dl < 4) return 0;
    cmd = *(DWORD *)d;
    if (!(*(WORD *)(pm + 4) & 0x8000)) {
        /* N18 C.9 (black taskbar): client (dwmapi) requests. Every process here uses the 19041 dwmapi, whose ids
         * are the Win7 ones shifted (dwmapi export -> command, tools: msgmap.py over both dwmapi builds):
         *   ExtendFrameIntoClientArea 19041 0x1a -> Win7 0x19, EnableBlurBehindWindow 0x21 -> 0x20 (both 0x1c bytes,
         *   same layout: +4 hwnd, +c MARGINS / flags,fEnable,hasRgn,fTransitionOnMaximized). Win7 dwmredir handles
         *   0x19/0x20 itself (CRedirectionManager, before uDWM). Other client commands are logged (log_msg). */
        /* Framing (dwmapi!CPortClient::SendRequest): DataLength = 8 + request; d+0 cmd, d+4 result, d+8 the request
         * struct itself, which starts with the cmd again -> both copies are renumbered. */
        static LONG nc7;
        DWORD to = 0;
        if (cmd == 0x4000001a && dl == 0x24) to = 0x40000019;
        else if (cmd == 0x40000021 && dl == 0x24) to = 0x40000020;
        if ((*(WORD *)(pm + 4) & 0xff) != 3 && InterlockedIncrement(&nc7) <= 60)   /* datagrams: dwm's own, noisy */
            out("DWMTR7: client type=%04x cmd=%08x len=%u -> %08x p=%08x %08x%c\n", *(WORD *)(pm + 4), cmd, dl, to,
                dl >= 12 ? *(DWORD *)(d + 8) : 0, dl >= 16 ? *(DWORD *)(d + 12) : 0, ' ');
        if (to) {
            *(DWORD *)d = to;
            if (*(DWORD *)(d + 8) == cmd) *(DWORD *)(d + 8) = to;
        }
        return 0;
    }
    /* N18 Faz C.6 (dwm7ap/aq): the 19041 win32k also gives the root desktop window (#32769, 1024x768, fl 0x15) a
     * sprite, the Win7 win32k never did. It is created first, so in the Win7 DWM window list it stays above Progman
     * (Progman's ZorderSprite has insertAfter 0) and its black GDI surface hides wallpaper and icons; only windows
     * z-ordered later appear above it. Drop its CreateSprite: the Win7 DWM never learns about it and every later
     * message for that sprite fails LookupContext harmlessly. HKLM\SOFTWARE\dwm7 "KeepRootSprite"=1 disables this. */
    /* N18 Faz C.7 (dwm7as): the 19041 win32k sends the sprites of every desktop of the session (CreateSprite +0x58:
     * 8-byte desktop id; DwmAsyncDesktopCreate 0x0d announces the ids, DwmSyncDesktopSwitch picks the shown one) and
     * the 19041 DWM composes only the active desktop. The Win7 DWM has no desktop notion (the Win7 win32k only
     * redirected the DWM's own desktop), so the Winlogon desktop's windows (LogonUI's ConsoleWindowClass, hwnd
     * 0x10040, desktop id 2) were composed on top of Default. Pass only sprites whose window lives on the DWM's own
     * desktop: GetAncestor(hwnd, GA_PARENT) of a top-level window is its desktop's root window, compared with
     * GetDesktopWindow(). Sprites without a window (cursor, hwnd 0) pass. HKLM\SOFTWARE\dwm7 "KeepAllDesktops"=1
     * disables this. */
    if (cmd == 0x40000002 && dl == 0xb4) {
        static int keep = -1, keepd = -1;
        static LONG nfor;
        char cls[16];
        HWND hw = (HWND)(ULONG_PTR)*(ULONG64 *)(d + 0xc), root = GetDesktopWindow(), par;
        if (keep < 0) {
            DWORD v = 0, sz = sizeof(v);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\dwm7", L"KeepRootSprite", RRF_RT_REG_DWORD, NULL, &v, &sz)) v = 0;
            keep = v != 0;
            v = 0; sz = sizeof(v);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\dwm7", L"KeepAllDesktops", RRF_RT_REG_DWORD, NULL, &v, &sz)) v = 0;
            keepd = v != 0;
            out("DWMTR7: own desktop root window %08x, KeepRootSprite=%u KeepAllDesktops=%u%c%c%c%c\n",
                (DWORD)(ULONG_PTR)root, (DWORD)keep, (DWORD)keepd, ' ', ' ', ' ', ' ');
        }
        if (!keep && GetClassNameA(hw, cls, sizeof(cls)) && !lstrcmpA(cls, "#32769")) {
            out("DWMTR7: root desktop window sprite %08x (hwnd %08x, #32769) not passed to the Win7 DWM%c%c%c%c%c\n",
                *(DWORD *)(d + 4), *(DWORD *)(d + 0xc), ' ', ' ', ' ', ' ', ' ');
            return 1;
        }
        if (!keepd && hw && root && (par = GetAncestor(hw, GA_PARENT)) != NULL && par != root) {
            if (InterlockedIncrement(&nfor) <= 20)
                out("DWMTR7: sprite %08x (hwnd %08x) is on another desktop (root %08x, id %08x:%08x) - composed hidden%c%c\n",
                    *(DWORD *)(d + 4), (DWORD)(ULONG_PTR)hw, (DWORD)(ULONG_PTR)par, *(DWORD *)(d + 0x58),
                    *(DWORD *)(d + 0x5c), ' ', ' ');
        }
        if (!keepd) desk_create(d, hw && root && (par = GetAncestor(hw, GA_PARENT)) != NULL && par != root);
    }
    if (cmd == 0x40000007 && dl == 0x10 && desk_show(d)) {
        static LONG nh;
        if (InterlockedIncrement(&nh) <= 20)
            out("DWMTR7: show %08x state %u kept hidden (inactive desktop)%c%c%c%c%c\n", *(DWORD *)(d + 4), *(DWORD *)(d + 0xc),
                ' ', ' ', ' ', ' ', ' ');
        *(DWORD *)(d + 0xc) = 0;
    }
    /* N18 F.3 (caption buttons): 19041 win32k asks the DWM DwmSyncHitTestQuery 0x40000018 (len 0x34: +4 hwnd,
     * +c msg, +10 thread value, +18 wParam, +20 lParam, +28 hit; reply +2c hit, +30 "DWM answered") from
     * xxxDCETrackCaptionButton, xxxDCEWindowHitTest2Internal and xxxSendNCHitTest. 0x40000018 is
     * DwmSyncGetTitleBarInfo for the Win7 DWM: its reply put another hit code into +2c, so the press on min/max/close
     * ended with "not on the button" and no WM_SYSCOMMAND. The Win7 win32k sent the same query as 0x40000017 with the
     * same layout (Win7 win32k!DwmSyncHitTestQuery: len 0x34, reply +2c/+30), answered by uDWM from the buttons it
     * draws itself. HKLM\SOFTWARE\dwm7 "CaptionTrack" (DWORD):
     *   2 (default): renumber to 0x40000017 and dispatch (Win7 uDWM hit-tests its own buttons);
     *   0: answer "not handled" (+30 = 0) -> 19041 kernel falls back to xxxTrackCaptionButton, whose button rects
     *      (xxxCalcCaptionButton, 19041 metrics) do not match the Win7 frame: max button 742..765 vs drawn ~712..736;
     *   1: answer +2c = +28 (button always counted as hit). */
    if (cmd == 0x40000018 && dl == 0x34) {
        static int mode = -1;
        static LONG nq;
        if (mode < 0) {
            DWORD v = 2, sz = sizeof(v);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\dwm7", L"CaptionTrack", RRF_RT_REG_DWORD, NULL, &v, &sz)) v = 2;
            mode = (int)v;
        }
        if (InterlockedIncrement(&nq) <= 20)
            out("DWMTR7: hit-test query hwnd=%08x msg=%x wp=%08x lp=%08x hit=%u -> mode %u%c\n", *(DWORD *)(d + 4),
                *(DWORD *)(d + 0xc), *(DWORD *)(d + 0x18), *(DWORD *)(d + 0x20), *(DWORD *)(d + 0x28), (DWORD)mode, ' ');
        if (mode == 2) { *(DWORD *)d = 0x40000017; return 0; }
        *(DWORD *)(d + 0x2c) = *(DWORD *)(d + 0x28);
        *(DWORD *)(d + 0x30) = mode ? 1 : 0;
        return 1;
    }
    switch (cmd) {
    case 0x40000002: if (dl == 0xb4) { nc = cmd; nl = 0x54; *(DWORD *)(d + 0x50) = *(DWORD *)(d + 0x54); } break;
    case 0x40000006:
        if (dl == 0xc4) {
            surf_flag(d);
            /* N18 Faz C.4 (dwm7ab/ac): sprite info (+0x9c, 12 bytes). Win7 ChooseSurfacePixelFormat picks X8 (0x58,
             * alpha ignored) only if info[0] bit0 is set and info[7] != 1 (per-pixel alpha); the 19041 win32k leaves
             * bit0 clear (conhost: 00000002 00ff0000, cursor: 01000002 01ff0000) -> 0x57, GDI's alpha byte 0 makes the
             * window transparent. Opaque = no per-pixel alpha -> set bit0. */
            /* dwm7ai: only for sysmem section surfaces (info bit1, conhost). Windows whose 19041 redirection surface
             * is a DX shared texture (notepad/calc/taskbar: info 0, OpenSharedResource fmt 87) take the other Win7
             * path, CMilWindowContext::UpdateIgnoreAlphaChannel, which ignores alpha only while bit0 is CLEAR. */
            if ((d[0x9c] & 2) && d[0x9c + 7] != 1) d[0x9c] |= 1;
            for (i = 0; i < 0xc4; i++) t[i] = d[i];
            for (i = 0; i < 0xc; i++) d[0x3c + i] = t[0x9c + i];
            for (i = 0; i < 0x14; i++) d[0x48 + i] = t[0xa8 + i];   /* surf q, fmt, cx, cy */
            nc = cmd; nl = 0x5c;
        }
        break;
    case 0x40000011: if (dl == 0x70) { nc = 0x40000010; nl = 0x34; *(DWORD *)(d + 0x30) = 0; } break;
    case 0x40000012: if (dl == 0x20) { nc = 0x40000011; nl = 0x1c; } break;
    case 0x40000013: if (dl == 0x14) { nc = 0x40000012; nl = 0x14; } break;
    case 0x40000014: if (dl == 0x0c) { nc = 0x40000013; nl = 0x0c; } break;
    case 0x40000015: if (dl == 0x40) { nc = 0x40000014; nl = 0x40; } break;
    case 0x40000016: if (dl == 0x14) { nc = 0x40000015; nl = 0x14; } break;
    /* N18 Faz C.10 (dwm7c10b): window region. 19041 win32k sends 0x40000081 {+4 hwnd, +0x10 has, +0x14 type,
     * +0x18 nrects, RECT[n]} (len 0x1c + 16n; 0x1c = region removed). The Win7 win32k sent 0x40000016 {+4 hwnd}
     * (len 0xc) and Win7 dwmredir (window + 0xfc) re-reads the region itself with user32!GetWindowRgnEx. Without it
     * the Start menu (SetWindowRgn 0,0,407,461) and the balloon tooltips keep a stale/no region: Win7 DWM then
     * drops the Start menu's blur and clips the balloons. Translate to the Win7 notification. */
    case 0x40000081: if (dl >= 0x1c) { nc = 0x40000016; nl = 0xc; } break;
    case 0x40000035: if (dl == 0x14) { nc = 0x40000037; nl = 0x14; } break;
    case 0x4000003a: if (dl == 0x14) { nc = 0x4000003f; nl = 0x14; } break;
    case 0x40000010: case 0x40000029: case 0x40000034: case 0x40000038: case 0x4000003f:
    case 0x40000043: case 0x40000044: case 0x40000045:
        i = (int)(cmd & 7);
        if (InterlockedIncrement(&g_drop[i]) <= 2)
            out("DWMTR7: drop 19041-only cmd=%08x len=%u (collides with a Win7 id)%c%c%c%c%c\n", cmd, dl, ' ', ' ', ' ', ' ', ' ');
        return 1;
    default: return 0;
    }
    if (!nl) return 0;
    *(DWORD *)d = nc;
    *(WORD *)pm = nl;
    *(WORD *)(pm + 2) = (WORD)(nl + 0x28);
    return 0;
}

/* N18 Faz C.4 (dwm7ad): Win7 win32k sent DirtySprite (Win7 cmd 0x40000004, len 0x18: +4 flags, +8 HSPRITE,
 * +0x10 update id) after GDI drew into a redirection surface; Win7 dwmredir -> GdiSpriteBitmap_NotifyDirty ->
 * Win7 dwmcore CMilGdiSpriteBitmap::NotifyDirty (flags bit0 = fetch the kernel dirty region, gdi #1007) and only
 * then copies the pixels. The 19041 win32k has no such message (its dwmcore polls), so window contents stayed black.
 * Synthesize it: on the port thread, at most every 30 ms, one DirtySprite per known sprite with a surface (the
 * kernel returns an empty region when nothing changed). Header copied from a real kernel message. */
static unsigned char g_tmpl[0x28];
static int g_haveTmpl;
static DWORD g_lastDirty;
static LONG g_dirtyLog;
static unsigned char *__stdcall fake_get(IPortMessage *m);
static const IPortMessageVtbl g_fakeVt = { NULL, NULL, fake_get };
static struct { IPortMessage pm; unsigned char buf[0x28 + 0x18]; } g_fake = { { &g_fakeVt }, { 0 } };
static unsigned char *__stdcall fake_get(IPortMessage *m) { UNREFERENCED_PARAMETER(m); return g_fake.buf; }

static void sprite_gone(ULONG64 spr)
{
    LONG i;
    AcquireSRWLockExclusive(&g_lock);
    for (i = 0; i < g_nspr; i++)
        if (g_spr[i] == spr) {
            g_spr[i] = g_spr[g_nspr - 1]; g_sur[i] = g_sur[g_nspr - 1]; g_ssz[i] = g_ssz[g_nspr - 1]; g_nspr--;
            break;
        }
    ReleaseSRWLockExclusive(&g_lock);
}

/* N18 F.4 (resize lag): inject_dirty ran only after a port message, so a window that painted after the last kernel
 * message of a burst (maximize/restore: the app repaints after its UpdateSprite) kept showing its old pixels until
 * some unrelated message arrived (~15 s; a new Explorer window could stay black). The Win7 win32k sent DirtySprite
 * from its own timer.
 * F.4 v1 ran the flush on its own thread under a lock shared with the port thread: it froze the USB image at the
 * Welcome screen (flush thread inside win32k holding the lock, port thread waiting on it - a sync kernel message
 * can then never be answered). So the Win7 dwmredir is only ever called on the port thread:
 * F.4 v2: the Win7 dwm.exe port loop does not block in NtReplyWaitReceivePort: it first waits in
 * dwmredir!DwmRedirectionManagerWaitForMultipleObjects(1, &port, &index) (dwm.exe 0x100001020; dwmredir runs its
 * own timed work inside that wait and returns only when a caller handle is signaled) and receives only when the
 * port is signaled. That export goes through this DLL, so TrWaitForMultipleObjects (below) adds one handle of its
 * own: a one-shot waitable timer, re-armed on every wait to 50 ms (200 ms when no kernel message came for 3 s).
 * When the timer is what woke the wait, the DirtySprite flush runs right there - on the port thread, between two
 * messages, exactly like the after-dispatch flush - and the wait starts again. No extra thread, no lock.
 * g_fake/spr[] are port-thread only. */
static const void *g_kview;                 /* view of the last kernel message */
static DWORD g_lastKmsg, g_portTid;
static LONG g_stop, g_haveKview, g_idleN;

static void inject_dirty(const void *view, DWORD iv)
{
    static ULONG64 spr[NSPR];               /* port thread only; static: no __chkstk under /NODEFAULTLIB */
    LONG n, i;
    DWORD now = GetTickCount();
    if (!g_haveTmpl || now - g_lastDirty < iv) return;
    g_lastDirty = now;
    AcquireSRWLockShared(&g_lock);
    for (n = 0; n < g_nspr; n++) ((volatile ULONG64 *)spr)[n] = g_spr[n];   /* volatile: no memcpy */
    ReleaseSRWLockShared(&g_lock);
    for (i = 0; i < n; i++) {
        unsigned char *b = g_fake.buf, *d = b + 0x28;
        LONG hr;
        int k;
        for (k = 0; k < 0x28; k++) b[k] = g_tmpl[k];
        *(WORD *)b = 0x18; *(WORD *)(b + 2) = 0x28 + 0x18;
        for (k = 0; k < 0x18; k++) d[k] = 0;
        *(DWORD *)d = 0x40000004; *(DWORD *)(d + 4) = 1; *(ULONG64 *)(d + 8) = spr[i];
        hr = g_real(&g_fake.pm, view);
        if (InterlockedIncrement(&g_dirtyLog) <= 12 || hr < 0 && g_dirtyLog < 60)
            out("DWMTR7: DirtySprite(synth) sprite %08x%08x -> %08x%c%c%c%c\n", (DWORD)(spr[i] >> 32), (DWORD)spr[i],
                (DWORD)hr, ' ', ' ', ' ', ' ');
        if (hr < 0) sprite_gone(spr[i]);   /* LookupContext failed: sprite destroyed */
    }
}

static LONG show_inject(ULONG64 spr, DWORD state, const void *view)
{
    unsigned char *b = g_fake.buf, *d = b + 0x28;
    int k;
    if (!g_haveTmpl) return E_FAIL;
    for (k = 0; k < 0x28; k++) b[k] = g_tmpl[k];
    *(WORD *)b = 0x10; *(WORD *)(b + 2) = 0x28 + 0x10;
    for (k = 0; k < 0x18; k++) d[k] = 0;
    *(DWORD *)d = 0x40000007; *(ULONG64 *)(d + 4) = spr; *(DWORD *)(d + 0xc) = state;
    return g_real(&g_fake.pm, view);
}

static void desk_switch(DWORD desk, const void *view)
{
    static ULONG64 spr[NSPR];               /* port thread only */
    static BYTE st[NSPR];
    LONG i, n = 0, on = 0, off = 0, bad = 0;
    DWORD old;
    AcquireSRWLockExclusive(&g_lock);
    old = g_active;
    g_active = desk;
    for (i = 0; i < g_nd; i++) {
        BYTE want = g_ddesk[i] == desk ? g_dk[i] : 0;
        if (want != g_dv[i]) { g_dv[i] = want; spr[n] = g_dspr[i]; st[n++] = want; }
    }
    ReleaseSRWLockExclusive(&g_lock);
    for (i = 0; i < n; i++) {
        if (show_inject(spr[i], st[i], view) < 0) bad++;
        if (st[i]) on++; else off++;
    }
    out("DWMTR7: desktop switch %u -> %u: %u sprites shown, %u hidden, %u failed (%u tracked)%c\n", old, desk,
        (DWORD)on, (DWORD)off, (DWORD)bad, (DWORD)g_nd, ' ');
}

/* diagnostics: first-chance exceptions in the Win7 dwm (code, module+offset, two args), logging only */
static LONG g_vehN;
static LONG CALLBACK veh(EXCEPTION_POINTERS *ep)
{
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    HMODULE m = NULL;
    char nm[64];
    DWORD c = er->ExceptionCode;
    if (c == 0x406D1388 || c == 0x40010006 || c == 0x4001000A || c == DBG_PRINTEXCEPTION_C) return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_vehN) > 12) return EXCEPTION_CONTINUE_SEARCH;
    nm[0] = 0;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)er->ExceptionAddress, &m))
        GetModuleFileNameA(m, nm, sizeof(nm));
    {
        char s[300];
        wsprintfA(s, "DWMTR7: EXC %08lx at %s+%lx args %p %p tid=%lu\n", c, nm,
                  (DWORD)((ULONG_PTR)er->ExceptionAddress - (ULONG_PTR)m), (void *)er->ExceptionInformation[0],
                  (void *)er->ExceptionInformation[1], GetCurrentThreadId());
        OutputDebugStringA(s);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

/* N18 Faz C.6 (dwm7ap) diagnostics: sprite lifetime / z-order / show messages with the window class, to find why the
 * desktop sprite (wallpaper content valid in its texture) is not visible. 19041 layouts (offsets from the command):
 * 02 Create +4 hwnd +c parent +14 RECT +24 fl; 03 Destroy +4; 05 Zorder +4 sprite +c insertAfter; 07 Show +4 +c. */
typedef int (WINAPI *PFN_GCN)(HWND, LPSTR, int);
static LONG g_trN;
static void tr_log(const unsigned char *pm, LONG hr)
{
    static PFN_GCN gcn;
    const unsigned char *d = pm + 0x28;
    WORD dl = *(const WORD *)pm;
    DWORD cmd;
    char cls[48], m[400];
    ULONG64 a, b;
    if (!(*(const WORD *)(pm + 4) & 0x8000) || dl < 0xc) return;
    cmd = *(const DWORD *)d;
    {   /* N18 C.10 diag: every server message about the Start menu (first DV2ControlHost created with fl bit0)
         * and about the latest DwmProbe window, for comparison */
        static ULONG64 wspr[2]; static DWORD whw[2]; static LONG nw;
        int w;
        if (cmd == 0x40000002 && dl >= 0x28) {
            char c2[32];
            if (!gcn) { HMODULE u = GetModuleHandleW(L"user32.dll"); gcn = u ? (PFN_GCN)GetProcAddress(u, "GetClassNameA") : NULL; }
            if (gcn && gcn((HWND)(ULONG_PTR)*(const ULONG64 *)(d + 0xc), c2, sizeof(c2))) {
                w = !lstrcmpA(c2, "DwmProbe") ? 1 : (!lstrcmpA(c2, "DV2ControlHost") && !wspr[0] && (*(const DWORD *)(d + 0x24) & 1)) ? 0 : -1;
                if (w >= 0) { wspr[w] = *(const ULONG64 *)(d + 4); whw[w] = *(const DWORD *)(d + 0xc); }
            }
        }
        for (w = 0; w < 2; w++)
            if (wspr[w] && cmd != 0x40000006 && (*(const ULONG64 *)(d + 4) == wspr[w] || *(const DWORD *)(d + 4) == whw[w] ||
                                                 (dl >= 0x14 && *(const ULONG64 *)(d + 0xc) == wspr[w])) && InterlockedIncrement(&nw) <= 120) {
                char *q = m; int k;
                q += wsprintfA(q, "DWMTR7: %s %08x len=%u hr=%08x:", w ? "PR" : "SM", cmd, (DWORD)dl, (DWORD)hr);
                for (k = 4; k + 4 <= dl && k < 0x60; k += 4) q += wsprintfA(q, " %08x", *(const DWORD *)(d + k));
                lstrcatA(q, "\n");
                OutputDebugStringA(m);
            }
    }
    if (cmd == 0x40000002 || cmd == 0x4000000d) {              /* dwm7as: raw payload (desktop id hunt) */
        static LONG nraw;
        int k;
        if (InterlockedIncrement(&nraw) <= 40 || cmd == 0x4000000d) {
            char *q = m;
            q += wsprintfA(q, "DWMTR7: RAW %08x len=%u:", cmd, (DWORD)dl);
            for (k = 4; k + 4 <= dl && k < 0x80; k += 4) q += wsprintfA(q, " %08x", *(const DWORD *)(d + k));
            lstrcatA(q, "\n");
            OutputDebugStringA(m);
        }
    }
    if (cmd != 0x40000002 && cmd != 0x40000003 && cmd != 0x40000005 && cmd != 0x40000007) return;
    if (InterlockedIncrement(&g_trN) > 400) return;
    if (!gcn) { HMODULE u = GetModuleHandleW(L"user32.dll"); gcn = u ? (PFN_GCN)GetProcAddress(u, "GetClassNameA") : NULL; }
    a = *(const ULONG64 *)(d + 4);
    b = dl >= 0x14 ? *(const ULONG64 *)(d + 0xc) : 0;
    cls[0] = 0;
    if (cmd == 0x40000002 && gcn && !gcn((HWND)(ULONG_PTR)b, cls, sizeof(cls))) cls[0] = 0;   /* +c = hwnd */
    if (cmd == 0x40000002 && dl >= 0x28)
        wsprintfA(m, "DWMTR7: TR create %08x par=%08x rc=%d,%d,%d,%d fl=%08x [%s] hr=%08x\n", (DWORD)a, (DWORD)b,
                  *(const int *)(d + 0x14), *(const int *)(d + 0x18), *(const int *)(d + 0x1c), *(const int *)(d + 0x20),
                  *(const DWORD *)(d + 0x24), cls, (DWORD)hr);
    else
        wsprintfA(m, "DWMTR7: TR %s %08x arg=%08x%08x len=%u [%s] hr=%08x\n",
                  cmd == 0x40000003 ? "destroy" : cmd == 0x40000005 ? "zorder" : "show", (DWORD)a, (DWORD)(b >> 32),
                  (DWORD)b, (DWORD)dl, cls, (DWORD)hr);
    OutputDebugStringA(m);
}

LONG __cdecl TrDispatchMessage(IPortMessage *msg, const void *view)
{
    unsigned char *pm;
    LONG hr;
    if (!g_real) {
        HMODULE h = LoadLibraryW(L"dwmredir.dll");    /* the Win7 one beside us (application directory) */
        g_real = h ? (PFN_DISPATCH)GetProcAddress(h, "DwmRedirectionManagerDispatchMessage") : NULL;
        out("DWMTR7: Faz A logger up, Win7 dwmredir=%08x%08x dispatch ok=%u%c%c%c%c\n",
            (DWORD)((ULONG_PTR)h >> 32), (DWORD)(ULONG_PTR)h, g_real != NULL, ' ', ' ', ' ', ' ');
        if (!g_real) return E_FAIL;
        AddVectoredExceptionHandler(1, veh);
    }
    pm = msg && msg->v ? msg->v->GetMessage(msg) : NULL;
    if (pm) {                                          /* copy first: a sync reply may reuse the buffer */
        unsigned char c[0x34], c2[0x28 + 0x80];
        WORD tl = *(WORD *)(pm + 2), i;
        for (i = 0; i < sizeof(c2); i++) c2[i] = i < tl ? pm[i] : 0;
        if (*(WORD *)c2 > sizeof(c2) - 0x28) *(WORD *)c2 = sizeof(c2) - 0x28;
        for (i = 0; i < sizeof(c); i++) c[i] = i < tl ? pm[i] : 0;
        if (tl < 0x28) *(WORD *)c = 0;                 /* header only: no command */
        else if (*(WORD *)c > tl - 0x28) *(WORD *)c = (WORD)(tl - 0x28);
        if (tl >= 0x28 + 0xc4 && *(WORD *)pm == 0xc4 && *(DWORD *)(pm + 0x28) == 0x40000006) {
            static LONG n6;
            if (InterlockedIncrement(&n6) <= 16)
                out("DWMTR7: UpdateSprite19041 fl=%08x surf=%08x%08x fmt=%x cx=%d cy=%d new=%08x\n", *(DWORD *)(pm + 0x34),
                    *(DWORD *)(pm + 0xd4), *(DWORD *)(pm + 0xd0), *(DWORD *)(pm + 0xd8), *(DWORD *)(pm + 0xdc),
                    *(DWORD *)(pm + 0xe0), *(DWORD *)(pm + 0xe4));
        }
        if (tl >= 0x28 && (*(WORD *)(pm + 4) & 0x8000) && !g_haveTmpl) {
            for (i = 0; i < 0x28; i++) g_tmpl[i] = pm[i];
            g_haveTmpl = 1;
        }
        if (tl >= 0x28 && (*(WORD *)(pm + 4) & 0x8000)) {   /* F.4: kernel message: view, time, port thread */
            g_kview = view; g_lastKmsg = GetTickCount(); g_portTid = GetCurrentThreadId(); g_haveKview = 1;
        }
        if (tl >= 0x28 + 0xc && *(WORD *)pm >= 0xc && *(DWORD *)(pm + 0x28) == 0x40000003 && (*(WORD *)(pm + 4) & 0x8000))
        {   sprite_gone(*(ULONG64 *)(pm + 0x2c));      /* DestroySprite (+4 HSPRITE), same id in both */
            desk_gone(*(ULONG64 *)(pm + 0x2c)); }
        g_pendHide = 0;
        hr = xlate(pm) ? S_OK : g_real(msg, view);
        if (g_pendHide && hr >= 0) show_inject(g_pendHide, 0, view);   /* created visible on an inactive desktop */
        g_pendHide = 0;
        if (g_resync) { g_resync = 0; desk_switch(g_active, view); }   /* N18 C.12: hide own-desktop sprites shown so far */
        if (tl >= 0x28 + 0xc && *(DWORD *)(c2 + 0x28) == 0x4000000f && (*(WORD *)(c2 + 4) & 0x8000) && *(DWORD *)(c2 + 0x30))
            desk_switch(*(DWORD *)(c2 + 0x30), view);   /* DwmSyncDesktopSwitch +8 = desktop index */
        if (hr >= 0 && !(*(WORD *)(c2 + 4) & 0x8000) && *(WORD *)c2 == 0x24 &&
            (*(DWORD *)(c2 + 0x28) == 0x40000021 || *(DWORD *)(c2 + 0x28) == 0x4000001a)) {
            /* N18 C.9: the new blur/glass state only shows once the window's surface is composed again; explorer
             * sets it right after the taskbar's first paint, so the bar stayed black until something repainted it.
             * Ask the owner for a repaint (posted, served after this request is answered). +0x34 = HWND. */
            HWND w = (HWND)(ULONG_PTR)*(DWORD *)(c2 + 0x34);
            if (IsWindow(w)) RedrawWindow(w, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ALLCHILDREN);
        }
        if (!(*(WORD *)(c2 + 4) & 0x8000) && *(WORD *)c2 == 0x24 && *(DWORD *)(c2 + 0x28) == 0x40000021) {
            static LONG nb;   /* N18 C.10 diag: BlurBehind request + server result (reply reuses pm: +0x2c) */
            if (InterlockedIncrement(&nb) <= 40)
                out("DWMTR7: blur hwnd=%08x fl=%x en=%u rgn=%u trans=%u disp=%08x res=%08x\n", *(DWORD *)(c2 + 0x34),
                    *(DWORD *)(c2 + 0x3c), *(DWORD *)(c2 + 0x40), *(DWORD *)(c2 + 0x44), *(DWORD *)(c2 + 0x48),
                    (DWORD)hr, *(DWORD *)(pm + 0x2c));
            if (nb <= 40 && *(DWORD *)(c2 + 0x44))
                out("DWMTR7: blur view=%08x%08x [%08x %08x %08x %08x]\n", (DWORD)((ULONG_PTR)view >> 32),
                    (DWORD)(ULONG_PTR)view, view ? ((const DWORD *)view)[0] : 0, view ? ((const DWORD *)view)[2] : 0,
                    view ? ((const DWORD *)view)[4] : 0, view ? ((const DWORD *)view)[5] : 0, ' ');
            if (nb <= 40 && *(DWORD *)(c2 + 0x44) && view && ((const ULONG_PTR *)view)[2]) {
                const DWORD *r = (const DWORD *)((const ULONG_PTR *)view)[2];   /* RGNDATAHEADER + rects */
                out("DWMTR7: blur rgn hdr sz=%u type=%u n=%u bytes=%u bound=%d,%d,%d\n", r[0], r[1], r[2], r[3], r[4],
                    r[5], r[6]);
                out("DWMTR7: blur rgn bound.b=%d r0=%d,%d,%d,%d%c%c\n", r[7], r[8], r[9], r[10], r[11], ' ', ' ');
            }
        }
        log_msg(c, hr);
        if (tl >= 0x28) tr_log(c2, hr);
        inject_dirty(view, 30);
        return hr;
    }
    return g_real(msg, view);
}

/* N18 Faz B (dwm7k): which step of CRedirectionState::StartTransport / StartDesktopComposition / StopTransport
 * runs - pass-through wrappers (x64: four register arguments forwarded unchanged), result logged. */
typedef LONG (__cdecl *PFN_4)(void *, void *, void *, void *);
static int strstr_a(const char *h, const char *n)   /* no CRT */
{
    for (; *h; h++) { const char *a = h, *b = n; while (*b && *a == *b) { a++; b++; } if (!*b) return 1; }
    return 0;
}
static PFN_4 redir(const char *n)
{
    HMODULE h = LoadLibraryW(L"dwmredir.dll");
    return h ? (PFN_4)GetProcAddress(h, n) : NULL;
}
#define WRAP(n) \
LONG __cdecl Tr##n(void *a, void *b, void *c, void *d) \
{ \
    static PFN_4 f; LONG r; \
    if (!f) f = redir(#n); \
    if (strstr_a(#n, "Shutdown")) g_stop = 1; \
    r = f ? f(a, b, c, d) : (LONG)0x8007007f; \
    out("DWMTR7: " #n "(%x,%x) -> %08x tid=%u\n", (DWORD)(ULONG_PTR)a, (DWORD)(ULONG_PTR)b, (DWORD)r, \
        GetCurrentThreadId(), 0, 0, 0); \
    return r; \
}
WRAP(DwmInitializeTransport)
WRAP(DwmShutdownTransport)
WRAP(DwmRedirectionManagerLockMemoryAllocations)
WRAP(DwmRedirectionManagerShutdown)
WRAP(DwmRedirectionManagerEnableMMCSS)
WRAP(DwmVersionCheck)
WRAP(DwmRedirectionManagerInitialize)

/* N18 F.4 v2 (see inject_dirty): idle DirtySprite flush on the port thread. dwmredir's wait takes the caller's
 * handles first (index = WAIT_OBJECT_0 + i) and appends its own after them, so one extra caller handle is safe. */
typedef LONG (__cdecl *PFN_WFMO)(DWORD, HANDLE *, DWORD *);
LONG __cdecl TrWaitForMultipleObjects(DWORD n, HANDLE *h, DWORD *idx)
{
    static PFN_WFMO f;
    static HANDLE tmr;
    HANDLE hh[8];
    DWORD i;
    LONG hr;
    if (!f) f = (PFN_WFMO)redir("DwmRedirectionManagerWaitForMultipleObjects");
    if (!f) return (LONG)0x8007007f;
    if (!tmr) {
        tmr = CreateWaitableTimerW(NULL, FALSE, NULL);           /* synchronization timer: reset when it wakes a wait */
        out("DWMTR7: F.4 idle-flush timer ok=%u (tid %u)%c%c%c%c%c%c\n", tmr ? (DWORD)1 : 0, GetCurrentThreadId(), ' ',
            ' ', ' ', ' ', ' ');
        if (!tmr) tmr = INVALID_HANDLE_VALUE;
    }
    for (i = 0; i < n && i < 7; i++) hh[i] = h[i];
    for (;;) {
        LARGE_INTEGER due;
        DWORD iv;
        if (g_stop || tmr == INVALID_HANDLE_VALUE || n > 6 || !idx || !g_haveKview || !g_haveTmpl ||
            GetCurrentThreadId() != g_portTid)
            return f(n, h, idx);
        iv = GetTickCount() - g_lastKmsg < 3000 ? 50 : 200;
        due.QuadPart = -(LONGLONG)iv * 10000;
        if (!SetWaitableTimer(tmr, &due, 0, NULL, NULL, FALSE)) {
            static LONG ns;
            if (InterlockedIncrement(&ns) <= 5) out("DWMTR7: F.4 SetWaitableTimer failed %u%c%c%c%c%c%c\n", GetLastError(),
                                                    ' ', ' ', ' ', ' ', ' ', ' ');
            return f(n, h, idx);
        }
        hh[n] = tmr;
        hr = f(n + 1, hh, idx);
        if (hr < 0 || *idx != n) {                               /* a caller handle (or an error): as before */
            CancelWaitableTimer(tmr);
            return hr;
        }
        /* g_idleN: idle-flush count (read it with kd; periodic OutputDebugString lines from here did not reach kd) */
        if (InterlockedIncrement(&g_idleN) == 1)
            out("DWMTR7: F.4 idle flush on the port thread (tid %u)%c%c%c%c%c%c\n", GetCurrentThreadId(), ' ', ' ',
                ' ', ' ', ' ', ' ');
        inject_dirty(g_kview, iv / 2);                           /* iv/2: timer and tick granularity */
    }
}
