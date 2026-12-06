/* tstk.exe <pid> : print a user-mode stack of every thread of a process (export-level symbols).
   Claude, 2026-12-05 (N18 E.9b) - used to see where NetSetupSvc's ServiceMain hangs without kd.
   Build: cl /O1 tstk.c dbghelp.lib */
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    DWORD pid = argc > 1 ? strtoul(argv[1], 0, 0) : 0;
    HANDLE tok; TOKEN_PRIVILEGES tp = { 1 };
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &tok) &&
        LookupPrivilegeValueA(0, "SeDebugPrivilege", &tp.Privileges[0].Luid)) {
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED; AdjustTokenPrivileges(tok, FALSE, &tp, 0, 0, 0);
    }
    HANDLE hp = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!hp) { printf("OpenProcess %lu failed %lu\n", pid, GetLastError()); return 1; }
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_EXACT_SYMBOLS);
    if (!SymInitialize(hp, "C:\\nonexistent", TRUE)) printf("SymInitialize %lu\n", GetLastError());
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te = { sizeof te };
    for (BOOL ok = Thread32First(sn, &te); ok; ok = Thread32Next(sn, &te)) {
        if (te.th32OwnerProcessID != pid) continue;
        HANDLE ht = OpenThread(THREAD_ALL_ACCESS, FALSE, te.th32ThreadID);
        if (!ht) { printf("tid %lu: OpenThread %lu\n", te.th32ThreadID, GetLastError()); continue; }
        SuspendThread(ht);
        CONTEXT c = { 0 }; c.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext(ht, &c)) {
            printf("== tid %lu\n", te.th32ThreadID);
            STACKFRAME64 f = { 0 };
            f.AddrPC.Offset = c.Rip; f.AddrPC.Mode = AddrModeFlat;
            f.AddrStack.Offset = c.Rsp; f.AddrStack.Mode = AddrModeFlat;
            f.AddrFrame.Offset = c.Rbp; f.AddrFrame.Mode = AddrModeFlat;
            for (int i = 0; i < 40; i++) {
                if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, hp, ht, &f, &c, 0, SymFunctionTableAccess64, SymGetModuleBase64, 0)) break;
                DWORD64 a = f.AddrPC.Offset, disp = 0;
                char buf[sizeof(SYMBOL_INFO) + 256]; SYMBOL_INFO *s = (SYMBOL_INFO *)buf;
                s->SizeOfStruct = sizeof(SYMBOL_INFO); s->MaxNameLen = 255;
                IMAGEHLP_MODULE64 m = { sizeof m };
                const char *mn = SymGetModuleInfo64(hp, a, &m) ? m.ModuleName : "?";
                if (SymFromAddr(hp, a, &disp, s)) printf("  %s!%s+0x%llx\n", mn, s->Name, disp);
                else printf("  %s+0x%llx\n", mn, m.BaseOfImage ? a - m.BaseOfImage : a);
                if (!a) break;
            }
        } else printf("tid %lu: GetThreadContext %lu\n", te.th32ThreadID, GetLastError());
        ResumeThread(ht); CloseHandle(ht);
    }
    return 0;
}
