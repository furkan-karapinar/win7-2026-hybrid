/* runu: run a command line in the active console session as the logged-on user (WTSQueryUserToken),
 * on winsta0\default. Used from the SYSTEM agent (session 0). usage: runu <waitms> <cmdline...> */
#include <windows.h>
#include <wtsapi32.h>
#include <userenv.h>
#include <stdio.h>
#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "userenv.lib")
#pragma comment(lib, "advapi32.lib")
int wmain(int argc, wchar_t **argv)
{
    DWORD sid = WTSGetActiveConsoleSessionId(), w, code = 0;
    HANDLE t = NULL, t2 = NULL;
    void *env = NULL;
    STARTUPINFOW si; PROCESS_INFORMATION pi;
    WCHAR cmd[2048] = L"";
    int i;
    if (argc < 3) { printf("usage: runu <waitms> <cmd...>\n"); return 2; }
    w = (DWORD)_wtoi(argv[1]);
    for (i = 2; i < argc; i++) { if (i > 2) lstrcatW(cmd, L" "); lstrcatW(cmd, argv[i]); }
    if (!WTSQueryUserToken(sid, &t)) { printf("WTSQueryUserToken(%lu) %lu\n", sid, GetLastError()); return 1; }
    if (!DuplicateTokenEx(t, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &t2)) { printf("dup %lu\n", GetLastError()); return 1; }
    CreateEnvironmentBlock(&env, t2, FALSE);
    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si); si.lpDesktop = L"winsta0\\default";
    if (!CreateProcessAsUserW(t2, NULL, cmd, NULL, NULL, FALSE, CREATE_UNICODE_ENVIRONMENT, env, NULL, &si, &pi)) {
        printf("cpau %lu\n", GetLastError()); return 1;
    }
    printf("session %lu pid %lu started\n", sid, pi.dwProcessId);
    if (w) {
        DWORD r = WaitForSingleObject(pi.hProcess, w);
        GetExitCodeProcess(pi.hProcess, &code);
        printf("wait %lu exit %08lx\n", r, code);
    }
    return 0;
}
