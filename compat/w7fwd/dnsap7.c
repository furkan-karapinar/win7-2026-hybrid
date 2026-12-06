/*
 * dnsap7.dll - Win7 dnsapi compatibility forwarder (N16n). Claude, 2026-11-29.
 * Win7 dnsrslvr imports DnsLogInit/DnsLogIt/DnsLogTime (debug-log helpers, gone in 19041). Patched dnsrslvr loads
 * "dnsap7.dll" (same length as "DNSAPI.dll"): every 19041 dnsapi export forwards, the log helpers are no-ops.
 */
#include "dnsap7_exports.h"
#pragma comment(linker, "/EXPORT:DnsLogInit=DnsLogStub")
#pragma comment(linker, "/EXPORT:DnsLogIt=DnsLogStub")
#pragma comment(linker, "/EXPORT:DnsLogTime=DnsLogStub")
__declspec(noinline) long DnsLogStub(void) { return 0; }
