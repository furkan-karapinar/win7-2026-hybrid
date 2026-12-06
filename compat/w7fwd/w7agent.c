/*
 * w7agent.exe - live inspection/command agent for the Win7-on-19041 guest (N19). Claude, 2026-12-02.
 * Runs as a LocalSystem own-process service (stage_w10k.ps1 registers it when out\w7agent.exe exists) and talks
 * to the host over COM2 (qrun.ps1: COM2 -> tcp 127.0.0.1:6666+Inst; host side: tools\agent.py). No re-staging
 * or reboot is needed to look at processes, run commands, read/write files or registry, or grab dumps.
 * Protocol: one command per line from the host. Every reply ends with a line "@@END <code>". Asynchronous
 * process events (watch on) are lines starting with "@@EVT ". Binary data travels as base64 lines.
 *   ping | ps | mods <pid> | threads <pid> | kill <pid> [code]
 *   exec <timeout_s> <cmdline>      SYSTEM, session 0, stdout+stderr streamed, exit code in @@END
 *   run <cmdline>                   in the console session (user token if logged on, else SYSTEM token)
 *   runsys <cmdline>                SYSTEM token, console session, winsta0\default (sees the user's desktop)
 *   put <path> <bytes>  + base64 lines + "."     |   get <path>  -> base64 lines
 *   dump <pid> <path> [type_hex]    MiniDumpWriteDump (dbghelp)    |   watch on|off   process start/exit events
 *   desk                            input desktop name and console session id
 */
#include <windows.h>
#include <tlhelp32.h>

static HANDLE g_com = INVALID_HANDLE_VALUE, g_heap;
static CRITICAL_SECTION g_wl;
static volatile LONG g_watch;
static SERVICE_STATUS_HANDLE g_ss;
static SERVICE_STATUS g_st;

static void dbg(const char *s) { OutputDebugStringA(s); }

static void sendb(const void *p, DWORD n)
{
    DWORD w;
    const char *c = (const char *)p;
    EnterCriticalSection(&g_wl);
    while (n && g_com != INVALID_HANDLE_VALUE) {
        if (!WriteFile(g_com, c, n, &w, NULL) || !w) break;
        c += w; n -= w;
    }
    LeaveCriticalSection(&g_wl);
}

static void outf(const char *f, ...)
{
    char m[1100];
    int n;
    va_list a;
    va_start(a, f);
    n = wvsprintfA(m, f, a);
    va_end(a);
    if (n > 0) sendb(m, (DWORD)n);
}

static void endc(DWORD code) { outf("@@END %d\r\n", (int)code); }

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int sieq(const char *a, const char *b) { return lstrcmpiA(a, b) == 0; }

static unsigned __int64 num(const char **p)
{
    unsigned __int64 v = 0;
    const char *s = *p;
    int hex = 0;
    while (*s == ' ') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { hex = 1; s += 2; }
    for (;; s++) {
        char c = *s;
        if (c >= '0' && c <= '9') v = v * (hex ? 16 : 10) + (c - '0');
        else if (hex && c >= 'a' && c <= 'f') v = v * 16 + (c - 'a' + 10);
        else if (hex && c >= 'A' && c <= 'F') v = v * 16 + (c - 'A' + 10);
        else break;
    }
    while (*s == ' ') s++;
    *p = s;
    return v;
}

/* next space-delimited word (or "quoted") into w; returns rest */
static const char *word(const char *s, char *w, int max)
{
    int n = 0;
    while (*s == ' ') s++;
    if (*s == '"') { s++; while (*s && *s != '"' && n < max - 1) w[n++] = *s++; if (*s == '"') s++; }
    else while (*s && *s != ' ' && n < max - 1) w[n++] = *s++;
    w[n] = 0;
    while (*s == ' ') s++;
    return s;
}

/* ---- serial line input ---- */
static char g_rb[4096];
static int g_rn, g_rp;

static int g_idle;   /* put: give up after this many 1 s reads with no data (0 = wait forever) */

static int readline(char *l, int max)   /* 1 = line, 0 = port gone / idle limit */
{
    int n = 0, idle = 0;
    for (;;) {
        DWORD r;
        while (g_rp < g_rn) {
            char c = g_rb[g_rp++];
            if (c == '\n') { if (n && l[n - 1] == '\r') n--; l[n] = 0; return 1; }
            if (n < max - 1) l[n++] = c;
        }
        g_rp = g_rn = 0;
        if (!ReadFile(g_com, g_rb, sizeof(g_rb), &r, NULL)) return 0;
        g_rn = (int)r;
        if (r) idle = 0;
        else if (g_idle && ++idle >= g_idle) { l[n] = 0; return 0; }
    }
}

/* ---- base64 ---- */
static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64v(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static DWORD b64dec(const char *s, BYTE *o)
{
    DWORD n = 0, acc = 0;
    int bits = 0, v;
    for (; *s; s++) {
        if ((v = b64v(*s)) < 0) continue;
        acc = (acc << 6) | (DWORD)v; bits += 6;
        if (bits >= 8) { bits -= 8; o[n++] = (BYTE)(acc >> bits); }
    }
    return n;
}

/* ---- commands ---- */
static void c_ps(void)
{
    PROCESSENTRY32W pe;
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (s == INVALID_HANDLE_VALUE) { endc(GetLastError()); return; }
    pe.dwSize = sizeof(pe);
    outf("%6s %6s %4s %4s  %s\r\n", "pid", "ppid", "sess", "thr", "image");
    if (Process32FirstW(s, &pe)) do {
        DWORD ss = (DWORD)-1;
        ProcessIdToSessionId(pe.th32ProcessID, &ss);
        outf("%6u %6u %4d %4u  %ls\r\n", pe.th32ProcessID, pe.th32ParentProcessID, (int)ss, pe.cntThreads, pe.szExeFile);
    } while (Process32NextW(s, &pe));
    CloseHandle(s);
    endc(0);
}

static void c_mods(DWORD pid)
{
    MODULEENTRY32W me;
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    if (s == INVALID_HANDLE_VALUE) { endc(GetLastError()); return; }
    me.dwSize = sizeof(me);
    if (Module32FirstW(s, &me)) do
        outf("%p %8x  %ls\r\n", me.modBaseAddr, me.modBaseSize, me.szExePath);
    while (Module32NextW(s, &me));
    CloseHandle(s);
    endc(0);
}

static void c_threads(DWORD pid)
{
    THREADENTRY32 te;
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (s == INVALID_HANDLE_VALUE) { endc(GetLastError()); return; }
    te.dwSize = sizeof(te);
    if (Thread32First(s, &te)) do
        if (te.th32OwnerProcessID == pid) {
            HANDLE t = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
            DWORD ec = 0;
            if (t) { GetExitCodeThread(t, &ec); CloseHandle(t); }
            outf("tid %6u prio %2d %s\r\n", te.th32ThreadID, te.tpBasePri, ec == STILL_ACTIVE ? "" : "(exited)");
        }
    while (Thread32Next(s, &te));
    CloseHandle(s);
    endc(0);
}

static void c_kill(DWORD pid, DWORD code)
{
    HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!p) { endc(GetLastError()); return; }
    endc(TerminateProcess(p, code) ? 0 : GetLastError());
    CloseHandle(p);
}

static void c_exec(DWORD tmo, const char *cmd)
{
    SECURITY_ATTRIBUTES sa;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    HANDLE rd, wr;
    char *cl, *buf;
    DWORD t0 = GetTickCount(), ec = (DWORD)-1, n, av;
    int len = slen(cmd), done = 0;
    sa.nLength = sizeof(sa); sa.lpSecurityDescriptor = NULL; sa.bInheritHandle = TRUE;
    if (!CreatePipe(&rd, &wr, &sa, 0)) { endc(GetLastError()); return; }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    SecureZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = wr;
    cl = (char *)HeapAlloc(g_heap, 0, len + 16);
    buf = (char *)HeapAlloc(g_heap, 0, 4096);
    lstrcpyA(cl, cmd);
    if (!CreateProcessA(NULL, cl, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, "C:\\Windows\\System32", &si, &pi)) {
        DWORD e = GetLastError();
        outf("CreateProcess failed %u\r\n", e);
        CloseHandle(rd); CloseHandle(wr); HeapFree(g_heap, 0, cl); HeapFree(g_heap, 0, buf);
        endc(e); return;
    }
    CloseHandle(wr);
    for (;;) {
        while (PeekNamedPipe(rd, NULL, 0, NULL, &av, NULL) && av) {
            if (!ReadFile(rd, buf, av > 4096 ? 4096 : av, &n, NULL) || !n) break;
            sendb(buf, n);
        }
        if (done) break;
        if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) { done = 1; continue; }
        if (tmo && GetTickCount() - t0 > tmo * 1000) { outf("\r\n[exec: still running after %u s, pid %u left alive]\r\n", tmo, pi.dwProcessId); break; }
    }
    if (done) GetExitCodeProcess(pi.hProcess, &ec);
    CloseHandle(rd); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    HeapFree(g_heap, 0, cl); HeapFree(g_heap, 0, buf);
    endc(ec);
}

typedef BOOL (WINAPI *QUT)(ULONG, PHANDLE);

static void c_run(const char *cmd, int sys)
{
    HANDLE tok = NULL, dup = NULL;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD sid = WTSGetActiveConsoleSessionId(), e;
    char *cl;
    if (!sys) {
        HMODULE w = LoadLibraryW(L"wtsapi32.dll");
        QUT q = w ? (QUT)GetProcAddress(w, "WTSQueryUserToken") : NULL;
        if (q && q(sid, &tok)) dup = tok;
    }
    if (!dup) {
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &tok) ||
            !DuplicateTokenEx(tok, MAXIMUM_ALLOWED, NULL, SecurityIdentification, TokenPrimary, &dup)) { endc(GetLastError()); return; }
        CloseHandle(tok);
        SetTokenInformation(dup, TokenSessionId, &sid, sizeof(sid));
    }
    SecureZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.lpDesktop = "winsta0\\default";
    cl = (char *)HeapAlloc(g_heap, 0, slen(cmd) + 16);
    lstrcpyA(cl, cmd);
    if (CreateProcessAsUserA(dup, NULL, cl, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        outf("pid %u session %u (%s token)\r\n", pi.dwProcessId, sid, sys ? "SYSTEM" : (dup == tok ? "user" : "SYSTEM"));
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread); e = 0;
    } else e = GetLastError();
    CloseHandle(dup);
    HeapFree(g_heap, 0, cl);
    endc(e);
}

static void c_put(char *a)
{
    char path[MAX_PATH], *l = (char *)HeapAlloc(g_heap, 0, 2048);
    BYTE *o = (BYTE *)HeapAlloc(g_heap, 0, 2048);
    const char *r = word(a, path, MAX_PATH);
    DWORD want = (DWORD)num(&r), got = 0, w, e = 0;
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) e = GetLastError();
    outf("@@READY ack\r\n");            /* N19a: host waits for "@@A" after every line (no UART flow control: a
                                          busy guest let serial.sys drop half of a 190 KB upload) */
    g_idle = 15;                       /* an aborted upload must not leave the agent eating later commands */
    while (readline(l, 2048) && !(l[0] == '.' && !l[1])) {
        DWORD n = b64dec(l, o);
        if (f != INVALID_HANDLE_VALUE && !WriteFile(f, o, n, &w, NULL) && !e) e = GetLastError();
        got += n;
        outf("@@A\r\n");
    }
    g_idle = 0;
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (!e && got != want) e = ERROR_INVALID_DATA;
    outf("put %s: %u of %u bytes\r\n", path, got, want);
    HeapFree(g_heap, 0, l); HeapFree(g_heap, 0, o);
    endc(e);
}

static void c_get(char *a)
{
    char path[MAX_PATH], line[80];
    BYTE in[57];
    DWORD n, tot = 0;
    HANDLE f;
    word(a, path, MAX_PATH);
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { endc(GetLastError()); return; }
    while (ReadFile(f, in, sizeof(in), &n, NULL) && n) {
        DWORD i, k = 0;
        for (i = 0; i < n; i += 3) {
            DWORD v = (DWORD)in[i] << 16 | (i + 1 < n ? (DWORD)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
            line[k++] = b64[v >> 18 & 63];
            line[k++] = b64[v >> 12 & 63];
            line[k++] = i + 1 < n ? b64[v >> 6 & 63] : '=';
            line[k++] = i + 2 < n ? b64[v & 63] : '=';
        }
        line[k++] = '\r'; line[k++] = '\n';
        sendb(line, k);
        tot += n;
    }
    CloseHandle(f);
    outf("@@SIZE %u\r\n", tot);
    endc(0);
}

typedef BOOL (WINAPI *MDW)(HANDLE, DWORD, HANDLE, int, void *, void *, void *);

static void c_dump(char *a)
{
    char ps[32], path[MAX_PATH];
    const char *r = word(a, ps, 32), *q = ps;
    DWORD pid = (DWORD)num(&q), typ, e = 0;
    HMODULE dh = LoadLibraryW(L"dbghelp.dll");
    MDW mdw = dh ? (MDW)GetProcAddress(dh, "MiniDumpWriteDump") : NULL;
    HANDLE p, f;
    r = word(r, path, MAX_PATH);
    typ = *r ? (DWORD)num(&r) : 0x1826;   /* WithDataSegs|HandleData|UnloadedModules|ThreadInfo|FullMemoryInfo */
    if (!mdw) { endc(GetLastError()); return; }
    p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE, pid);
    if (!p) { endc(GetLastError()); return; }
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) e = GetLastError();
    else { if (!mdw(p, pid, f, (int)typ, NULL, NULL, NULL)) e = GetLastError(); outf("dump %u -> %s size %u\r\n", pid, path, GetFileSize(f, NULL)); CloseHandle(f); }
    CloseHandle(p);
    endc(e);
}

static void c_desk(void)
{
    char n[128];
    DWORD l;
    HDESK d = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    lstrcpyA(n, "?");
    if (d) { GetUserObjectInformationA(d, UOI_NAME, n, sizeof(n), &l); CloseDesktop(d); }
    else wsprintfA(n, "(OpenInputDesktop failed %u: session-0 service; use 'runsys' for the console session)", GetLastError());
    outf("console session %u, agent input desktop: %s\r\n", WTSGetActiveConsoleSessionId(), n);
    endc(0);
}

/* ---- process watcher ---- */
#define MAXW 1024
static DWORD w_pid[MAXW];
static HANDLE w_h[MAXW];
static WCHAR w_nm[MAXW][32];

static DWORD WINAPI watcher(void *x)
{
    int n = 0, first = 1, i;
    (void)x;
    while (g_watch) {
        PROCESSENTRY32W pe;
        HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        for (i = 0; i < n; i++)
            if (w_h[i] && WaitForSingleObject(w_h[i], 0) == WAIT_OBJECT_0) {
                DWORD ec = 0;
                GetExitCodeProcess(w_h[i], &ec);
                outf("@@EVT - %u %ls exit 0x%x\r\n", w_pid[i], w_nm[i], ec);
                CloseHandle(w_h[i]);
                w_h[i] = w_h[--n]; w_pid[i] = w_pid[n]; lstrcpynW(w_nm[i], w_nm[n], 32); i--;
            }
        pe.dwSize = sizeof(pe);
        if (s != INVALID_HANDLE_VALUE && Process32FirstW(s, &pe)) do {
            int k;
            for (k = 0; k < n && w_pid[k] != pe.th32ProcessID; k++) ;
            if (k == n && n < MAXW && pe.th32ProcessID) {
                w_pid[n] = pe.th32ProcessID;
                w_h[n] = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                lstrcpynW(w_nm[n], pe.szExeFile, 32);
                if (!first) outf("@@EVT + %u %ls parent %u%s\r\n", pe.th32ProcessID, pe.szExeFile, pe.th32ParentProcessID, w_h[n] ? "" : " (no handle)");
                if (w_h[n]) n++;
            }
        } while (Process32NextW(s, &pe));
        if (s != INVALID_HANDLE_VALUE) CloseHandle(s);
        first = 0;
        Sleep(100);
    }
    for (i = 0; i < n; i++) CloseHandle(w_h[i]);
    return 0;
}

/* ---- main loop ---- */
static void serve(void)
{
    char *l = (char *)HeapAlloc(g_heap, 0, 4096), cmd[32];
    HANDLE wt = NULL;
    for (;;) {
        DCB dcb;
        COMMTIMEOUTS to;
        while ((g_com = CreateFileW(L"\\\\.\\COM2", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL)) == INVALID_HANDLE_VALUE) {
            char m[96];
            wsprintfA(m, "W7AGENT: COM2 open failed %u, retry\n", GetLastError());
            dbg(m);
            Sleep(5000);
        }
        SecureZeroMemory(&dcb, sizeof(dcb));
        dcb.DCBlength = sizeof(dcb);
        GetCommState(g_com, &dcb);
        dcb.BaudRate = 115200; dcb.ByteSize = 8; dcb.Parity = NOPARITY; dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = 1; dcb.fOutxCtsFlow = 0; dcb.fOutxDsrFlow = 0; dcb.fDtrControl = DTR_CONTROL_ENABLE;
        dcb.fRtsControl = RTS_CONTROL_ENABLE; dcb.fOutX = 0; dcb.fInX = 0;
        SetCommState(g_com, &dcb);
        SetupComm(g_com, 65536, 16384);   /* N19a: large serial.sys receive buffer, the agent may lag under TCG */
        to.ReadIntervalTimeout = MAXDWORD; to.ReadTotalTimeoutMultiplier = MAXDWORD; to.ReadTotalTimeoutConstant = 1000;
        to.WriteTotalTimeoutMultiplier = 0; to.WriteTotalTimeoutConstant = 5000;
        SetCommTimeouts(g_com, &to);
        dbg("W7AGENT: listening on COM2\n");
        outf("@@HELLO w7agent pid %u\r\n", GetCurrentProcessId());
        while (readline(l, 4096)) {
            const char *r = word(l, cmd, 32), *q;
            if (!cmd[0]) continue;
            if (sieq(cmd, "ping")) { outf("pong w7agent pid %u\r\n", GetCurrentProcessId()); endc(0); }
            else if (sieq(cmd, "ps")) c_ps();
            else if (sieq(cmd, "mods")) { q = r; c_mods((DWORD)num(&q)); }
            else if (sieq(cmd, "threads")) { q = r; c_threads((DWORD)num(&q)); }
            else if (sieq(cmd, "kill")) { DWORD p; q = r; p = (DWORD)num(&q); c_kill(p, *q ? (DWORD)num(&q) : 1); }
            else if (sieq(cmd, "exec")) { DWORD t; q = r; t = (DWORD)num(&q); c_exec(t, q); }
            else if (sieq(cmd, "run")) c_run(r, 0);
            else if (sieq(cmd, "runsys")) c_run(r, 1);
            else if (sieq(cmd, "put")) c_put((char *)r);
            else if (sieq(cmd, "get")) c_get((char *)r);
            else if (sieq(cmd, "dump")) c_dump((char *)r);
            else if (sieq(cmd, "desk")) c_desk();
            else if (sieq(cmd, "watch")) {
                if (sieq(r, "on") && !g_watch) { g_watch = 1; wt = CreateThread(NULL, 0, watcher, NULL, 0, NULL); }
                else if (sieq(r, "off") && g_watch) { g_watch = 0; if (wt) { WaitForSingleObject(wt, 3000); CloseHandle(wt); wt = NULL; } }
                outf("watch %s\r\n", g_watch ? "on" : "off");
                endc(0);
            }
            else { outf("unknown command '%s' (ping ps mods threads kill exec run runsys put get dump desk watch)\r\n", cmd); endc(1); }
        }
        CloseHandle(g_com);
        g_com = INVALID_HANDLE_VALUE;
        Sleep(1000);
    }
}

static DWORD WINAPI ctl(DWORD c, DWORD t, void *d, void *x)
{
    (void)t; (void)d; (void)x;
    if (c == SERVICE_CONTROL_STOP || c == SERVICE_CONTROL_SHUTDOWN) {
        g_st.dwCurrentState = SERVICE_STOPPED;
        SetServiceStatus(g_ss, &g_st);
        ExitProcess(0);
    }
    SetServiceStatus(g_ss, &g_st);
    return NO_ERROR;
}

static DWORD WINAPI serve_thread(void *x) { (void)x; serve(); return 0; }

static void WINAPI svc_main(DWORD ac, LPWSTR *av)
{
    (void)ac; (void)av;
    g_ss = RegisterServiceCtrlHandlerExW(L"w7agent", ctl, NULL);
    SecureZeroMemory(&g_st, sizeof(g_st));
    g_st.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_st.dwCurrentState = SERVICE_RUNNING;
    g_st.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    SetServiceStatus(g_ss, &g_st);
    CloseHandle(CreateThread(NULL, 0, serve_thread, NULL, 0, NULL));
}

void agent_main(void)
{
    SERVICE_TABLE_ENTRYW t[2];
    g_heap = GetProcessHeap();
    InitializeCriticalSection(&g_wl);
    t[0].lpServiceName = L"w7agent"; t[0].lpServiceProc = svc_main;
    t[1].lpServiceName = NULL; t[1].lpServiceProc = NULL;
    dbg("W7AGENT: start\n");
    if (!StartServiceCtrlDispatcherW(t)) serve();   /* not started by the SCM: run in place */
    ExitProcess(0);
}
