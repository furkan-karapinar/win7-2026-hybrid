# Builds compat\wlumfd\out\wlumfd.dll (no CRT; kernel32 only) and out\winlogon.exe (patched Win7 winlogon).
# Claude, 2026-11-28.
param([string]$Winlogon7 = "$PSScriptRoot\..\..\_scratch\w7bin\winlogon.exe")
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$vs = (Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\2022\*\VC\Auxiliary\Build\vcvars64.bat" | Select -First 1).Directory.Parent.Parent.Parent.FullName
$out = Join-Path $here 'out'; New-Item -ItemType Directory -Force $out | Out-Null
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cd /d `"$out`" && " +
       "cl /nologo /c /O1 /GS- /W4 /Zl `"$here\wlumfd.c`" && " +
       "link /nologo /DLL /ENTRY:DllMain /NODEFAULTLIB /SUBSYSTEM:WINDOWS,6.01 /OUT:wlumfd.dll wlumfd.obj kernel32.lib user32.lib advapi32.lib gdi32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
python -I (Join-Path $here '..\..\tools\patch_winlogon.py') $Winlogon7 (Join-Path $out 'winlogon.exe')
if ($LASTEXITCODE) { throw "patch failed ($LASTEXITCODE)" }
Get-Item (Join-Path $out 'wlumfd.dll'), (Join-Path $out 'winlogon.exe')
