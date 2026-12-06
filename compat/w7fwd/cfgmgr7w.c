/*
 * cfgmgr7w.dll - Win7 cfgmgr32 compatibility forwarder (N16n). Claude, 2026-11-29.
 * Win7 audiosrv/bdesvc/srvsvc import CMP_RegisterNotification/CMP_UnregisterNotification, private Win7 cfgmgr32
 * exports that Win7 user32!RegisterDeviceNotificationWorker was built on; 19041 cfgmgr32 dropped them. Patched
 * importers load "cfgmgr7w.dll" (same length as "CFGMGR32.dll"): every 19041 cfgmgr32 export forwards to it, the two
 * Win7 names are rebuilt on the public API.
 * Win7 call (user32): CMP_RegisterNotification(hRecipient, type /DEVICE_NOTIFY_*_HANDLE/, reserved, filter,
 *                                             allInterfaceClasses /0|1/, &hDevNotify) -> CONFIGRET
 */
#include "cfgmgr7w_exports.h"
typedef void *HANDLE;
__declspec(dllimport) void *__stdcall RegisterDeviceNotificationW(HANDLE, void *, unsigned long);
__declspec(dllimport) int __stdcall UnregisterDeviceNotification(void *);
#define CR_SUCCESS 0
#define CR_INVALID_POINTER 3
#define CR_FAILURE 0x13

#pragma comment(linker, "/EXPORT:CMP_RegisterNotification=CmpRegister")
#pragma comment(linker, "/EXPORT:CMP_UnregisterNotification=CmpUnregister")
unsigned long CmpRegister(HANDLE h, unsigned long type, void *reserved, void *filter, unsigned long all, void **out)
{
    (void)reserved;
    if (!out) return CR_INVALID_POINTER;
    *out = RegisterDeviceNotificationW(h, filter, (type & 3) | (all ? 4 : 0));
    return *out ? CR_SUCCESS : CR_FAILURE;
}
unsigned long CmpUnregister(void *h) { return UnregisterDeviceNotification(h) ? CR_SUCCESS : CR_FAILURE; }
