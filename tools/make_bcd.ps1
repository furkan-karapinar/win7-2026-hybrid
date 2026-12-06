# Build a clean BIOS BCD store on a mounted Win7 volume. Claude, 2026-11-26.
# Usage: make_bcd.ps1 -W W:  [-Kernel ntoskrnl.exe] [-Hal hal.dll] [-Extra @('testsigning on','nointegritychecks on')]
param([string]$W = 'W:', [string]$Kernel = '', [string]$Hal = '', [string[]]$Extra = @(), [string]$WinloadPath = '\Windows\system32\winload.exe', [switch]$Debug, [string]$Locale = 'tr-TR', [switch]$BootDebug)
$ErrorActionPreference = 'Stop'
$S = "$W\Boot\BCD"
Get-ChildItem "$W\Boot\BCD*" -Force -ErrorAction SilentlyContinue | ForEach-Object { attrib -s -h -r $_.FullName; Remove-Item $_.FullName -Force }
bcdedit /createstore $S | Out-Null
function B { param([Parameter(ValueFromRemainingArguments)]$a) $o = & bcdedit /store $S @a 2>&1; if ($LASTEXITCODE) { throw "bcdedit $a -> $o" }; $o }
B /create '{bootmgr}' /d 'Windows Boot Manager' | Out-Null
B /set '{bootmgr}' device boot | Out-Null
B /set '{bootmgr}' locale $Locale | Out-Null
B /set '{bootmgr}' timeout 0 | Out-Null
$o = B /create /d 'Windows 7' /application osloader
$id = [regex]::Match(($o -join ' '), '\{[0-9a-fA-F-]{36}\}').Value
B /set $id device boot | Out-Null
B /set $id osdevice boot | Out-Null
B /set $id path $WinloadPath | Out-Null
B /set $id systemroot '\Windows' | Out-Null
B /set $id locale $Locale | Out-Null
B /set $id nx OptIn | Out-Null
B /set $id bootstatuspolicy IgnoreAllFailures | Out-Null
# N16x: no WinRE in the image - after one failed boot the 10.0 bootmgr launches the recovery sequence -> 0xc000000f
B /set $id recoveryenabled No | Out-Null
if ($Kernel) { B /set $id kernel $Kernel | Out-Null }
if ($Hal) { B /set $id hal $Hal | Out-Null }
foreach ($e in $Extra) { $p = $e -split ' ', 2; B /set $id $p[0] $p[1] | Out-Null }
if ($Debug) {
    B /set $id debug on | Out-Null
    B /create '{dbgsettings}' | Out-Null
    B /set '{dbgsettings}' debugtype serial | Out-Null
    B /set '{dbgsettings}' debugport 1 | Out-Null
    B /set '{dbgsettings}' baudrate 115200 | Out-Null
    # fresh store has no {globalsettings} inheritance -> put the transport on the entries themselves
    foreach ($e in '{bootmgr}', $id) { B /set $e debugtype serial | Out-Null; B /set $e debugport 1 | Out-Null; B /set $e baudrate 115200 | Out-Null }
    if ($BootDebug) { B /set $id bootdebug on | Out-Null }
}
B /set '{bootmgr}' default $id | Out-Null
B /set '{bootmgr}' displayorder $id | Out-Null
"BCD ok: $id"


