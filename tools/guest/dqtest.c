/* dqtest.exe : DevCreateObjectQuery smoke test (19041 NetSetupSvc throws when it fails -> service stuck START_PENDING).
   Claude, 2026-12-05 (N18 E.9b). Build: cl /O1 dqtest.c cfgmgr32.lib */
#include <windows.h>
#include <devquery.h>
#include <stdio.h>
static volatile LONG n, done;
static void WINAPI cb(HDEVQUERY q, PVOID ctx, const DEV_QUERY_RESULT_ACTION_DATA *a)
{
    if (a->Action == DevQueryResultStateChange) { printf("  state %d\n", a->Data.State); if (a->Data.State != DevQueryStateInitialized) done = 1; }
    else if (a->Action == DevQueryResultAdd) InterlockedIncrement(&n);
}
int main(int argc, char **argv)
{
    int types[] = { DevObjectTypeDevice, DevObjectTypeDeviceInterface };
    for (int i = 0; i < 2; i++) {
        HDEVQUERY q = 0; n = 0; done = 0;
        HRESULT hr = DevCreateObjectQuery(types[i], DevQueryFlagUpdateResults, 0, NULL, 0, NULL, cb, NULL, &q);
        printf("type %d: DevCreateObjectQuery hr=0x%08lx\n", types[i], (unsigned long)hr);
        for (int t = 0; t < 50 && SUCCEEDED(hr) && !done; t++) Sleep(100);
        printf("  results %ld\n", n);
        if (q) DevCloseObjectQuery(q);
    }
    return 0;
}
