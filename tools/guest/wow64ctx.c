/* wow64ctx: dump the WOW64 (x86) context + stack words of every thread of a 32-bit process, and its 32-bit modules.
 * N18 Faz C.19 (32-bit dxdiag EIP=0x2003). usage: wow64ctx <pid>   (x64 build, run as SYSTEM by the agent)
 * x86 build (wow64ctx32.exe): same, plus the 32-bit ntdll unload event trace of the target (RtlGetUnloadEventTraceEx:
 * the x86 ntdll is at the same base in every WOW64 process, so its trace pointers are valid in the target too). */
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#ifdef _M_IX86
typedef struct { DWORD Base, Size, Seq, Tds, Sum; WCHAR Name[32]; DWORD Ver[2]; } UET;
typedef void (WINAPI *GUET)(PULONG *, PULONG *, PVOID *);
static void unloads(HANDLE p)
{
    GUET f = (GUET)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetUnloadEventTraceEx");
    PULONG psz, pcnt; PVOID ptr; DWORD sz = 0, cnt = 0, arr = 0, k; SIZE_T got;
    if (!f) { printf("no RtlGetUnloadEventTraceEx\n"); return; }
    f(&psz, &pcnt, &ptr);
    ReadProcessMemory(p, psz, &sz, 4, &got); ReadProcessMemory(p, pcnt, &cnt, 4, &got); ReadProcessMemory(p, ptr, &arr, 4, &got);
    printf("unload trace size %lu count %lu at %08lx\n", sz, cnt, arr);
    for (k = 0; arr && sz >= sizeof(UET) && k < cnt && k < 64; k++) {
        UET u; if (!ReadProcessMemory(p, (void *)(arr + k * sz), &u, sizeof(u), &got) || !u.Base) continue;
        printf("unl seq %lu %08lx %08lx %.32ls\n", u.Seq, u.Base, u.Size, u.Name);
    }
}
#define GETCTX(t, c) GetThreadContext(t, c)
typedef CONTEXT WCTX;
#define WCTX_FULL CONTEXT_FULL
#else
#define GETCTX(t, c) Wow64GetThreadContext(t, c)
typedef WOW64_CONTEXT WCTX;
#define WCTX_FULL WOW64_CONTEXT_FULL
#endif
int wmain(int argc, wchar_t **argv)
{
    DWORD pid = argc > 1 ? (DWORD)_wtoi(argv[1]) : 0, i;
    HANDLE p = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid), s;
    THREADENTRY32 te; MODULEENTRY32W me;
    if (!p) { printf("open %lu\n", GetLastError()); return 1; }
    for (i = 2; i < (DWORD)argc; i++) {   /* extra args: hex addresses -> allocation base + mapped file */
        MEMORY_BASIC_INFORMATION mb; WCHAR fn[MAX_PATH] = L""; ULONG_PTR a = (ULONG_PTR)wcstoul(argv[i] + (argv[i][0] == '@'), NULL, 16);
        if (argv[i][0] == '@') {          /* @addr: dump 64 dwords */
            DWORD w[64], j; SIZE_T g = 0;
            ReadProcessMemory(p, (void *)a, w, sizeof(w), &g);
            printf("mem %08lx (%lu bytes)", (DWORD)a, (DWORD)g);
            for (j = 0; j < g / 4; j++) printf("%s%08lx", j % 8 ? " " : "\n  ", w[j]);
            printf("\n");
            continue;
        }
        VirtualQueryEx(p, (void *)a, &mb, sizeof(mb));
        GetMappedFileNameW(p, (void *)a, fn, MAX_PATH);
        printf("addr %08lx base %08lx +%lx %ls\n", (DWORD)a, (DWORD)(ULONG_PTR)mb.AllocationBase, (DWORD)(a - (ULONG_PTR)mb.AllocationBase), fn);
    }
#ifdef _M_IX86
    unloads(p);
#endif
    s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE32 | TH32CS_SNAPMODULE, pid);
    me.dwSize = sizeof(me);
    if (s != INVALID_HANDLE_VALUE && Module32FirstW(s, &me))
        do printf("mod %08lx %08lx %ls\n", (DWORD)(ULONG_PTR)me.modBaseAddr, me.modBaseSize, me.szModule); while (Module32NextW(s, &me));
    s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); te.dwSize = sizeof(te);
    if (Thread32First(s, &te)) do {
        WCTX c; HANDLE t; DWORD stk[2048]; SIZE_T got = 0;
        if (te.th32OwnerProcessID != pid) continue;
        t = OpenThread(THREAD_ALL_ACCESS, FALSE, te.th32ThreadID);
        if (!t) continue;
        SuspendThread(t);
        c.ContextFlags = WCTX_FULL;
        if (GETCTX(t, &c)) {
            printf("tid %lu eip %08lx esp %08lx ebp %08lx eax %08lx ecx %08lx edx %08lx esi %08lx edi %08lx\n", te.th32ThreadID,
                   c.Eip, c.Esp, c.Ebp, c.Eax, c.Ecx, c.Edx, c.Esi, c.Edi);
            if (ReadProcessMemory(p, (void *)(ULONG_PTR)c.Esp, stk, sizeof(stk), &got))
                for (i = 0; i < got / 4; i++) printf("%s%08lx", i % 8 ? " " : "\n  ", stk[i]);
            printf("\n");
        }
        ResumeThread(t); CloseHandle(t);
    } while (Thread32Next(s, &te));
    return 0;
}
