/* cputime.exe <pid> <seconds> <out.txt> : CPU time a process used over <seconds> (GetProcessTimes), as % of one core.
   Claude, 2026-12-06 (N18 F.4: cost of the dwmtrans DirtySprite flush). Build: cl /O1 cputime.c */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static ULONG64 ft(FILETIME f) { return ((ULONG64)f.dwHighDateTime << 32) | f.dwLowDateTime; }

int main(int argc, char **argv)
{
    FILETIME c, e, k0, u0, k1, u1;
    DWORD pid, sec;
    HANDLE h;
    FILE *f;
    if (argc < 4) return 1;
    pid = strtoul(argv[1], 0, 0); sec = strtoul(argv[2], 0, 0);
    f = fopen(argv[3], "w");
    if (!f) return 2;
    h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h || !GetProcessTimes(h, &c, &e, &k0, &u0)) { fprintf(f, "open/times failed %lu\n", GetLastError()); return 3; }
    Sleep(sec * 1000);
    GetProcessTimes(h, &c, &e, &k1, &u1);
    fprintf(f, "pid %lu over %lu s: kernel %.1f ms user %.1f ms = %.2f%% of one core\n", pid, sec,
            (ft(k1) - ft(k0)) / 1e4, (ft(u1) - ft(u0)) / 1e4,
            ((ft(k1) - ft(k0)) + (ft(u1) - ft(u0))) / 1e5 / sec);
    fclose(f);
    return 0;
}
