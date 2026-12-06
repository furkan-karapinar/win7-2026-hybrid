# Builds the compat\w7fwd forwarders (Win7 -> 19041 import compatibility, N15/N16n). Claude, 2026-11-28/29.
#   ntdl7, krnl32w7         : gen.py name lists + stubs
#   cfgmgr7w, dnsap7, setupap7, regap7, uxthem7, dwmap7, uxini7 : fwd.py ordinal-preserving lists of the 19041 DLL + stubs
param([string]$Sys32 = "$PSScriptRoot\..\..\_scratch\wimmnt\Windows\System32")
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$out = Join-Path $here 'out'; New-Item -ItemType Directory -Force $out | Out-Null
python -I (Join-Path $here 'gen.py') $Sys32 $out
if ($LASTEXITCODE) { throw "gen failed" }
# name = 19041 target, skip list (defined in <name>.c), extra libs
$fwd = [ordered]@{ cfgmgr7w = @('cfgmgr32', @(), 'user32.lib'); dnsap7 = @('dnsapi', @(), '');
                   setupap7 = @('setupapi', @(), ''); regap7 = @('regapi', @(), ''); uxthem7 = @('uxtheme', @('#4', '#13', 'OpenThemeData', 'DrawThemeBackground', 'CloseThemeData', 'SetWindowTheme', 'DrawThemeText', 'OpenThemeDataEx', 'OpenThemeDataForDpi', 'GetCurrentThemeName', 'DrawThemeBackgroundEx', 'DrawThemeEdge', 'DrawThemeIcon', 'DrawThemeTextEx', 'GetThemeBackgroundContentRect', 'GetThemeBackgroundExtent', 'GetThemeBackgroundRegion', 'GetThemeBitmap', 'GetThemeBool', 'GetThemeColor', 'GetThemeEnumValue', 'GetThemeFilename', 'GetThemeFont', 'GetThemeInt', 'GetThemeIntList', 'GetThemeMargins', 'GetThemeMetric', 'GetThemePartSize', 'GetThemePosition', 'GetThemePropertyOrigin', 'GetThemeRect', 'GetThemeStream', 'GetThemeString', 'GetThemeSysColor', 'GetThemeTextExtent', 'GetThemeTextMetrics', 'HitTestThemeBackground', 'IsThemeBackgroundPartiallyTransparent', 'IsThemePartDefined', 'GetWindowTheme'), 'kernel32.lib gdi32.lib user32.lib');   # N16w tray, N18 C.10 Win7 Start menu theme routing
                   dwmap7 = @('dwmapi', @('#115', '#120', '#125', '#126', '#129', '#130', 'DwmExtendFrameIntoClientArea'), 'kernel32.lib user32.lib');   # N18 E.8 ExtendFrame dedupe (x64 only)
                   uxini7 = @('uxinit', @('ThemesOnCreateSession', '#13'), 'uxinit.lib kernel32.lib user32.lib');   # N16p
                   user7w = @('user32', @('PaintDesktop', 'PaintMonitor', '#2000', 'EnumDisplayDevicesW'), 'kernel32.lib user32.lib gdi32.lib advapi32.lib');   # N16t wallpaper
                   imm7w = @('imm32', @('CtfImmLastEnabledWndDestroy'), 'kernel32.lib');   # N16x sigdiff
                   gdi7w = @('gdi32', @('#1000', '#1001', '#1002', '#1003', '#1004', '#1005', '#1006', '#1007', '#1008', '#1009', '#1010', '#1011'), 'kernel32.lib user32.lib') }   # N18 Win7 DWM: #1011 NtGdiSfmGetNotificationTokens
foreach ($n in $fwd.Keys) {
    python -I (Join-Path $here 'fwd.py') "$Sys32\$($fwd[$n][0]).dll" "$out\$($n)_exports.h" @($fwd[$n][1])
    if ($LASTEXITCODE) { throw "fwd $n failed" }
}
Set-Content (Join-Path $out 'uxinit.def') "LIBRARY uxinit.dll`nEXPORTS`n ThemesOnEarlyCreateSession`n ThemesOnCreateSession" -Encoding ascii
$vs = (Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\2022\*\VC\Auxiliary\Build\vcvars64.bat" | Select -First 1).Directory.Parent.Parent.Parent.FullName
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && lib /nologo /def:uxinit.def /machine:x64 /out:uxinit.lib"
if ($LASTEXITCODE) { throw "uxinit.lib failed" }
foreach ($n in @('ntdl7', 'krnl32w7') + $fwd.Keys) {
    $lib = if ($fwd.Contains($n)) { $fwd[$n][2] } else { '' }
    $entry = '/NOENTRY'
    $cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && " +
           "cl /nologo /c /O1 /GS- /W4 /Zl /I`"$out`" `"$here\$n.c`" && " +
           "link /nologo /DLL $entry /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:$n.dll $n.obj $lib"
    cmd /c $cmd
    if ($LASTEXITCODE) { throw "build $n failed ($LASTEXITCODE)" }
}
# api-set stand-in for 19041 d3d9 (no code, one forwarder)
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /Zl `"$here\shfold7.c`" && " +
       "link /nologo /DLL /NOENTRY /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:w7shellfolders-compat-forwarder-l1-1.dll shfold7.obj"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build shfold7 failed ($LASTEXITCODE)" }
# N18 Faz A: Win7 DWM protocol layer (dwmredir proxy) + System32\dwm.exe launcher
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /O1 /GS- /W4 /Zl `"$here\dwmtrans.c`" `"$here\dwmlnch.c`" && " +
       "link /nologo /DLL /NOENTRY /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:dwmtrans.dll dwmtrans.obj kernel32.lib user32.lib advapi32.lib && " +
       "link /nologo /ENTRY:lnch_main /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:dwmlnch.exe dwmlnch.obj kernel32.lib user32.lib advapi32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build dwmtrans/dwmlnch failed ($LASTEXITCODE)" }
# N18 Faz C.8: desktop switch test tool (staged as System32\dsktest.exe with -Dwm7)
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /O1 /GS- /W4 /Zl `"$here\dsktest.c`" && " +
       "link /nologo /ENTRY:dsk_main /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:dsktest.exe dsktest.obj kernel32.lib user32.lib gdi32.lib shell32.lib advapi32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build dsktest failed ($LASTEXITCODE)" }
# N19: live inspection agent (LocalSystem service on COM2; host side tools\agent.py)
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /O1 /GS- /W4 /Zl `"$here\w7agent.c`" && " +
       "link /nologo /ENTRY:agent_main /NODEFAULTLIB /SUBSYSTEM:CONSOLE,6.01 /OUT:w7agent.exe w7agent.obj kernel32.lib user32.lib advapi32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build w7agent failed ($LASTEXITCODE)" }
# N18 E.6: w10klog diagnostic logger service (C:\W10KLogs + mirror to <Ventoy>:\W10KLogs; mouse clicks only, no keyboard)
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /O1 /GS- /Gs1000000 /W4 /Zl `"$here\w10klog.c`" && " +
       "link /nologo /ENTRY:wl_main /NODEFAULTLIB /STACK:0x100000,0x100000 /SUBSYSTEM:CONSOLE,6.01 /OUT:w10klog.exe w10klog.obj kernel32.lib user32.lib gdi32.lib advapi32.lib shell32.lib cfgmgr32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build w10klog failed ($LASTEXITCODE)" }
# N18 Faz C.12: Win7 LogonUI host for the 19041 winlogon (staged as System32\LogonUI.exe, 19041 one -> LogonUI10.exe)
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /O1 /GS- /W4 /Zl `"$here\lui7.c`" && " +
       "link /nologo /ENTRY:lui_main /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /MANIFEST:EMBED /OUT:lui7.exe lui7.obj kernel32.lib user32.lib gdi32.lib ole32.lib rpcrt4.lib uuid.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build lui7 failed ($LASTEXITCODE)" }
# N18 Faz A.2: in-process UxSms (\UxSmsApiPort) for the Win7 dwm.exe (its ntdll import -> uxsm7.dll)
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /O1 /GS- /W4 /Zl `"$here\uxsm7.c`" && " +
       "link /nologo /DLL /NOENTRY /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:uxsm7.dll uxsm7.obj kernel32.lib user32.lib advapi32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build uxsm7 failed ($LASTEXITCODE)" }
# N18 Faz A.3: d3d10_1 logging proxy for the Win7 dwmcore (import d3d10_1.dll -> d3dlog7.dll)
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /O1 /GS- /W4 /Zl `"$here\d3dlog7.c`" && " +
       "link /nologo /DLL /NOENTRY /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:d3dlog7.dll d3dlog7.obj kernel32.lib user32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build d3dlog7 failed ($LASTEXITCODE)" }
# N18 Faz B: Win7 theme layer for the Win7 uDWM (import UxTheme.dll -> uxtdwm7.dll, private Win7 uxtheme copy)
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && cl /nologo /c /O1 /GS- /W4 /Zl `"$here\uxtdwm7.c`" && " +
       "link /nologo /DLL /NOENTRY /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:uxtdwm7.dll uxtdwm7.obj kernel32.lib user32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build uxtdwm7 failed ($LASTEXITCODE)" }
# N18 Faz C.19: WOW64 (x86) variants of the Win7 ordinal/name forwarders -> out32 (staged into SysWOW64 by
# stage_w10k.ps1, importers re-pointed by patchlist32.txt). Export lists from the 19041 SysWOW64 (_scratch\w10x).
$wx86 = (Resolve-Path "$PSScriptRoot\..\..\_scratch\w10x\1\Windows\SysWOW64").Path
$out32 = Join-Path $here 'out32'; New-Item -ItemType Directory -Force $out32 | Out-Null
python -I (Join-Path $here 'gen.py') $wx86 $out32 --x86
if ($LASTEXITCODE) { throw "gen x86 failed" }
python -I (Join-Path $here 'fwd.py') "$wx86\dwmapi.dll" "$out32\dwmap7_exports.h" @($fwd['dwmap7'][1] | ? { $_ -ne 'DwmExtendFrameIntoClientArea' })
if ($LASTEXITCODE) { throw "fwd x86 dwmap7 failed" }
foreach ($n in 'ntdl7', 'krnl32w7', 'dwmap7') {
    $cmd = "`"$vs\VC\Auxiliary\Build\vcvars32.bat`" >nul && cd /d `"$out32`" && " +
           "cl /nologo /c /O1 /GS- /W4 /Zl /I`"$out32`" `"$here\$n.c`" && " +
           "link /nologo /DLL /NOENTRY /NODEFAULTLIB /MACHINE:X86 /SAFESEH:NO /SUBSYSTEM:WINDOWS,6.01 /OUT:$n.dll $n.obj"
    cmd /c $cmd
    if ($LASTEXITCODE) { throw "build x86 $n failed ($LASTEXITCODE)" }
}
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars32.bat`" >nul && cd /d `"$out32`" && cl /nologo /c /Zl `"$here\shfold7.c`" && " +
       "link /nologo /DLL /NOENTRY /NODEFAULTLIB /MACHINE:X86 /SAFESEH:NO /SUBSYSTEM:WINDOWS,6.01 /OUT:w7shellfolders-compat-forwarder-l1-1.dll shfold7.obj"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build x86 shfold7 failed ($LASTEXITCODE)" }
Get-ChildItem $out, $out32 -Filter *.dll
