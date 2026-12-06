/* capt.exe : call ntdll!RtlDeriveCapabilitySidsFromName (19041 svchost needs it for SvchostPushServiceGlobals)
   and print the NTSTATUS. Claude, 2026-12-05 (N18 E.9b). Build: cl /O1 capt.c */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>
typedef NTSTATUS (NTAPI *F)(PUNICODE_STRING, PSID, PSID);
int main(void)
{
    F f = (F)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlDeriveCapabilitySidsFromName");
    if (!f) { printf("export missing\n"); return 1; }
    static BYTE g[64], s[64]; UNICODE_STRING n; RtlInitUnicodeString(&n, L"internetClient");
    NTSTATUS st = f(&n, g, s);
    printf("RtlDeriveCapabilitySidsFromName -> 0x%08lx\n", (unsigned long)st);
    return 0;
}
