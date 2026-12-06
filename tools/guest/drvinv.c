/* drvinv: kernel driver inventory for the 19041-kernel / Win7-userland guest (N18 Faz D, sürücü uyumluluğu).
 * Part 1 "mod": every loaded kernel module (EnumDeviceDrivers) with its file version.
 * Part 2 "svc": every driver service (SERVICE_DRIVER) with start type, state, Win32/service exit code, image path, version.
 * usage: drvinv > out.txt   (x64 build, run as SYSTEM by the agent; guest PowerShell is unusable). */
#include <windows.h>
#include <psapi.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <stdio.h>
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "advapi32.lib")

static void ver(const WCHAR *path, WCHAR *out)
{
    DWORD h, n = GetFileVersionInfoSizeW(path, &h); VS_FIXEDFILEINFO *fi; UINT l; void *b;
    wcscpy(out, L"-");
    if (!n || !(b = malloc(n))) return;
    if (GetFileVersionInfoW(path, 0, n, b) && VerQueryValueW(b, L"\\", (void **)&fi, &l))
        swprintf(out, 32, L"%u.%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
                 HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
    free(b);
}

/* \SystemRoot\..., \??\C:\..., system32\... -> Win32 path */
static void fix(const WCHAR *in, WCHAR *out)
{
    WCHAR win[MAX_PATH]; GetWindowsDirectoryW(win, MAX_PATH);
    if (!_wcsnicmp(in, L"\\SystemRoot\\", 12)) swprintf(out, MAX_PATH, L"%s\\%s", win, in + 12);
    else if (!_wcsnicmp(in, L"\\??\\", 4)) wcscpy(out, in + 4);
    else if (!_wcsnicmp(in, L"\\Windows\\", 9)) swprintf(out, MAX_PATH, L"%s\\%s", win, in + 9);
    else if (in[0] && in[1] != L':') swprintf(out, MAX_PATH, L"%s\\%s", win, in);
    else wcscpy(out, in);
}

int wmain(void)
{
    LPVOID mods[1024]; DWORD need, i, n, cnt = 0, resume = 0; SC_HANDLE scm; BYTE *buf; WCHAR raw[MAX_PATH], p[MAX_PATH], v[32];
    static const char *st[] = { "?", "stopped", "start_pending", "stop_pending", "running", "cont", "pause_pending", "paused" };
    if (EnumDeviceDrivers(mods, sizeof(mods), &need))
        for (i = 0; i < need / sizeof(LPVOID); i++) {
            raw[0] = 0; GetDeviceDriverFileNameW(mods[i], raw, MAX_PATH);
            fix(raw, p); ver(p, v);
            wprintf(L"mod %p %s %s\n", mods[i], v, p);
        }
    scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (!scm) { printf("scm %lu\n", GetLastError()); return 1; }
    EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_DRIVER, SERVICE_STATE_ALL, NULL, 0, &need, &cnt, &resume, NULL);
    buf = malloc(need + 4096); resume = 0;
    if (!EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_DRIVER, SERVICE_STATE_ALL, buf, need + 4096, &need, &cnt, &resume, NULL)) {
        printf("enum %lu\n", GetLastError()); return 1;
    }
    for (i = 0; i < cnt; i++) {
        ENUM_SERVICE_STATUS_PROCESSW *e = (ENUM_SERVICE_STATUS_PROCESSW *)buf + i;
        SC_HANDLE s = OpenServiceW(scm, e->lpServiceName, SERVICE_QUERY_CONFIG);
        BYTE cb[8192]; QUERY_SERVICE_CONFIGW *c = (QUERY_SERVICE_CONFIGW *)cb; DWORD start = 9;
        raw[0] = 0;
        if (s && QueryServiceConfigW(s, c, sizeof(cb), &n)) { start = c->dwStartType; if (c->lpBinaryPathName) wcsncpy(raw, c->lpBinaryPathName, MAX_PATH - 1); }
        if (!raw[0]) swprintf(raw, MAX_PATH, L"system32\\drivers\\%s.sys", e->lpServiceName);
        fix(raw, p); ver(p, v);
        wprintf(L"svc %s start=%lu %S w32=%lu svc=%lu %s %s\n", e->lpServiceName, start,
                st[e->ServiceStatusProcess.dwCurrentState & 7], e->ServiceStatusProcess.dwWin32ExitCode,
                e->ServiceStatusProcess.dwServiceSpecificExitCode, v, p);
        if (s) CloseServiceHandle(s);
    }
    {   /* Part 3 "dev": every present devnode with its PnP status / problem code, service and hardware id */
        HDEVINFO h = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
        SP_DEVINFO_DATA dd; dd.cbSize = sizeof(dd);
        for (i = 0; h != INVALID_HANDLE_VALUE && SetupDiEnumDeviceInfo(h, i, &dd); i++) {
            ULONG stt = 0, prob = 0; WCHAR svc[64] = L"-", hw[256] = L"-", desc[128] = L"-", id[256] = L"-";
            CM_Get_DevNode_Status(&stt, &prob, dd.DevInst, 0);
            SetupDiGetDeviceRegistryPropertyW(h, &dd, SPDRP_SERVICE, NULL, (BYTE *)svc, sizeof(svc), NULL);
            SetupDiGetDeviceRegistryPropertyW(h, &dd, SPDRP_HARDWAREID, NULL, (BYTE *)hw, sizeof(hw), NULL);
            SetupDiGetDeviceRegistryPropertyW(h, &dd, SPDRP_DEVICEDESC, NULL, (BYTE *)desc, sizeof(desc), NULL);
            CM_Get_Device_IDW(dd.DevInst, id, 256, 0);
            wprintf(L"dev prob=%lu st=%08lx svc=%s id=%s hw=%s desc=%s\n", prob, stt, svc, id, hw, desc);
        }
    }
    return 0;
}
