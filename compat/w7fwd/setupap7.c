/*
 * setupap7.dll - Win7 setupapi compatibility forwarder (N16n). Claude, 2026-11-29.
 * Win7 drvinst imports pSetupSetDriverPackageRestorePoint/pSetupValidateDriverPackage (19041 moved driver-package
 * validation into the driver store). Patched drvinst loads "setupap7.dll" (same length as "SETUPAPI.dll"): every
 * 19041 setupapi export forwards; restore point = skipped, validation = NO_ERROR (the 19041 driver store and kernel CI
 * still validate the package and its signature when it is imported/loaded).
 */
#include "setupap7_exports.h"
#pragma comment(linker, "/EXPORT:pSetupSetDriverPackageRestorePoint=SetupStub")
#pragma comment(linker, "/EXPORT:pSetupValidateDriverPackage=SetupStub")
__declspec(noinline) unsigned long SetupStub(void) { return 0; }
