/*
 * wlumfd.dll - Win7 winlogon.exe compatibility layer for the Win10 19041 win32k (N14). Claude, 2026-11-28.
 *
 * Why: 19041 win32kfull renders fonts out of process (User-Mode Font Driver host, fontdrvhost.exe). Every GUI
 * process' gdi init (GreWaitForTextReady -> UmfdHostLifeTimeManager::WaitForSessionRasterizerInitialization) and
 * csrss' AddInitialFonts block until the session's UMFD host is registered. On Win10 the session's winlogon,
 * right after RegisterLogonProcess (CreatePrimaryTerminal -> LaunchUmfdHostWithVirtualAccountAsync), launches
 * fontdrvhost.exe suspended and registers it with NamedEscape(NULL, L"UmfdHost", 0x13, {cmd 0, hProcess});
 * win32kfull!NtGdiExtEscape accepts that only from the gpidLogon process (UmfdDispatchWinLogonEscape ->
 * InitializeUmfdAndRegisterHost). The Win7 winlogon has no UMFD code -> LogonUI hangs, black screen.
 *
 * How it gets loaded: tools\patch_winlogon.py renames winlogon's static import "WINSTA.dll" to the same-length
 * "WLUMFD.dll". This DLL forwards the 10 winsta functions winlogon imports to the real winsta.dll, and in
 * DllMain (imports are already snapped) redirects winlogon's IAT slot for USER32!RegisterLogonProcess to
 * hk_RegisterLogonProcess: call the real function (winlogon is now gpidLogon), then do what 19041
 * winlogon!LaunchUmfdHostWithCurrentTokenUnconditional does, synchronously, before winlogon continues.
 * (Win10 normally uses the "Font Driver Host\UMFD-<n>" virtual account; the current-token path is Win10's own
 * fallback. TODO: virtual account.)
 */
#include <windows.h>
#include <aclapi.h>
#include <tlhelp32.h>

/* the winsta.dll imports of the Win7 winlogon.exe (dumpbin /imports) */
#pragma comment(linker, "/EXPORT:WinStationFreeMemory=winsta.WinStationFreeMemory")
#pragma comment(linker, "/EXPORT:WinStationReportUIResult=winsta.WinStationReportUIResult")
#pragma comment(linker, "/EXPORT:WinStationNegotiateSession=winsta.WinStationNegotiateSession")
#pragma comment(linker, "/EXPORT:WinStationIsSessionPermitted=winsta.WinStationIsSessionPermitted")
#pragma comment(linker, "/EXPORT:WinStationQueryInformationW=winsta.WinStationQueryInformationW")
#pragma comment(linker, "/EXPORT:_WinStationWaitForConnect=winsta._WinStationWaitForConnect")
#pragma comment(linker, "/EXPORT:WinStationDisconnect=winsta.WinStationDisconnect")
#pragma comment(linker, "/EXPORT:WinStationFreeUserCredentials=winsta.WinStationFreeUserCredentials")
#pragma comment(linker, "/EXPORT:WinStationGetUserCredentials=winsta.WinStationGetUserCredentials")
#pragma comment(linker, "/EXPORT:WinStationIsSessionRemoteable=winsta.WinStationIsSessionRemoteable")

typedef int (WINAPI *PFN_NAMEDESCAPE)(HDC, LPCWSTR, int, int, LPCSTR, int, LPSTR);
typedef BOOL (WINAPI *PFN_REGLOGON)(DWORD, BOOL);

typedef struct _UMFD_WINLOGON_ESCAPE {   /* 16 bytes, read by win32kfull!UmfdDispatchWinLogonEscape */
    DWORD  Command;                       /* 0 = InitializeUmfdAndRegisterHost, 1 = TerminateUmfdHost */
    DWORD  Reserved;
    HANDLE Process;                       /* host process handle (cmd 0) */
} UMFD_WINLOGON_ESCAPE;

static PFN_REGLOGON g_real;
static LONG g_launched;

static void dbg(const char *s) { OutputDebugStringA(s); }

static void launch_umfd(void)
{
    WCHAR app[MAX_PATH];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    UMFD_WINLOGON_ESCAPE in, out;
    PFN_NAMEDESCAPE pNamedEscape;
    HMODULE gdi;
    UINT n;

    gdi = LoadLibraryW(L"gdi32.dll");
    pNamedEscape = gdi ? (PFN_NAMEDESCAPE)GetProcAddress(gdi, "NamedEscape") : NULL;
    if (!pNamedEscape) { dbg("WLUMFD: NamedEscape not found\n"); return; }

    n = GetSystemDirectoryW(app, MAX_PATH - 20);
    if (!n || n >= MAX_PATH - 20) return;
    lstrcatW(app, L"\\fontdrvhost.exe");

    SecureZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    si.lpDesktop = L"Winsta0\\Default";
    SecureZeroMemory(&pi, sizeof pi);
    if (!CreateProcessW(app, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT,
                        NULL, NULL, &si, &pi)) {
        dbg("WLUMFD: CreateProcess(fontdrvhost) failed\n");
        return;
    }
    SecureZeroMemory(&in, sizeof in);
    SecureZeroMemory(&out, sizeof out);
    in.Command = 0;
    in.Process = pi.hProcess;
    pNamedEscape(NULL, L"UmfdHost", 0x13, sizeof in, (LPCSTR)&in, sizeof out, (LPSTR)&out);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    dbg("WLUMFD: fontdrvhost launched and registered\n");
}

/*
 * N16: 19041 win32k shows the desktop only through DWM; Win10 winlogon starts it per session with
 * dwminit!DwmpCreateSessionProcess(SessionId) (waits for LSA, logs on "Window Manager\DWM-<n>",
 * CreateProcessAsUser dwm.exe). The Win7 winlogon has no such call. Run it on its own thread so winlogon goes on.
 */
typedef HRESULT (WINAPI *PFN_DWMCREATE)(DWORD);

/*
 * bn106: dwm.exe (token: "Window Manager\DWM-<n>" + Window Manager Group S-1-5-90-0) died in user32 init
 * (C0000142, USER32 DllMain): the Win7 winlogon's Winsta0/desktop DACLs do not know that group. Add an allow ACE.
 */
static BOOL grant_wm(HANDLE h, DWORD mask)
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID wm = NULL;
    PACL dacl = NULL, nd = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    EXPLICIT_ACCESSW ea;
    BOOL ok = FALSE;

    if (!AllocateAndInitializeSid(&nt, 2, 90, 0, 0, 0, 0, 0, 0, 0, &wm)) return FALSE;
    if (GetSecurityInfo(h, SE_WINDOW_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &dacl, NULL, &sd) == ERROR_SUCCESS) {
        SecureZeroMemory(&ea, sizeof ea);
        ea.grfAccessPermissions = mask;
        ea.grfAccessMode = GRANT_ACCESS;
        ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        ea.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
        ea.Trustee.ptstrName = (LPWSTR)wm;
        if (SetEntriesInAclW(1, &ea, dacl, &nd) == ERROR_SUCCESS) {
            ok = SetSecurityInfo(h, SE_WINDOW_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, nd, NULL) == ERROR_SUCCESS;
            LocalFree(nd);
        }
        LocalFree(sd);
    }
    FreeSid(wm);
    return ok;
}

static void grant_dwm_access(void)
{
    static const WCHAR *desks[] = { L"Default", L"Winlogon", L"Disconnect" };
    HWINSTA ws;
    int i, tries;

    /* bn142: in a re-created session the LSA event is already set, so this runs before the Win7 winlogon has created
       WinSta0 -> no ACE -> dwm C0000142. Wait for it like for the desktops below. */
    for (tries = 0, ws = NULL; tries < 40 && !ws; tries++) {
        ws = OpenWindowStationW(L"WinSta0", FALSE, READ_CONTROL | WRITE_DAC);
        if (!ws) Sleep(250);
    }
    if (!ws) { dbg("WLUMFD: OpenWindowStation(WinSta0) failed\n"); return; }
    dbg(grant_wm(ws, 0x000F037F) ? "WLUMFD: WinSta0 DWM ACE added\n" : "WLUMFD: WinSta0 DWM ACE failed\n");
    for (i = 0; i < 3; i++) {
        HDESK d = NULL;
        for (tries = 0; tries < 40 && !d; tries++) {   /* the Win7 winlogon may still be creating them */
            HWINSTA old = GetProcessWindowStation();
            SetProcessWindowStation(ws);
            d = OpenDesktopW(desks[i], 0, FALSE, READ_CONTROL | WRITE_DAC);
            SetProcessWindowStation(old);
            if (!d) Sleep(250);
        }
        if (!d) { dbg("WLUMFD: OpenDesktop failed\n"); continue; }
        dbg(grant_wm(d, 0x000F01FF) ? "WLUMFD: desktop DWM ACE added\n" : "WLUMFD: desktop DWM ACE failed\n");
        CloseDesktop(d);
    }
    CloseWindowStation(ws);
}

/* pid of dwm.exe in this session (dwminit keeps its process handle private) */
static DWORD find_dwm(DWORD sid)
{
    PROCESSENTRY32W pe;
    DWORD pid = 0, ps;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    pe.dwSize = sizeof pe;
    if (Process32FirstW(snap, &pe)) do {
        if (!lstrcmpiW(pe.szExeFile, L"dwm.exe") && ProcessIdToSessionId(pe.th32ProcessID, &ps) && ps == sid)
            pid = pe.th32ProcessID;
    } while (Process32NextW(snap, &pe));
    CloseHandle(snap);
    return pid;
}

static void init_session_theme(void);
static DWORD WINAPI dwm_thread(LPVOID p)
{
    HMODULE h;
    PFN_DWMCREATE pCreate;
    DWORD sid = 0;
    HRESULT hr;
    int restarts;
    (void)p;
    h = LoadLibraryW(L"dwminit.dll");
    pCreate = h ? (PFN_DWMCREATE)GetProcAddress(h, "DwmpCreateSessionProcess") : NULL;
    if (!pCreate) { dbg("WLUMFD: dwminit!DwmpCreateSessionProcess not found\n"); return 1; }
    /* bn104/105: the argument is the pid of the DWM being replaced (0 = first launch), not the session id: with a
       non-zero pid and no ghDwmProcess the worker returns at once. gSessionId comes from dwminit itself.
       gDwmFirstLaunch is 0 here, so the worker skips its own WaitForLsa -> wait for the same event first. */
    {
        HANDLE ev = CreateEventW(NULL, TRUE, FALSE, L"Global\\LSA_SUBSYSTEM_INITIALIZED");
        if (ev) { WaitForSingleObject(ev, 120000); CloseHandle(ev); }
    }
    grant_dwm_access();
    /* bn156/157: called from RegisterLogonProcess itself (WinSta0/desktops not created yet) it bugchecked 0x3B in
       win32k -> here, once the LSA is up and the desktops exist, still before the first dwm.exe */
    init_session_theme();
    ProcessIdToSessionId(GetCurrentProcessId(), &sid);
    hr = pCreate(0);
    dbg(SUCCEEDED(hr) ? "WLUMFD: DwmpCreateSessionProcess ok\n" : "WLUMFD: DwmpCreateSessionProcess failed\n");
    /* bn115-122: the first dwm.exe exits nondeterministically early in boot (80070490 / 80070006: device and
       channel races). dwminit does not watch its child (REA: DwmpCreateSessionProcess only CreateProcessAsUser's
       it and keeps the handle); Win10 winlogon waits on the DWM process and calls DwmpCreateSessionProcess(<old
       pid>), which restarts it. The Win7 winlogon has no such code -> do it here. */
    for (restarts = 0; restarts < 10; restarts++) {
        DWORD pid = 0;
        HANDLE ph;
        int w;
        for (w = 0; w < 120 && !pid; w++) {   /* first launch: dwminit creates dwm.exe on its own thread */
            pid = find_dwm(sid);
            if (!pid) Sleep(250);
        }
        ph = pid ? OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
        if (!ph) { dbg("WLUMFD: dwm.exe not found, no watch\n"); break; }
        WaitForSingleObject(ph, INFINITE);
        {   /* bn143: log the exit code so a breakpoint-free boot (full speed) still says why dwm left */
            DWORD code = 0;
            char msg[96];
            GetExitCodeProcess(ph, &code);
            wsprintfA(msg, "WLUMFD: dwm.exe pid %lu exited 0x%08lx, restarting (tick %lu)\n", pid, code, GetTickCount());
            dbg(msg);
        }
        CloseHandle(ph);
        Sleep(1000);
        /* bn126: the restarted dwm died C0000142 (USER32 init) in LdrpInitializationFailure: at user logon the Win7
           winlogon rewrites the WinSta0/Default DACLs, dropping the Window Manager group ACE -> grant it again. */
        grant_dwm_access();
        hr = pCreate(pid);
        dbg(SUCCEEDED(hr) ? "WLUMFD: DWM restart ok\n" : "WLUMFD: DWM restart failed\n");
    }
    return 0;
}

static void launch_dwm(void)
{
    HANDLE t = CreateThread(NULL, 0, dwm_thread, NULL, 0, NULL);
    if (t) CloseHandle(t); else dbg("WLUMFD: CreateThread(dwm) failed\n");
}

/* N16q diagnostic: text is missing everywhere (desktop icon labels, tray clock). Every 10 s, for 2 minutes, measure in
   this session whether a UI face resolves, has glyphs, measures, and whether TextOutW puts ink into a 32bpp DIB. */
static int CALLBACK fam_cb(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp)
{ (void)lf; (void)tm; (void)type; ++*(int *)lp; return 1; }

static void probe_face(HDC dc, DWORD *px, const WCHAR *name, DWORD tick)
{
    char msg[300]; WCHAR face[40]; WORD gi[2] = {0, 0}; SIZE sz = {0, 0}; int ink = 0, i, tout;
    HFONT f = CreateFontW(-20, 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, name);
    HGDIOBJ old = SelectObject(dc, f);
    face[0] = 0; GetTextFaceW(dc, 40, face);
    GetGlyphIndicesW(dc, L"Ab", 2, gi, GGI_MARK_NONEXISTING_GLYPHS);
    GetTextExtentPoint32W(dc, L"Hello", 5, &sz);
    for (i = 0; i < 200 * 40; i++) px[i] = 0x00ffffff;
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, 0);
    SetLastError(0);
    tout = TextOutW(dc, 2, 2, L"Hello", 5);
    GdiFlush();
    for (i = 0; i < 200 * 40; i++) if ((px[i] & 0xffffff) != 0xffffff) ink++;
    wsprintfA(msg, "WLUMFD: FONT t=%lu req=%ls face=%ls gi=%x,%x ext=%dx%d tout=%d le=%lu ink=%d\n",
              tick, name, face, gi[0], gi[1], sz.cx, sz.cy, tout, GetLastError(), ink);
    dbg(msg);
    SelectObject(dc, old); DeleteObject(f);
}

/* Win7 shadow/glow/glass text (LogonUI "Welcome", desktop labels, tray clock) goes through uxtheme!DrawThemeTextEx */
typedef struct { DWORD dwSize, dwFlags; COLORREF crText, crBorder, crShadow; int iTextShadowType; POINT ptShadowOffset;
                 int iBorderSize, iFontPropId, iColorPropId, iStateId; BOOL fApplyOverlay; int iGlowSize;
                 void *pfnDrawTextCallback; LPARAM lParam; } DTTOPTS7;
typedef HANDLE (WINAPI *PFN_OTD)(HWND, LPCWSTR);
typedef HRESULT (WINAPI *PFN_DTTE)(HANDLE, HDC, int, int, LPCWSTR, int, DWORD, LPRECT, const DTTOPTS7 *);

static void probe_dtte(HDC dc, DWORD *px)
{
    static const DWORD fl[3] = { 0x1 /*TEXTCOLOR*/, 0x1 | 0x2000 /*COMPOSITED*/, 0x1 | 0x2000 | 0x800 /*GLOWSIZE*/ };
    HMODULE ux = LoadLibraryW(L"uxtheme.dll");
    PFN_OTD otd = ux ? (PFN_OTD)GetProcAddress(ux, "OpenThemeData") : NULL;
    PFN_DTTE dtte = ux ? (PFN_DTTE)GetProcAddress(ux, "DrawThemeTextEx") : NULL;
    HANDLE th; int k, i;
    char msg[200];
    if (!otd || !dtte) { dbg("WLUMFD: DTTE uxtheme missing\n"); return; }
    SetLastError(0);
    th = otd(NULL, L"WINDOW");
    {
        typedef BOOL (WINAPI *PFN_B)(void);
        typedef HRESULT (WINAPI *PFN_CTN)(LPWSTR, int, LPWSTR, int, LPWSTR, int);
        DWORD le = GetLastError();
        PFN_B ita = (PFN_B)GetProcAddress(ux, "IsThemeActive"), iat = (PFN_B)GetProcAddress(ux, "IsAppThemed");
        PFN_CTN ctn = (PFN_CTN)GetProcAddress(ux, "GetCurrentThemeName");
        WCHAR nm[MAX_PATH]; HRESULT hc;
        nm[0] = 0;
        hc = ctn ? ctn(nm, MAX_PATH, NULL, 0, NULL, 0) : E_FAIL;
        wsprintfA(msg, "WLUMFD: THEME otd=%p le=%lu active=%d appthemed=%d ctn=%08lx name=%ls\n",
                  th, le, ita ? ita() : -1, iat ? iat() : -1, (DWORD)hc, nm);
        dbg(msg);
    }
    for (k = 0; k < 3; k++) {
        DTTOPTS7 o; RECT rc = { 2, 2, 198, 38 }; HRESULT hr; int ink = 0, alpha = 0;
        HFONT f = CreateFontW(-20, 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
        HGDIOBJ old = SelectObject(dc, f);
        for (i = 0; i < 200 * 40; i++) px[i] = 0x00ffffff;
        SecureZeroMemory(&o, sizeof o);
        o.dwSize = sizeof o; o.dwFlags = fl[k]; o.crText = 0; o.iGlowSize = 8;
        hr = dtte(th, dc, 0, 0, L"Hello", -1, 0x20 /*DT_SINGLELINE*/, &rc, &o);
        GdiFlush();
        for (i = 0; i < 200 * 40; i++) { if (px[i] != 0x00ffffff) ink++; if (px[i] >> 24) alpha++; }
        wsprintfA(msg, "WLUMFD: DTTE theme=%p flags=%lx hr=%08lx ink=%d alpha=%d\n", th, fl[k], (DWORD)hr, ink, alpha);
        dbg(msg);
        SelectObject(dc, old); DeleteObject(f);
    }
}

static DWORD WINAPI font_probe(LPVOID p)
{
    int k;
    (void)p;
    for (k = 0; k < 12; k++) {
        char msg[160]; BITMAPINFO bi; DWORD *px = NULL; HBITMAP bm; HDC dc; int fam = 0; LOGFONTW lf;
        Sleep(10000);
        dc = CreateCompatibleDC(NULL);
        SecureZeroMemory(&bi, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = 200; bi.bmiHeader.biHeight = -40;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        bm = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0) : NULL;
        if (!dc || !bm || !px) {
            wsprintfA(msg, "WLUMFD: FONT probe setup failed dc=%p bm=%p le=%lu\n", dc, bm, GetLastError());
            dbg(msg);
            if (dc) DeleteDC(dc);
            continue;
        }
        SelectObject(dc, bm);
        SecureZeroMemory(&lf, sizeof lf); lf.lfCharSet = DEFAULT_CHARSET;
        EnumFontFamiliesExW(dc, &lf, fam_cb, (LPARAM)&fam, 0);
        wsprintfA(msg, "WLUMFD: FONT t=%lu families=%d\n", GetTickCount(), fam);
        dbg(msg);
        probe_face(dc, px, L"Segoe UI", GetTickCount());
        probe_face(dc, px, L"Tahoma", GetTickCount());
        probe_face(dc, px, L"System", GetTickCount());
        probe_dtte(dc, px);
        DeleteDC(dc); DeleteObject(bm);
    }
    return 0;
}

/* N16q: load the session theme before dwm / LogonUI start. 19041 udwm exits 0x80070490 and Win7 LogonUI/DUI never
   re-themes (no text: DrawThemeTextEx without a theme draws nothing) when they start before the theme is active.
   uxini7 #7 = 19041 ThemesOnEarlyCreateSession + ThemesOnCreateSession (idempotent). Then wait, bounded, for the
   Themes service to make the theme active. */
/* N16r diagnostic: clients find the root section \Sessions\N\Windows\ThemeSection but both theme-section names in it
   (+0, +0x208) are empty -> uxtheme!CUxThemeFile::GetGlobalTheme 80070490. 19041 uxinit loads the theme itself:
   WaitForServiceReady -> InitializeUserTheme -> LoadCurrentTheme -> LoadThemeAsSystem -> LoadTheme (registry,
   CVSCache, CheckThemeFileSignature, LoaderLoadTheme, SendAcquireOrAddTheme). Trace which step fails by wrapping
   uxinit's (delay-)imports for registry / file / library / CryptoAPI calls. */
typedef HANDLE (WINAPI *PFN_CFW)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HMODULE (WINAPI *PFN_LLEW)(LPCWSTR, HANDLE, DWORD);
typedef LONG (WINAPI *PFN_ROK)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY);
typedef LONG (WINAPI *PFN_RQV)(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef BOOL (WINAPI *PFN_CAC)(ULONG_PTR *, LPCWSTR, LPCWSTR, DWORD, DWORD);
typedef BOOL (WINAPI *PFN_CCH)(ULONG_PTR, UINT, ULONG_PTR, DWORD, ULONG_PTR *);
static PFN_CFW r_CreateFileW; static PFN_LLEW r_LoadLibraryExW; static PFN_ROK r_RegOpenKeyExW;
static PFN_RQV r_RegQueryValueExW; static PFN_CAC r_CryptAcquireContextW; static PFN_CCH r_CryptCreateHash;

static HANDLE WINAPI w_CreateFileW(LPCWSTR n, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t)
{
    char m[400]; HANDLE h = r_CreateFileW(n, a, s, sa, c, f, t); DWORD le = GetLastError();
    wsprintfA(m, "UXH: CreateFileW %.180ls acc=%lx disp=%lu -> %p le=%lu\n", n ? n : L"(null)", a, c, h, le);
    dbg(m); SetLastError(le); return h;
}
static HMODULE WINAPI w_LoadLibraryExW(LPCWSTR n, HANDLE f, DWORD fl)
{
    char m[400]; HMODULE h = r_LoadLibraryExW(n, f, fl); DWORD le = GetLastError();
    wsprintfA(m, "UXH: LoadLibraryExW %.180ls fl=%lx -> %p le=%lu\n", n ? n : L"(null)", fl, h, le);
    dbg(m); SetLastError(le); return h;
}
static LONG WINAPI w_RegOpenKeyExW(HKEY k, LPCWSTR sk, DWORD o, REGSAM sam, PHKEY r)
{
    char m[400]; LONG rc = r_RegOpenKeyExW(k, sk, o, sam, r);
    wsprintfA(m, "UXH: RegOpenKeyExW %p %.180ls -> %ld\n", k, sk ? sk : L"(null)", rc);
    dbg(m); return rc;
}
static LONG WINAPI w_RegQueryValueExW(HKEY k, LPCWSTR v, LPDWORD rs, LPDWORD ty, LPBYTE d, LPDWORD cb)
{
    char m[500]; LONG rc = r_RegQueryValueExW(k, v, rs, ty, d, cb);
    if (rc == 0 && d && ty && (*ty == REG_SZ || *ty == REG_EXPAND_SZ))
        wsprintfA(m, "UXH: RegQueryValueExW %.60ls -> 0 \"%.180ls\"\n", v ? v : L"(default)", (LPCWSTR)d);
    else if (rc == 0 && d && ty && *ty == REG_DWORD)
        wsprintfA(m, "UXH: RegQueryValueExW %.60ls -> 0 dword %lu\n", v ? v : L"(default)", *(DWORD *)d);
    else
        wsprintfA(m, "UXH: RegQueryValueExW %.60ls -> %ld\n", v ? v : L"(default)", rc);
    dbg(m); return rc;
}
static BOOL WINAPI w_CryptAcquireContextW(ULONG_PTR *p, LPCWSTR c, LPCWSTR pr, DWORD t, DWORD f)
{
    char m[300]; BOOL b = r_CryptAcquireContextW(p, c, pr, t, f); DWORD le = GetLastError();
    wsprintfA(m, "UXH: CryptAcquireContextW prov=%.80ls type=%lu fl=%lx -> %d le=%lx\n", pr ? pr : L"(null)", t, f, b, le);
    dbg(m); SetLastError(le); return b;
}
static BOOL WINAPI w_CryptCreateHash(ULONG_PTR p, UINT alg, ULONG_PTR k, DWORD f, ULONG_PTR *h)
{
    char m[160]; BOOL b = r_CryptCreateHash(p, alg, k, f, h); DWORD le = GetLastError();
    wsprintfA(m, "UXH: CryptCreateHash alg=%x -> %d le=%lx\n", alg, b, le);
    dbg(m); SetLastError(le); return b;
}

/* 19041 USERAPIHOOKINFO: cbSize, then module/function names of the hook and of the offload procedure */
typedef struct { DWORD cb; LPCWSTR m1, f1, m2, f2; } UAHI7;
typedef BOOL (WINAPI *PFN_RUAH)(const UAHI7 *);
static PFN_RUAH r_RegisterUserApiHook;
static BOOL WINAPI w_RegisterUserApiHook(const UAHI7 *i)
{
    char m[500]; BOOL b = r_RegisterUserApiHook(i); DWORD le = GetLastError();
    wsprintfA(m, "UXH: RegisterUserApiHook cb=%lu %.120ls!%.40ls -> %d le=%lu t=%lu\n", i ? i->cb : 0,
              i && i->m1 ? i->m1 : L"", i && i->f1 ? i->f1 : L"", b, le, GetTickCount());
    dbg(m); SetLastError(le); return b;
}

static int patch_thunks(BYTE *base, DWORD intRva, DWORD iatRva, const char *name, void *fn)
{
    ULONG_PTR *nt = (ULONG_PTR *)(base + intRva), *iat = (ULONG_PTR *)(base + iatRva); int n = 0; DWORD op;
    for (; *nt; nt++, iat++) {
        if (IMAGE_SNAP_BY_ORDINAL64(*nt)) continue;
        if (lstrcmpA((const char *)((PIMAGE_IMPORT_BY_NAME)(base + (DWORD)*nt))->Name, name)) continue;
        if (VirtualProtect(iat, sizeof(*iat), PAGE_READWRITE, &op)) { *iat = (ULONG_PTR)fn; VirtualProtect(iat, sizeof(*iat), op, &op); n++; }
    }
    return n;
}
static int patch_import(HMODULE m, const char *name, void *fn)
{
    BYTE *b = (BYTE *)m; PIMAGE_NT_HEADERS64 h = (PIMAGE_NT_HEADERS64)(b + ((PIMAGE_DOS_HEADER)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = h->OptionalHeader.DataDirectory; int n = 0;
    if (dd[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress) {
        PIMAGE_IMPORT_DESCRIPTOR d = (PIMAGE_IMPORT_DESCRIPTOR)(b + dd[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
        for (; d->Name; d++) n += patch_thunks(b, d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk, d->FirstThunk, name, fn);
    }
    if (dd[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].VirtualAddress) {
        PIMAGE_DELAYLOAD_DESCRIPTOR d = (PIMAGE_DELAYLOAD_DESCRIPTOR)(b + dd[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].VirtualAddress);
        for (; d->DllNameRVA; d++) n += patch_thunks(b, d->ImportNameTableRVA, d->ImportAddressTableRVA, name, fn);
    }
    return n;
}
static void hook_uxinit(void)
{
    HMODULE ux = GetModuleHandleW(L"uxinit.dll"), kb = GetModuleHandleW(L"kernelbase.dll"), ad = LoadLibraryW(L"advapi32.dll");
    char m[200];
    if (!ux || !kb || !ad) { dbg("UXH: uxinit/kernelbase/advapi32 missing\n"); return; }
    r_CreateFileW = (PFN_CFW)GetProcAddress(kb, "CreateFileW");
    r_LoadLibraryExW = (PFN_LLEW)GetProcAddress(kb, "LoadLibraryExW");
    r_RegOpenKeyExW = (PFN_ROK)GetProcAddress(kb, "RegOpenKeyExW");
    r_RegQueryValueExW = (PFN_RQV)GetProcAddress(kb, "RegQueryValueExW");
    r_CryptAcquireContextW = (PFN_CAC)GetProcAddress(ad, "CryptAcquireContextW");
    r_CryptCreateHash = (PFN_CCH)GetProcAddress(ad, "CryptCreateHash");
    wsprintfA(m, "UXH: hooked cf=%d ll=%d rok=%d rqv=%d cac=%d cch=%d\n",
              r_CreateFileW ? patch_import(ux, "CreateFileW", w_CreateFileW) : -1,
              r_LoadLibraryExW ? patch_import(ux, "LoadLibraryExW", w_LoadLibraryExW) : -1,
              r_RegOpenKeyExW ? patch_import(ux, "RegOpenKeyExW", w_RegOpenKeyExW) : -1,
              r_RegQueryValueExW ? patch_import(ux, "RegQueryValueExW", w_RegQueryValueExW) : -1,
              r_CryptAcquireContextW ? patch_import(ux, "CryptAcquireContextW", w_CryptAcquireContextW) : -1,
              r_CryptCreateHash ? patch_import(ux, "CryptCreateHash", w_CryptCreateHash) : -1);
    dbg(m);
    {   HMODULE uxt = GetModuleHandleW(L"uxtheme.dll"), u32 = GetModuleHandleW(L"user32.dll");
        r_RegisterUserApiHook = u32 ? (PFN_RUAH)GetProcAddress(u32, "RegisterUserApiHook") : NULL;
        wsprintfA(m, "UXH: hooked uxtheme RegisterUserApiHook=%d\n",
                  uxt && r_RegisterUserApiHook ? patch_import(uxt, "RegisterUserApiHook", w_RegisterUserApiHook) : -1);
        dbg(m);
    }
}

/* read the two theme-section names from this session's root section, as uxtheme!CUxThemeFile::GetGlobalTheme does */
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } USTR7;
typedef struct { ULONG Length; HANDLE Root; USTR7 *Name; ULONG Attr; PVOID Sd, Qos; } OA7;
typedef LONG (NTAPI *PFN_NOS)(PHANDLE, ACCESS_MASK, OA7 *);
static void dump_root_section(void)
{
    WCHAR nm[80]; char m[600]; USTR7 us; OA7 oa; HANDLE h = NULL; LONG st; DWORD sid = 0; const WCHAR *v;
    PFN_NOS nos = (PFN_NOS)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtOpenSection");
    ProcessIdToSessionId(GetCurrentProcessId(), &sid);
    if (sid) wsprintfW(nm, L"\\Sessions\\%lu\\Windows\\ThemeSection", sid); else lstrcpyW(nm, L"\\Windows\\ThemeSection");
    us.Buffer = nm; us.Length = (USHORT)(lstrlenW(nm) * 2); us.MaximumLength = us.Length + 2;
    SecureZeroMemory(&oa, sizeof(oa)); oa.Length = sizeof(oa); oa.Name = &us; oa.Attr = 0x40; /* OBJ_CASE_INSENSITIVE */
    st = nos ? nos(&h, SECTION_MAP_READ, &oa) : -1;
    v = st >= 0 ? (const WCHAR *)MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0) : NULL;
    wsprintfA(m, "UXH: root %ls st=%lx view=%p a=\"%.100ls\" b=\"%.100ls\"\n", nm, st, v,
              v ? v : L"", v ? (const WCHAR *)((const BYTE *)v + 0x208) : L"");
    dbg(m);
    if (v) UnmapViewOfFile(v);
    if (h) CloseHandle(h);
}

static void init_session_theme(void)
{
    typedef long (WINAPI *PFN_CS)(void);
    typedef BOOL (WINAPI *PFN_B)(void);
    char m[120]; DWORD t0 = GetTickCount(); int i; BOOL act = FALSE;
    HMODULE ui = LoadLibraryW(L"uxini7.dll"), ux = LoadLibraryW(L"uxtheme.dll");
    PFN_CS cs = ui ? (PFN_CS)GetProcAddress(ui, MAKEINTRESOURCEA(7)) : NULL;
    PFN_B ita = ux ? (PFN_B)GetProcAddress(ux, "IsThemeActive") : NULL;
    if (!cs || !ita) { dbg("WLUMFD: theme init: uxini7/uxtheme missing\n"); return; }
    hook_uxinit();
    cs();
    for (i = 0; i < 120 && !(act = ita()); i++) Sleep(250);       /* <= 30 s */
    wsprintfA(m, "WLUMFD: theme init t=%lu active=%d after %lu ms\n", t0, act, GetTickCount() - t0);
    dbg(m);
    dump_root_section();
}

static BOOL WINAPI hk_RegisterLogonProcess(DWORD pid, BOOL secure)
{
    BOOL r = g_real(pid, secure);
    if (r && InterlockedExchange(&g_launched, 1) == 0) {
        HANDLE t; char m[80];
        wsprintfA(m, "WLUMFD: RegisterLogonProcess t=%lu\n", GetTickCount()); dbg(m);
        launch_umfd();
        launch_dwm();
        t = CreateThread(NULL, 0, font_probe, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    return r;
}

/* redirect the exe's IAT slot that holds USER32!RegisterLogonProcess */
static void hook_exe_iat(void)
{
    BYTE *base = (BYTE *)GetModuleHandleW(NULL);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    IMAGE_NT_HEADERS *nt;
    IMAGE_DATA_DIRECTORY *dd;
    IMAGE_IMPORT_DESCRIPTOR *imp;
    FARPROC target;

    if (!base || !u32) { dbg("WLUMFD: no exe/user32\n"); return; }
    target = GetProcAddress(u32, "RegisterLogonProcess");
    if (!target) { dbg("WLUMFD: RegisterLogonProcess not exported\n"); return; }
    nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd->VirtualAddress) return;
    for (imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + dd->VirtualAddress); imp->Name; imp++) {
        ULONG_PTR *slot = (ULONG_PTR *)(base + imp->FirstThunk);
        for (; *slot; slot++) {
            if (*slot == (ULONG_PTR)target) {
                DWORD old;
                if (VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) {
                    g_real = (PFN_REGLOGON)target;
                    *slot = (ULONG_PTR)hk_RegisterLogonProcess;
                    VirtualProtect(slot, sizeof *slot, old, &old);
                    dbg("WLUMFD: RegisterLogonProcess hooked\n");
                }
                return;
            }
        }
    }
    dbg("WLUMFD: RegisterLogonProcess IAT slot not found\n");
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        hook_exe_iat();
    }
    return TRUE;
}
