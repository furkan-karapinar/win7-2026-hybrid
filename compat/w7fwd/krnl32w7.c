/*
 * krnl32w7.dll - Win7 kernel32 name compatibility forwarder (N15). Claude, 2026-11-28.
 * Some Win7 modules import kernel32 names that 19041 kernel32 no longer exports (Win7 shell32:
 * WerpNotifyUseStringResource, which 19041 keeps in kernelbase). Patched modules import "krnl32w7.dll" (same
 * length as "KERNEL32.dll"): every 19041 kernel32 name forwards to kernel32, the extras to their 19041 home
 * (gen.py K32_EXTRA). No code, no imports, no entry point.
 */
#include "krnl32w7_exports.h"

#ifndef _M_IX86
/* bn100: forwarding to kernelbase.WerpNotifyUseStringResource still failed in LogonUI (NtRaiseHardError in
   LdrpSnapModule), so this WER string-resource notification is a local no-op (S_OK). */
#pragma comment(linker, "/EXPORT:WerpNotifyUseStringResource=WerpStub")
__declspec(noinline) long WerpStub(void) { return 0; }

/* N16n (sysmap.py): Win7 kernel32 names 19041 dropped. intl.cpl NLS ETW helpers, timedate.cpl/tzutil time-zone
   redirection query (FALSE: no per-process TZ redirection, as on Win7 without app-compat), regsvc global state. */
#pragma comment(linker, "/EXPORT:NlsEventDataDescCreate=K32Stub0")
#pragma comment(linker, "/EXPORT:NlsWriteEtwEvent=K32Stub0")
#pragma comment(linker, "/EXPORT:IsTimeZoneRedirectionEnabled=K32Stub0")
#pragma comment(linker, "/EXPORT:RegKrnGetGlobalState=K32Stub0")
__declspec(noinline) long K32Stub0(void) { return 0; }

/* N18 Faz C.8b (dwm7bm): Win7 shell32!AuxUlibInitialize (aux_ulib, used by AicLaunchAdminProcess before the UAC
   RPC to appinfo) does GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "PrivIsDllSynchronizationHeld"); 19041
   kernel32 has no such export -> ShellExecuteEx "runas" failed with 127 (ERROR_PROC_NOT_FOUND) before any prompt.
   shell32's L"kernel32.dll" lookups now name krnl32w7.dll (patchlist wstr:), so the name lives here:
   BOOL PrivIsDllSynchronizationHeld(PBOOL held) - *held = the calling thread owns the loader lock
   (PEB+0x110 LoaderLock, RTL_CRITICAL_SECTION.OwningThread +0x10 vs TEB ClientId.UniqueThread +0x48). */
#include <intrin.h>
#pragma comment(linker, "/EXPORT:PrivIsDllSynchronizationHeld=K32PrivIsDllSyncHeld")
__declspec(noinline) int K32PrivIsDllSyncHeld(int *held)
{
    unsigned __int64 peb = __readgsqword(0x60), tid = __readgsqword(0x48);
    unsigned char *ll = *(unsigned char **)(peb + 0x110);
    if (!held) return 0;
    *held = ll && *(unsigned __int64 *)(ll + 0x10) == tid;
    return 1;
}
#else
/* N18 Faz C.19 (WOW64): x86 stdcall stubs, argument bytes from the Win7 x86 kernel32/kernelbase (_scratch\wow7):
   WerpNotifyUseStringResource 4, NlsEventDataDescCreate 0x10, NlsWriteEtwEvent 0x14, IsTimeZoneRedirectionEnabled 0,
   RegKrnGetGlobalState 0, PrivIsDllSynchronizationHeld 4 (x86 PEB fs:0x30, LoaderLock PEB+0xA0, OwningThread +0x8,
   TEB ClientId.UniqueThread fs:0x24). */
#include <intrin.h>
typedef int I;
#pragma comment(linker, "/EXPORT:WerpNotifyUseStringResource=_K32Stub4@4")
#pragma comment(linker, "/EXPORT:NlsEventDataDescCreate=_K32Stub16@16")
#pragma comment(linker, "/EXPORT:NlsWriteEtwEvent=_K32Stub20@20")
#pragma comment(linker, "/EXPORT:IsTimeZoneRedirectionEnabled=_K32Stub0@0")
#pragma comment(linker, "/EXPORT:RegKrnGetGlobalState=_K32Stub0@0")
#pragma comment(linker, "/EXPORT:PrivIsDllSynchronizationHeld=_K32PrivIsDllSyncHeld@4")
__declspec(noinline) long __stdcall K32Stub0(void) { return 0; }
__declspec(noinline) long __stdcall K32Stub4(I a) { (void)a; return 0; }
__declspec(noinline) long __stdcall K32Stub16(I a, I b, I c, I d) { (void)a; (void)b; (void)c; (void)d; return 0; }
__declspec(noinline) long __stdcall K32Stub20(I a, I b, I c, I d, I e) { (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
__declspec(noinline) int __stdcall K32PrivIsDllSyncHeld(int *held)
{
    unsigned long peb = __readfsdword(0x30), tid = __readfsdword(0x24);
    unsigned char *ll = *(unsigned char **)(peb + 0xA0);
    if (!held) return 0;
    *held = ll && *(unsigned long *)(ll + 0x8) == tid;
    return 1;
}
#endif
