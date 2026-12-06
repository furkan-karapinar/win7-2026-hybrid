/* trigrt.exe <service> : re-apply a service's trigger info through the SCM API (QueryServiceConfig2 ->
   ChangeServiceConfig2) so the running SCM registers triggers that were restored with reg import.
   Claude, 2026-12-05 (N18 E.9c). Build: cl /O1 trigrt.c advapi32.lib */
#include <windows.h>
#include <stdio.h>

int wmain(int argc, wchar_t **argv)
{
    if (argc < 2) { printf("usage: trigrt <service>\n"); return 2; }
    SC_HANDLE m = OpenSCManagerW(0, 0, SC_MANAGER_CONNECT);
    SC_HANDLE s = m ? OpenServiceW(m, argv[1], SERVICE_QUERY_CONFIG | SERVICE_CHANGE_CONFIG) : 0;
    if (!s) { printf("open failed %lu\n", GetLastError()); return 1; }
    static BYTE buf[65536]; DWORD need = 0;
    if (!QueryServiceConfig2W(s, SERVICE_CONFIG_TRIGGER_INFO, buf, sizeof buf, &need)) {
        printf("query failed %lu\n", GetLastError()); return 1;
    }
    SERVICE_TRIGGER_INFO *ti = (SERVICE_TRIGGER_INFO *)buf;
    printf("%lu triggers\n", ti->cTriggers);
    SERVICE_TRIGGER_INFO none = {0};
    if (!ChangeServiceConfig2W(s, SERVICE_CONFIG_TRIGGER_INFO, &none)) printf("clear failed %lu\n", GetLastError());
    if (!ChangeServiceConfig2W(s, SERVICE_CONFIG_TRIGGER_INFO, ti)) {
        printf("set all failed %lu; retrying without network-endpoint (RPC) triggers\n", GetLastError());
        DWORD n = 0;
        for (DWORD i = 0; i < ti->cTriggers; i++)
            if (ti->pTriggers[i].dwTriggerType != SERVICE_TRIGGER_TYPE_NETWORK_ENDPOINT) ti->pTriggers[n++] = ti->pTriggers[i];
        ti->cTriggers = n;
        if (!ChangeServiceConfig2W(s, SERVICE_CONFIG_TRIGGER_INFO, ti)) { printf("set failed %lu\n", GetLastError()); return 1; }
        printf("%lu triggers kept\n", n);
        return 0;
    }
    printf("triggers re-applied\n");
    return 0;
}
