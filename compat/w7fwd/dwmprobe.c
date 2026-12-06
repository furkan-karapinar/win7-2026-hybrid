/*
 * dwmprobe.exe - DWM client API probe (N18 C.9, black taskbar). Claude, 2026-12-02.
 *   dwmprobe [dll] [seconds]
 * Loads the given dwmapi (default "dwmapi.dll" = System32 19041; e.g. C:\Windows\dwm7\dwmapi.dll = the Win7 one,
 * loaded with LOAD_WITH_ALTERED_SEARCH_PATH so its user7w/gdi7w come from its own directory), opens a 400x300
 * top-level window whose client area is GDI black (alpha 0), calls DwmIsCompositionEnabled,
 * DwmEnableBlurBehindWindow (whole window) and DwmExtendFrameIntoClientArea (-1 = sheet of glass) and logs the
 * HRESULTs (OutputDebugString "DWMPROBE:" + C:\Windows\Temp\dwmprobe.txt). With working glass the window body is
 * the blurred desktop; without it, black.
 */
#include <windows.h>

typedef struct { DWORD dwFlags; BOOL fEnable; HRGN hRgnBlur; BOOL fTransitionOnMaximized; } BB;
typedef struct { int l, r, t, b; } MG;
typedef LONG (WINAPI *PFN_ISC)(BOOL *);
typedef LONG (WINAPI *PFN_BB)(HWND, const BB *);
typedef LONG (WINAPI *PFN_EF)(HWND, const MG *);

#pragma function(memset)
void *__cdecl memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }

static HANDLE g_f = INVALID_HANDLE_VALUE;
static void logf(const char *f, DWORD a, DWORD b, DWORD c)
{
    char m[300]; DWORD w;
    int n = wsprintfA(m, f, a, b, c);
    OutputDebugStringA(m);
    if (g_f != INVALID_HANDLE_VALUE) WriteFile(g_f, m, n, &w, NULL);
}

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_ERASEBKGND) { RECT r; GetClientRect(h, &r); FillRect((HDC)w, &r, (HBRUSH)GetStockObject(BLACK_BRUSH)); return 1; }
    if (m == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(h, m, w, l);
}

void __cdecl probe_main(void)
{
    LPWSTR cl = GetCommandLineW(), dll = L"dwmapi.dll";
    int argc, secs = 60;
    LPWSTR *av = CommandLineToArgvW(cl, &argc);
    HMODULE hm; HWND hw; WNDCLASSW wc = {0}; MSG msg; BOOL en = 2; LONG r;
    PFN_ISC isc; PFN_BB bb; PFN_EF ef;
    BB b = {0}; MG mg = {-1, -1, -1, -1};
    DWORD t0;
    if (av && argc > 1) dll = av[1];
    if (av && argc > 2) { secs = 0; for (LPWSTR p = av[2]; *p >= '0' && *p <= '9'; p++) secs = secs * 10 + (*p - '0'); }
    g_f = CreateFileW(L"C:\\Windows\\Temp\\dwmprobe.txt", FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, 0, NULL);
    hm = LoadLibraryExW(dll, NULL, dll[0] && dll[1] == ':' ? LOAD_WITH_ALTERED_SEARCH_PATH : 0);
    logf("DWMPROBE: pid %u dwmapi module %08x err %u\n", GetCurrentProcessId(), (DWORD)(ULONG_PTR)hm, hm ? 0 : GetLastError());
    if (!hm) ExitProcess(1);
    isc = (PFN_ISC)GetProcAddress(hm, "DwmIsCompositionEnabled");
    bb = (PFN_BB)GetProcAddress(hm, "DwmEnableBlurBehindWindow");
    ef = (PFN_EF)GetProcAddress(hm, "DwmExtendFrameIntoClientArea");
    wc.lpfnWndProc = wp; wc.hInstance = GetModuleHandleW(NULL); wc.lpszClassName = L"DwmProbe";
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&wc);
    {   /* "p": WS_POPUP at full size (taskbar/Start menu style); "q": Start-menu-like = WS_POPUP created 0x0 hidden,
         * blur requested, then sized 400x300 and shown (N18 C.10) */
        WCHAR m3 = (av && argc > 3) ? av[3][0] : 0;
        if (m3 == 'p')
            hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmProbe", dll, WS_POPUP | WS_VISIBLE, 560, 40, 400, 300,
                                 NULL, NULL, wc.hInstance, NULL);
        else if (m3 == 'q' || m3 == 'w')
            hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmProbe", dll, WS_POPUP, 0, 0, 0, 0,
                                 NULL, NULL, wc.hInstance, NULL);
        else
            hw = CreateWindowExW(WS_EX_TOPMOST, L"DwmProbe", dll, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 560, 40, 400, 300,
                                 NULL, NULL, wc.hInstance, NULL);
    }
    {   /* raw connect to the 19041 client port name (what dwmapi!CPortClient does), status logged */
        typedef struct { USHORT l, m; PWSTR b; } US;
        typedef struct { ULONG n; HANDLE r; US *o; ULONG a; PVOID sd, sq; } OA;
        typedef LONG (NTAPI *PFN_CP)(HANDLE *, US *, void *, void *, void *, ULONG *, void *, ULONG *);
        PFN_CP cp = (PFN_CP)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtConnectPort");
        WCHAR nm[64]; US u; HANDLE ph = NULL; DWORD sess = 0; LONG st;
        SECURITY_QUALITY_OF_SERVICE qos;   /* as dwmapi: {0xc, SecurityIdentification, 1, 1} */
        ProcessIdToSessionId(GetCurrentProcessId(), &sess);
        wsprintfW(nm, L"\\Sessions\\%u\\Windows\\DwmApiPort", sess);
        u.b = nm; u.l = (USHORT)(lstrlenW(nm) * 2); u.m = u.l + 2;
        qos.Length = sizeof(qos); qos.ImpersonationLevel = SecurityIdentification;
        qos.ContextTrackingMode = 1; qos.EffectiveOnly = 1;
        st = cp ? cp(&ph, &u, &qos, NULL, NULL, NULL, NULL, NULL) : -1;
        logf("DWMPROBE: NtConnectPort(\\Sessions\\%u\\Windows\\DwmApiPort) -> %08x handle %08x\n", sess, (DWORD)st,
             (DWORD)(ULONG_PTR)ph);
        if (ph) CloseHandle(ph);
    }
    r = isc ? isc(&en) : -1;
    logf("DWMPROBE: hwnd %08x IsCompositionEnabled hr %08x en %u\n", (DWORD)(ULONG_PTR)hw, (DWORD)r, (DWORD)en);
    b.dwFlags = 1; b.fEnable = TRUE;
    if (av && argc > 3 && av[3][0] == 'w')   /* "w": as "q" plus a window region (Start menu has one, N18 C.10) */
        logf("DWMPROBE: SetWindowRgn -> %u%c%c\n", (DWORD)SetWindowRgn(hw, CreateRoundRectRgn(0, 0, 401, 301, 12, 12), FALSE), ' ', ' ');
    if (av && argc > 3 && (av[3][0] == 'r' || av[3][0] == 'p' || av[3][0] == 'q' || av[3][0] == 'w')) {   /* "r": blur only the left half (DWM_BB_BLURREGION), no ExtendFrame */
        b.dwFlags = 3; b.hRgnBlur = CreateRectRgn(0, 0, 190, 300);
    }
    r = bb ? bb(hw, &b) : -1;
    logf("DWMPROBE: EnableBlurBehindWindow hr %08x%c%c\n", (DWORD)r, ' ', ' ');
    if (av && argc > 3 && av[3][0] != 'e') ef = NULL;
    if (av && argc > 3 && (av[3][0] == 'q' || av[3][0] == 'w')) SetWindowPos(hw, HWND_TOPMOST, 560, 40, 400, 300, SWP_SHOWWINDOW | SWP_NOACTIVATE);   /* "b": blur-behind only (the taskbar's case) */
    r = ef ? ef(hw, &mg) : -1;
    logf("DWMPROBE: ExtendFrameIntoClientArea(-1) hr %08x%c%c\n", (DWORD)r, ' ', ' ');
    InvalidateRect(hw, NULL, TRUE);
    t0 = GetTickCount();
    SetTimer(hw, 1, 500, NULL);
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (GetTickCount() - t0 > (DWORD)secs * 1000) break;
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    logf("DWMPROBE: done%c%c%c\n", ' ', ' ', ' ');
    ExitProcess(0);
}
