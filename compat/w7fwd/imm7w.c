/*
 * imm7w.dll - Win7 imm32 signature compatibility forwarder (N16x). Claude, 2026-11-30.
 * tools\sigdiff.py (same name, different arity): Win7 msctf.dll (in every GUI process, TSF) calls the private
 *   imm32!CtfImmLastEnabledWndDestroy(LPARAM)          Win7: = ActivateOrDeactivateTIM(lParam != 0, 4)
 * 19041 folded that export into ActivateOrDeactivateTIM(BOOL, DWORD) itself (identical-code folding), so the Win7
 * caller's one argument leaves the second one as whatever edx held. Patched msctf loads "imm7w.dll" (same length
 * as "IMM32.dll"): every 19041 export forwards, CtfImmLastEnabledWndDestroy rebuilds the Win7 call.
 */
#include <windows.h>
#include "imm7w_exports.h"

typedef BOOL (WINAPI *PFN_TIM)(BOOL, DWORD);

__declspec(dllexport) BOOL WINAPI CtfImmLastEnabledWndDestroy(LPARAM lParam)
{
    static PFN_TIM pf;
    if (!pf) {
        HMODULE h = GetModuleHandleW(L"imm32.dll");
        if (!h)
            h = LoadLibraryW(L"imm32.dll");
        pf = h ? (PFN_TIM)GetProcAddress(h, "CtfImmLastEnabledWndDestroy") : 0;
    }
    return pf ? pf(lParam != 0, 4) : FALSE;
}
