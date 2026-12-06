/*
 * ntdl7.dll - Win7 ntdll ordinal compatibility forwarder (N15). Claude, 2026-11-28.
 * Win7 modules (shlwapi, shell32, winmm, apphelp, ... - tools\impgap.py) import Win7 ntdll NONAME ordinals 1..7
 * (Ait.../Sbt... application-telemetry functions). 19041 ntdll starts its ordinals at 8, so these imports fail with
 * C0000138 and the loader raises a hard error (LogonUI hung in LdrpSnapModule -> NtRaiseHardError, bn97).
 * Patched Win7 modules import "ntdl7.dll" (tools\patch_import.py, same length as "ntdll.dll"): every 19041 ntdll
 * name and ordinal 8 forward to ntdll, ordinals 1..7 are no-op stubs here (telemetry only; return 0).
 * No imports, no entry point.
 */
#include "ntdl7_exports.h"

#pragma comment(linker, "/EXPORT:RtlDispatchAPC_ord8=ntdll.#8,@8,NONAME")
#ifndef _M_IX86
#pragma comment(linker, "/EXPORT:AitLogFeatureUsageByApp_ord1=AitStub1,@1,NONAME")
#pragma comment(linker, "/EXPORT:AitFireParentUsageEvent_ord2=AitStub2,@2,NONAME")
#pragma comment(linker, "/EXPORT:SbtLogSystemUsageByParent_ord3=AitStub3,@3,NONAME")
#pragma comment(linker, "/EXPORT:SbtLogSystemUsageByStack_ord4=AitStub4,@4,NONAME")
#pragma comment(linker, "/EXPORT:SbtDisableForCurrentProcess_ord5=AitStub5,@5,NONAME")
#pragma comment(linker, "/EXPORT:SbtLogDllMapping_ord6=AitStub6,@6,NONAME")
#pragma comment(linker, "/EXPORT:SbtLogExeInitializing_ord7=AitStub7,@7,NONAME")

/* x64: caller cleans the stack, so one argument-less body serves every signature */
#define STUB(n) __declspec(noinline) long AitStub##n(void) { return 0; }
STUB(1) STUB(2) STUB(3) STUB(4) STUB(5) STUB(6) STUB(7)
#else
/* N18 Faz C.19 (WOW64): x86 stdcall - the stub must pop exactly the Win7 x86 ntdll argument bytes (ret N read from
   _scratch\wow7
tdll.dll): #1 4, #2 0x10, #3 0x20, #4 0x1c, #5 0, #6 8, #7 0. */
#pragma comment(linker, "/EXPORT:AitLogFeatureUsageByApp_ord1=_AitStub1@4,@1,NONAME")
#pragma comment(linker, "/EXPORT:AitFireParentUsageEvent_ord2=_AitStub2@16,@2,NONAME")
#pragma comment(linker, "/EXPORT:SbtLogSystemUsageByParent_ord3=_AitStub3@32,@3,NONAME")
#pragma comment(linker, "/EXPORT:SbtLogSystemUsageByStack_ord4=_AitStub4@28,@4,NONAME")
#pragma comment(linker, "/EXPORT:SbtDisableForCurrentProcess_ord5=_AitStub5@0,@5,NONAME")
#pragma comment(linker, "/EXPORT:SbtLogDllMapping_ord6=_AitStub6@8,@6,NONAME")
#pragma comment(linker, "/EXPORT:SbtLogExeInitializing_ord7=_AitStub7@0,@7,NONAME")
typedef int I;
__declspec(noinline) long __stdcall AitStub1(I a) { (void)a; return 0; }
__declspec(noinline) long __stdcall AitStub2(I a, I b, I c, I d) { (void)a; (void)b; (void)c; (void)d; return 0; }
__declspec(noinline) long __stdcall AitStub3(I a, I b, I c, I d, I e, I f, I g, I h) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; return 0; }
__declspec(noinline) long __stdcall AitStub4(I a, I b, I c, I d, I e, I f, I g) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; return 0; }
__declspec(noinline) long __stdcall AitStub5(void) { return 0; }
__declspec(noinline) long __stdcall AitStub6(I a, I b) { (void)a; (void)b; return 0; }
__declspec(noinline) long __stdcall AitStub7(void) { return 0; }
#endif
