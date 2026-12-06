/*
 * dsktest.exe - N18 Faz C.8 test tool (Claude, 2026-12-02): a desktop switch like UAC's secure desktop, to test the
 * Win7 DWM under the 19041 kernel. After DSKTEST_DELAY seconds (command line, default 150) it creates desktop
 * "dsktest", switches to it, shows a green window with a caption on it for 30 s, then switches back to Default and
 * repeats once more after 20 s. Log prefix "DSKTEST:" (kd).
 */
#include <windows.h>
#include <shellapi.h>

static void logf(const char *f, DWORD a, DWORD b)
{
    char m[200];
    wsprintfA(m, f, a, b);
    OutputDebugStringA(m);
}

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        RECT rc;
        HDC dc = BeginPaint(h, &ps);
        HBRUSH b = CreateSolidBrush(RGB(0x20, 0xa0, 0x40));
        GetClientRect(h, &rc);
        FillRect(dc, &rc, b);
        DeleteObject(b);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        DrawTextA(dc, "dsktest: second desktop (Win7 DWM desktop switch test)", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static DWORD WINAPI on_desk(void *p)
{
    HDESK d = (HDESK)p;
    WNDCLASSA wc;
    HWND h;
    MSG msg;
    DWORD t0;
    if (!SetThreadDesktop(d)) { logf("DSKTEST: SetThreadDesktop failed gle=%u%c\n", GetLastError(), ' '); return 1; }
    SecureZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = wp; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "DskTestWnd";
    wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    RegisterClassA(&wc);
    h = CreateWindowExA(0, "DskTestWnd", "dsktest", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 150, 600, 400, NULL, NULL, wc.hInstance, NULL);
    logf("DSKTEST: window %08x on desktop %08x\n", (DWORD)(ULONG_PTR)h, (DWORD)(ULONG_PTR)GetDesktopWindow());
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 30000) {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        MsgWaitForMultipleObjects(0, NULL, FALSE, 100, QS_ALLINPUT);
    }
    DestroyWindow(h);
    return 0;
}

/* N18 Faz C.8: name of the input desktop. 19041 win32kfull!EditionOpenInputDesktop returns gspdeskDisconnect
 * instead of grpdeskRitInput while win32kbase!gbDesktopLocked is set (RemoteDisableScreen, cleared by
 * RemoteRedrawScreen); xxxSwitchDesktop then refuses every switch without SetLastError. */
static void log_input(const char *when)
{
    char n[64], m[160];
    DWORD k = 0;
    HDESK h = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    n[0] = 0;
    if (h) { if (!GetUserObjectInformationA(h, UOI_NAME, n, sizeof(n), &k)) n[0] = 0; CloseDesktop(h); }
    wsprintfA(m, "DSKTEST: %s: input desktop '%s' (open %s, gle=%u)\n", when, n, h ? "ok" : "failed", h ? 0 : GetLastError());
    OutputDebugStringA(m);
}

/* int3 for the kernel debugger (kd triage reads win32k state, then "gn"); skipped here when nobody handles it */
static LONG CALLBACK skip_bp(EXCEPTION_POINTERS *ep)
{
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_BREAKPOINT) return EXCEPTION_CONTINUE_SEARCH;
    if (*(unsigned char *)ep->ContextRecord->Rip == 0xcc) ep->ContextRecord->Rip++;
    return EXCEPTION_CONTINUE_EXECUTION;
}

/* N18 Faz C.8b: "dsktest.exe uac [delay]" - a real UAC prompt (consent.exe on the secure Winlogon desktop):
 * ShellExecuteEx "runas" cmd.exe; a helper thread logs the input desktop every 3 s while the prompt is up. */
static volatile LONG g_uacDone;
static DWORD WINAPI uac_watch(void *p)
{
    DWORD k;
    UNREFERENCED_PARAMETER(p);
    for (k = 0; k < 20 && !g_uacDone; k++) {
        Sleep(3000);
        log_input("during UAC");
        if (k == 5 && 0 && !g_uacDone && GetFileAttributesA("C:\\Windows\\System32\\dsktest.kd") != INVALID_FILE_ATTRIBUTES) {
            OutputDebugStringA("DSKTEST: kd break (UAC still pending)\n");
            DebugBreak();
        }
    }
    return 0;
}

/* dwm7bi: ShellExecuteEx runas failed with 127 (ERROR_PROC_NOT_FOUND) and no appinfo in any svchost: probe the
 * AppInfo service (shell32!AicpStartAIS starts it on demand) */
static void ais_probe(const char *when)
{
    SC_HANDLE m = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT), s;
    SERVICE_STATUS_PROCESS st;
    DWORD k = 0;
    char b[200];
    if (!m) { logf("DSKTEST: AIS OpenSCManager gle=%u%c\n", GetLastError(), ' '); return; }
    s = OpenServiceA(m, "appinfo", SERVICE_QUERY_STATUS | SERVICE_START);
    if (!s) s = OpenServiceA(m, "appinfo", SERVICE_QUERY_STATUS);
    if (!s) { logf("DSKTEST: AIS OpenService gle=%u%c\n", GetLastError(), ' '); CloseServiceHandle(m); return; }
    if (!lstrcmpA(when, "start")) {
        BOOL ok = StartServiceA(s, 0, NULL);
        logf("DSKTEST: AIS StartService ok=%u gle=%u\n", ok, ok ? 0 : GetLastError());
        Sleep(3000);
    }
    SecureZeroMemory(&st, sizeof(st));
    if (QueryServiceStatusEx(s, SC_STATUS_PROCESS_INFO, (BYTE *)&st, sizeof(st), &k)) {
        wsprintfA(b, "DSKTEST: AIS %s: state %u pid %u win32exit %u svcexit %u\n", when, st.dwCurrentState, st.dwProcessId,
                  st.dwWin32ExitCode, st.dwServiceSpecificExitCode);
        OutputDebugStringA(b);
    } else logf("DSKTEST: AIS query gle=%u%c\n", GetLastError(), ' ');
    CloseServiceHandle(s);
    CloseServiceHandle(m);
}

static void uac_test(DWORD delay)
{
    SHELLEXECUTEINFOW ei;
    HANDLE th;
    BOOL ok;
    logf("DSKTEST: UAC test in %u s%c\n", delay, ' ');
    Sleep(delay * 1000);
    log_input("before UAC");
    ais_probe("before");
    ais_probe("start");
    {   /* C.8b: Win7 shell32!AicpExpandMappedDrive -> WNetGetConnectionW(L"C:") returned 127 (dwm7bs) */
        typedef DWORD (WINAPI *WGC)(LPCWSTR, LPWSTR, LPDWORD);
        HMODULE mpr = LoadLibraryW(L"mpr.dll");
        WGC wgc = mpr ? (WGC)GetProcAddress(mpr, "WNetGetConnectionW") : NULL;
        WCHAR rb[260];
        DWORD rl = 260, r = 0xffffffff;
        char m[200];
        wsprintfA(m, "DSKTEST: mpr %p (gle %u) WNetGetConnectionW %p\n", mpr, GetLastError(), wgc);
        OutputDebugStringA(m);
        if (wgc) {
            SetLastError(0);
            r = wgc(L"C:", rb, &rl);
            logf("DSKTEST: WNetGetConnectionW(C:) -> %u gle %u\n", r, GetLastError());
        }
    }
    SecureZeroMemory(&ei, sizeof(ei));
    ei.cbSize = sizeof(ei);
    ei.fMask = SEE_MASK_NOCLOSEPROCESS;
    ei.lpVerb = L"runas";
    ei.lpFile = L"cmd.exe";
    ei.lpParameters = L"/k title elevated cmd (dsktest UAC)";
    ei.nShow = SW_SHOWNORMAL;
    th = CreateThread(NULL, 0, uac_watch, NULL, 0, NULL);
    if (GetFileAttributesA("C:\\Windows\\System32\\dsktest.kd") != INVALID_FILE_ATTRIBUTES) {
        OutputDebugStringA("DSKTEST: kd break before runas\n");
        DebugBreak();
    }
    OutputDebugStringA("DSKTEST: UAC ShellExecuteEx runas cmd.exe\n");
    ok = ShellExecuteExW(&ei);
    g_uacDone = 1;
    logf("DSKTEST: UAC ShellExecuteEx -> ok=%u gle=%u (1223 = declined)\n", ok, ok ? 0 : GetLastError());
    if (ok && ei.hProcess) { logf("DSKTEST: elevated pid %u%c\n", GetProcessId(ei.hProcess), ' '); CloseHandle(ei.hProcess); }
    log_input("after UAC");
    if (th) { WaitForSingleObject(th, 10000); CloseHandle(th); }
}

void __cdecl dsk_main(void)
{
    const char *c = GetCommandLineA();
    DWORD delay = 0, round;
    HDESK def = OpenDesktopA("Default", 0, FALSE, DESKTOP_SWITCHDESKTOP);
    if (*c == '"') { c++; while (*c && *c != '"') c++; if (*c) c++; } else while (*c && *c != ' ') c++;
    while (*c == ' ') c++;
    while (*c >= '0' && *c <= '9') delay = delay * 10 + (DWORD)(*c++ - '0');
    if (c[0] == 'u' && c[1] == 'a' && c[2] == 'c') {
        c += 3; while (*c == ' ') c++;
        while (*c >= '0' && *c <= '9') delay = delay * 10 + (DWORD)(*c++ - '0');
        AddVectoredExceptionHandler(1, skip_bp);
        uac_test(delay ? delay : 90);
        logf("DSKTEST: done%c%c\n", ' ', ' ');
        ExitProcess(0);
    }
    if (!delay) delay = 150;
    logf("DSKTEST: up, switching in %u s%c\n", delay, ' ');
    log_input("start");
    AddVectoredExceptionHandler(1, skip_bp);
    if (GetFileAttributesA("C:\\Windows\\System32\\dsktest.kd") != INVALID_FILE_ATTRIBUTES) { OutputDebugStringA("DSKTEST: kd break\n"); DebugBreak(); }
    {   /* N18 Faz C.8 experiment: Win7 winlogon (CSession::PerformDelayedSwitchToApplicationDesktop) waits for this
         * event (set by explorer) before switching the input desktop Winlogon -> Default */
        HANDLE ev = OpenEventA(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, "ShellDesktopSwitchEvent");
        logf("DSKTEST: ShellDesktopSwitchEvent open ok=%u gle=%u\n", ev != NULL, ev ? 0 : GetLastError());
        if (ev) {   /* dwm7bg: first see whether winlogon's own timeout (DelayedDesktopSwitchTimeout) switches */
            DWORD k;
            logf("DSKTEST: event state before %u (0 = already set)%c\n", WaitForSingleObject(ev, 0), ' ');
            for (k = 0; k < 6; k++) { Sleep(10000); log_input("waiting for winlogon"); }
            logf("DSKTEST: event state now %u, setting it%c\n", WaitForSingleObject(ev, 0), ' ');
            SetEvent(ev);
            Sleep(8000);
            log_input("after ShellDesktopSwitchEvent");
            CloseHandle(ev);
        }
    }
    Sleep(delay * 1000);
    for (round = 1; round <= 2; round++) {
        HDESK d = CreateDesktopA("dsktest", NULL, NULL, 0, GENERIC_ALL, NULL);
        HANDLE th;
        if (!d) { logf("DSKTEST: CreateDesktop failed gle=%u%c\n", GetLastError(), ' '); break; }
        { BOOL ok = SwitchDesktop(d); logf("DSKTEST: round %u SwitchDesktop(dsktest) -> %08x (0 ok, 8000xxxx gle)\n", round, ok ? 0 : GetLastError() | 0x80000000); }
        log_input("after switch");
        th = CreateThread(NULL, 0, on_desk, d, 0, NULL);
        if (th) { WaitForSingleObject(th, 60000); CloseHandle(th); }
        { BOOL ok = def ? SwitchDesktop(def) : FALSE; logf("DSKTEST: round %u SwitchDesktop(Default) -> %08x (0 ok, 8000xxxx gle)\n", round, ok ? 0 : GetLastError() | 0x80000000); }
        CloseDesktop(d);
        Sleep(20000);
    }
    logf("DSKTEST: done%c%c\n", ' ', ' ');
    ExitProcess(0);
}
