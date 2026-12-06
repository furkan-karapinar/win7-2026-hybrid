/* stk.exe <pid> <rounds> <interval_ms> <out.txt> : periodically suspends every thread of <pid>, walks its stack with
   dbghelp (exports only, no symbol server) and writes module!symbol+off frames. Used to see where explorer's UI thread
   waits while a restored window keeps its stale layout (N18 F.4). Claude, 2026-12-05.
   Build: cl /O1 stk.c dbghelp.lib psapi.lib */
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>

static void frame(FILE *f, HANDLE hp, DWORD64 a)
{
    char buf[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *si = (SYMBOL_INFO *)buf;
    DWORD64 disp = 0, mb = SymGetModuleBase64(hp, a);
    char mod[MAX_PATH] = "?";
    if (mb) {
        char *p;
        GetModuleBaseNameA(hp, (HMODULE)mb, mod, sizeof(mod));
        if ((p = strrchr(mod, '.'))) *p = 0;
    }
    si->SizeOfStruct = sizeof(SYMBOL_INFO); si->MaxNameLen = 255;
    if (SymFromAddr(hp, a, &disp, si)) fprintf(f, "    %s!%s+%llx (rva %llx)\n", mod, si->Name, disp, a - mb);
    else fprintf(f, "    %s+%llx\n", mod, a - mb);
}

int main(int argc, char **argv)
{
    DWORD pid, rounds, iv, r;
    HANDLE hp;
    FILE *f;
    if (argc < 5) return 1;
    pid = strtoul(argv[1], 0, 0); rounds = strtoul(argv[2], 0, 0); iv = strtoul(argv[3], 0, 0);
    f = fopen(argv[4], "w");
    if (!f) return 2;
    hp = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!hp) { fprintf(f, "OpenProcess %lu\n", GetLastError()); return 3; }
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_EXACT_SYMBOLS);
    SymInitialize(hp, NULL, TRUE);
    for (r = 0; r < rounds; r++) {
        HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 te = {sizeof(te)};
        SymRefreshModuleList(hp);
        fprintf(f, "=== round %lu t=%lu\n", r, GetTickCount());
        for (BOOL ok = Thread32First(sn, &te); ok; ok = Thread32Next(sn, &te)) {
            HANDLE ht;
            CONTEXT c;
            STACKFRAME64 sf;
            int n;
            if (te.th32OwnerProcessID != pid) continue;
            ht = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
            if (!ht) continue;
            if (SuspendThread(ht) == (DWORD)-1) { CloseHandle(ht); continue; }
            ZeroMemory(&c, sizeof(c)); c.ContextFlags = CONTEXT_FULL;
            if (GetThreadContext(ht, &c)) {
                fprintf(f, "  tid %lu\n", te.th32ThreadID);
                ZeroMemory(&sf, sizeof(sf));
                sf.AddrPC.Offset = c.Rip; sf.AddrPC.Mode = AddrModeFlat;
                sf.AddrFrame.Offset = c.Rbp; sf.AddrFrame.Mode = AddrModeFlat;
                sf.AddrStack.Offset = c.Rsp; sf.AddrStack.Mode = AddrModeFlat;
                for (n = 0; n < 40; n++) {
                    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, hp, ht, &sf, &c, NULL, SymFunctionTableAccess64,
                                     SymGetModuleBase64, NULL) || !sf.AddrPC.Offset) break;
                    frame(f, hp, sf.AddrPC.Offset);
                }
            }
            ResumeThread(ht);
            CloseHandle(ht);
        }
        CloseHandle(sn);
        fflush(f);
        if (r + 1 < rounds) Sleep(iv);
    }
    fclose(f);
    return 0;
}
