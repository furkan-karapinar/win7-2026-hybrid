/*
 * w10klog.exe - boot/session flight recorder for the Win7-on-19041 image (N18 E.6). Claude, 2026-12-05.
 * LocalSystem auto-start own-process service. Writes to C:\W10KLogs\<boot stamp>\ (inside the VHD) and mirrors
 * every file to <X>:\W10KLogs\<boot stamp>\ on the volume that holds \ISO\w10k.vhd (the Ventoy USB partition),
 * so the logs can be read on any PC. Files are flushed line by line (hard power-off safe).
 *   main.log   timeline: process start/exit (+exit codes), service/driver state changes, devices with problems,
 *              session changes, helper launches, errors of this tool
 *   snap.log   periodic snapshots: processes (CPU/WS/handles), memory, failed services, all devices,
 *              display/DPI registry (GraphicsDrivers, Video, HKU LogPixels), system info
 *   dbwin0.log OutputDebugString of session 0 (services)
 *   user-sN.log / dbwin-sN.log   helper (w10klog -user) in console session N, SYSTEM token on winsta0\default:
 *              display modes, metrics, DPI, monitors, DWM composition, foreground/hung windows, WM_DISPLAYCHANGE /
 *              WM_SETTINGCHANGE / DWM events, mouse button clicks (position + window under the point).
 *              Keyboard input is never recorded.
 *              Alt+F5 (RegisterHotKey, N18 F.8) = forced restart; no other key is seen by this tool.
 *   files\     copies of ntbtlog.txt, Minidump, LiveKernelReports, setupapi logs, WER reports, System/Application evtx
 * Console test: w10klog -dir <path>   (runs the service loop in place; Ctrl+C to stop)
 */
#include <windows.h>
#include <tlhelp32.h>
#include <cfgmgr32.h>
#include <shellapi.h>
#define PSAPI_VERSION 2
#include <psapi.h>

enum { F_MAIN, F_SNAP, F_DBW, F_N };
static HANDLE g_f[2][F_N];
static WCHAR g_fn[F_N][40];
static WCHAR g_dir[MAX_PATH], g_mdir[MAX_PATH], g_exe[MAX_PATH], g_win[MAX_PATH];
static CRITICAL_SECTION g_cs;
static HANDLE g_stop;
static SERVICE_STATUS_HANDLE g_ss;
static SERVICE_STATUS g_st;
static int g_user;

static void zmem(void *p, SIZE_T n) { volatile unsigned char *c = (volatile unsigned char *)p; while (n--) *c++ = 0; }

/* ---------------------------------------------------------------- logging */
static void wr(int fi, const char *s, int n)
{
    int p; DWORD w;
    for (p = 0; p < 2; p++)
        if (g_f[p][fi] && g_f[p][fi] != INVALID_HANDLE_VALUE) WriteFile(g_f[p][fi], s, (DWORD)n, &w, NULL);
}

static void flushf(int fi)
{
    int p;
    for (p = 0; p < 2; p++)
        if (g_f[p][fi] && g_f[p][fi] != INVALID_HANDLE_VALUE) FlushFileBuffers(g_f[p][fi]);
}

static void lg(int fi, const char *f, ...)
{
    char m[1100], h[64];
    SYSTEMTIME t;
    va_list a;
    int n, k;
    GetLocalTime(&t);
    n = wsprintfA(h, "%02u:%02u:%02u.%03u +%lus ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                  (DWORD)(GetTickCount64() / 1000));
    va_start(a, f);
    k = wvsprintfA(m, f, a);
    va_end(a);
    if (k < 0) k = 0;
    EnterCriticalSection(&g_cs);
    wr(fi, h, n); wr(fi, m, k); wr(fi, "\r\n", 2);
    if (fi != F_DBW) flushf(fi);
    LeaveCriticalSection(&g_cs);
}

static HANDLE openlog(const WCHAR *dir, const WCHAR *name)
{
    WCHAR p[MAX_PATH];
    wsprintfW(p, L"%s\\%s", dir, name);
    return CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

static void mkdirs(const WCHAR *path)
{
    WCHAR p[MAX_PATH];
    int i;
    lstrcpynW(p, path, MAX_PATH);
    for (i = 3; p[i]; i++)
        if (p[i] == L'\\') { p[i] = 0; CreateDirectoryW(p, NULL); p[i] = L'\\'; }
    CreateDirectoryW(p, NULL);
}

static void open_all(int which, const WCHAR *dir)
{
    int i;
    for (i = 0; i < F_N; i++) g_f[which][i] = openlog(dir, g_fn[i]);
}

/* volume that holds \ISO\w10k.vhd (Ventoy partition) -> mirror */
static void try_mirror(void)
{
    WCHAR p[MAX_PATH], root[16], sub[MAX_PATH];
    WCHAR c;
    int i;
    if (g_mdir[0]) return;
    for (c = L'D'; c <= L'Z'; c++) {
        if (c == g_win[0]) continue;
        wsprintfW(p, L"%c:\\ISO\\w10k.vhd", c);
        if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) continue;
        wsprintfW(root, L"%c:\\W10KLogs", c);
        lstrcpyW(sub, g_dir + lstrlenW(L"C:\\W10KLogs"));          /* "\<stamp>" */
        wsprintfW(p, L"%s%s", root, sub);
        mkdirs(p);
        EnterCriticalSection(&g_cs);
        for (i = 0; i < F_N; i++) {                                 /* bring the mirror up to date first */
            WCHAR s[MAX_PATH], d[MAX_PATH];
            flushf(i);
            wsprintfW(s, L"%s\\%s", g_dir, g_fn[i]); wsprintfW(d, L"%s\\%s", p, g_fn[i]);
            CopyFileW(s, d, FALSE);
        }
        lstrcpyW(g_mdir, p);
        open_all(1, g_mdir);
        LeaveCriticalSection(&g_cs);
        lg(F_MAIN, "mirror: %S", g_mdir);
        return;
    }
}

/* ---------------------------------------------------------------- DBWIN (OutputDebugString) */
static DWORD WINAPI dbwin_thread(LPVOID par)
{
    int fi = (int)(INT_PTR)par;
    SECURITY_DESCRIPTOR sd;
    SECURITY_ATTRIBUTES sa;
    HANDLE rdy, dat, map;
    char *b, line[1024];
    int i;
    InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&sd, TRUE, NULL, FALSE);
    sa.nLength = sizeof sa; sa.lpSecurityDescriptor = &sd; sa.bInheritHandle = FALSE;
    rdy = CreateEventW(&sa, FALSE, FALSE, L"DBWIN_BUFFER_READY");
    if (!rdy || GetLastError() == ERROR_ALREADY_EXISTS) { lg(F_MAIN, "dbwin: another capture is active (%lu)", GetLastError()); return 0; }
    dat = CreateEventW(&sa, FALSE, FALSE, L"DBWIN_DATA_READY");
    map = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, 4096, L"DBWIN_BUFFER");
    b = map ? (char *)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 4096) : NULL;
    if (!dat || !b) { lg(F_MAIN, "dbwin: setup failed %lu", GetLastError()); return 0; }
    lg(F_MAIN, "dbwin: capturing");
    for (;;) {
        SetEvent(rdy);
        if (WaitForSingleObject(dat, INFINITE) != WAIT_OBJECT_0) break;
        for (i = 0; i < (int)sizeof line - 1 && b[4 + i]; i++) line[i] = b[4 + i];
        while (i && (line[i - 1] == '\n' || line[i - 1] == '\r')) i--;
        line[i] = 0;
        lg(fi, "[%lu] %s", *(DWORD *)b, line);
    }
    return 0;
}

static DWORD WINAPI dbwin_flush_thread(LPVOID p)
{
    (void)p;
    for (;;) { Sleep(1000); EnterCriticalSection(&g_cs); flushf(F_DBW); LeaveCriticalSection(&g_cs); }
}

/* ---------------------------------------------------------------- registry */
static void reg_dump(int fi, HKEY root, const WCHAR *path, int depth)
{
    HKEY k;
    DWORD i, nl, dl, t;
    WCHAR name[260], sub[600];
    static BYTE d[4096];
    LONG r = RegOpenKeyExW(root, path, 0, KEY_READ, &k);
    if (r) { lg(fi, "REG [%S] open error %ld", path, r); return; }
    lg(fi, "REG [%S]", path);
    for (i = 0;; i++) {
        nl = 260; dl = sizeof d - 4;
        r = RegEnumValueW(k, i, name, &nl, NULL, &t, d, &dl);
        if (r == ERROR_NO_MORE_ITEMS) break;
        if (r) { lg(fi, "   value #%lu error %ld", i, r); continue; }
        d[dl] = d[dl + 1] = d[dl + 2] = d[dl + 3] = 0;
        if (t == REG_DWORD) lg(fi, "   %S = 0x%lx", name[0] ? name : L"@", *(DWORD *)d);
        else if (t == REG_SZ || t == REG_EXPAND_SZ) lg(fi, "   %S = \"%S\"", name[0] ? name : L"@", (WCHAR *)d);
        else if (t == REG_MULTI_SZ) {
            WCHAR *w = (WCHAR *)d; DWORD j;
            for (j = 0; j + 1 < dl / 2; j++) if (!w[j]) w[j] = L'|';
            lg(fi, "   %S = [%S]", name, w);
        } else {
            char hx[100]; DWORD j, n = dl < 32 ? dl : 32;
            for (j = 0; j < n; j++) wsprintfA(hx + j * 2, "%02x", d[j]);
            hx[n * 2] = 0;
            lg(fi, "   %S = type %lu len %lu %s%s", name, t, dl, hx, dl > 32 ? ".." : "");
        }
    }
    if (depth > 0)
        for (i = 0;; i++) {
            nl = 260;
            if (RegEnumKeyExW(k, i, name, &nl, NULL, NULL, NULL, NULL)) break;
            wsprintfW(sub, L"%s\\%s", path, name);
            reg_dump(fi, root, sub, depth - 1);
        }
    RegCloseKey(k);
}

static void reg_one(int fi, HKEY root, const WCHAR *path, const WCHAR *val)
{
    HKEY k; DWORD t, dl; BYTE d[520];
    if (RegOpenKeyExW(root, path, 0, KEY_READ, &k)) return;
    dl = sizeof d - 2;
    if (!RegQueryValueExW(k, val, NULL, &t, d, &dl)) {
        d[dl] = d[dl + 1] = 0;
        if (t == REG_DWORD) lg(fi, "   %S\\%S = 0x%lx (%lu)", path, val, *(DWORD *)d, *(DWORD *)d);
        else if (t == REG_SZ) lg(fi, "   %S\\%S = \"%S\"", path, val, (WCHAR *)d);
        else lg(fi, "   %S\\%S type %lu len %lu", path, val, t, dl);
    }
    RegCloseKey(k);
}

static void dpi_regs(void)
{
    HKEY k; DWORD i, nl; WCHAR sid[200], p[400];
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Hardware Profiles\\Current\\Software\\Fonts", L"LogPixels");
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontDPI", L"LogPixels");
    if (RegOpenKeyExW(HKEY_USERS, NULL, 0, KEY_READ, &k)) return;
    for (i = 0;; i++) {
        nl = 200;
        if (RegEnumKeyExW(k, i, sid, &nl, NULL, NULL, NULL, NULL)) break;
        if (lstrlenW(sid) > 8 && !lstrcmpiW(sid + lstrlenW(sid) - 8, L"_Classes")) continue;
        wsprintfW(p, L"%s\\Control Panel\\Desktop", sid);
        reg_one(F_SNAP, HKEY_USERS, p, L"LogPixels");
        reg_one(F_SNAP, HKEY_USERS, p, L"Win8DpiScaling");
        reg_one(F_SNAP, HKEY_USERS, p, L"DpiScalingVer");
        reg_one(F_SNAP, HKEY_USERS, p, L"PerMonitorSettings");
        wsprintfW(p, L"%s\\Control Panel\\Desktop\\WindowMetrics", sid);
        reg_one(F_SNAP, HKEY_USERS, p, L"AppliedDPI");
        wsprintfW(p, L"%s\\Software\\Microsoft\\Windows\\DWM", sid);
        reg_one(F_SNAP, HKEY_USERS, p, L"Composition");
        reg_one(F_SNAP, HKEY_USERS, p, L"CompositionPolicy");
    }
    RegCloseKey(k);
}

static void display_regs(void)
{
    lg(F_SNAP, "==== display / DPI registry");
    dpi_regs();
    reg_dump(F_SNAP, HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\GraphicsDrivers\\Configuration", 4);
    reg_dump(F_SNAP, HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\GraphicsDrivers\\Connectivity", 2);
    reg_dump(F_SNAP, HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Video", 2);
    reg_dump(F_SNAP, HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\UxSms", 0);
}

/* ---------------------------------------------------------------- system info */
static void sysinfo(void)
{
    typedef LONG (WINAPI *RGV)(OSVERSIONINFOW *);
    OSVERSIONINFOW v; MEMORYSTATUSEX m; SYSTEM_INFO si;
    WCHAR cn[64], lab[64], fs[16], root[4];
    DWORD n = 64, drv, i;
    RGV rgv = (RGV)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    zmem(&v, sizeof v); v.dwOSVersionInfoSize = sizeof v;
    if (rgv) rgv(&v);
    GetComputerNameW(cn, &n);
    zmem(&m, sizeof m); m.dwLength = sizeof m; GlobalMemoryStatusEx(&m);
    GetNativeSystemInfo(&si);
    lg(F_SNAP, "==== system: %S kernel %lu.%lu.%lu cpus %lu RAM %lu MB windir %S", cn, v.dwMajorVersion, v.dwMinorVersion,
       v.dwBuildNumber, si.dwNumberOfProcessors, (DWORD)(m.ullTotalPhys >> 20), g_win);
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", L"SystemStartOptions");
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", L"FirmwareBootDevice");
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName");
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemManufacturer");
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName");
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BIOSVersion");
    reg_one(F_SNAP, HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
    drv = GetLogicalDrives();
    for (i = 0; i < 26; i++) {
        ULARGE_INTEGER fr, tot;
        DWORD ty;
        if (!(drv & (1u << i))) continue;
        wsprintfW(root, L"%c:\\", L'A' + i);
        ty = GetDriveTypeW(root);
        lab[0] = fs[0] = 0; fr.QuadPart = tot.QuadPart = 0;
        if (ty != DRIVE_REMOVABLE || i > 1) {
            GetVolumeInformationW(root, lab, 64, NULL, NULL, NULL, fs, 16);
            GetDiskFreeSpaceExW(root, &fr, &tot, NULL);
        }
        lg(F_SNAP, "   drive %S type %lu fs %S label '%S' size %lu MB free %lu MB", root, ty, fs, lab,
           (DWORD)(tot.QuadPart >> 20), (DWORD)(fr.QuadPart >> 20));
    }
}

static void memsnap(void)
{
    MEMORYSTATUSEX m;
    zmem(&m, sizeof m); m.dwLength = sizeof m; GlobalMemoryStatusEx(&m);
    lg(F_SNAP, "==== memory: load %lu%% phys avail %lu/%lu MB commit avail %lu/%lu MB", m.dwMemoryLoad,
       (DWORD)(m.ullAvailPhys >> 20), (DWORD)(m.ullTotalPhys >> 20), (DWORD)(m.ullAvailPageFile >> 20),
       (DWORD)(m.ullTotalPageFile >> 20));
}

/* ---------------------------------------------------------------- processes */
typedef struct { DWORD pid, ppid; HANDLE h; WCHAR name[64]; int seen; } PREC;
static PREC g_p[1024];
static int g_np, g_pinit;

static void proc_tick(int full)
{
    PROCESSENTRY32W e;
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    int i;
    if (s == INVALID_HANDLE_VALUE) { lg(F_MAIN, "toolhelp failed %lu", GetLastError()); return; }
    for (i = 0; i < g_np; i++) g_p[i].seen = 0;
    if (full) lg(F_SNAP, "==== processes (pid ppid thr handles ws_kb cpu_ms name)");
    zmem(&e, sizeof e); e.dwSize = sizeof e;
    if (Process32FirstW(s, &e)) do {
        for (i = 0; i < g_np; i++) if (g_p[i].pid == e.th32ProcessID && !lstrcmpiW(g_p[i].name, e.szExeFile)) break;
        if (i == g_np && g_np < 1024) {
            WCHAR img[MAX_PATH]; DWORD n = MAX_PATH;
            PREC *p = &g_p[g_np++];
            p->pid = e.th32ProcessID; p->ppid = e.th32ParentProcessID;
            lstrcpynW(p->name, e.szExeFile, 64);
            p->h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, p->pid);
            img[0] = 0;
            if (p->h) QueryFullProcessImageNameW(p->h, 0, img, &n);
            if (g_pinit) lg(F_MAIN, "PROC START pid %lu ppid %lu %S  %S", p->pid, p->ppid, p->name, img);
            else lg(F_MAIN, "PROC (running) pid %lu ppid %lu %S  %S", p->pid, p->ppid, p->name, img);
        }
        if (i < g_np) g_p[i].seen = 1;
        if (full) {
            DWORD hc = 0, ws = 0, cpu = 0;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
            if (h) {
                FILETIME a, b, k, u; PROCESS_MEMORY_COUNTERS mc;
                GetProcessHandleCount(h, &hc);
                zmem(&mc, sizeof mc); mc.cb = sizeof mc;
                if (K32GetProcessMemoryInfo(h, &mc, sizeof mc)) ws = (DWORD)(mc.WorkingSetSize >> 10);
                if (GetProcessTimes(h, &a, &b, &k, &u))
                    cpu = (DWORD)((((ULONGLONG)k.dwHighDateTime << 32 | k.dwLowDateTime) +
                                   ((ULONGLONG)u.dwHighDateTime << 32 | u.dwLowDateTime)) / 10000);
                CloseHandle(h);
            }
            lg(F_SNAP, "   %5lu %5lu %3lu %5lu %7lu %8lu %S", e.th32ProcessID, e.th32ParentProcessID, e.cntThreads, hc, ws, cpu, e.szExeFile);
        }
    } while (Process32NextW(s, &e));
    CloseHandle(s);
    for (i = 0; i < g_np; i++) {
        if (g_p[i].seen) continue;
        {
            DWORD code = 0xFFFFFFFF;
            if (g_p[i].h) { GetExitCodeProcess(g_p[i].h, &code); CloseHandle(g_p[i].h); }
            lg(F_MAIN, "PROC EXIT  pid %lu %S code 0x%08lx%s", g_p[i].pid, g_p[i].name, code,
               (code & 0xC0000000) == 0xC0000000 ? "  <-- CRASH/NTSTATUS" : "");
            g_p[i] = g_p[--g_np]; i--;
        }
    }
    g_pinit = 1;
}

/* ---------------------------------------------------------------- services + drivers */
typedef struct { WCHAR n[64]; DWORD st; } SVC;
static SVC g_sv[2000];
static int g_nsv, g_svinit;
static const char *stn(DWORD s)
{
    static const char *t[] = { "?", "STOPPED", "START_PENDING", "STOP_PENDING", "RUNNING", "CONT_PENDING", "PAUSE_PENDING", "PAUSED" };
    return s < 8 ? t[s] : "?";
}

static void svc_tick(int full)
{
    static BYTE buf[64 * 1024];   /* >256K gives RPC_X_BAD_STUB_DATA (1783) */
    SC_HANDLE m = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    DWORD need, cnt, resume = 0, i, nrun = 0;
    int j;
    if (!m) { lg(F_MAIN, "OpenSCManager failed %lu", GetLastError()); return; }
    if (full) lg(F_SNAP, "==== services/drivers not running with an error code (name state win32 svc-specific)");
    for (;;) {
        BOOL ok = EnumServicesStatusExW(m, SC_ENUM_PROCESS_INFO, SERVICE_WIN32 | SERVICE_DRIVER, SERVICE_STATE_ALL,
                                        buf, sizeof buf, &need, &cnt, &resume, NULL);
        ENUM_SERVICE_STATUS_PROCESSW *e = (ENUM_SERVICE_STATUS_PROCESSW *)buf;
        if (!ok && GetLastError() != ERROR_MORE_DATA) { lg(F_MAIN, "EnumServicesStatusEx failed %lu", GetLastError()); break; }
        for (i = 0; i < cnt; i++) {
            SERVICE_STATUS_PROCESS *s = &e[i].ServiceStatusProcess;
            if (s->dwCurrentState == SERVICE_RUNNING) nrun++;
            for (j = 0; j < g_nsv; j++) if (!lstrcmpiW(g_sv[j].n, e[i].lpServiceName)) break;
            if (j == g_nsv && g_nsv < 2000) { lstrcpynW(g_sv[g_nsv].n, e[i].lpServiceName, 64); g_sv[g_nsv++].st = 0; }
            if (j < 2000 && g_sv[j].st != s->dwCurrentState) {
                if (g_svinit || s->dwCurrentState != SERVICE_STOPPED || (s->dwWin32ExitCode && s->dwWin32ExitCode != 1077))
                    lg(F_MAIN, "SVC %S: %s -> %s pid %lu exit %lu/%lu", e[i].lpServiceName, stn(g_sv[j].st), stn(s->dwCurrentState),
                       s->dwProcessId, s->dwWin32ExitCode, s->dwServiceSpecificExitCode);
                g_sv[j].st = s->dwCurrentState;
            }
            if (full && s->dwCurrentState != SERVICE_RUNNING && s->dwWin32ExitCode && s->dwWin32ExitCode != 1077)
                lg(F_SNAP, "   %S %s %lu %lu  (%S)", e[i].lpServiceName, stn(s->dwCurrentState), s->dwWin32ExitCode,
                   s->dwServiceSpecificExitCode, e[i].lpDisplayName);
        }
        if (ok) break;
    }
    if (full) lg(F_SNAP, "   (%lu running)", nrun);
    CloseServiceHandle(m);
    g_svinit = 1;
}

/* ---------------------------------------------------------------- devices */
static const DEVPROPKEY k_probst = { { 0x4340a6c5, 0x93fa, 0x4706, { 0x97, 0x2c, 0x7b, 0x64, 0x80, 0x08, 0xa5, 0xa7 } }, 12 };
static DWORD g_devsum = 1;

static void dev_tick(int full)
{
    static DEVINST st[4096];
    int sp = 0, n = 0, np = 0, pass;
    DWORD sum = 0;
    DEVINST root, c;
    if (CM_Locate_DevNodeW(&root, NULL, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) { lg(F_MAIN, "CM_Locate_DevNode failed"); return; }
    for (pass = 0; pass < 2; pass++) {   /* pass 0: checksum of the problem set, pass 1: print if changed / full */
        int print = pass == 1;
        if (print && !full && sum == g_devsum) break;
        if (print) lg(full ? F_SNAP : F_MAIN, full ? "==== devices (status problem probstatus id | service | desc)" : "DEVICES with problems changed:");
        sp = 0; st[sp++] = root; n = np = 0;
        while (sp) {
            DEVINST d = st[--sp];
            ULONG s = 0, pr = 0;
            WCHAR id[220], sv[64], de[128];
            int bad;
            n++;
            CM_Get_DevNode_Status(&s, &pr, d, 0);
            bad = (s & DN_HAS_PROBLEM) != 0;
            if (CM_Get_Device_IDW(d, id, 220, 0) != CR_SUCCESS) id[0] = 0;
            if (pass == 0 && bad) { WCHAR *q; sum = sum * 31 + pr; for (q = id; *q; q++) sum = sum * 33 + *q; }
            if (print && (bad || full)) {
                ULONG l; DEVPROPTYPE t; DWORD ps = 0;
                l = sizeof sv; if (CM_Get_DevNode_Registry_PropertyW(d, CM_DRP_SERVICE, NULL, sv, &l, 0)) sv[0] = 0;
                l = sizeof de; if (CM_Get_DevNode_Registry_PropertyW(d, CM_DRP_DEVICEDESC, NULL, de, &l, 0)) de[0] = 0;
                l = sizeof ps; if (CM_Get_DevNode_PropertyW(d, &k_probst, &t, (PBYTE)&ps, &l, 0)) ps = 0;
                lg(full ? F_SNAP : F_MAIN, "   %s%08lx %3lu %08lx %S | %S | %S", bad ? "!! " : "   ", s, pr, ps, id, sv, de);
                if (bad) np++;
            }
            if (sp < 4000 && CM_Get_Child(&c, d, 0) == CR_SUCCESS) {
                st[sp++] = c;
                while (sp < 4000 && CM_Get_Sibling(&c, c, 0) == CR_SUCCESS) st[sp++] = c;
            }
        }
        if (print) lg(full ? F_SNAP : F_MAIN, "   (%d devnodes, %d with problems)", n, np);
    }
    g_devsum = sum;
}

/* ---------------------------------------------------------------- file collection */
static int same_file(const WCHAR *a, const WCHAR *b)
{
    WIN32_FILE_ATTRIBUTE_DATA x, y;
    if (!GetFileAttributesExW(a, GetFileExInfoStandard, &x) || !GetFileAttributesExW(b, GetFileExInfoStandard, &y)) return 0;
    return x.nFileSizeLow == y.nFileSizeLow && x.nFileSizeHigh == y.nFileSizeHigh &&
           x.ftLastWriteTime.dwLowDateTime == y.ftLastWriteTime.dwLowDateTime;
}

static void put_file(const WCHAR *src, const WCHAR *flat)
{
    WCHAR d[MAX_PATH];
    int p;
    for (p = 0; p < 2; p++) {
        const WCHAR *base = p ? g_mdir : g_dir;
        if (!base[0] || base[0] == L'*') continue;
        wsprintfW(d, L"%s\\files", base); CreateDirectoryW(d, NULL);
        wsprintfW(d, L"%s\\files\\%s", base, flat);
        if (same_file(src, d)) continue;
        if (CopyFileW(src, d, FALSE)) lg(F_MAIN, "collected %S -> %S", src, d);
        else lg(F_MAIN, "collect %S failed %lu", src, GetLastError());
    }
}

static void collect_glob(const WCHAR *dir, const WCHAR *pat, const WCHAR *prefix, int recurse)
{
    WIN32_FIND_DATAW f;
    WCHAR q[MAX_PATH], s[MAX_PATH], fl[MAX_PATH];
    HANDLE h;
    wsprintfW(q, L"%s\\%s", dir, pat);
    h = FindFirstFileW(q, &f);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (f.nFileSizeHigh || f.nFileSizeLow > 400u * 1024 * 1024) {
                lg(F_MAIN, "skip big file %S\\%S (%lu MB)", dir, f.cFileName, f.nFileSizeHigh ? 4096 : f.nFileSizeLow >> 20);
                continue;
            }
            wsprintfW(s, L"%s\\%s", dir, f.cFileName);
            wsprintfW(fl, L"%s_%s", prefix, f.cFileName);
            put_file(s, fl);
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    if (!recurse) return;
    wsprintfW(q, L"%s\\*", dir);
    h = FindFirstFileW(q, &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || f.cFileName[0] == L'.') continue;
        wsprintfW(s, L"%s\\%s", dir, f.cFileName);
        wsprintfW(fl, L"%s_%s", prefix, f.cFileName);
        collect_glob(s, pat, fl, recurse - 1);
    } while (FindNextFileW(h, &f));
    FindClose(h);
}

static void collect_files(void)
{
    WCHAR d[MAX_PATH], pd[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA a;
    wsprintfW(d, L"%s", g_win);
    collect_glob(d, L"ntbtlog.txt", L"win", 0);
    wsprintfW(d, L"%s\\Minidump", g_win);          collect_glob(d, L"*.dmp", L"minidump", 0);
    wsprintfW(d, L"%s\\LiveKernelReports", g_win); collect_glob(d, L"*.dmp", L"lkr", 2);
    wsprintfW(d, L"%s\\inf", g_win);               collect_glob(d, L"setupapi*.log", L"inf", 0);
    wsprintfW(d, L"%s\\Panther", g_win);           collect_glob(d, L"*.log", L"panther", 0);
    if (GetEnvironmentVariableW(L"ProgramData", pd, MAX_PATH)) {
        wsprintfW(d, L"%s\\Microsoft\\Windows\\WER", pd); collect_glob(d, L"*.wer", L"wer", 3);
    }
    wsprintfW(d, L"%s\\MEMORY.DMP", g_win);
    if (GetFileAttributesExW(d, GetFileExInfoStandard, &a))
        lg(F_MAIN, "note: %S exists (%lu MB, not copied)", d, a.nFileSizeHigh ? 4096 : a.nFileSizeLow >> 20);
}

static DWORD run_wait(WCHAR *cmd, DWORD ms)
{
    STARTUPINFOW si; PROCESS_INFORMATION pi; DWORD code = 0xFFFFFFFF;
    zmem(&si, sizeof si); si.cb = sizeof si;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return GetLastError() | 0x80000000;
    if (WaitForSingleObject(pi.hProcess, ms) == WAIT_TIMEOUT) { TerminateProcess(pi.hProcess, 1); code = 0xFFFFFFFE; }
    else GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return code;
}

static void export_evtx(DWORD ms)
{
    static const WCHAR *logs[] = { L"System", L"Application", L"Microsoft-Windows-Diagnostics-Performance/Operational" };
    static const WCHAR *names[] = { L"System.evtx", L"Application.evtx", L"DiagPerf.evtx" };
    WCHAR cmd[MAX_PATH * 2], tmp[MAX_PATH];
    int i;
    wsprintfW(tmp, L"%s\\files", g_dir); CreateDirectoryW(tmp, NULL);
    for (i = 0; i < 3; i++) {
        DWORD r;
        wsprintfW(tmp, L"%s\\evtx_tmp_%s", g_dir, names[i]);
        wsprintfW(cmd, L"\"%s\\System32\\wevtutil.exe\" epl \"%s\" \"%s\" /ow:true", g_win, logs[i], tmp);
        r = run_wait(cmd, ms);
        if (r) { lg(F_MAIN, "wevtutil %S -> 0x%lx", logs[i], r); continue; }
        put_file(tmp, names[i]);
        DeleteFileW(tmp);
    }
}

/* ---------------------------------------------------------------- user-session helper launcher */
static HANDLE g_helper;
static DWORD g_hsid = 0xFFFFFFFF, g_hstarts;

static void helper_tick(void)
{
    DWORD sid = WTSGetActiveConsoleSessionId(), code;
    HANDLE me, tok;
    STARTUPINFOW si; PROCESS_INFORMATION pi;
    WCHAR cmd[MAX_PATH * 3];
    if (g_helper && WaitForSingleObject(g_helper, 0) == WAIT_OBJECT_0) {
        GetExitCodeProcess(g_helper, &code);
        lg(F_MAIN, "helper (session %lu) exited 0x%08lx", g_hsid, code);
        CloseHandle(g_helper); g_helper = NULL;
    }
    if (sid == 0xFFFFFFFF || sid == 0) return;
    if (g_helper && sid == g_hsid) return;
    if (g_helper) { TerminateProcess(g_helper, 0); CloseHandle(g_helper); g_helper = NULL; }
    if (g_hstarts >= 30) return;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &me)) return;
    if (!DuplicateTokenEx(me, MAXIMUM_ALLOWED, NULL, SecurityIdentification, TokenPrimary, &tok)) { CloseHandle(me); return; }
    CloseHandle(me);
    if (!SetTokenInformation(tok, TokenSessionId, &sid, sizeof sid)) { lg(F_MAIN, "helper: TokenSessionId failed %lu", GetLastError()); CloseHandle(tok); return; }
    zmem(&si, sizeof si); si.cb = sizeof si; si.lpDesktop = L"winsta0\\default";
    wsprintfW(cmd, L"\"%s\" -user %lu \"%s\" \"%s\"", g_exe, sid, g_dir, (g_mdir[0] && g_mdir[0] != L'*') ? g_mdir : L"-");
    g_hstarts++;
    if (CreateProcessAsUserW(tok, g_exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        g_helper = pi.hProcess; CloseHandle(pi.hThread); g_hsid = sid;
        lg(F_MAIN, "helper started in session %lu pid %lu", sid, pi.dwProcessId);
    } else lg(F_MAIN, "helper: CreateProcessAsUser session %lu failed %lu", sid, GetLastError());
    CloseHandle(tok);
}

/* ---------------------------------------------------------------- N18 F.9: one-shot driver installer
 * If %SystemDrive%\Drivers\install.cmd exists and install.done does not, run it as SYSTEM (UAC elevation is not
 * needed and not reliable on the laptop). install.cmd writes install.done; delete it to run the installer again. */
static DWORD WINAPI drv_thread(LPVOID p)
{
    wchar_t dir[MAX_PATH], cmdf[MAX_PATH], done[MAX_PATH], cl[MAX_PATH * 2 + 32];
    STARTUPINFOW si; PROCESS_INFORMATION pi; DWORD code = 0, w;
    (void)p;
    if (!GetEnvironmentVariableW(L"SystemDrive", dir, 8)) lstrcpyW(dir, L"C:");
    lstrcatW(dir, L"\\Drivers");
    wsprintfW(cmdf, L"%s\\install.cmd", dir); wsprintfW(done, L"%s\\install.done", dir);
    if (GetFileAttributesW(cmdf) == INVALID_FILE_ATTRIBUTES || GetFileAttributesW(done) != INVALID_FILE_ATTRIBUTES) return 0;
    if (WaitForSingleObject(g_stop, 20000) == WAIT_OBJECT_0) return 0;   /* let PnP enumerate first */
    zmem(&si, sizeof si); si.cb = sizeof si;
    wsprintfW(cl, L"cmd.exe /c \"\"%s\"\"", cmdf);
    if (!CreateProcessW(NULL, cl, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, dir, &si, &pi)) {
        lg(F_MAIN, "DRIVERS install.cmd start failed %lu", GetLastError()); return 0;
    }
    lg(F_MAIN, "DRIVERS install.cmd started pid %lu", pi.dwProcessId);
    w = WaitForSingleObject(pi.hProcess, 45 * 60 * 1000);
    GetExitCodeProcess(pi.hProcess, &code);
    lg(F_MAIN, "DRIVERS install.cmd %s, exit %lu (log %S\\install.log)", w == WAIT_OBJECT_0 ? "finished" : "still running after 45 min", code, dir);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    wsprintfW(cl, L"%s\\install.log", dir);
    put_file(cl, L"drivers_install.log");             /* into C:\W10KLogs\<boot> and the USB mirror */
    return 0;
}

/* ---------------------------------------------------------------- service worker */
static void worker(void)
{
    DWORD t0 = (DWORD)(GetTickCount64() / 1000), last_snap = 0, last_files = 0, last_evtx = 0, last_reg = 0, i;
    lg(F_MAIN, "==== w10klog start, dir %S", g_dir);
    try_mirror();
    sysinfo();
    display_regs();
    memsnap();
    svc_tick(1);
    dev_tick(1);
    proc_tick(1);
    collect_files();
    CreateThread(NULL, 0, dbwin_thread, (LPVOID)(INT_PTR)F_DBW, 0, NULL);
    CreateThread(NULL, 0, dbwin_flush_thread, NULL, 0, NULL);
    CreateThread(NULL, 0, drv_thread, NULL, 0, NULL);
    for (i = 1;; i++) {
        DWORD up = (DWORD)(GetTickCount64() / 1000), el = up - t0;
        DWORD snapint = el < 600 ? 30 : 120;
        int full = up - last_snap >= snapint;
        if (WaitForSingleObject(g_stop, 2000) == WAIT_OBJECT_0) break;
        proc_tick(full);
        if (i % 3 == 0) { helper_tick(); svc_tick(0); }
        if (i % 5 == 0) dev_tick(0);
        if (full) { last_snap = up; memsnap(); svc_tick(1); dpi_regs(); }
        if (up - last_files >= 60) { last_files = up; try_mirror(); collect_files(); }
        if (up - last_reg >= 600) { if (last_reg) { display_regs(); dev_tick(1); } last_reg = up; }
        if (el >= 120 && up - last_evtx >= 300) { last_evtx = up; export_evtx(30000); }
    }
    lg(F_MAIN, "==== stop requested: final snapshot");
    proc_tick(1); svc_tick(1); dev_tick(1); memsnap();
    collect_files();
    export_evtx(15000);
    lg(F_MAIN, "==== w10klog end");
}

/* ---------------------------------------------------------------- user-session helper */
static char g_last[16384];
static DWORD g_lastfull;
typedef BOOL (WINAPI *IGWT)(HWND, LPWSTR, int);
static IGWT g_igwt;
static HRESULT (WINAPI *g_dwmce)(BOOL *);

static int ap(char *b, int n, const char *f, ...)
{
    va_list a; int k;
    if (n > (int)sizeof g_last - 1100) return n;
    va_start(a, f); k = wvsprintfA(b + n, f, a); va_end(a);
    return k > 0 ? n + k : n;
}

static void wtitle(HWND w, WCHAR *t, int n)
{
    t[0] = 0;
    if (g_igwt) g_igwt(w, t, n);      /* InternalGetWindowText never sends messages (safe on hung windows) */
}

/* ---------------------------------------------------------------- thread diagnostics (E.7b)
 * HUNGDUMP: when a visible window stops answering (IsHungAppWindow), dump every thread of its process (state, wait
 *   reason, kernel/user CPU and the delta since the last look, Win32 start address as module+rva) and, for the hung
 *   thread plus the two busiest others, the register context and a heuristic stack (return addresses on the stack that
 *   follow a CALL instruction, as module+rva). The thread is suspended only for GetThreadContext.
 * CPUTOP: every 30 s the 8 threads system-wide with the most CPU in that interval (kernel threads as driver+rva).
 * Raw layouts: SYSTEM_PROCESS_INFORMATION (x64, 0x100 bytes) + SYSTEM_THREAD_INFORMATION (x64, 0x50 bytes). */
typedef LONG (NTAPI *NQSI_T)(ULONG, PVOID, ULONG, PULONG);
typedef LONG (NTAPI *NQIT_T)(HANDLE, ULONG, PVOID, ULONG, PULONG);
static NQSI_T g_nqsi;
static NQIT_T g_nqit;
static BYTE *g_spi;
static ULONG g_spisz;
#define SPI_NEXT(p)     (*(ULONG *)(p))
#define SPI_NTHR(p)     (*(ULONG *)((p) + 4))
#define SPI_NAMELEN(p)  (*(USHORT *)((p) + 0x38))
#define SPI_NAME(p)     (*(WCHAR **)((p) + 0x40))
#define SPI_PID(p)      ((DWORD)*(ULONG_PTR *)((p) + 0x50))
#define SPI_THR(p, i)   ((p) + 0x100 + (SIZE_T)(i) * 0x50)
#define STI_KT(t)       (*(ULONGLONG *)(t))
#define STI_UT(t)       (*(ULONGLONG *)((t) + 8))
#define STI_START(t)    (*(ULONG_PTR *)((t) + 32))
#define STI_TID(t)      ((DWORD)*(ULONG_PTR *)((t) + 48))
#define STI_PRI(t)      (*(LONG *)((t) + 56))
#define STI_CSW(t)      (*(ULONG *)((t) + 64))
#define STI_STATE(t)    (*(ULONG *)((t) + 68))
#define STI_WAIT(t)     (*(ULONG *)((t) + 72))

static int spi_snap(void)
{
    ULONG need = 0; LONG st;
    if (!g_nqsi) return 0;
    for (;;) {
        if (!g_spi) {
            if (!g_spisz) g_spisz = 4u << 20;
            g_spi = (BYTE *)VirtualAlloc(NULL, g_spisz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (!g_spi) return 0;
        }
        st = g_nqsi(5 /* SystemProcessInformation */, g_spi, g_spisz, &need);
        if (st == (LONG)0xC0000004) {
            VirtualFree(g_spi, 0, MEM_RELEASE); g_spi = NULL;
            g_spisz = (need > g_spisz ? need : g_spisz) * 2;
            if (g_spisz > (64u << 20)) return 0;
            continue;
        }
        return st >= 0;
    }
}

static void spi_name(BYTE *p, WCHAR *o, int n)
{
    int k = SPI_NAMELEN(p) / 2, i;
    WCHAR *s = SPI_NAME(p);
    if (!s) { lstrcpynW(o, SPI_PID(p) ? L"?" : L"Idle", n); return; }
    if (k > n - 1) k = n - 1;
    for (i = 0; i < k; i++) o[i] = s[i];
    o[k] = 0;
}

typedef struct { DWORD tid, pid; ULONGLONG t; } TT;
static TT g_tt[16384];
static DWORD g_ttn;
static ULONGLONG tt_delta(DWORD tid, DWORD pid, ULONGLONG t)      /* CPU (100 ns) since the last look at this thread */
{
    DWORD h = (tid * 2654435761u) & 16383, k;
    if (g_ttn > 12000) { zmem(g_tt, sizeof g_tt); g_ttn = 0; }
    for (k = 0; k < 16384; k++) {
        TT *e = &g_tt[(h + k) & 16383];
        if (e->tid == tid && e->pid == pid) { ULONGLONG d = t >= e->t ? t - e->t : 0; e->t = t; return d; }
        if (!e->tid) { e->tid = tid; e->pid = pid; e->t = t; g_ttn++; return 0; }
    }
    return 0;
}

static LPVOID g_drv[1024];
static WCHAR g_drvn[1024][32];
static DWORD g_ndrv;
static void drv_load(void)
{
    DWORD need = 0, i;
    if (!K32EnumDeviceDrivers(g_drv, sizeof g_drv, &need)) return;
    g_ndrv = need / sizeof(LPVOID);
    if (g_ndrv > 1024) g_ndrv = 1024;
    for (i = 0; i < g_ndrv; i++) { g_drvn[i][0] = 0; K32GetDeviceDriverBaseNameW(g_drv[i], g_drvn[i], 32); }
}
static int kaddr(char *b, int n, ULONG_PTR a)
{
    DWORD i, best = 0xFFFFFFFF; ULONG_PTR bb = 0;
    for (i = 0; i < g_ndrv; i++) {
        ULONG_PTR base = (ULONG_PTR)g_drv[i];
        if (base && base <= a && base > bb) { bb = base; best = i; }
    }
    if (best != 0xFFFFFFFF && a - bb < 0x4000000) return ap(b, n, "%S+%lx", g_drvn[best], (DWORD)(a - bb));
    return ap(b, n, "%p", (void *)a);
}

typedef struct { ULONG_PTR b, e; WCHAR n[32]; } MODR;
static MODR g_mod[512];
static int g_nmod;
static void mods_load(HANDLE hp)
{
    static HMODULE hm[512];
    DWORD need = 0, i, k; MODULEINFO mi;
    g_nmod = 0;
    if (!K32EnumProcessModulesEx(hp, hm, sizeof hm, &need, LIST_MODULES_ALL)) return;
    k = need / sizeof(HMODULE);
    if (k > 512) k = 512;
    for (i = 0; i < k; i++) {
        if (!K32GetModuleInformation(hp, hm[i], &mi, sizeof mi)) continue;
        g_mod[g_nmod].b = (ULONG_PTR)mi.lpBaseOfDll;
        g_mod[g_nmod].e = g_mod[g_nmod].b + mi.SizeOfImage;
        g_mod[g_nmod].n[0] = 0;
        K32GetModuleBaseNameW(hp, hm[i], g_mod[g_nmod].n, 32);
        g_nmod++;
    }
}
static MODR *mod_of(ULONG_PTR a)
{
    int i;
    for (i = 0; i < g_nmod; i++) if (a >= g_mod[i].b && a < g_mod[i].e) return &g_mod[i];
    return NULL;
}
static int uaddr(char *b, int n, ULONG_PTR a)
{
    MODR *m = mod_of(a);
    return m ? ap(b, n, "%S+%lx", m->n, (DWORD)(a - m->b)) : ap(b, n, "%p", (void *)a);
}

static const char *wrn(ULONG w)
{
    static const char *t[] = { "Executive", "FreePage", "PageIn", "PoolAlloc", "DelayExec", "Suspended", "UserRequest",
        "WrExecutive", "WrFreePage", "WrPageIn", "WrPoolAlloc", "WrDelayExec", "WrSuspended", "WrUserRequest", "WrSpare0",
        "WrQueue", "WrLpcReceive", "WrLpcReply", "WrVirtualMemory", "WrPageOut", "WrRendezvous", "WrKeyedEvent",
        "WrTerminated", "WrProcessInSwap", "WrCpuRateControl", "WrCalloutStack", "WrKernel", "WrResource", "WrPushLock",
        "WrMutex", "WrQuantumEnd", "WrDispatchInt", "WrPreempted", "WrYieldExecution", "WrFastMutex", "WrGuardedMutex",
        "WrRundown", "WrAlertByThreadId", "WrDeferredPreempt", "WrPhysicalFault", "WrIoRing", "WrMdlCache" };
    return w < sizeof t / sizeof t[0] ? t[w] : "?";
}
static const char *tsn(ULONG s)
{
    static const char *t[] = { "Init", "Ready", "Running", "Standby", "Terminated", "Wait", "Transition", "DeferredReady",
        "GateWait", "WaitProcSwap" };
    return s < 10 ? t[s] : "?";
}

static ULONG_PTR w32start(DWORD tid)
{
    ULONG_PTR a = 0;
    HANDLE ht = OpenThread(THREAD_QUERY_INFORMATION, FALSE, tid);
    if (ht) { if (g_nqit) g_nqit(ht, 9 /* ThreadQuerySetWin32StartAddress */, &a, sizeof a, NULL); CloseHandle(ht); }
    return a;
}

/* context + heuristic stack of one thread of the process hp (g_mod must describe hp) */
static int thread_stack(char *b, int n, HANDLE hp, DWORD tid)
{
    static ULONG_PTR st[8192];
    CONTEXT ctx; HANDLE ht; SIZE_T got = 0, r; DWORD i, fr = 0, sus;
    BYTE pre[8];
    ht = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
    if (!ht) return ap(b, n, "    stack tid %lu: OpenThread failed %lu\r\n", tid, GetLastError());
    zmem(&ctx, sizeof ctx);
    ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    sus = SuspendThread(ht);
    if (sus == (DWORD)-1) { n = ap(b, n, "    stack tid %lu: SuspendThread failed %lu\r\n", tid, GetLastError()); CloseHandle(ht); return n; }
    if (!GetThreadContext(ht, &ctx)) { ResumeThread(ht); n = ap(b, n, "    stack tid %lu: GetThreadContext failed %lu\r\n", tid, GetLastError()); CloseHandle(ht); return n; }
    /* copy the stack while suspended so it is consistent */
    for (i = 0; i < 16; i++) {          /* page by page up to 64 KB: the read stops at the stack base */
        ULONG_PTR va = ((ctx.Rsp & ~(ULONG_PTR)7) + got);
        SIZE_T want = 0x1000 - (va & 0xFFF);
        if (got + want > sizeof st) break;
        r = 0;
        if (!ReadProcessMemory(hp, (LPCVOID)va, (BYTE *)st + got, want, &r) || !r) break;
        got += r;
    }
    ResumeThread(ht);
    CloseHandle(ht);
    n = ap(b, n, "    stack tid %lu (suspend count was %lu): rip ", tid, sus);
    n = uaddr(b, n, (ULONG_PTR)ctx.Rip);
    n = ap(b, n, " rsp %p\r\n      rax %p rcx %p rdx %p r8 %p r9 %p r10 %p\r\n", (void *)ctx.Rsp, (void *)ctx.Rax,
           (void *)ctx.Rcx, (void *)ctx.Rdx, (void *)ctx.R8, (void *)ctx.R9, (void *)ctx.R10);
    for (i = 0; i < got / 8 && fr < 40; i++) {
        ULONG_PTR a = st[i];
        if (!mod_of(a)) continue;
        r = 0;
        if (!ReadProcessMemory(hp, (LPCVOID)(a - 7), pre, 7, &r) || r != 7) continue;
        /* return address must follow a CALL: E8 rel32 | FF /2 (2,3,6,7 byte forms) */
        if (pre[2] == 0xE8 || (pre[5] == 0xFF && (pre[6] & 0x38) == 0x10) || (pre[4] == 0xFF && (pre[5] & 0x38) == 0x10) ||
            (pre[1] == 0xFF && (pre[2] & 0x38) == 0x10) || (pre[0] == 0xFF && (pre[1] & 0x38) == 0x10)) {
            n = ap(b, n, "      [rsp+%04lx] ", (DWORD)(i * 8));
            n = uaddr(b, n, a);
            n = ap(b, n, "\r\n");
            fr++;
        }
    }
    return n;
}

static void dump_out(const char *b, int n)
{
    EnterCriticalSection(&g_cs); wr(F_MAIN, b, n); flushf(F_MAIN); LeaveCriticalSection(&g_cs);
}

static DWORD g_ndumps;
static void hung_dump(DWORD pid, DWORD htid, HWND w, DWORD hung_s)
{
    static char b[16384];
    int n = 0; ULONG i; BYTE *p;
    WCHAR nm[64], cls[64], t[96];
    HANDLE hp;
    DWORD busy[2] = { 0, 0 }; ULONGLONG bd[2] = { 0, 0 };
    if (!spi_snap()) { lg(F_MAIN, "HUNGDUMP pid %lu: process snapshot failed", pid); return; }
    for (p = g_spi;; p += SPI_NEXT(p)) {
        if (SPI_PID(p) == pid) break;
        if (!SPI_NEXT(p)) { lg(F_MAIN, "HUNGDUMP pid %lu: process gone", pid); return; }
    }
    g_ndumps++;
    spi_name(p, nm, 64);
    cls[0] = 0; GetClassNameW(w, cls, 64); wtitle(w, t, 96);
    hp = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (hp) mods_load(hp); else g_nmod = 0;
    n = ap(b, n, "HUNGDUMP #%lu %S pid %lu, window %p [%S] '%S' hung %lus, its thread %lu; %lu threads%s\r\n", g_ndumps, nm,
           pid, w, cls, t, hung_s, htid, SPI_NTHR(p), hp ? "" : " (OpenProcess failed)");
    n = ap(b, n, "    tid    state/wait          pri  kernel_ms  user_ms  d_ms  ctxsw   start\r\n");
    for (i = 0; i < SPI_NTHR(p); i++) {
        BYTE *th = SPI_THR(p, i);
        DWORD tid = STI_TID(th);
        ULONGLONG tot = STI_KT(th) + STI_UT(th), d = tt_delta(tid, pid, tot);
        n = ap(b, n, "  %s%6lu %-8s %-13s %3ld %9lu %8lu %5lu %8lu  ", tid == htid ? "*" : " ", tid, tsn(STI_STATE(th)),
               STI_STATE(th) == 5 ? wrn(STI_WAIT(th)) : "", STI_PRI(th), (DWORD)(STI_KT(th) / 10000),
               (DWORD)(STI_UT(th) / 10000), (DWORD)(d / 10000), STI_CSW(th));
        n = uaddr(b, n, w32start(tid));
        n = ap(b, n, "\r\n");
        if (tid != htid) {
            if (d > bd[0]) { bd[1] = bd[0]; busy[1] = busy[0]; bd[0] = d; busy[0] = tid; }
            else if (d > bd[1]) { bd[1] = d; busy[1] = tid; }
        }
    }
    if (hp) {
        n = thread_stack(b, n, hp, htid);
        for (i = 0; i < 2; i++) if (busy[i] && bd[i] >= 10000 * 200) n = thread_stack(b, n, hp, busy[i]);   /* >= 200 ms */
        CloseHandle(hp);
    }
    dump_out(b, n);
}

static void cpu_top(void)
{
    static char b[8192];
    static ULONGLONG last;
    typedef struct { DWORD pid, tid; ULONGLONG d; ULONG st, wt; ULONG_PTR start; WCHAR nm[24]; } TOP;
    static TOP top[8];
    int n = 0, k, j; BYTE *p; ULONG i;
    ULONGLONG now = GetTickCount64(), all = 0, sys = 0;
    if (!spi_snap()) return;
    zmem(top, sizeof top);
    for (p = g_spi;; p += SPI_NEXT(p)) {
        DWORD pid = SPI_PID(p);
        for (i = 0; i < SPI_NTHR(p); i++) {
            BYTE *th = SPI_THR(p, i);
            ULONGLONG d = tt_delta(STI_TID(th), pid, STI_KT(th) + STI_UT(th));
            if (!pid) continue;                     /* idle */
            all += d; if (pid == 4) sys += d;
            for (k = 0; k < 8 && d <= top[k].d; k++) ;
            if (k < 8) {
                for (j = 7; j > k; j--) { BYTE *dd = (BYTE *)&top[j], *ss = (BYTE *)&top[j - 1]; SIZE_T z; for (z = 0; z < sizeof(TOP); z++) dd[z] = ss[z]; }
                top[k].pid = pid; top[k].tid = STI_TID(th); top[k].d = d; top[k].st = STI_STATE(th); top[k].wt = STI_WAIT(th);
                top[k].start = STI_START(th); spi_name(p, top[k].nm, 24);
            }
        }
        if (!SPI_NEXT(p)) break;
    }
    if (last && now > last) {
        DWORD ms = (DWORD)(now - last);
        n = ap(b, n, "CPUTOP last %lu ms: all threads %lu ms (%lu%% of one core), System %lu ms\r\n", ms,
               (DWORD)(all / 10000), (DWORD)(all / 100 / ms), (DWORD)(sys / 10000));
        for (k = 0; k < 8 && top[k].d; k++) {
            n = ap(b, n, "   %6lu ms  %S pid %lu tid %lu %s %s  ", (DWORD)(top[k].d / 10000), top[k].nm, top[k].pid, top[k].tid,
                   tsn(top[k].st), top[k].st == 5 ? wrn(top[k].wt) : "");
            if (top[k].pid == 4) n = kaddr(b, n, top[k].start);
            else {
                HANDLE hp = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, top[k].pid);
                if (hp) { mods_load(hp); n = uaddr(b, n, w32start(top[k].tid)); CloseHandle(hp); }
            }
            n = ap(b, n, "\r\n");
        }
        dump_out(b, n);
    }
    last = now;
}

typedef struct { HWND w; DWORD tid, pid; ULONGLONG first, lastdump; DWORD ndump; int seen; } HUNG;
static HUNG g_hung[32];
static void hung_mark(HWND w, DWORD tid, DWORD pid)
{
    int i, f = -1;
    for (i = 0; i < 32; i++) {
        if (g_hung[i].tid == tid && g_hung[i].pid == pid) { g_hung[i].seen = 1; return; }
        if (!g_hung[i].tid && f < 0) f = i;
    }
    if (f < 0) return;
    g_hung[f].w = w; g_hung[f].tid = tid; g_hung[f].pid = pid; g_hung[f].first = GetTickCount64();
    g_hung[f].lastdump = 0; g_hung[f].ndump = 0; g_hung[f].seen = 1;
}
static void hung_process(void)
{
    int i; ULONGLONG now = GetTickCount64();
    for (i = 0; i < 32; i++) {
        HUNG *h = &g_hung[i];
        if (!h->tid) continue;
        if (!h->seen) {
            lg(F_MAIN, "HUNG cleared: tid %lu pid %lu after %lu s", h->tid, h->pid, (DWORD)((now - h->first) / 1000));
            zmem(h, sizeof *h);
            continue;
        }
        h->seen = 0;
        if (g_ndumps < 40 && h->ndump < 6 && (!h->ndump || now - h->lastdump >= 20000)) {
            hung_dump(h->pid, h->tid, h->w, (DWORD)((now - h->first) / 1000));
            h->ndump++; h->lastdump = now;
        }
    }
}

/* WM_POWERBROADCAST is counted and summarized (the laptop sent ~60/s, E.7) */
static DWORD g_pwr_n, g_pwr_wp;
static ULONGLONG g_pwr_since;
static void power_summary(int force)
{
    ULONGLONG now = GetTickCount64();
    SYSTEM_POWER_STATUS ps;
    if (!g_pwr_n || (!force && now - g_pwr_since < 10000)) return;
    zmem(&ps, sizeof ps); GetSystemPowerStatus(&ps);
    lg(F_MAIN, "POWER %lu WM_POWERBROADCAST in %lu ms (last wParam 0x%lx); AC %u battery flag 0x%x %u%% life %ld s",
       g_pwr_n, (DWORD)(now - g_pwr_since), g_pwr_wp, ps.ACLineStatus, ps.BatteryFlag, ps.BatteryLifePercent,
       (LONG)ps.BatteryLifeTime);
    g_pwr_n = 0; g_pwr_since = now;
}

static void enable_priv(const WCHAR *name)
{
    HANDLE tok; TOKEN_PRIVILEGES tp;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) return;
    tp.PrivilegeCount = 1; tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueW(NULL, name, &tp.Privileges[0].Luid)) AdjustTokenPrivileges(tok, FALSE, &tp, 0, NULL, NULL);
    CloseHandle(tok);
}

typedef struct { char *b; int n; int full; } ENUMCTX;
static BOOL CALLBACK enum_wnd(HWND w, LPARAM lp)
{
    ENUMCTX *c = (ENUMCTX *)lp;
    WCHAR cls[64], t[96]; DWORD pid = 0; RECT r; int hung;
    cls[0] = t[0] = 0; r.left = r.top = r.right = r.bottom = 0;
    if (!IsWindowVisible(w)) return TRUE;
    hung = IsHungAppWindow(w);
    if (hung) {
        WCHAR gc[16]; DWORD hp = 0, ht = GetWindowThreadProcessId(w, &hp);
        gc[0] = 0; GetClassNameW(w, gc, 16);
        if (ht && hp != GetCurrentProcessId() && lstrcmpW(gc, L"Ghost")) hung_mark(w, ht, hp);   /* Ghost = DWM copy */
    }
    if (!hung && !c->full) return TRUE;
    GetClassNameW(w, cls, 64); wtitle(w, t, 96); GetWindowThreadProcessId(w, &pid); GetWindowRect(w, &r);
    c->n = ap(c->b, c->n, "   %swnd %p pid %lu [%S] '%S' (%ld,%ld)-(%ld,%ld)\r\n", hung ? "HUNG " : "", w, pid, cls, t,
              r.left, r.top, r.right, r.bottom);
    return TRUE;
}

static BOOL CALLBACK enum_mon(HMONITOR m, HDC dc, LPRECT rc, LPARAM lp)
{
    ENUMCTX *c = (ENUMCTX *)lp;
    MONITORINFOEXW mi;
    (void)dc; (void)rc;
    zmem(&mi, sizeof mi); mi.cbSize = sizeof mi;
    GetMonitorInfoW(m, (MONITORINFO *)&mi);
    c->n = ap(c->b, c->n, "   monitor %S (%ld,%ld)-(%ld,%ld) work (%ld,%ld)-(%ld,%ld) flags %lx\r\n", mi.szDevice,
              mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom,
              mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom, mi.dwFlags);
    return TRUE;
}

static int display_state(char *b, int n)
{
    HDC dc = GetDC(NULL);
    DISPLAY_DEVICEW dd, md;
    DEVMODEW dm;
    DWORD i, j;
    BOOL comp = FALSE;
    ENUMCTX c;
    HDESK in;
    WCHAR dn[64];
    dn[0] = 0;
    in = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (in) { DWORD l; GetUserObjectInformationW(in, UOI_NAME, dn, sizeof dn, &l); CloseDesktop(in); }
    if (g_dwmce) g_dwmce(&comp);
    n = ap(b, n, "   input desktop '%S' dwm composition %d\r\n", dn, comp);
    n = ap(b, n, "   metrics: screen %dx%d virtual %d,%d %dx%d monitors %d\r\n", GetSystemMetrics(SM_CXSCREEN),
           GetSystemMetrics(SM_CYSCREEN), GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
           GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN), GetSystemMetrics(SM_CMONITORS));
    if (dc) {
        n = ap(b, n, "   dc: HORZRES %d VERTRES %d DESKTOPHORZRES %d DESKTOPVERTRES %d LOGPIXELS %d/%d VREFRESH %d BPP %d\r\n",
               GetDeviceCaps(dc, HORZRES), GetDeviceCaps(dc, VERTRES), GetDeviceCaps(dc, DESKTOPHORZRES),
               GetDeviceCaps(dc, DESKTOPVERTRES), GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY),
               GetDeviceCaps(dc, VREFRESH), GetDeviceCaps(dc, BITSPIXEL));
        ReleaseDC(NULL, dc);
    }
    for (i = 0; i < 16; i++) {
        zmem(&dd, sizeof dd); dd.cb = sizeof dd;
        if (!EnumDisplayDevicesW(NULL, i, &dd, 0)) break;
        n = ap(b, n, "   adapter %S '%S' flags %lx id %S\r\n", dd.DeviceName, dd.DeviceString, dd.StateFlags, dd.DeviceID);
        zmem(&dm, sizeof dm); dm.dmSize = sizeof dm;
        if (EnumDisplaySettingsExW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &dm, 0))
            n = ap(b, n, "      current %lux%lu %lubpp %luHz pos %ld,%ld orient %lu\r\n", dm.dmPelsWidth, dm.dmPelsHeight,
                   dm.dmBitsPerPel, dm.dmDisplayFrequency, dm.dmPosition.x, dm.dmPosition.y, dm.dmDisplayOrientation);
        zmem(&dm, sizeof dm); dm.dmSize = sizeof dm;
        if (EnumDisplaySettingsExW(dd.DeviceName, ENUM_REGISTRY_SETTINGS, &dm, 0))
            n = ap(b, n, "      registry %lux%lu %lubpp %luHz\r\n", dm.dmPelsWidth, dm.dmPelsHeight, dm.dmBitsPerPel, dm.dmDisplayFrequency);
        for (j = 0; j < 4; j++) {
            zmem(&md, sizeof md); md.cb = sizeof md;
            if (!EnumDisplayDevicesW(dd.DeviceName, j, &md, 0)) break;
            n = ap(b, n, "      monitor %S '%S' flags %lx id %S\r\n", md.DeviceName, md.DeviceString, md.StateFlags, md.DeviceID);
        }
    }
    c.b = b; c.n = n; c.full = 0;
    EnumDisplayMonitors(NULL, NULL, enum_mon, (LPARAM)&c);
    return c.n;
}

static void list_modes(void)
{
    DISPLAY_DEVICEW dd; DEVMODEW dm; DWORD i, k;
    for (i = 0; i < 8; i++) {
        zmem(&dd, sizeof dd); dd.cb = sizeof dd;
        if (!EnumDisplayDevicesW(NULL, i, &dd, 0)) break;
        if (!(dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
        for (k = 0; k < 200; k++) {
            zmem(&dm, sizeof dm); dm.dmSize = sizeof dm;
            if (!EnumDisplaySettingsExW(dd.DeviceName, k, &dm, 0)) break;
            lg(F_MAIN, "   mode %S #%lu %lux%lu %lubpp %luHz", dd.DeviceName, k, dm.dmPelsWidth, dm.dmPelsHeight, dm.dmBitsPerPel, dm.dmDisplayFrequency);
        }
    }
}

static void user_tick(void)
{
    static char b[sizeof g_last];
    int n = 0;
    DWORD now = (DWORD)(GetTickCount64() / 1000);
    int full = now - g_lastfull >= 60;
    HWND fg = GetForegroundWindow();
    ENUMCTX c;
    n = display_state(b, n);
    if (fg) {
        WCHAR cls[64], t[96]; DWORD pid = 0; RECT r;
        cls[0] = t[0] = 0; r.left = r.top = r.right = r.bottom = 0;
        GetClassNameW(fg, cls, 64); wtitle(fg, t, 96); GetWindowThreadProcessId(fg, &pid); GetWindowRect(fg, &r);
        n = ap(b, n, "   foreground %p pid %lu [%S] '%S' (%ld,%ld)-(%ld,%ld) hung %d\r\n", fg, pid, cls, t,
               r.left, r.top, r.right, r.bottom, IsHungAppWindow(fg));
    }
    c.b = b; c.n = n; c.full = full;
    EnumWindows(enum_wnd, (LPARAM)&c);
    n = c.n;
    b[n] = 0;
    {
        static ULONGLONG lastcpu;
        ULONGLONG t = GetTickCount64();
        hung_process();
        power_summary(0);
        if (!lastcpu) lastcpu = t;
        else if (t - lastcpu >= 30000) { cpu_top(); lastcpu = t; }
    }
    if (full || lstrcmpA(b, g_last)) {
        POINT p, pp;
        GetCursorPos(&p); pp = p; GetPhysicalCursorPos(&pp);
        lg(F_MAIN, "STATE%s cursor %ld,%ld physical %ld,%ld", full ? " (periodic)" : " (changed)", p.x, p.y, pp.x, pp.y);
        EnterCriticalSection(&g_cs); wr(F_MAIN, b, n); flushf(F_MAIN); LeaveCriticalSection(&g_cs);
        lstrcpyA(g_last, b);
        if (full) g_lastfull = now;
    }
}

static LRESULT CALLBACK mouse_ll(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION && (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_LBUTTONUP)) {
        MSLLHOOKSTRUCT *m = (MSLLHOOKSTRUCT *)lp;
        HWND w = WindowFromPoint(m->pt), top = w ? GetAncestor(w, GA_ROOT) : NULL;
        WCHAR cls[64], t[96]; DWORD pid = 0; RECT r;
        cls[0] = t[0] = 0; r.left = r.top = r.right = r.bottom = 0;
        if (top) { GetClassNameW(top, cls, 64); wtitle(top, t, 96); GetWindowThreadProcessId(top, &pid); GetWindowRect(top, &r); }
        lg(F_MAIN, "MOUSE %s at %ld,%ld -> wnd %p [%S] '%S' pid %lu rect (%ld,%ld)-(%ld,%ld) hung %d",
           wp == WM_LBUTTONDOWN ? "L-down" : wp == WM_RBUTTONDOWN ? "R-down" : "L-up", m->pt.x, m->pt.y, top, cls, t, pid,
           r.left, r.top, r.right, r.bottom, top ? IsHungAppWindow(top) : 0);
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

#define HK_RESTART 0x5F5
static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_TIMER: user_tick(); return 0;
    case WM_DISPLAYCHANGE: lg(F_MAIN, "EVENT WM_DISPLAYCHANGE %lux%lu %lubpp", (DWORD)LOWORD(lp), (DWORD)HIWORD(lp), (DWORD)wp); list_modes(); user_tick(); break;
    case WM_SETTINGCHANGE: lg(F_MAIN, "EVENT WM_SETTINGCHANGE action %lu area '%S'", (DWORD)wp, lp ? (WCHAR *)lp : L""); break;
    case 0x031E: lg(F_MAIN, "EVENT WM_DWMCOMPOSITIONCHANGED"); user_tick(); break;
    case WM_THEMECHANGED: lg(F_MAIN, "EVENT WM_THEMECHANGED"); break;
    case WM_DEVICECHANGE: lg(F_MAIN, "EVENT WM_DEVICECHANGE 0x%lx", (DWORD)wp); break;
    case WM_POWERBROADCAST:
        if (!g_pwr_n && GetTickCount64() - g_pwr_since >= 10000) { g_pwr_since = GetTickCount64(); lg(F_MAIN, "EVENT WM_POWERBROADCAST 0x%lx (further ones are counted)", (DWORD)wp); }
        g_pwr_n++; g_pwr_wp = (DWORD)wp; break;
    case WM_QUERYENDSESSION: lg(F_MAIN, "EVENT WM_QUERYENDSESSION 0x%lx", (DWORD)lp); return TRUE;
    case WM_ENDSESSION: power_summary(1); lg(F_MAIN, "EVENT WM_ENDSESSION %lu", (DWORD)wp); break;
    case WM_HOTKEY:            /* N18 F.8: Alt+F5 = forced restart (no keyboard logging: only this one registered hotkey) */
        if (wp == HK_RESTART) {
            lg(F_MAIN, "HOTKEY Alt+F5 -> forced restart");
            EnterCriticalSection(&g_cs); flushf(F_MAIN); LeaveCriticalSection(&g_cs);
            enable_priv(L"SeShutdownPrivilege");
            if (!InitiateSystemShutdownExW(NULL, NULL, 0, TRUE, TRUE, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED))
                lg(F_MAIN, "HOTKEY restart failed %lu", GetLastError());
        }
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void user_main(DWORD sid)
{
    WNDCLASSW wc; HWND h; MSG msg; HMODULE dwm, u32 = GetModuleHandleW(L"user32.dll");
    char b[4096]; int n;
    g_igwt = (IGWT)GetProcAddress(u32, "InternalGetWindowText");
    dwm = LoadLibraryW(L"dwmapi.dll");
    if (dwm) *(FARPROC *)&g_dwmce = GetProcAddress(dwm, "DwmIsCompositionEnabled");
    g_nqsi = (NQSI_T)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    g_nqit = (NQIT_T)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread");
    enable_priv(L"SeDebugPrivilege");
    drv_load();
    lg(F_MAIN, "==== w10klog helper start, session %lu pid %lu", sid, GetCurrentProcessId());
    n = display_state(b, 0); b[n] = 0;
    lg(F_MAIN, "STATE as seen by a DPI-unaware process:");
    EnterCriticalSection(&g_cs); wr(F_MAIN, b, n); flushf(F_MAIN); LeaveCriticalSection(&g_cs);
    SetProcessDPIAware();
    lg(F_MAIN, "SetProcessDPIAware done; display modes:");
    list_modes();
    CreateThread(NULL, 0, dbwin_thread, (LPVOID)(INT_PTR)F_DBW, 0, NULL);
    CreateThread(NULL, 0, dbwin_flush_thread, NULL, 0, NULL);
    zmem(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc; wc.hInstance = GetModuleHandleW(NULL); wc.lpszClassName = L"W10KLogHelper";
    RegisterClassW(&wc);
    h = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"w10klog", WS_POPUP, 0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
    if (!h) lg(F_MAIN, "helper window failed %lu", GetLastError());
    if (!SetWindowsHookExW(WH_MOUSE_LL, mouse_ll, wc.hInstance, 0)) lg(F_MAIN, "mouse hook failed %lu", GetLastError());
    if (!RegisterHotKey(h, HK_RESTART, MOD_ALT | 0x4000 /* MOD_NOREPEAT */, VK_F5)) lg(F_MAIN, "Alt+F5 hotkey failed %lu", GetLastError());
    else lg(F_MAIN, "Alt+F5 hotkey registered (forced restart)");
    SetTimer(h, 1, 3000, NULL);
    cpu_top();                 /* baseline for the per-thread CPU deltas */
    user_tick();
    while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    lg(F_MAIN, "==== helper end");
}

/* ---------------------------------------------------------------- service plumbing */
static DWORD WINAPI ctl(DWORD c, DWORD type, LPVOID data, LPVOID ctx)
{
    (void)ctx;
    switch (c) {
    case SERVICE_CONTROL_STOP:
    case SERVICE_CONTROL_SHUTDOWN:
    case SERVICE_CONTROL_PRESHUTDOWN:
        lg(F_MAIN, "SCM control %lu (%s)", c, c == SERVICE_CONTROL_STOP ? "stop" : "shutdown");
        g_st.dwCurrentState = SERVICE_STOP_PENDING; g_st.dwWaitHint = 60000; g_st.dwCheckPoint++;
        SetServiceStatus(g_ss, &g_st);
        SetEvent(g_stop);
        return NO_ERROR;
    case SERVICE_CONTROL_SESSIONCHANGE: {
        static const char *ev[] = { "?", "CONSOLE_CONNECT", "CONSOLE_DISCONNECT", "REMOTE_CONNECT", "REMOTE_DISCONNECT",
                                    "LOGON", "LOGOFF", "LOCK", "UNLOCK", "REMOTE_CONTROL", "CREATE", "TERMINATE" };
        DWORD s = data ? ((WTSSESSION_NOTIFICATION *)data)->dwSessionId : 0;
        lg(F_MAIN, "SESSION %s session %lu", type < 12 ? ev[type] : "?", s);
        return NO_ERROR; }
    case SERVICE_CONTROL_INTERROGATE: return NO_ERROR;
    }
    return ERROR_CALL_NOT_IMPLEMENTED;
}

static void WINAPI svc_main(DWORD argc, LPWSTR *argv)
{
    (void)argc; (void)argv;
    g_ss = RegisterServiceCtrlHandlerExW(L"w10klog", ctl, NULL);
    zmem(&g_st, sizeof g_st);
    g_st.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_st.dwCurrentState = SERVICE_RUNNING;
    g_st.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN | SERVICE_ACCEPT_PRESHUTDOWN | SERVICE_ACCEPT_SESSIONCHANGE;
    SetServiceStatus(g_ss, &g_st);
    worker();
    g_st.dwCurrentState = SERVICE_STOPPED; g_st.dwCheckPoint = 0; g_st.dwWaitHint = 0;
    SetServiceStatus(g_ss, &g_st);
}

static BOOL WINAPI on_ctrlc(DWORD t) { (void)t; SetEvent(g_stop); return TRUE; }

void wl_main(void)
{
    int argc = 0, i;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    SYSTEMTIME t;
    InitializeCriticalSection(&g_cs);
    g_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    GetModuleFileNameW(NULL, g_exe, MAX_PATH);
    GetWindowsDirectoryW(g_win, MAX_PATH);
    if (argc >= 2 && !lstrcmpiW(argv[1], L"-hangtest")) {                  /* test target: a window whose thread sleeps */
        HWND w = CreateWindowExW(0, L"STATIC", L"w10klog hang test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 120,
                                 NULL, NULL, GetModuleHandleW(NULL), NULL);
        MSG m; DWORD t0 = GetTickCount();
        while (GetTickCount() - t0 < 1500) { if (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m); else Sleep(10); }
        (void)w;
        Sleep(60000);
        ExitProcess(0);
    }
    if (argc >= 5 && !lstrcmpiW(argv[1], L"-user")) {                     /* helper: -user <sid> <dir> <mirror|-> */
        DWORD sid = 0; WCHAR *q;
        for (q = argv[2]; *q >= L'0' && *q <= L'9'; q++) sid = sid * 10 + (*q - L'0');
        g_user = 1;
        lstrcpynW(g_dir, argv[3], MAX_PATH);
        if (lstrcmpW(argv[4], L"-")) lstrcpynW(g_mdir, argv[4], MAX_PATH);
        wsprintfW(g_fn[F_MAIN], L"user-s%lu.log", sid);
        wsprintfW(g_fn[F_SNAP], L"user-s%lu.log", sid);
        wsprintfW(g_fn[F_DBW], L"dbwin-s%lu.log", sid);
        open_all(0, g_dir);
        if (g_mdir[0]) open_all(1, g_mdir);
        user_main(sid);
        ExitProcess(0);
    }
    lstrcpyW(g_fn[F_MAIN], L"main.log"); lstrcpyW(g_fn[F_SNAP], L"snap.log"); lstrcpyW(g_fn[F_DBW], L"dbwin0.log");
    GetLocalTime(&t);
    if (argc >= 3 && !lstrcmpiW(argv[1], L"-dir")) {                       /* console test run */
        wsprintfW(g_dir, L"%s\\boot-%04u%02u%02u-%02u%02u%02u", argv[2], t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        mkdirs(g_dir); open_all(0, g_dir);
        SetConsoleCtrlHandler(on_ctrlc, TRUE);
        g_mdir[0] = L'*';      /* no mirror in test mode */
        g_mdir[1] = 0;
        worker();
        ExitProcess(0);
    }
    wsprintfW(g_dir, L"%c:\\W10KLogs\\boot-%04u%02u%02u-%02u%02u%02u", g_win[0], t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    mkdirs(g_dir);
    open_all(0, g_dir);
    {
        SERVICE_TABLE_ENTRYW st[2];
        st[0].lpServiceName = L"w10klog"; st[0].lpServiceProc = svc_main;
        st[1].lpServiceName = NULL; st[1].lpServiceProc = NULL;
        if (!StartServiceCtrlDispatcherW(st)) { lg(F_MAIN, "not started by SCM (%lu): running in place", GetLastError()); worker(); }
    }
    ExitProcess(0);
}
