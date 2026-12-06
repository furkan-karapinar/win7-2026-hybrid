/*
 * user7w.dll - Win7 shell32 -> 19041 user32 desktop-wallpaper compatibility (N16t). Claude, 2026-11-29.
 * Win7 explorer paints the desktop background with user32!PaintDesktop and expects win32k to draw the wallpaper
 * bitmap (Win7 win32k loads it on SPI_SETDESKWALLPAPER). Since Windows 8, win32k only stores the file name and tells
 * the shell (win32kfull!xxxSetDeskWallpaper -> xxxNotifyShellOfWallpaperChange); xxxInternalPaintDesktop fills the
 * background colour only, and the Win8+ explorer draws the image itself. On 19041 the Win7 desktop stays black (bn171).
 * Patched Win7 shell32 imports "user7w.dll" (same length as "USER32.dll"): every 19041 user32 export forwards at its
 * own ordinal (fwd.py), PaintDesktop is defined here: the 19041 PaintDesktop first (background colour), then the
 * wallpaper from HKCU\Control Panel\Desktop (Wallpaper, WallpaperStyle, TileWallpaper), decoded with WIC, per monitor.
 */
#include "user7w_exports.h"
#pragma comment(linker, "/EXPORT:PaintDesktop=W7PaintDesktop")

#define COBJMACROS
#include <windows.h>
#include <wincodec.h>

static const GUID k_IID_IWICImagingFactory = { 0xec5ec8a9, 0xc395, 0x4314, { 0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70 } };
static const GUID k_PF32bppBGR = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0e } };
int _fltused;                             /* no CRT: IWICFormatConverter_Initialize takes a double (0.0) */
typedef HRESULT (WINAPI *PFN_WICFACT)(UINT, IWICImagingFactory **);

static SRWLOCK g_lock = SRWLOCK_INIT;
static WCHAR g_path[MAX_PATH];           /* cached image */
static FILETIME g_ft;
static HBITMAP g_bmp;
static int g_w, g_h, g_logged;
static HBITMAP g_sbmp;                    /* cached scaled copy for one target size */
static int g_sw, g_sh, g_sx, g_sy, g_scw, g_sch, g_style;

static void dbg(const char *f, long a, long b)
{
    char m[200];
    wsprintfA(m, f, a, b);
    OutputDebugStringA(m);
}

static HBITMAP load_image(const WCHAR *path, int *w, int *h)
{
    static PFN_WICFACT pf;
    IWICImagingFactory *fac = NULL; IWICBitmapDecoder *dec = NULL; IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL; HBITMAP bmp = NULL; void *bits = NULL; UINT iw = 0, ih = 0; HRESULT hr;
    BITMAPINFO bi;
    if (!pf) { HMODULE m = LoadLibraryW(L"windowscodecs.dll"); pf = m ? (PFN_WICFACT)GetProcAddress(m, "WICCreateImagingFactory_Proxy") : NULL; }
    if (!pf) return NULL;
    hr = pf(WINCODEC_SDK_VERSION1, &fac);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateDecoderFromFilename(fac, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr)) hr = IWICBitmapDecoder_GetFrame(dec, 0, &fr);
    if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateFormatConverter(fac, &cv);
    if (SUCCEEDED(hr)) hr = IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &k_PF32bppBGR, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) hr = IWICFormatConverter_GetSize(cv, &iw, &ih);
    if (SUCCEEDED(hr) && (!iw || !ih || iw > 16384 || ih > 16384)) hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        SecureZeroMemory(&bi, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = (LONG)iw; bi.bmiHeader.biHeight = -(LONG)ih;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (!bmp) hr = E_OUTOFMEMORY;
    }
    if (SUCCEEDED(hr)) hr = IWICFormatConverter_CopyPixels(cv, NULL, iw * 4, iw * 4 * ih, (BYTE *)bits);
    if (FAILED(hr) && bmp) { DeleteObject(bmp); bmp = NULL; }
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    if (fac) IWICImagingFactory_Release(fac);
    dbg("U7W: wallpaper load hr=%08lx size=%ld\n", (long)hr, (long)(iw << 16 | (ih & 0xffff)));
    *w = (int)iw; *h = (int)ih;
    return bmp;
}

static DWORD reg_sz_int(HKEY k, const WCHAR *name, DWORD def)
{
    WCHAR b[16]; DWORD cb = sizeof b - sizeof(WCHAR), t, v = 0; int i;
    if (RegQueryValueExW(k, name, NULL, &t, (BYTE *)b, &cb) || (t != REG_SZ && t != REG_DWORD)) return def;
    if (t == REG_DWORD) return *(DWORD *)b;
    b[cb / sizeof(WCHAR)] = 0;
    for (i = 0; b[i] >= L'0' && b[i] <= L'9'; i++) v = v * 10 + (b[i] - L'0');
    return i ? v : def;
}

/* wallpaper settings: path (SPI, else registry), style 0 centre / 2 stretch / 6 fit / 10 fill / 22 span, tile */
static BOOL settings(WCHAR *path, DWORD *style, DWORD *tile)
{
    HKEY k; DWORD cb, t;
    path[0] = 0; *style = 10; *tile = 0;
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, path, 0);
    if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &k)) {
        if (!path[0]) {
            cb = (MAX_PATH - 1) * sizeof(WCHAR);
            if (RegQueryValueExW(k, L"Wallpaper", NULL, &t, (BYTE *)path, &cb) || t != REG_SZ) path[0] = 0;
            else path[cb / sizeof(WCHAR)] = 0;
        }
        *style = reg_sz_int(k, L"WallpaperStyle", 10);
        *tile = reg_sz_int(k, L"TileWallpaper", 0);
        RegCloseKey(k);
    }
    return path[0] != 0;
}

/* destination rect (in monitor-relative coords) and source rect for one monitor of mw x mh */
static void place(DWORD style, int iw, int ih, int mw, int mh, RECT *d, RECT *s)
{
    int w, h;
    SetRect(s, 0, 0, iw, ih);
    switch (style) {
    case 2:  SetRect(d, 0, 0, mw, mh); break;                                   /* stretch */
    case 6:                                                                    /* fit */
        if ((LONGLONG)iw * mh > (LONGLONG)ih * mw) { w = mw; h = MulDiv(ih, mw, iw); } else { h = mh; w = MulDiv(iw, mh, ih); }
        SetRect(d, (mw - w) / 2, (mh - h) / 2, (mw - w) / 2 + w, (mh - h) / 2 + h); break;
    case 0:  SetRect(d, (mw - iw) / 2, (mh - ih) / 2, (mw - iw) / 2 + iw, (mh - ih) / 2 + ih); break;   /* centre */
    default:                                                                   /* 10 fill, 22 span: crop to cover */
        SetRect(d, 0, 0, mw, mh);
        if ((LONGLONG)iw * mh > (LONGLONG)ih * mw) { w = MulDiv(mw, ih, mh); SetRect(s, (iw - w) / 2, 0, (iw - w) / 2 + w, ih); }
        else { h = MulDiv(mh, iw, mw); SetRect(s, 0, (ih - h) / 2, iw, (ih - h) / 2 + h); }
    }
}

typedef struct { HDC dc; POINT org; DWORD style, tile; } PAINT;

static BOOL CALLBACK paint_mon(HMONITOR hm, HDC unused, LPRECT mr, LPARAM lp)
{
    PAINT *p = (PAINT *)lp; HDC mem, mem2; HGDIOBJ o, o2; RECT d, s; int x0, y0, mw, mh, x, y;
    (void)hm; (void)unused;
    x0 = mr->left - p->org.x; y0 = mr->top - p->org.y; mw = mr->right - mr->left; mh = mr->bottom - mr->top;
    mem = CreateCompatibleDC(p->dc);
    if (!mem) return TRUE;
    o = SelectObject(mem, g_bmp);
    if (p->tile && p->style == 0) {
        for (y = 0; y < mh; y += g_h)
            for (x = 0; x < mw; x += g_w)
                BitBlt(p->dc, x0 + x, y0 + y, min(g_w, mw - x), min(g_h, mh - y), mem, 0, 0, SRCCOPY);
    } else {
        place(p->style, g_w, g_h, mw, mh, &d, &s);
        if (d.right - d.left == s.right - s.left && d.bottom - d.top == s.bottom - s.top) {
            BitBlt(p->dc, x0 + d.left, y0 + d.top, d.right - d.left, d.bottom - d.top, mem, s.left, s.top, SRCCOPY);
        } else {
            /* scale once into a cached bitmap (HALFTONE is slow), then blit */
            if (!g_sbmp || g_sw != d.right - d.left || g_sh != d.bottom - d.top || g_sx != s.left || g_sy != s.top ||
                g_scw != s.right - s.left || g_sch != s.bottom - s.top || g_style != (int)p->style) {
                if (g_sbmp) { DeleteObject(g_sbmp); g_sbmp = NULL; }
                g_sbmp = CreateCompatibleBitmap(p->dc, d.right - d.left, d.bottom - d.top);
                if (g_sbmp && (mem2 = CreateCompatibleDC(p->dc)) != NULL) {
                    o2 = SelectObject(mem2, g_sbmp);
                    SetStretchBltMode(mem2, HALFTONE); SetBrushOrgEx(mem2, 0, 0, NULL);
                    StretchBlt(mem2, 0, 0, d.right - d.left, d.bottom - d.top, mem, s.left, s.top, s.right - s.left, s.bottom - s.top, SRCCOPY);
                    SelectObject(mem2, o2); DeleteDC(mem2);
                    g_sw = d.right - d.left; g_sh = d.bottom - d.top; g_sx = s.left; g_sy = s.top;
                    g_scw = s.right - s.left; g_sch = s.bottom - s.top; g_style = (int)p->style;
                }
            }
            if (g_sbmp) {
                SelectObject(mem, g_sbmp);
                BitBlt(p->dc, x0 + d.left, y0 + d.top, g_sw, g_sh, mem, 0, 0, SRCCOPY);
            }
        }
    }
    SelectObject(mem, o); DeleteDC(mem);
    return TRUE;
}

/* load/refresh the cached image for the current settings; caller holds g_lock */
static BOOL ensure_image(PAINT *p)
{
    WCHAR path[MAX_PATH]; WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!settings(path, &p->style, &p->tile) || !GetFileAttributesExW(path, GetFileExInfoStandard, &fa)) return FALSE;
    if (!g_bmp || lstrcmpiW(path, g_path) || CompareFileTime(&fa.ftLastWriteTime, &g_ft)) {
        if (g_bmp) { DeleteObject(g_bmp); g_bmp = NULL; }
        if (g_sbmp) { DeleteObject(g_sbmp); g_sbmp = NULL; }
        g_bmp = load_image(path, &g_w, &g_h);
        lstrcpynW(g_path, path, MAX_PATH); g_ft = fa.ftLastWriteTime;
    }
    return g_bmp != NULL;
}

/* window-DC path of Win7 CDesktopBrowser::PaintWallpaper (and other PaintDesktop callers): device coords, all monitors */
/* N17i (2026-11-30): the 19041 PaintDesktop (win32k) sends message 0x34 (wParam 6) to the shell window while it
   paints: Win8+ explorer then draws the wallpaper itself. Win7 CDesktopBrowser forwards 0x34 to DefView ->
   CDefView::_SetViewColors -> InvalidateRect(desktop listview) -> repaint -> PaintDesktop -> 0x34 ... an endless
   desktop repaint loop (~7/s, bt60/bt61). We draw the wallpaper here anyway, so the background colour is filled
   directly (COLOR_DESKTOP, the colour PaintDesktop uses) and win32k's PaintDesktop is not called. */
static BOOL fill_desktop(HDC dc)
{
    RECT rc;
    if (GetClipBox(dc, &rc) == ERROR) return FALSE;
    return FillRect(dc, &rc, GetSysColorBrush(COLOR_DESKTOP)) != 0;
}

BOOL WINAPI W7PaintDesktop(HDC dc)
{
    PAINT p; BOOL r = fill_desktop(dc);
    if (!r) return r;
    AcquireSRWLockExclusive(&g_lock);
    if (ensure_image(&p)) {
        p.dc = dc;
        if (!GetDCOrgEx(dc, &p.org)) p.org.x = p.org.y = 0;
        EnumDisplayMonitors(NULL, NULL, paint_mon, (LPARAM)&p);
        if (!(g_logged & 1)) { g_logged |= 1; dbg("U7W: PaintDesktop wallpaper style=%ld tile=%ld\n", (long)p.style, (long)p.tile); }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return r;
}

/* memory-DC path (desktop SysListView32 double buffer): Win7 shell32 sets the window origin so logical = screen
   coordinates and calls PaintMonitor(hmon, hdc, monitor rect ??? clip box) per monitor (bn176). */
typedef BOOL (WINAPI *PFN_PAINTMON)(HMONITOR, HDC, LPCRECT);
#pragma comment(linker, "/EXPORT:PaintMonitor=W7PaintMonitor")
BOOL WINAPI W7PaintMonitor(HMONITOR hm, HDC dc, LPCRECT prc)
{
    static PFN_PAINTMON real;
    PAINT p; MONITORINFO mi; BOOL r; int sv;
    if (!real) real = (PFN_PAINTMON)GetProcAddress(GetModuleHandleW(L"user32.dll"), "PaintMonitor");
    r = real ? real(hm, dc, prc) : FALSE;
    if (!r || !prc) return r;
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(hm, &mi)) return r;
    AcquireSRWLockExclusive(&g_lock);
    if (ensure_image(&p)) {
        p.dc = dc; p.org.x = p.org.y = 0;
        sv = SaveDC(dc);
        IntersectClipRect(dc, prc->left, prc->top, prc->right, prc->bottom);
        paint_mon(hm, NULL, &mi.rcMonitor, (LPARAM)&p);
        if (sv) RestoreDC(dc, sv);
        if (!(g_logged & 2)) { g_logged |= 2; dbg("U7W: PaintMonitor wallpaper style=%ld tile=%ld\n", (long)p.style, (long)p.tile); }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return r;
}

/* N17i (2026-11-30): Win7 shell32 imports USER32 ordinal 2000 = DesktopHasWatermarkText (BOOL, no args; Win7 user32
   NONAME @2000). In 19041 user32, @2000 is the named export GetWindowProcessHandle(HWND, DWORD), so the ordinal
   forwarder sent CDefView::_SetViewColors into GetWindowProcessHandle with stale rcx/rdx: a random "watermark" answer
   on every call -> the desktop listview colours changed on every WM_PRINTCLIENT/0x34 -> InvalidateRect -> endless
   desktop repaint (~7/s, bt57-bt59). 19041 has no watermark-text export (win32k paints the build/eval watermark
   itself), so the Win7 meaning is: no shell-visible watermark text. GetWindowProcessHandle stays exported by name. */
#pragma comment(linker, "/EXPORT:DesktopHasWatermarkText=W7DesktopHasWatermarkText,@2000,NONAME")
BOOL WINAPI W7DesktopHasWatermarkText(void)
{
    return FALSE;
}

/* N18 Faz A (2026-11-30): Win7 DWM stack (dwm.exe, dwmcore, dwmredir, uDWM, dwmapi in %windir%\dwm7) -> 19041 user32.
   reports\dwmport\README.md, katman 2. Win7 user32 had these as plain win32k stubs; the 19041 kernel has no such
   services (kgaps.tsv). Return conventions read from Win7 win32k (BOOL + SetLastError, BindSwapChain -1 on failure,
   ReportPendingBindingsToDwm NTSTATUS). Every call logs "DWM7U:" (kd). */
typedef BOOL (WINAPI *PFN_B0)(void);
static PFN_B0 u32fn(const char *n)
{
    HMODULE h = GetModuleHandleW(L"user32.dll");
    return h ? (PFN_B0)GetProcAddress(h, n) : NULL;
}

/* Win7 NtUserDwmStartRedirection(BOOL) == 19041 NtUserDwmKernelStartup(void): both -> zzzDwmStartRedirection */
#pragma comment(linker, "/EXPORT:DwmStartRedirection=W7DwmStartRedirection")
BOOL WINAPI W7DwmStartRedirection(BOOL f)
{
    PFN_B0 p = u32fn("DwmKernelStartup");
    BOOL r;
    if (!f) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    r = p ? p() : FALSE;
    dbg("DWM7U: DwmStartRedirection -> DwmKernelStartup=%d gle=%d\n", r, r ? 0 : (long)GetLastError());
    return r;
}

#pragma comment(linker, "/EXPORT:DwmStopRedirection=W7DwmStopRedirection")
BOOL WINAPI W7DwmStopRedirection(void)
{
    PFN_B0 p = u32fn("DwmKernelShutdown");
    BOOL r = p ? p() : FALSE;
    dbg("DWM7U: DwmStopRedirection -> DwmKernelShutdown=%d gle=%d\n", r, r ? 0 : (long)GetLastError());
    return r;
}

/* Win7: is the thread on a desktop of this session. 19041 has no service. N18 C.9 (black taskbar): GetThreadDesktop
 * returns NULL for another process's thread on 19041, so Win7 dwm!CPortBase rejected EVERY client connection to its
 * API port (NtAcceptConnectPort FALSE; winlogon, explorer, dwmapi) -> DWM_E_COMPOSITIONDISABLED for blur/glass.
 * Now: own-process threads via GetThreadDesktop, other threads by "owning process is in this session". */
#pragma comment(linker, "/EXPORT:CheckDesktopByThreadId=W7CheckDesktopByThreadId")
BOOL WINAPI W7CheckDesktopByThreadId(DWORD tid)
{
    BOOL r = GetThreadDesktop(tid) != NULL;
    if (!r) {
        /* No handle to the client thread is needed (the DWM token cannot open winlogon): walk
         * SystemProcessInformation (x64: SessionId +0x64, threads at +0x100, 0x50 each, ClientId.UniqueThread +0x30). */
        typedef LONG (NTAPI *PFN_QSI)(ULONG, void *, ULONG, ULONG *);
        PFN_QSI q = (PFN_QSI)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
        ULONG sz = 0x40000, need = 0;
        unsigned char *b = NULL;
        DWORD me = (DWORD)-2;
        LONG st = -1;
        ProcessIdToSessionId(GetCurrentProcessId(), &me);
        while (q) {
            b = (unsigned char *)VirtualAlloc(NULL, sz, MEM_COMMIT, PAGE_READWRITE);
            if (!b) break;
            st = q(5, b, sz, &need);
            if (st != (LONG)0xC0000004) break;            /* STATUS_INFO_LENGTH_MISMATCH */
            VirtualFree(b, 0, MEM_RELEASE); b = NULL;
            sz = need + 0x10000;
        }
        if (b && st >= 0) {
            unsigned char *p = b;
            for (;;) {
                ULONG i, nt = *(ULONG *)(p + 4);
                for (i = 0; i < nt; i++)
                    if ((DWORD)*(ULONG_PTR *)(p + 0x100 + i * 0x50 + 0x30) == tid) { r = *(ULONG *)(p + 0x64) == me; break; }
                if (i < nt || !*(ULONG *)p) break;
                p += *(ULONG *)p;
            }
        }
        if (b) VirtualFree(b, 0, MEM_RELEASE);
    }
    static LONG n;
    if (InterlockedIncrement(&n) <= 40) dbg("DWM7U: CheckDesktopByThreadId(%u) -> %d\n", (long)tid, r);
    if (!r) SetLastError(ERROR_INVALID_PARAMETER);
    return r;
}

/* Flip3D window transform: no 19041 equivalent, accepted and ignored (Flip3D off). */
#pragma comment(linker, "/EXPORT:UpdateWindowTransform=W7UpdateWindowTransform")
BOOL WINAPI W7UpdateWindowTransform(HWND h, void *m, BOOL f)
{
    UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(m); UNREFERENCED_PARAMETER(f);
    return TRUE;
}

/* SfmDx*: windowed-D3D swap chain redirection (19041 uses composition surfaces instead) - Faz C. Until then every
   request fails cleanly so dwmcore treats the D3D window as not redirected. */
static void sfm_log(const char *n)
{
    static LONG c;
    char m[120];
    if (InterlockedIncrement(&c) > 20) return;
    wsprintfA(m, "DWM7U: %s -> not supported (Faz C)\n", n);
    OutputDebugStringA(m);
}
#define SFM_FAIL(name, ret) \
\
    ULONG_PTR WINAPI W7##name(void *a, void *b, void *c, void *d) \
    { UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(c); UNREFERENCED_PARAMETER(d); \
      sfm_log(#name); SetLastError(ERROR_NOT_SUPPORTED); return (ret); }
#pragma comment(linker, "/EXPORT:SfmDxOpenSwapChain=W7SfmDxOpenSwapChain")
SFM_FAIL(SfmDxOpenSwapChain, 0)
#pragma comment(linker, "/EXPORT:SfmDxBindSwapChain=W7SfmDxBindSwapChain")
SFM_FAIL(SfmDxBindSwapChain, (ULONG_PTR)(DWORD)-1)
#pragma comment(linker, "/EXPORT:SfmDxReleaseSwapChain=W7SfmDxReleaseSwapChain")
SFM_FAIL(SfmDxReleaseSwapChain, 0)
#pragma comment(linker, "/EXPORT:SfmDxQuerySwapChainBindingStatus=W7SfmDxQuerySwapChainBindingStatus")
SFM_FAIL(SfmDxQuerySwapChainBindingStatus, 0)
#pragma comment(linker, "/EXPORT:SfmDxSetSwapChainBindingStatus=W7SfmDxSetSwapChainBindingStatus")
SFM_FAIL(SfmDxSetSwapChainBindingStatus, 0)
#pragma comment(linker, "/EXPORT:SfmDxSetSwapChainStats=W7SfmDxSetSwapChainStats")
SFM_FAIL(SfmDxSetSwapChainStats, 0)
/* NTSTATUS: nothing pending is STATUS_SUCCESS */
#pragma comment(linker, "/EXPORT:SfmDxReportPendingBindingsToDwm=W7SfmDxReportPendingBindingsToDwm")
SFM_FAIL(SfmDxReportPendingBindingsToDwm, 0)

/* N18 Faz A.3 (2026-11-30): dwm!CDwmAppHost::VerifyDisplayModesViaGDI (Win7 6.1.7600) needs, for every display device
   attached to the desktop on the console, StateFlags bit 0x00800000 (set by Win7 win32k, undocumented; 19041 is
   WDDM-only and does not report it) - otherwise disqualification 0x4000232F and no composition. Only inside the Win7
   DWM process (image under \dwm7\): log the real flags, add the bit to attached, non-mirroring, non-remote devices. */
#pragma comment(linker, "/EXPORT:EnumDisplayDevicesW=W7EnumDisplayDevicesW")
typedef BOOL (WINAPI *PFN_EDD)(LPCWSTR, DWORD, PDISPLAY_DEVICEW, DWORD);
static int is_dwm7(void)
{
    static int v = -1;
    if (v < 0) {
        WCHAR p[MAX_PATH], *s;
        DWORD n = GetModuleFileNameW(NULL, p, MAX_PATH);
        v = 0;
        for (s = p; n && *s; s++)
            if (s[0] == L'\\' && (s[1] | 0x20) == L'd' && (s[2] | 0x20) == L'w' && (s[3] | 0x20) == L'm' && s[4] == L'7' && s[5] == L'\\') v = 1;
    }
    return v;
}
BOOL WINAPI W7EnumDisplayDevicesW(LPCWSTR dev, DWORD i, PDISPLAY_DEVICEW dd, DWORD fl)
{
    static PFN_EDD p;
    BOOL r;
    if (!p) p = (PFN_EDD)u32fn("EnumDisplayDevicesW");
    if (!p) { SetLastError(ERROR_PROC_NOT_FOUND); return FALSE; }
    r = p(dev, i, dd, fl);
    if (r && !dev && dd && is_dwm7()) {
        DWORD f = dd->StateFlags;
        if ((f & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && !(f & DISPLAY_DEVICE_MIRRORING_DRIVER) && !(f & 0x06000000))
            dd->StateFlags |= 0x00800000;
        dbg("DWM7U: EnumDisplayDevicesW #%d flags %08x", (long)i, (long)f);
        dbg(" -> %08x%c\n", (long)dd->StateFlags, ' ');
    }
    return r;
}
