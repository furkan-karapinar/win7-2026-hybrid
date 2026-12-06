// dbgmini <pid> <seconds>: attach (Win32 debug API), log first-chance exceptions with module+offset stacks, detach.
// dbgmini a <secs> <pid> <module> <rva>... : attach to a running process and set int3s at module+rva (N18 F.2).
// Leaves the target running (DebugSetProcessKillOnExit FALSE + DebugActiveProcessStop). Claude, N18 E.9d.
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <tlhelp32.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "psapi.lib")
static HANDLE hp;
static DWORD64 bpaddr[32]; static BYTE bporig[32]; static int nbp; static int pend[1024];
static DWORD64 rbaddr[64]; static BYTE rborig[64]; static DWORD rbtid[64]; static DWORD64 rbfrom[64]; static int nrb;   // one-shot return breakpoints (log rax)
static void modof(DWORD64 a, char *out, size_t n) {
    HMODULE mods[1024]; DWORD cb;
    if (EnumProcessModulesEx(hp, mods, sizeof mods, &cb, LIST_MODULES_ALL)) {
        for (DWORD i = 0; i < cb / sizeof(HMODULE); i++) {
            MODULEINFO mi;
            if (GetModuleInformation(hp, mods[i], &mi, sizeof mi) && a >= (DWORD64)mi.lpBaseOfDll &&
                a < (DWORD64)mi.lpBaseOfDll + mi.SizeOfImage) {
                char nm[MAX_PATH]; GetModuleBaseNameA(hp, mods[i], nm, sizeof nm);
                _snprintf(out, n, "%s+0x%llx", nm, a - (DWORD64)mi.lpBaseOfDll); return;
            }
        }
    }
    _snprintf(out, n, "0x%llx", a);
}
int main(int argc, char **argv) {
    DWORD pid = atoi(argv[1]); DWORD secs = argc > 2 ? atoi(argv[2]) : 30; int nexc = 0;
    if (argv[1][0] == 'a') { secs = atoi(argv[2]); pid = atoi(argv[3]); }
    else if (argv[1][0] == 'w') {   // dbgmini w <secs> <exe>: wait for a NEW process named <exe>, then attach
        static DWORD old[4096]; int no = 0; PROCESSENTRY32 pe; pe.dwSize = sizeof pe;
        HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        for (BOOL ok = Process32First(sn, &pe); ok && no < 4096; ok = Process32Next(sn, &pe)) old[no++] = pe.th32ProcessID;
        CloseHandle(sn); pid = 0; DWORD tw = GetTickCount();
        while (!pid && GetTickCount() - tw < 60000) {
            sn = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            for (BOOL ok = Process32First(sn, &pe); ok; ok = Process32Next(sn, &pe)) {
                if (_stricmp(pe.szExeFile, argv[3])) continue;
                if (getenv("DBGMINI_PARENT") && pe.th32ParentProcessID != (DWORD)atoi(getenv("DBGMINI_PARENT"))) continue;
                int seen = 0; for (int i = 0; i < no; i++) if (old[i] == pe.th32ProcessID) seen = 1;
                if (!seen) { pid = pe.th32ProcessID; break; }
            }
            CloseHandle(sn);
        }
        if (!pid) { printf("no new process\n"); return 1; }
    }
    if (!DebugActiveProcess(pid)) { printf("attach failed %lu\n", GetLastError()); return 1; }
    DebugSetProcessKillOnExit(FALSE);
    DWORD t0 = GetTickCount(); DEBUG_EVENT e; int syminit = 0;
    printf("attached %lu\n", pid); fflush(stdout);
    while (GetTickCount() - t0 < secs * 1000) {
        if (!WaitForDebugEvent(&e, 500)) continue;
        DWORD cont = DBG_CONTINUE;
        if (e.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) {
            hp = e.u.CreateProcessInfo.hProcess;
            if (e.u.CreateProcessInfo.hFile) CloseHandle(e.u.CreateProcessInfo.hFile);
        } else if (e.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT) {
            if (e.u.LoadDll.hFile) {
                char nm[MAX_PATH] = ""; GetFinalPathNameByHandleA(e.u.LoadDll.hFile, nm, sizeof nm, 0);
                if (argv[1][0] == 'w' || (argv[1][0] != 'a' && GetTickCount() - t0 > 1500)) printf("load %p %s\n", e.u.LoadDll.lpBaseOfDll, nm);
                CloseHandle(e.u.LoadDll.hFile);
                // dbgmini w <secs> <exe> <module> <rva>... : int3 at module+rva once the module loads
                if ((argv[1][0] == 'w' || argv[1][0] == 'a') && argc > 5 && StrStrIA(nm, argv[4]) && !nbp) {
                    for (int i = 5; i < argc && nbp < 32; i++) {
                        DWORD64 a = (DWORD64)e.u.LoadDll.lpBaseOfDll + strtoull(argv[i], NULL, 16);
                        BYTE cc = 0xCC; SIZE_T w;
                        if (ReadProcessMemory(hp, (void *)a, &bporig[nbp], 1, &w) && WriteProcessMemory(hp, (void *)a, &cc, 1, &w)) {
                            FlushInstructionCache(hp, (void *)a, 1); bpaddr[nbp++] = a;
                        } else printf("bp write failed %llx err=%lu\n", a, GetLastError());
                    }
                    printf("set %d breakpoints in %s\n", nbp, argv[4]);
                }
            }
        } else if (e.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) {
            printf("process exit code=%lx\n", e.u.ExitProcess.dwExitCode); fflush(stdout);
            ContinueDebugEvent(e.dwProcessId, e.dwThreadId, DBG_CONTINUE); break;
        } else if (e.dwDebugEventCode == UNLOAD_DLL_DEBUG_EVENT) {
            printf("unload %p\n", e.u.UnloadDll.lpBaseOfDll);
        } else if (e.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT) {
            char s[512] = ""; SIZE_T got = 0; DWORD n = e.u.DebugString.nDebugStringLength; if (n > 511) n = 511;
            if (!e.u.DebugString.fUnicode) { ReadProcessMemory(hp, e.u.DebugString.lpDebugStringData, s, n, &got); s[got] = 0; printf("dbgstr: %s\n", s); }
        } else if (e.dwDebugEventCode == EXCEPTION_DEBUG_EVENT) {
            EXCEPTION_RECORD *r = &e.u.Exception.ExceptionRecord;
            cont = DBG_EXCEPTION_NOT_HANDLED;
            if (r->ExceptionCode == EXCEPTION_BREAKPOINT || r->ExceptionCode == EXCEPTION_SINGLE_STEP) {
                int k = -1; for (int i = 0; i < nbp; i++) if (bpaddr[i] == (DWORD64)r->ExceptionAddress) k = i;
                HANDLE ht = OpenThread(THREAD_ALL_ACCESS, FALSE, e.dwThreadId);
                CONTEXT c = {0}; c.ContextFlags = CONTEXT_FULL;
                int rb = -1; for (int i = 0; i < nrb; i++) if (rbaddr[i] == (DWORD64)r->ExceptionAddress && rbtid[i] == e.dwThreadId) rb = i;
                if (r->ExceptionCode == EXCEPTION_BREAKPOINT && k < 0 && rb >= 0 && ht && GetThreadContext(ht, &c)) {
                    SIZE_T w; int still = 0;
                    printf("RET rva+%llx tid=%lu rax=%llx\n", rbfrom[rb], e.dwThreadId, c.Rax);
                    for (int i = 0; i < nrb; i++) if (i != rb && rbaddr[i] == rbaddr[rb]) still = 1;
                    if (!still) { WriteProcessMemory(hp, (void *)rbaddr[rb], &rborig[rb], 1, &w); FlushInstructionCache(hp, (void *)rbaddr[rb], 1); }
                    c.Rip--; SetThreadContext(ht, &c);
                    rbaddr[rb] = rbaddr[nrb - 1]; rborig[rb] = rborig[nrb - 1]; rbtid[rb] = rbtid[nrb - 1]; rbfrom[rb] = rbfrom[nrb - 1]; nrb--;
                    fflush(stdout); CloseHandle(ht); cont = DBG_CONTINUE; goto next;
                }
                if (r->ExceptionCode == EXCEPTION_BREAKPOINT && k >= 0 && ht && GetThreadContext(ht, &c)) {
                    DWORD64 ret = 0; SIZE_T w; ReadProcessMemory(hp, (void *)c.Rsp, &ret, 8, &w);
                    char rl[300]; modof(ret, rl, sizeof rl);
                    printf("BP rva+%llx tid=%lu ret=%s rcx=%llx rdx=%llx r8=%llx r9=%llx\n", (DWORD64)r->ExceptionAddress - bpaddr[0] + strtoull(argv[5], NULL, 16),
                           e.dwThreadId, rl, c.Rcx, c.Rdx, c.R8, c.R9);
                    DWORD64 regs[4] = {c.Rdx, c.R8, c.R9, c.Rcx};
                    for (int q = 0; q < 4; q++) {
                        WCHAR ws[128] = {0}; if (regs[q] > 0x10000 && ReadProcessMemory(hp, (void *)regs[q], ws, sizeof ws - 2, &w)) {
                            int ok = ws[0] >= 0x20 && ws[0] < 0x7f && ws[1] >= 0x20 && ws[1] < 0x7f;
                            if (ok) wprintf(L"   str[%d]=%.120s\n", q, ws);
                        }
                    }
                    if (getenv("DBGMINI_RET") && nrb < 64) {   // also stop once at the return address of this call
                        BYTE cc = 0xCC, ob = 0; int have = -1;
                        for (int i = 0; i < nrb; i++) if (rbaddr[i] == ret) have = i;
                        if (have >= 0) ob = rborig[have];
                        if (have >= 0 || (ReadProcessMemory(hp, (void *)ret, &ob, 1, &w) && WriteProcessMemory(hp, (void *)ret, &cc, 1, &w))) {
                            FlushInstructionCache(hp, (void *)ret, 1);
                            rbaddr[nrb] = ret; rborig[nrb] = ob; rbtid[nrb] = e.dwThreadId;
                            rbfrom[nrb++] = (DWORD64)r->ExceptionAddress - bpaddr[0] + strtoull(argv[5], NULL, 16);
                        }
                    }
                    WriteProcessMemory(hp, (void *)bpaddr[k], &bporig[k], 1, &w); FlushInstructionCache(hp, (void *)bpaddr[k], 1);
                    c.Rip--; c.EFlags |= 0x100; SetThreadContext(ht, &c); pend[e.dwThreadId & 1023] = k + 1;
                    fflush(stdout);
                } else if (r->ExceptionCode == EXCEPTION_SINGLE_STEP && pend[e.dwThreadId & 1023]) {
                    int j = pend[e.dwThreadId & 1023] - 1; pend[e.dwThreadId & 1023] = 0;
                    BYTE cc = 0xCC; SIZE_T w; WriteProcessMemory(hp, (void *)bpaddr[j], &cc, 1, &w); FlushInstructionCache(hp, (void *)bpaddr[j], 1);
                }
                if (ht) CloseHandle(ht);
                cont = DBG_CONTINUE; goto next;
            }
            if (r->ExceptionCode == 0x4000001F) { cont = DBG_CONTINUE; goto next; }
            if (!syminit) { SymSetOptions(SYMOPT_DEFERRED_LOADS); SymInitialize(hp, NULL, TRUE); syminit = 1; }
            char loc[300]; modof((DWORD64)r->ExceptionAddress, loc, sizeof loc);
            printf("\n== exc #%d code=%08lx first=%lu tid=%lu at %s nparams=%lu\n", ++nexc, r->ExceptionCode,
                   e.u.Exception.dwFirstChance, e.dwThreadId, loc, r->NumberParameters);
            for (DWORD i = 0; i < r->NumberParameters; i++) printf("  p[%lu]=%llx\n", i, (DWORD64)r->ExceptionInformation[i]);
            if (r->ExceptionCode == 0xE06D7363 && r->NumberParameters >= 3) {
                BYTE ob[64]; SIZE_T got = 0;
                ReadProcessMemory(hp, (void *)r->ExceptionInformation[1], ob, sizeof ob, &got);
                printf("  obj:"); for (SIZE_T i = 0; i < got; i++) printf("%s%02x", i % 16 ? "" : "\n   ", ob[i]); printf("\n");
                char ti[300]; modof((DWORD64)r->ExceptionInformation[2], ti, sizeof ti); printf("  throwinfo=%s\n", ti);
            }
            HANDLE ht = OpenThread(THREAD_ALL_ACCESS, FALSE, e.dwThreadId);
            CONTEXT c = {0}; c.ContextFlags = CONTEXT_FULL;
            if (ht && GetThreadContext(ht, &c)) {
                STACKFRAME64 f = {0};
                f.AddrPC.Offset = c.Rip; f.AddrPC.Mode = AddrModeFlat;
                f.AddrStack.Offset = c.Rsp; f.AddrStack.Mode = AddrModeFlat;
                f.AddrFrame.Offset = c.Rbp; f.AddrFrame.Mode = AddrModeFlat;
                for (int i = 0; i < 40; i++) {
                    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, hp, ht, &f, &c, NULL, SymFunctionTableAccess64,
                                     SymGetModuleBase64, NULL)) break;
                    if (!f.AddrPC.Offset) break;
                    modof(f.AddrPC.Offset, loc, sizeof loc); printf("  %02d %s\n", i, loc);
                }
            }
            if (ht) CloseHandle(ht);
            fflush(stdout);
        }
    next:
        ContinueDebugEvent(e.dwProcessId, e.dwThreadId, cont);
    }
    DebugActiveProcessStop(pid);
    printf("detached, %d exceptions\n", nexc);
    return 0;
}
