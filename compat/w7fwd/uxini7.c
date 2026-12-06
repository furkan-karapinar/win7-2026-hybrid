/*
 * uxini7.dll - Win7 winlogon -> 19041 uxinit compatibility (N16p). Claude, 2026-11-29.
 * Win7 winlogon delay-imports uxinit by ordinal (#7..#12, #14). 19041 uxinit split session creation in two:
 *   #13 ThemesOnEarlyCreateSession  CreateNamedSection + Remote_InitUserRegistry (19041 winlogon calls it first)
 *   #7  ThemesOnCreateSession       WaitForServiceReady + ThemeWatchForStart + SendPendingVisualStyleToService
 * #7 alone sends nothing (no named section), so the Themes service never loads a theme for the session and
 * udwm!CDesktopManager::LoadTheme OpenThemeData(NULL, L"DWMWindow") fails ERROR_NOT_FOUND -> dwm exits 0x80070490
 * (bn145: MilInstrumentationCheckHR at LoadTheme+0x10c93, line 0x2BB). Win7 winlogon never calls #13, and in Win7
 * #13 is ThemesOnCreateSessionWithPID. Patched winlogon loads "uxini7.dll" (same length as "uxinit.dll"):
 *   #7  ThemesOnCreateSession        -> 19041 Early + Create
 *   #13 ThemesOnCreateSessionWithPID -> same (pid ignored: 19041 uses the caller's own pid)
 *   #14 ThemesOnWinlogonSetup        -> S_OK (setup mode only; gone in 19041)
 * every other 19041 export forwards at its own ordinal (#1, #3..#6, #8..#12 have the Win7 meaning).
 */
#include "uxini7_exports.h"
#pragma comment(linker, "/EXPORT:ThemesOnCreateSession=W7ThemesOnCreateSession,@7")
#pragma comment(linker, "/EXPORT:ThemesOnCreateSessionWithPID=W7ThemesOnCreateSessionWithPID,@13,NONAME")
#pragma comment(linker, "/EXPORT:ThemesOnWinlogonSetup=W7ThemesOnWinlogonSetup,@14,NONAME")

__declspec(dllimport) long __stdcall ThemesOnEarlyCreateSession(void);
__declspec(dllimport) long __stdcall ThemesOnCreateSession(void);

#include <windows.h>
/* N16q: Win7 winlogon reaches its create-session notification ~13 s after RegisterLogonProcess (bn153: t=21062 vs
   8343), long after dwm and LogonUI started unthemed. compat\wlumfd calls #7 itself before it starts dwm; the late
   call from winlogon is then a no-op. */
static volatile LONG g_done;
long W7ThemesOnCreateSession(void)
{
    char m[160]; DWORD t0 = GetTickCount(); long e, c;
    if (InterlockedExchange(&g_done, 1)) {
        wsprintfA(m, "UXINI7: CreateSession t=%lu already done\n", t0);
        OutputDebugStringA(m);
        return 0;
    }
    e = ThemesOnEarlyCreateSession();      /* failure is not fatal for 19041 winlogon either */
    c = ThemesOnCreateSession();
    wsprintfA(m, "UXINI7: CreateSession t=%lu early=%08lx create=%08lx (%lu ms)\n", t0, (DWORD)e, (DWORD)c, GetTickCount() - t0);
    OutputDebugStringA(m);
    return c;
}

long W7ThemesOnCreateSessionWithPID(unsigned long pid)
{
    (void)pid;
    return W7ThemesOnCreateSession();
}

long W7ThemesOnWinlogonSetup(void) { return 0; }
