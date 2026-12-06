/*
 * dwmlnch.exe - staged as System32\dwm.exe (N18 Faz A). Claude, 2026-11-30.
 * The 19041 winlogon (dwminit.dll) starts System32\dwm.exe with CreateProcessAsUserW under the DWM-n virtual account
 * ("Window Manager Group"); the 19041 kernel accepts as DWM only a process with that identity
 * (CheckDwmProcessSecurityIdentifier -> g_pepDwm). This launcher runs inside that process and starts:
 *   1. %windir%\dwm7\dwm.exe  - the Win7 DWM stack (patched imports: user7w/gdi7w/dwmtrans), when the folder exists
 *      and HKLM\SOFTWARE\dwm7 "Enable" (DWORD, default 1) is not 0;
 *   2. %windir%\dwm10\dwm.exe - the 19041 DWM, when (1) is off or exits within 60 s (fallback: 19041 has no
 *      uncomposed mode, a dead DWM means a black screen).
 * Same token (inherited), same command line tail, inheritable handles passed on. The child runs in a kill-on-close
 * job, so it dies with the launcher when dwminit terminates "dwm.exe"; the launcher exits with the child's exit code
 * so dwminit's restart logic sees the real result. Log prefix "DWMLNCH:" (kd).
 */
#include <windows.h>
#include <tlhelp32.h>

/* N18 Faz C.3 (2026-12-02): with a composing DWM present, the 19041 logoncontroller builds the XAML LogonUX
 * (dcomp/d3d11), which the Win7 DWM cannot host -> LogonUI hangs in CLogonController::DoModal (dwm7w/dwm7x).
 * Without DWM the console logon path works (bt37). So the Win7 DWM is started only once the user shell exists
 * (userinit.exe or explorer.exe in this session); HKLM\SOFTWARE\dwm7 "DelayUntilShell" (DWORD, default 1). */
static BOOL shell_up(DWORD sess)
{
    PROCESSENTRY32W pe;
    BOOL found = FALSE;
    HANDLE s;
    UNREFERENCED_PARAMETER(sess);
    s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (s == INVALID_HANDLE_VALUE) return FALSE;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(s, &pe)) do {
        /* no session filter: the DWM-n account cannot open the user's processes (ProcessIdToSessionId fails,
           dwm7y), and the console session is the only interactive one here */
        if (!lstrcmpiW(pe.szExeFile, L"userinit.exe") || !lstrcmpiW(pe.szExeFile, L"explorer.exe")) { found = TRUE; break; }
    } while (Process32NextW(s, &pe));
    CloseHandle(s);
    return found;
}

static void logf(const char *f, DWORD a, DWORD b)
{
    char m[300];
    wsprintfA(m, f, a, b);
    OutputDebugStringA(m);
}

static void logw(const char *pre, const WCHAR *w)
{
    char m[400];
    wsprintfA(m, "DWMLNCH: %s %ls\n", pre, w);
    OutputDebugStringA(m);
}

static HANDLE g_job;

/* N18 Faz C.8 (dwm7bd): the 19041 dwminit!DwmpCreateSessionProcessWorker calls WaitForInputIdle(dwm.exe, INFINITE)
 * while holding the dwminit lock; winlogon's main thread then blocks in WLGeneric_DwmControl_Enter ->
 * DwmpNotifyUserLogon (RtlAcquireSRWLockShared) and the Win7 winlogon state machine never reaches
 * DelayedSwitchDesktop: the input desktop stayed "Winlogon" (keyboard never reached the user's apps, SwitchDesktop
 * from the user session refused). A GUI-subsystem process becomes "input idle" only when one of its threads waits
 * for messages, so the launcher peeks its (empty) queue at once and waits for its children with
 * MsgWaitForMultipleObjects. */
static DWORD wait_pump(HANDLE h, DWORD ms)
{
    DWORD t0 = GetTickCount(), r, left;
    MSG m;
    for (;;) {
        left = ms == INFINITE ? INFINITE : (GetTickCount() - t0 >= ms ? 0 : ms - (GetTickCount() - t0));
        r = MsgWaitForMultipleObjects(1, &h, FALSE, left, QS_ALLINPUT);
        if (r != WAIT_OBJECT_0 + 1) return r;            /* signaled, timeout or failure */
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    }
}

static HANDLE run(const WCHAR *exe, const WCHAR *tail)
{
    static WCHAR cmd[2048];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    SecureZeroMemory(&si, sizeof(si));            /* no CRT memset */
    si.cb = sizeof(si);
    if (lstrlenW(exe) + lstrlenW(tail) + 4 >= 2048) return NULL;
    lstrcpyW(cmd, L"\""); lstrcatW(cmd, exe); lstrcatW(cmd, L"\""); lstrcatW(cmd, tail);
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) { logw("missing", exe); return NULL; }
    if (!CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        logf("DWMLNCH: CreateProcess failed gle=%u%c\n", GetLastError(), ' ');
        logw("  for", exe);
        return NULL;
    }
    if (g_job && !AssignProcessToJobObject(g_job, pi.hProcess))
        logf("DWMLNCH: job assign failed gle=%u%c\n", GetLastError(), ' ');
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    logf("DWMLNCH: started pid=%u%c\n", pi.dwProcessId, ' ');
    logw("  image", exe);
    return pi.hProcess;
}

void __cdecl lnch_main(void)
{
    WCHAR win[MAX_PATH], p7[MAX_PATH + 32], p10[MAX_PATH + 32];
    const WCHAR *tail = GetCommandLineW();
    DWORD en = 1, sz = sizeof(en), code = 1;
    HANDLE h = NULL;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;

    {   /* input idle for dwminit's WaitForInputIdle (see wait_pump) */
        MSG m;
        PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE);
    }
    if (*tail == L'"') { tail++; while (*tail && *tail != L'"') tail++; if (*tail) tail++; }
    else while (*tail && *tail != L' ' && *tail != L'\t') tail++;     /* tail keeps its leading blank */
    GetWindowsDirectoryW(win, MAX_PATH);
    lstrcpyW(p7, win); lstrcatW(p7, L"\\dwm7\\dwm.exe");
    lstrcpyW(p10, win); lstrcatW(p10, L"\\dwm10\\dwm.exe");
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\dwm7", L"Enable", RRF_RT_REG_DWORD, NULL, &en, &sz);
    logf("DWMLNCH: up pid=%u dwm7 Enable=%u\n", GetCurrentProcessId(), en);
    logw("  args", tail);

    g_job = CreateJobObjectW(NULL, NULL);
    if (g_job) {
        SecureZeroMemory(&li, sizeof(li));
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof(li));
    }
    if (en) {
        DWORD dl = 1, sess = 0, t;
        sz = sizeof(dl);
        RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\dwm7", L"DelayUntilShell", RRF_RT_REG_DWORD, NULL, &dl, &sz);
        ProcessIdToSessionId(GetCurrentProcessId(), &sess);
        if (dl) {
            for (t = 0; t < 1800 && !shell_up(sess); t++) Sleep(500);
            logf("DWMLNCH: shell wait done after %u ms (session %u)\n", t * 500, sess);
        }
        h = run(p7, tail);
    }
    if (h) {
        if (wait_pump(h, 60000) == WAIT_TIMEOUT) {
            logf("DWMLNCH: Win7 DWM alive after 60 s, staying with it%c%c\n", ' ', ' ');
            wait_pump(h, INFINITE);
            GetExitCodeProcess(h, &code);
            logf("DWMLNCH: Win7 DWM exited code=%08x%c\n", code, ' ');
            ExitProcess(code);
        }
        GetExitCodeProcess(h, &code);
        logf("DWMLNCH: Win7 DWM exited early code=%08x -> 19041 DWM%c\n", code, ' ');
        CloseHandle(h);
    }
    h = run(p10, tail);
    if (!h) ExitProcess(GetLastError() ? GetLastError() : 1);
    wait_pump(h, INFINITE);
    GetExitCodeProcess(h, &code);
    logf("DWMLNCH: 19041 DWM exited code=%08x%c\n", code, ' ');
    ExitProcess(code);
}
