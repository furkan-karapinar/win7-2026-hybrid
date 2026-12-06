/*
 * uxthem7.dll - Win7 uxtheme ordinal compatibility forwarder (N16n). Claude, 2026-11-29.
 * Win7 sethc imports uxtheme #4 (ApplyTheme); 19041 uxtheme forwards #4 to SHUNIMPL (tools\ordmap.py), so loading
 * sethc fails. Patched sethc loads "uxthem7.dll" (same length as "UxTheme.dll"): every 19041 uxtheme export forwards
 * at its own ordinal, #4 returns E_NOTIMPL (sethc only applies the high-contrast theme through it).
 * Win7 themeui also delay-imports #13 (DrawNCPreview, SHUNIMPL in 19041): E_NOTIMPL, no non-client preview.
 *
 * N16w (2026-11-30): Win7 explorer taskbar classes. Win7 explorer opens OpenThemeData(hwnd, "TrayNotify") and
 * ("ShowDesktop" | "VerticalShowDesktop"); 19041 aero.msstyles only has "TrayNotifyHoriz::TrayNotify" /
 * "TaskbarShowDesktop", so both return NULL and explorer falls back to classic painting:
 *   CTrayNotify::_Paint        FillRect(COLOR_BTNFACE) -> alpha-0 GDI pixels on the composited taskbar, DWM adds
 *                              240,240,240 to the glass -> white notification area (bn181b: 244,255,255).
 *   CShowDesktopButton::_Paint FillRect + DrawEdge -> grey classic button.
 * Here those two classes get a real 19041 theme handle (metrics, margins and fonts keep working) and
 * DrawThemeBackground for them is drawn by us: the 19041 parts are opaque white placeholder fills (Win10 explorer
 * never paints them), so the tray background stays glass (explorer already drew it with DrawThemeParentBackground)
 * plus a thin separator, and the show-desktop button is a translucent Win7-like glass strip with hot/pressed states.
 * The show-desktop button actually does SetWindowTheme(hwnd, "ShowDesktop") + OpenThemeData(hwnd, "Button"), so the
 * windows are remembered in SetWindowTheme. The clock opens "Clock" (subapp "TrayNotifyComposited"); it is mapped to
 * "TrayNotify::Clock" (opened without hwnd: the subapp hides it) and its DrawThemeText becomes white
 * DrawThemeTextEx(DTT_COMPOSITED) - plain GDI text into the clock's 32bpp DIB left alpha 0 (white boxes, bn182-184).
 */
#include <windows.h>
#include <intrin.h>
#pragma intrinsic(_ReturnAddress)
#include "uxthem7_exports.h"
#pragma comment(linker, "/EXPORT:ApplyTheme_ord4=ApplyThemeStub,@4,NONAME")
__declspec(noinline) long ApplyThemeStub(void) { return (long)0x80004001; }
#pragma comment(linker, "/EXPORT:DrawNCPreview_ord13=ApplyThemeStub,@13,NONAME")

typedef HANDLE HTHEME7;
typedef HTHEME7 (WINAPI *PFN_OPEN)(HWND, LPCWSTR);
typedef HRESULT (WINAPI *PFN_DRAW)(HTHEME7, HDC, int, int, LPCRECT, LPCRECT);
typedef HRESULT (WINAPI *PFN_CLOSE)(HTHEME7);

enum { K_NONE = 0, K_TRAY = 1, K_SHOWDESK = 2, K_CLOCK = 4, NSLOT = 32 };
static HTHEME7 volatile g_h[NSLOT];
static LONG volatile g_k[NSLOT];
static LONG volatile g_logged;
static HWND volatile g_sdw[8];   /* windows given SetWindowTheme(.., "ShowDesktop" | "VerticalShowDesktop") */

static FARPROC real(const char *name)
{
    HMODULE m = GetModuleHandleW(L"uxtheme.dll");
    if (!m) m = LoadLibraryW(L"uxtheme.dll");
    return m ? GetProcAddress(m, name) : NULL;
}

static void track(HTHEME7 h, LONG kind)
{
    int i;
    for (i = 0; i < NSLOT; i++)
        if (!InterlockedCompareExchangePointer((PVOID volatile *)&g_h[i], h, NULL)) { InterlockedExchange(&g_k[i], kind); return; }
}

static LONG kind_of(HTHEME7 h)
{
    int i;
    if (!h) return K_NONE;
    for (i = 0; i < NSLOT; i++) if (g_h[i] == h) return g_k[i];
    return K_NONE;
}

static void untrack(HTHEME7 h)
{
    int i;
    for (i = 0; i < NSLOT; i++)
        if (g_h[i] == h) { InterlockedExchange(&g_k[i], K_NONE); InterlockedCompareExchangePointer((PVOID volatile *)&g_h[i], NULL, h); }
}

static void log_once(LONG bit, const char *s)
{
    if (!(InterlockedOr(&g_logged, bit) & bit)) OutputDebugStringA(s);
}

/* N17j: Win7 look without replacing the system theme. 19041 dwm/udwm needs the 19041 aero.msstyles (DWMWindow),
   while Win7 explorer/shell32/comctl32 need the Win7 classes (StartPanelComposited, TaskBarComposited, TrayNotify*,
   ShowDesktop, Win7 control bitmaps). The Win7 aero.msstyles is staged at Resources\Themes\aero7 and loaded privately
   in-process, the way Win7 uxtheme!OpenThemeFile (#2) did:
     19041 uxtheme #92 LoaderLoadTheme(hFile, hInst, path, color, size, &hShared, name, cch, &hNonShared, name, cch,
                                       pfnCreate, &hReuse, dpiOverride, wOverride, fHighContrast)
       -> CThemeLoader::LoadTheme parses the msstyles (LoadThemeLibrary: PACKTHEM_VERSION must be 4 - Win7 is 4) into
          two anonymous sections (CUxThemeFile::CreateFileW, no named object, nothing global is changed);
     a CUxThemeFile {"thmfile", pShared, hShared, pNonShared, hNonShared, -1, "end"} (layout from
       CUxThemeFile::CUxThemeFile / OpenFromHandle / ValidateObj) is built over read-only views of both sections;
     19041 uxtheme #16 OpenThemeDataFromFile(pThemeFile, hwnd, classList, fNoWindowProp) returns a normal HTHEME bound to
       that file (CRenderList::OpenRenderObject), so every other theme API works on it unchanged.
   A class the Win7 file does not have falls back to the 19041 system theme below. No file = feature off. */
typedef struct { char sig[8]; void *pShared; HANDLE hShared; void *pNon; HANDLE hNon; LONG_PTR m1; DWORD end, pad; } THEMEFILE7;
typedef HRESULT (WINAPI *PFN_LLT)(HANDLE, HINSTANCE, LPCWSTR, LPCWSTR, LPCWSTR, HANDLE *, LPWSTR, UINT, HANDLE *, LPWSTR,
                                  UINT, void *, HANDLE *, int, WORD, int);
typedef HTHEME7 (WINAPI *PFN_OTDFF)(void *, HWND, LPCWSTR, int);
static THEMEFILE7 g_tf;
static LONG volatile g_tfstate;   /* 0 untried, 1 loading, 2 ready, 3 off */
static PFN_OTDFF g_otdff;

/* N18 Faz B (dwm7n): image under \dwm7\ = the Win7 DWM stack (stage_w10k -Dwm7) */
static BOOL is_dwm7_path(const WCHAR *s)
{
    for (; *s; s++)
        if (s[0] == L'\\' && (s[1] | 0x20) == L'd' && (s[2] | 0x20) == L'w' && (s[3] | 0x20) == L'm' && s[4] == L'7' && s[5] == L'\\')
            return TRUE;
    return FALSE;
}

static BOOL skip_process(void)
{
    static const WCHAR *const no[] = {L"logonui.exe", L"dwm.exe", L"winlogon.exe", L"consent.exe", L"csrss.exe"};
    WCHAR p[MAX_PATH], *b;
    int i;
    DWORD n = GetModuleFileNameW(NULL, p, MAX_PATH);
    if (!n || n >= MAX_PATH) return TRUE;
    for (b = p + n; b > p && b[-1] != L'\\'; b--) ;
    if (is_dwm7_path(p)) return FALSE;   /* N18 Faz B: the Win7 uDWM (Windows\dwm7) needs the Win7 DWMWindow class */
    for (i = 0; i < (int)(sizeof no / sizeof no[0]); i++) if (!lstrcmpiW(b, no[i])) return TRUE;
    return FALSE;
}

static void w7_load(void)
{
    WCHAR path[MAX_PATH];
    HANDLE hs = NULL, hn = NULL;
    HRESULT hr = E_FAIL;
    PFN_LLT llt;
    HMODULE ux = GetModuleHandleW(L"uxtheme.dll");
    char m[200];
    if (!ux) ux = LoadLibraryW(L"uxtheme.dll");
    llt = ux ? (PFN_LLT)GetProcAddress(ux, MAKEINTRESOURCEA(92)) : NULL;
    g_otdff = ux ? (PFN_OTDFF)GetProcAddress(ux, MAKEINTRESOURCEA(16)) : NULL;
    if (!llt || !g_otdff || skip_process()) goto off;
    if (!GetWindowsDirectoryW(path, MAX_PATH - 40)) goto off;
    lstrcatW(path, L"\\Resources\\Themes\\aero7\\aero.msstyles");
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) goto off;
    hr = llt(NULL, NULL, path, L"NormalColor", L"NormalSize", &hs, NULL, 0, &hn, NULL, 0, NULL, NULL, 0, 0, 0);
    if (SUCCEEDED(hr) && hs && hn) {
        g_tf.pShared = MapViewOfFile(hs, FILE_MAP_READ, 0, 0, 0);
        g_tf.pNon = MapViewOfFile(hn, FILE_MAP_READ, 0, 0, 0);
    }
    wsprintfA(m, "UXT7: Win7 aero.msstyles private load hr=%08lx shared=%p non=%p\n", hr, g_tf.pShared, g_tf.pNon);
    OutputDebugStringA(m);
    if (!g_tf.pShared || !g_tf.pNon) goto off;
    { static const char sg[8] = "thmfile"; int i; for (i = 0; i < 8; i++) g_tf.sig[i] = sg[i]; }
    g_tf.hShared = hs; g_tf.hNon = hn; g_tf.m1 = -1;
    g_tf.end = 0x00646e65;   /* "end" */
    InterlockedExchange(&g_tfstate, 2);
    return;
off:
    InterlockedExchange(&g_tfstate, 3);
}

static HTHEME7 w7_open(HWND hwnd, LPCWSTR cls)
{
    HTHEME7 h = NULL;
    LONG s = g_tfstate;
    if (s == 0 && !InterlockedCompareExchange(&g_tfstate, 1, 0)) { w7_load(); s = g_tfstate; }
    if (s != 2 || !cls) return NULL;   /* 1: another thread is loading - this call uses the 19041 theme */
    h = g_otdff(&g_tf, hwnd, cls, 0);
    return h;
}

/* N18 Faz C.10 (dwm7c10g): Win7 Start menu theme from the original Win7 uxtheme copy.
 * The private load above never worked: the 19041 loader wants the AMAP resource that the Win7 aero.msstyles does not
 * have (LoaderLoadTheme -> 0x80070715, logged every boot). So Win7 explorer's Start menu classes
 *   StartPanelPriv, StartPanelComposited::StartPanelPriv, StartPanelBottom / StartPanelCompositedBottom::StartPanelPriv
 * and the controls the Start menu re-themes with SetWindowTheme(hwnd, "StartPanelComposited" | "StartMenu*", ..)
 * fell back to 19041 placeholders / classic painting: COLOR_BTNFACE (f0f0f0) GDI fills with alpha 0 over the
 * blur-behind region -> the menu showed the desktop through it, additively brightened (c10f_start.png).
 * The Win7 uDWM already gets the Win7 aero.msstyles from the unmodified Win7 uxtheme copy (dwm7\w7uxthm.dll, loaded by
 * dwm7\uxtdwm7.dll with its \ThemeApiPort emulation, N18 Faz B). The same copy serves these classes here:
 *   OpenThemeData*(hwnd, cls)  cls has "StartPanel"/"StartMenu", or hwnd's SetWindowTheme subapp has it
 *                              -> uxtdwm7!OpenThemeData(hwnd, "subapp::cls"); the HTHEME is returned as a tagged
 *                              value 0x7E7000xx (the two uxthemes number their handles independently and collide)
 *   every HTHEME API below     tagged handle -> the Win7 copy's function, any other handle -> 19041 uxtheme
 *   GetWindowTheme(hwnd)       the tagged handle last opened for that window
 * Nothing is patched; classes not listed keep the 19041 theme. */
#define X7TAG 0x7E700000u
enum { X7SLOT = 192 };
static HTHEME7 volatile g_x7h[X7SLOT];    /* Win7 copy handle per tag slot */
static HWND volatile g_x7w[X7SLOT];       /* window it was opened for (GetWindowTheme) */
static HMODULE g_x7;
static LONG volatile g_x7state;           /* 0 untried, 1 loading, 2 ready, 3 off */
static LONG volatile g_x7log;
typedef FARPROC (WINAPI *PFN_W7PROC)(const char *);
static PFN_W7PROC g_x7proc;
static struct { HWND volatile w; WCHAR app[40]; } g_sub[64];   /* SetWindowTheme subapps with StartPanel/StartMenu */

static BOOL has_start(LPCWSTR s)
{
    for (; s && *s; s++)
        if ((s[0] | 0x20) == L's' && (s[1] | 0x20) == L't' && (s[2] | 0x20) == L'a' && (s[3] | 0x20) == L'r' &&
            (s[4] | 0x20) == L't' && ((s[5] | 0x20) == L'p' || (s[5] | 0x20) == L'm'))
            return TRUE;   /* "StartPanel*" / "StartMenu*" */
    return FALSE;
}

static BOOL x7_ready(void)
{
    if (g_x7state == 0 && !InterlockedCompareExchange(&g_x7state, 1, 0)) {
        WCHAR p[MAX_PATH];
        UINT n = GetWindowsDirectoryW(p, MAX_PATH - 32);
        if (n && !skip_process()) {
            lstrcpyW(p + n, L"\\dwm7\\uxtdwm7.dll");
            g_x7 = LoadLibraryW(p);
            g_x7proc = g_x7 ? (PFN_W7PROC)GetProcAddress(g_x7, "W7Proc") : NULL;
        }
        {   char m[120]; wsprintfA(m, "UXT7: Win7 uxtheme copy (dwm7\\uxtdwm7) %s\n", g_x7proc ? "ready" : "missing");
            OutputDebugStringA(m); }
        InterlockedExchange(&g_x7state, g_x7proc ? 2 : 3);
    }
    while (g_x7state == 1) Sleep(1);
    return g_x7state == 2;
}

static HTHEME7 x7_real(HTHEME7 h)
{
    ULONG_PTR v = (ULONG_PTR)h;
    if ((v & ~(ULONG_PTR)0xff) != X7TAG || (v & 0xff) >= X7SLOT) return NULL;
    return g_x7h[v & 0xff];
}

static FARPROC x7fn(const char *name) { return x7_ready() ? g_x7proc(name) : NULL; }

/* hwnd's Start menu subapp, or NULL */
static LPCWSTR sub_of(HWND w)
{
    int i;
    if (!w) return NULL;
    for (i = 0; i < 64; i++) if (g_sub[i].w == w) return g_sub[i].app;
    return NULL;
}

/* N18 F.2 (2026-12-05): Win7 DirectUI (dui70) parses the Win7 shellstyle.dll stylesheets, whose gtc()/gtf()/gtmar()
 * values name Win7 aero.msstyles properties. 19041 aero.msstyles lacks some of them (first one hit:
 * gtc(ReadingPane, 1, 0, gradientcolor1) -> GetThemeColor 0x80070490); dui70 treats a failed lookup as a parse error,
 * so shell32!DUI_ReloadTheme -> CDUIViewFrame::CreateFrameWindow failed with 0x80070490 and every Explorer folder
 * window stayed empty (no DUIViewWndClassName / SHELLDLL_DefView). dui70 now imports uxthem7 (patchlist) and every
 * class it opens is served from the Win7 uxtheme copy on aero7 (same tagged handles as the Start menu); classes the
 * Win7 theme does not have still fall back to 19041. */
static HMODULE g_dui;
static BOOL from_dui(void *ra)
{
    HMODULE m = NULL;
    if (!g_dui) g_dui = GetModuleHandleW(L"dui70.dll");
    if (!g_dui || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      (LPCWSTR)ra, &m)) return FALSE;
    return m == g_dui;
}

static HTHEME7 x7_open(HWND hwnd, LPCWSTR cls, BOOL all)
{
    WCHAR nm[160];
    LPCWSTR sub = sub_of(hwnd);
    PFN_OPEN op;
    HTHEME7 h;
    int i;
    if (!cls || (!all && !has_start(cls) && !sub)) return NULL;
    if (!x7_ready() || !(op = (PFN_OPEN)GetProcAddress(g_x7, "OpenThemeData"))) return NULL;   /* uxtdwm7: the copy's #16 on aero7 */
    if (sub && !has_start(cls) && lstrlenW(sub) + lstrlenW(cls) < 150) { lstrcpyW(nm, sub); lstrcatW(nm, L"::"); lstrcatW(nm, cls); }
    else lstrcpynW(nm, cls, 160);
    h = op(hwnd, nm);
    /* N18 C.10b: the copy's #16 with a (comctl32 ListView) hwnd returns NULL for classes it has (MFU::ListView), so
     * retry without hwnd; Link/EmptyMarkup exist only as StartMenuComposited::* in Win7 aero -> use that subapp. */
    if (!h && hwnd) h = op(NULL, nm);
    if (!h && sub && !has_start(cls) && lstrlenW(cls) < 120) {
        lstrcpyW(nm, L"StartMenuComposited::"); lstrcatW(nm, cls);
        h = op(NULL, nm);
    }
    if (InterlockedIncrement(&g_x7log) <= 60) {
        char m[300]; wsprintfA(m, "UXT7: w7 open hwnd %08x '%ls' -> %p\n", (DWORD)(ULONG_PTR)hwnd, nm, h); OutputDebugStringA(m);
    }
    if (!h) return NULL;
    for (i = 0; i < X7SLOT; i++)
        if (!InterlockedCompareExchangePointer((PVOID volatile *)&g_x7h[i], h, NULL)) {
            g_x7w[i] = hwnd;
            return (HTHEME7)(ULONG_PTR)(X7TAG | (ULONG)i);
        }
    return NULL;   /* table full: 19041 theme */
}

/* x64: every HTHEME API takes only integer/pointer arguments (no floats), so one 10-argument thunk passes any of
   them through; the callee ignores the extra slots. Returns go back in rax unchanged. */
typedef INT_PTR (WINAPI *PFN_GEN)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
#define X7ROUTE(name, ord)                                                                                           \
    __pragma(comment(linker, "/EXPORT:" #name "=W7R_" #name ",@" #ord))                                              \
    INT_PTR WINAPI W7R_##name(void *a, void *b, void *c, void *d, void *e, void *f, void *g, void *h, void *i, void *j) \
    {                                                                                                                \
        static PFN_GEN p7, p19;                                                                                      \
        HTHEME7 r = x7_real((HTHEME7)a);                                                                             \
        if (r) {                                                                                                     \
            if (!p7) p7 = (PFN_GEN)x7fn(#name);                                                                      \
            return p7 ? p7(r, b, c, d, e, f, g, h, i, j) : (INT_PTR)E_FAIL;                                          \
        }                                                                                                            \
        if (!p19) p19 = (PFN_GEN)real(#name);                                                                        \
        return p19 ? p19(a, b, c, d, e, f, g, h, i, j) : (INT_PTR)E_FAIL;                                            \
    }
X7ROUTE(DrawThemeBackgroundEx, 47)
X7ROUTE(DrawThemeEdge, 58)
X7ROUTE(DrawThemeIcon, 59)
X7ROUTE(GetThemeBackgroundContentRect, 149)
X7ROUTE(GetThemeBackgroundExtent, 150)
X7ROUTE(GetThemeBackgroundRegion, 151)
X7ROUTE(GetThemeBitmap, 152)
X7ROUTE(GetThemeBool, 153)
X7ROUTE(GetThemeColor, 154)
X7ROUTE(GetThemeEnumValue, 156)
X7ROUTE(GetThemeFilename, 157)
X7ROUTE(GetThemeFont, 158)
X7ROUTE(GetThemeInt, 159)
X7ROUTE(GetThemeIntList, 160)
X7ROUTE(GetThemeMargins, 161)
X7ROUTE(GetThemeMetric, 162)
X7ROUTE(GetThemePartSize, 163)
X7ROUTE(GetThemePosition, 164)
X7ROUTE(GetThemePropertyOrigin, 165)
X7ROUTE(GetThemeRect, 166)
X7ROUTE(GetThemeStream, 167)
X7ROUTE(GetThemeString, 168)
X7ROUTE(GetThemeSysColor, 170)
X7ROUTE(GetThemeTextExtent, 176)
X7ROUTE(GetThemeTextMetrics, 177)
X7ROUTE(HitTestThemeBackground, 181)
X7ROUTE(IsThemeBackgroundPartiallyTransparent, 185)
X7ROUTE(IsThemePartDefined, 187)

#pragma comment(linker, "/EXPORT:GetWindowTheme=W7GetWindowTheme,@180")
HTHEME7 WINAPI W7GetWindowTheme(HWND hwnd)
{
    static PFN_OPEN pf;   /* (HWND) -> HTHEME; the second argument is ignored */
    int i;
    if (hwnd) for (i = X7SLOT - 1; i >= 0; i--) if (g_x7w[i] == hwnd && g_x7h[i]) return (HTHEME7)(ULONG_PTR)(X7TAG | (ULONG)i);
    if (!pf) pf = (PFN_OPEN)real("GetWindowTheme");
    return pf ? pf(hwnd, NULL) : NULL;
}

#pragma comment(linker, "/EXPORT:OpenThemeDataEx=W7OpenThemeDataEx,@61")
typedef HTHEME7 (WINAPI *PFN_OPENEX)(HWND, LPCWSTR, DWORD);
HTHEME7 WINAPI W7OpenThemeDataEx(HWND hwnd, LPCWSTR cls, DWORD fl)
{
    static PFN_OPENEX pf;
    HTHEME7 h = x7_open(hwnd, cls, from_dui(_ReturnAddress()));
    if (h) return h;
    h = w7_open(hwnd, cls);
    if (h) return h;
    if (!pf) pf = (PFN_OPENEX)real("OpenThemeDataEx");
    return pf ? pf(hwnd, cls, fl) : NULL;
}

#pragma comment(linker, "/EXPORT:OpenThemeDataForDpi=W7OpenThemeDataForDpi,@189")
typedef HTHEME7 (WINAPI *PFN_OPENDPI)(HWND, LPCWSTR, UINT);
HTHEME7 WINAPI W7OpenThemeDataForDpi(HWND hwnd, LPCWSTR cls, UINT dpi)
{
    static PFN_OPENDPI pf;
    HTHEME7 h = x7_open(hwnd, cls, from_dui(_ReturnAddress()));
    if (h) return h;
    h = w7_open(hwnd, cls);
    if (h) return h;
    if (!pf) pf = (PFN_OPENDPI)real("OpenThemeDataForDpi");
    return pf ? pf(hwnd, cls, dpi) : NULL;
}

/* N18 Faz C.16: Win7 explorer's Start menu power button (FUN_10001997c) does CoCreateInstance(
 * {14ce31dc-abc2-484c-b061-cf3416aed8ff} "Authentication UI Shutdown Choices", CLSCTX_INPROC) and reads the button caption
 * through it (vtbl +0x58 GetChoiceName). HKCR sends that CLSID to System32\authui.dll = the 19041 authui, whose object
 * is not the Win7 interface: the caption came back empty (DrawThemeTextEx part 37 with ''). Inside explorer.exe only,
 * route the Win7 authui CLSIDs explorer uses to the Win7 authui copy (authu7.dll, same as lui7) through explorer's own
 * import table; the registry and every other process are unchanged. */
typedef HRESULT (WINAPI *PFN_CCI)(const GUID *, IUnknown *, DWORD, const GUID *, void **);
typedef HRESULT (WINAPI *PFN_DGCO7)(const GUID *, const GUID *, void **);
static PFN_CCI g_cci0;
static LONG volatile g_exphook;
static const GUID g_expcls[] = {
    {0x14ce31dc, 0xabc2, 0x484c, {0xb0, 0x61, 0xcf, 0x34, 0x16, 0xae, 0xd8, 0xff}},   /* Shutdown Choices */
    {0xa0d018ee, 0x1100, 0x4389, {0xab, 0x44, 0x46, 0x4f, 0xaf, 0x00, 0x12, 0x88}}};  /* Logon Sound */
static const GUID g_iidcf = {0x00000001, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};

static int guid_eq(const GUID *a, const GUID *b)
{
    return ((const ULONGLONG *)a)[0] == ((const ULONGLONG *)b)[0] && ((const ULONGLONG *)a)[1] == ((const ULONGLONG *)b)[1];
}

static HRESULT WINAPI exp_cci(const GUID *c, IUnknown *outer, DWORD ctx, const GUID *iid, void **pv)
{
    int i;
    if (c && (ctx & CLSCTX_INPROC_SERVER))
        for (i = 0; i < (int)(sizeof(g_expcls) / sizeof(g_expcls[0])); i++)
            if (guid_eq(c, &g_expcls[i])) {
                static PFN_DGCO7 dg;
                HRESULT hr = E_FAIL;
                IClassFactory *f = NULL;
                char m[120];
                if (!dg) { HMODULE a7 = LoadLibraryW(L"authu7.dll"); if (a7) dg = (PFN_DGCO7)GetProcAddress(a7, "DllGetClassObject"); }
                if (dg) hr = dg(c, &g_iidcf, (void **)&f);
                if (SUCCEEDED(hr)) { hr = f->lpVtbl->CreateInstance(f, outer, iid, pv); f->lpVtbl->Release(f); }
                wsprintfA(m, "UXT7: explorer CoCreateInstance %08lx -> Win7 authu7 %08lx\n", c->Data1, hr);
                OutputDebugStringA(m);
                if (SUCCEEDED(hr)) return hr;
                break;
            }
    return g_cci0 ? g_cci0(c, outer, ctx, iid, pv) : REGDB_E_CLASSNOTREG;
}

static void exp_hook(void)
{
    WCHAR p[MAX_PATH];
    DWORD n;
    BYTE *b;
    IMAGE_NT_HEADERS *nh;
    IMAGE_IMPORT_DESCRIPTOR *d;
    if (g_exphook || InterlockedCompareExchange(&g_exphook, 1, 0)) return;
    n = GetModuleFileNameW(NULL, p, MAX_PATH);
    if (!n || n >= MAX_PATH || n < 13 || lstrcmpiW(p + n - 13, L"\\explorer.exe")) return;
    b = (BYTE *)GetModuleHandleW(NULL);
    nh = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    if (!nh->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress) return;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(b + nh->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress); d->Name; d++) {
        IMAGE_THUNK_DATA *nt = (IMAGE_THUNK_DATA *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        IMAGE_THUNK_DATA *it = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
        for (; nt->u1.AddressOfData; nt++, it++) {
            DWORD op;
            if (IMAGE_SNAP_BY_ORDINAL(nt->u1.Ordinal) ||
                lstrcmpA((char *)((IMAGE_IMPORT_BY_NAME *)(b + nt->u1.AddressOfData))->Name, "CoCreateInstance")) continue;
            if (!VirtualProtect(&it->u1.Function, 8, PAGE_READWRITE, &op)) continue;
            if (!g_cci0) g_cci0 = (PFN_CCI)it->u1.Function;
            it->u1.Function = (ULONG_PTR)exp_cci;
            VirtualProtect(&it->u1.Function, 8, op, &op);
            OutputDebugStringA("UXT7: explorer CoCreateInstance -> Win7 authui classes via authu7\n");
        }
    }
}

#pragma comment(linker, "/EXPORT:OpenThemeData=W7OpenThemeData,@188")
HTHEME7 WINAPI W7OpenThemeData(HWND hwnd, LPCWSTR cls)
{
    static PFN_OPEN pf;
    HTHEME7 h;
    LONG k = K_NONE;
    exp_hook();
    h = x7_open(hwnd, cls, from_dui(_ReturnAddress()));
    if (h) return h;
    h = w7_open(hwnd, cls);
    if (h) {
        if (!(InterlockedOr(&g_logged, 16) & 16)) OutputDebugStringA("UXT7: OpenThemeData served from the Win7 aero.msstyles\n");
        return h;
    }
    if (!pf) pf = (PFN_OPEN)real("OpenThemeData");
    if (!pf) return NULL;
    h = pf(hwnd, cls);
    if (!cls) return h;
    if (hwnd && !lstrcmpiW(cls, L"Button")) {
        /* CShowDesktopButton: SetWindowTheme(hwnd, "ShowDesktop") + OpenThemeData(hwnd, "Button"); 19041 has no
           ShowDesktop::Button, so the plain grey push button came back */
        int i;
        for (i = 0; i < 8; i++)
            if (g_sdw[i] == hwnd) {
                HTHEME7 t = pf(hwnd, L"TaskbarShowDesktop");
                /* N17j: with the Win7 aero.msstyles there is no TaskbarShowDesktop but a real ShowDesktop::Button:
                   keep the theme's own handle and drawing */
                if (!t) return h;
                if (h) { static PFN_CLOSE pc; if (!pc) pc = (PFN_CLOSE)real("CloseThemeData"); if (pc) pc(h); }
                h = t;
                track(h, K_SHOWDESK); log_once(K_SHOWDESK, "UXT7: ShowDesktop::Button -> 19041 TaskbarShowDesktop (glass)\n");
                return h;
            }
        return h;
    }
    if (h) return h;
    if (!lstrcmpiW(cls, L"Clock")) {
        h = pf(hwnd, L"TrayNotify::Clock");
        /* after SetWindowTheme(clock, "TrayNotifyComposited") the per-window subapp hides "TrayNotify::Clock" too */
        if (!h) h = pf(NULL, L"TrayNotify::Clock");
        if (h) { track(h, K_CLOCK); log_once(K_CLOCK, "UXT7: Clock -> 19041 TrayNotify::Clock (composited text)\n"); }
        return h;
    }
    if (!lstrcmpiW(cls, L"TrayNotify")) {
        k = K_TRAY;
        h = pf(hwnd, L"TrayNotifyHoriz::TrayNotify");
        if (!h) h = pf(hwnd, L"TaskBar");
    } else if (!lstrcmpiW(cls, L"ShowDesktop") || !lstrcmpiW(cls, L"VerticalShowDesktop")) {
        k = K_SHOWDESK;
        h = pf(hwnd, L"TaskbarShowDesktop");
        if (!h) h = pf(hwnd, L"TaskBar");
    }
    if (h && k) {
        track(h, k);
        log_once(k, k == K_TRAY ? "UXT7: TrayNotify -> 19041 TrayNotifyHoriz::TrayNotify (glass)\n"
                                : "UXT7: ShowDesktop -> 19041 TaskbarShowDesktop (glass)\n");
    }
    return h;
}

/* premultiplied ARGB rectangle blend (GDI fills leave alpha 0, which DWM would add to the glass) */
static void blend(HDC dc, int x, int y, int w, int hgt, BYTE a, BYTE r, BYTE g, BYTE b)
{
    static HDC mdc;
    static DWORD *px;
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (w <= 0 || hgt <= 0) return;
    if (!mdc) {
        BITMAPINFO bi;
        void *bits = NULL;
        HDC m = CreateCompatibleDC(NULL);
        HBITMAP bm;
        SecureZeroMemory(&bi, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = 1; bi.bmiHeader.biHeight = 1;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        bm = m ? CreateDIBSection(m, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
        if (!bm) { if (m) DeleteDC(m); return; }
        SelectObject(m, bm);
        px = (DWORD *)bits;
        mdc = m;
    }
    GdiFlush();
    *px = ((DWORD)a << 24) | ((DWORD)(r * a / 255) << 16) | ((DWORD)(g * a / 255) << 8) | (DWORD)(b * a / 255);
    GdiAlphaBlend(dc, x, y, w, hgt, mdc, 0, 0, 1, 1, bf);
}

static void draw_tray(HDC dc, const RECT *rc)
{
    int h = rc->bottom - rc->top;
    /* Win7 Aero: glass with a soft etched separator on the left edge of the notification area */
    blend(dc, rc->left, rc->top + h / 8, 1, h - h / 4, 0x50, 0, 0, 0);
    blend(dc, rc->left + 1, rc->top + h / 8, 1, h - h / 4, 0x50, 255, 255, 255);
}

static void draw_showdesk(HDC dc, const RECT *rc, int state)
{
    int w = rc->right - rc->left, h = rc->bottom - rc->top;
    BYTE body = state == 2 ? 0x48 : state == 3 ? 0x28 : 0x10;
    blend(dc, rc->left, rc->top, 1, h, 0x60, 0, 0, 0);                 /* dark etched edge */
    blend(dc, rc->left + 1, rc->top, 1, h, 0x70, 255, 255, 255);       /* light etched edge */
    blend(dc, rc->left + 2, rc->top, w - 2, h, body, 255, 255, 255);   /* glass body */
    if (state == 3) blend(dc, rc->left + 2, rc->top, w - 2, h, 0x30, 0, 0, 0);
    if (state == 2) blend(dc, rc->left + 2, rc->top, w - 2, h / 2, 0x20, 255, 255, 255);   /* gloss */
}

#pragma comment(linker, "/EXPORT:DrawThemeBackground=W7DrawThemeBackground,@57")
HRESULT WINAPI W7DrawThemeBackground(HTHEME7 ht, HDC dc, int part, int state, LPCRECT prc, LPCRECT pclip)
{
    static PFN_DRAW pf, p7;
    LONG k = kind_of(ht);
    HTHEME7 r7 = x7_real(ht);
    if (r7) {
        if (!p7) p7 = (PFN_DRAW)x7fn("DrawThemeBackground");
        return p7 ? p7(r7, dc, part, state, prc, pclip) : E_FAIL;
    }
    if (k == K_CLOCK) return S_OK;   /* clock: background already printed from the parent (SHSendPrintRect) */
    if (k && dc && prc) {
        int sv = SaveDC(dc);
        if (pclip) IntersectClipRect(dc, pclip->left, pclip->top, pclip->right, pclip->bottom);
        if (k == K_TRAY) draw_tray(dc, prc);
        else draw_showdesk(dc, prc, state);
        RestoreDC(dc, sv);
        (void)part;
        return S_OK;
    }
    if (!pf) pf = (PFN_DRAW)real("DrawThemeBackground");
    return pf ? pf(ht, dc, part, state, prc, pclip) : E_FAIL;
}

#pragma comment(linker, "/EXPORT:CloseThemeData=W7CloseThemeData,@53")
HRESULT WINAPI W7CloseThemeData(HTHEME7 ht)
{
    static PFN_CLOSE pf, p7;
    ULONG_PTR v = (ULONG_PTR)ht;
    HTHEME7 r7 = x7_real(ht);
    if (r7) {
        if (!p7) p7 = (PFN_CLOSE)x7fn("CloseThemeData");
        g_x7w[v & 0xff] = NULL;
        InterlockedExchangePointer((PVOID volatile *)&g_x7h[v & 0xff], NULL);
        return p7 ? p7(r7) : S_OK;
    }
    untrack(ht);
    if (!pf) pf = (PFN_CLOSE)real("CloseThemeData");
    return pf ? pf(ht) : E_FAIL;
}

#pragma comment(linker, "/EXPORT:SetWindowTheme=W7SetWindowTheme,@191")
typedef HRESULT (WINAPI *PFN_SWT)(HWND, LPCWSTR, LPCWSTR);
HRESULT WINAPI W7SetWindowTheme(HWND hwnd, LPCWSTR app, LPCWSTR idl)
{
    static PFN_SWT pf;
    int i;
    if (!pf) pf = (PFN_SWT)real("SetWindowTheme");
    for (i = 0; i < 8; i++)   /* forget an old registration of this window */
        if (g_sdw[i] == hwnd) InterlockedCompareExchangePointer((PVOID volatile *)&g_sdw[i], NULL, hwnd);
    if (hwnd && app && (!lstrcmpiW(app, L"ShowDesktop") || !lstrcmpiW(app, L"VerticalShowDesktop")))
        for (i = 0; i < 8; i++)
            if (!InterlockedCompareExchangePointer((PVOID volatile *)&g_sdw[i], hwnd, NULL)) break;
    if (hwnd) {   /* N18 C.10: Start menu subapps -> Win7 uxtheme copy (x7_open) */
        for (i = 0; i < 64; i++) if (g_sub[i].w == hwnd) InterlockedCompareExchangePointer((PVOID volatile *)&g_sub[i].w, NULL, hwnd);
        if (app && has_start(app) && lstrlenW(app) < 40)
            for (i = 0; i < 64; i++)
                if (!g_sub[i].w) { lstrcpyW(g_sub[i].app, app); if (!InterlockedCompareExchangePointer((PVOID volatile *)&g_sub[i].w, hwnd, NULL)) break; }
    }
    return pf ? pf(hwnd, app, idl) : E_FAIL;
}

/* Win7 clock on glass: CClockCtl::_DoPaint renders into a 32bpp DIB and calls DrawThemeText. Plain GDI text leaves
   alpha 0 (DWM shows the glass through the glyphs), so draw it as composited text (alpha-correct), white like the
   Win7 Aero taskbar clock. */
typedef struct { int cbSize; DWORD dwFlags; COLORREF crText, crBorder, crShadow; int iTextShadowType; POINT ptShadowOffset;
                 int iBorderSize, iFontPropId, iColorPropId, iStateId; BOOL fApplyOverlay; int iGlowSize;
                 void *pfnDrawTextCallback; LPARAM lParam; } DTTOPTS7;
typedef HRESULT (WINAPI *PFN_DTT)(HTHEME7, HDC, int, int, LPCWSTR, int, DWORD, DWORD, LPCRECT);
typedef HRESULT (WINAPI *PFN_DTTEX)(HTHEME7, HDC, int, int, LPCWSTR, int, DWORD, LPRECT, const DTTOPTS7 *);

/* N18 C.16 diagnostics: text drawn with Win7-copy theme handles (Start menu shutdown button has no caption) */
static LONG volatile g_x7txt;
static void x7_textlog(const char *fn, HTHEME7 ht, int part, int state, LPCWSTR s, int n, DWORD f, DWORD of, HRESULT hr)
{
    char m[300];
    if (InterlockedIncrement(&g_x7txt) > 80) return;
    wsprintfA(m, "UXT7: %s h=%p part=%d state=%d '%.40ls' n=%d f=%08lx dtt=%08lx hr=%08lx\n", fn, ht, part, state,
              s ? s : L"", n, f, of, hr);
    OutputDebugStringA(m);
}

#pragma comment(linker, "/EXPORT:DrawThemeTextEx=W7DrawThemeTextEx,@103")
HRESULT WINAPI W7DrawThemeTextEx(HTHEME7 ht, HDC dc, int part, int state, LPCWSTR s, int n, DWORD f, LPRECT prc, const DTTOPTS7 *o)
{
    static PFN_DTTEX pf, p7;
    HTHEME7 r7 = x7_real(ht);
    HRESULT hr;
    if (r7) {
        if (!p7) p7 = (PFN_DTTEX)x7fn("DrawThemeTextEx");
        hr = p7 ? p7(r7, dc, part, state, s, n, f, prc, o) : E_FAIL;
        x7_textlog("DrawThemeTextEx", ht, part, state, s, n, f, o ? o->dwFlags : 0, hr);
        return hr;
    }
    if (!pf) pf = (PFN_DTTEX)real("DrawThemeTextEx");
    return pf ? pf(ht, dc, part, state, s, n, f, prc, o) : E_FAIL;
}
#pragma comment(linker, "/EXPORT:DrawThemeText=W7DrawThemeText,@89")
HRESULT WINAPI W7DrawThemeText(HTHEME7 ht, HDC dc, int part, int state, LPCWSTR s, int n, DWORD f, DWORD f2, LPCRECT prc)
{
    static PFN_DTT pf, p7;
    static PFN_DTTEX pfx;
    HTHEME7 r7 = x7_real(ht);
    if (r7) {
        HRESULT hr;
        if (!p7) p7 = (PFN_DTT)x7fn("DrawThemeText");
        hr = p7 ? p7(r7, dc, part, state, s, n, f, f2, prc) : E_FAIL;
        x7_textlog("DrawThemeText", ht, part, state, s, n, f, 0, hr);
        return hr;
    }
    if (kind_of(ht) == K_CLOCK && prc) {
        DTTOPTS7 o;
        RECT r = *prc;
        if (!pfx) pfx = (PFN_DTTEX)real("DrawThemeTextEx");
        SecureZeroMemory(&o, sizeof o);
        o.cbSize = sizeof o;
        o.dwFlags = 0x0001 | 0x2000 | 0x0800;   /* DTT_TEXTCOLOR | DTT_COMPOSITED | DTT_GLOWSIZE */
        o.crText = RGB(255, 255, 255);
        o.iGlowSize = 0;
        SetBkMode(dc, TRANSPARENT);
        if (pfx) {
            HRESULT hr = pfx(ht, dc, part, state, s, n, f, &r, &o);
            if (!(InterlockedOr(&g_logged, 8) & 8)) {
                char m[120];
                wsprintfA(m, "UXT7: clock DrawThemeTextEx part=%d state=%d flags=%08lx hr=%08lx\n", part, state, f, hr);
                OutputDebugStringA(m);
            }
            if (SUCCEEDED(hr)) return S_OK;
        }
    }
    if (!pf) pf = (PFN_DTT)real("DrawThemeText");
    return pf ? pf(ht, dc, part, state, s, n, f, f2, prc) : E_FAIL;
}

/* N18 Faz B (dwm7n): Win7 uDWM!CDesktopManager::LoadTheme loads the current theme file as a datafile and passes it
 * as hInst to GetThemeStream (TMT_ATLASIMAGE); with OpenThemeData("DWMWindow") served from the private Win7
 * aero.msstyles the stream offsets belong to that file, so inside the Win7 DWM process the current theme name is
 * that file. Everywhere else (and if the private load is off) the 19041 answer is returned unchanged. */
#pragma comment(linker, "/EXPORT:GetCurrentThemeName=W7GetCurrentThemeName,@145")
typedef HRESULT (WINAPI *PFN_GCTN)(LPWSTR, int, LPWSTR, int, LPWSTR, int);
HRESULT WINAPI W7GetCurrentThemeName(LPWSTR fn, int cf, LPWSTR col, int cc, LPWSTR sz, int cs)
{
    static PFN_GCTN pf;
    WCHAR p[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, p, MAX_PATH);
    if (n && n < MAX_PATH && is_dwm7_path(p)) {
        LONG st = g_tfstate;
        if (st == 0 && !InterlockedCompareExchange(&g_tfstate, 1, 0)) { w7_load(); st = g_tfstate; }
        if (st == 2 && GetWindowsDirectoryW(p, MAX_PATH - 40)) {
            lstrcatW(p, L"\\Resources\\Themes\\aero7\\aero.msstyles");
            if (fn) { if (cf <= lstrlenW(p)) return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER); lstrcpyW(fn, p); }
            if (col && cc > 11) lstrcpyW(col, L"NormalColor");
            if (sz && cs > 10) lstrcpyW(sz, L"NormalSize");
            if (!(InterlockedOr(&g_logged, 32) & 32)) OutputDebugStringA("UXT7: GetCurrentThemeName -> Win7 aero7 (dwm7)\n");
            return S_OK;
        }
    }
    if (!pf) pf = (PFN_GCTN)real("GetCurrentThemeName");
    return pf ? pf(fn, cf, col, cc, sz, cs) : E_FAIL;
}
