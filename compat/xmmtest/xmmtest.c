/*
 * xmmtest.exe - guest XMM integrity stress test (N16u, bugcheck 0x3B investigation). Claude, 2026-11-30.
 * bn125/bn173: nt!CmpComputeComponentHashes faulted on a UNICODE_STRING.Buffer that had just been copied through
 * xmm6/xmm0 a few instructions earlier, with no call in between -> suspect XMM state lost across an interrupt / VM exit.
 * Threads: 3 checkers (xmm0-15 = per-thread pattern, spin, compare), 1 unbuffered disk reader (AHCI MMIO exits),
 * 1 deep registry opener (same kernel path as the crash). Reports via OutputDebugString ("XMMT:") to kd.
 */
#include <windows.h>

void xmm_check(const BYTE *pat, ULONG64 spins, BYTE *out);

static volatile LONG g_loops, g_bad, g_io, g_reg;

static DWORD WINAPI checker(LPVOID arg)
{
    __declspec(align(16)) static BYTE pats[4][256];
    __declspec(align(16)) BYTE out[256];
    DWORD id = (DWORD)(ULONG_PTR)arg, i, seed = 0x9e3779b9u * (id + 1);
    BYTE *pat = pats[id];
    char m[300];
    for (i = 0; i < 256; i++) { seed = seed * 1664525u + 1013904223u; pat[i] = (BYTE)(seed >> 24) | 1; }
    for (;;) {
        xmm_check(pat, 200000, out);
        InterlockedIncrement(&g_loops);
        for (i = 0; i < 256; i += 16) {
            if (RtlCompareMemory(pat + i, out + i, 16) != 16) {
                ULONG64 *e = (ULONG64 *)(pat + i), *g = (ULONG64 *)(out + i);
                LONG n = InterlockedIncrement(&g_bad);
                if (n <= 40) {
                    wsprintfA(m, "XMMT: BAD thr=%lu xmm%lu exp=%016I64x%016I64x got=%016I64x%016I64x loop=%ld\n",
                              id, i / 16, e[1], e[0], g[1], g[0], g_loops);
                    OutputDebugStringA(m);
                }
            }
        }
    }
}

static DWORD WINAPI io_thread(LPVOID arg)
{
    static __declspec(align(4096)) BYTE buf[65536];
    (void)arg;
    for (;;) {
        HANDLE h = CreateFileW(L"C:\\Windows\\System32\\shell32.dll", GENERIC_READ, FILE_SHARE_READ, NULL,
                               OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
        DWORD n;
        if (h == INVALID_HANDLE_VALUE) { Sleep(1000); continue; }
        while (ReadFile(h, buf, sizeof buf, &n, NULL) && n) InterlockedIncrement(&g_io);
        CloseHandle(h);
    }
}

static DWORD WINAPI reg_thread(LPVOID arg)
{
    (void)arg;
    for (;;) {
        HKEY k;
        if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management\\PrefetchParameters", 0, KEY_READ, &k)) RegCloseKey(k);
        if (!RegOpenKeyExW(HKEY_CLASSES_ROOT, L"CLSID\\{B056521A-9B10-425E-B616-1FCD828DB3B1}\\InProcServer32", 0, KEY_READ, &k)) RegCloseKey(k);
        /* bn173 shape: per-user classes through the HKCU\Software\Classes symbolic link (reparse) */
        if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{B056521A-9B10-425E-B616-1FCD828DB3B1}\\InProcServer32", 0, KEY_READ, &k)) RegCloseKey(k);
        /* > 8 components: CmpComputeComponentHashes -> CmpExpandPathInfo branch */
        if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\a\\b\\c\\d\\e\\f\\g\\h\\i\\j\\k\\l", 0, KEY_READ, &k)) RegCloseKey(k);
        if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\a\\b\\c\\d\\e\\f\\g\\h\\i\\j", 0, KEY_READ, &k)) RegCloseKey(k);
        InterlockedIncrement(&g_reg);
    }
}

void __stdcall XmmMain(void)
{
    DWORD i, t0 = GetTickCount();
    char m[200];
    OutputDebugStringA("XMMT: start\n");
    for (i = 0; i < 3; i++) CloseHandle(CreateThread(NULL, 0, checker, (LPVOID)(ULONG_PTR)i, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, io_thread, NULL, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, reg_thread, NULL, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, reg_thread, NULL, 0, NULL));
    for (;;) {
        Sleep(15000);
        wsprintfA(m, "XMMT: t=%lus loops=%ld bad=%ld io=%ld reg=%ld\n", (GetTickCount() - t0) / 1000, g_loops, g_bad, g_io, g_reg);
        OutputDebugStringA(m);
    }
}
