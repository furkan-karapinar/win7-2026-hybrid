/*
 * regap7.dll - Win7 regapi compatibility forwarder (N16n). Claude, 2026-11-29.
 * Win7 tscfgwmi imports RegQueryAllowDWM/RegSetWinStationAllowDWM (Win7 RDP desktop-composition policy, gone in 19041).
 * Patched tscfgwmi loads "regap7.dll" (same length as "REGAPI.dll"): every 19041 regapi export forwards; query =
 * FALSE (composition not allowed over RDP, the Win7 default), set = no-op.
 */
#include "regap7_exports.h"
#pragma comment(linker, "/EXPORT:RegQueryAllowDWM=RegStub")
#pragma comment(linker, "/EXPORT:RegSetWinStationAllowDWM=RegStub")
__declspec(noinline) long RegStub(void) { return 0; }
