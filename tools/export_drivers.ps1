# N18 F.9 driver exporter. Claude, 2026-12-07.
# Run on the laptop's Windows 11 as administrator. Exports every third-party (oemNN.inf) driver package that is bound to a
# device of this machine, checks that each package has a [Manufacturer] decoration a 19041 system accepts, and builds a
# Drivers folder for the hybrid:
#   Drivers\pkg\<oemNN>_<name>\   packages to install
#   excluded\...                  exported but not installed, kept outside Drivers (not copied to the VHD): firmware/BIOS capsules (always), display drivers,
#                                 software components and APOs (by default), incompatible decorations
#   Drivers\manifest.csv          what was found and why it was kept or excluded
#   Drivers\catoid.reg            the 19041 wintrust OID decoders the Win7-derived SOFTWARE hive lacks (without them a
#                                 Windows 10 catalog lists no members and pnputil fails with 0xE0000247)
#   Drivers\install.cmd           guest installer: reg import catoid.reg, pnputil /add-driver /install per package,
#                                 pnputil /scan-devices, writes install.log and install.done
# The hybrid's w10klog service runs C:\Drivers\install.cmd as SYSTEM at boot while install.done is absent (UAC elevation is
# not reliable there). Delete C:\Drivers\install.done to run it again.
#
#   .\export_drivers.ps1                          export to <repo>\_scratch\drivers_export\Drivers
#   .\export_drivers.ps1 -Vhd E:\ISO\w10k.vhd     also mount the hybrid VHD and copy the folder to its C:\Drivers
#   -IncludeDisplay                               install display drivers too (excluded by default)
#   -Exclude nvpcf,rogms                          more INF names to leave out
# The VHD must not be in use (not booted, not open in VMware/QEMU) when -Vhd is given.
param([string]$Out = '', [string]$Vhd = '', [switch]$IncludeDisplay, [string[]]$Exclude = @(), [string[]]$IncludeClass = @(),
      [int]$Build = 19041)
# Software components and audio processing objects install vendor services/apps (Win10+ user mode), not device drivers.
$SkipClass = @('SoftwareComponent', 'AudioProcessingObject')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (-not $Out) { $Out = Join-Path $root '_scratch\drivers_export' }
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) { throw 'Run this from an elevated (administrator) PowerShell.' }

function Read-Inf([string]$p) {
    $b = [IO.File]::ReadAllBytes($p)
    if ($b.Length -ge 2 -and $b[0] -eq 0xFF -and $b[1] -eq 0xFE) { return [Text.Encoding]::Unicode.GetString($b) }
    if ($b.Length -ge 3 -and $b[0] -eq 0xEF -and $b[1] -eq 0xBB) { return [Text.Encoding]::UTF8.GetString($b) }
    if ($b.Length -ge 2 -and $b[1] -eq 0) { return [Text.Encoding]::Unicode.GetString($b) }
    return [Text.Encoding]::Default.GetString($b)
}
# A decoration NTamd64[.major.minor[.ptype[.suite[.build]]]] applies to an x64 system of build $Build if the
# architecture is empty or amd64, the OS version is <= 10.0 and the build (if any) is <= $Build.
function Test-Decoration([string]$d) {
    $p = $d.Trim().ToLower().Split('.')
    if (-not $p[0].StartsWith('nt')) { return $false }
    if ($p[0].Substring(2) -notin @('', 'amd64')) { return $false }
    if ($p.Count -ge 3 -and $p[1] -match '^\d+$') {
        $mn = if ($p[2] -match '^\d+$') { [int]$p[2] } else { 0 }
        if ([int]$p[1] -gt 10 -or ([int]$p[1] -eq 10 -and $mn -gt 0)) { return $false }
        if ($p.Count -gt 5 -and $p[5] -match '^\d+$' -and [int]$p[5] -gt $Build) { return $false }
    }
    return $true
}
function Get-InfInfo([string]$p) {
    $t = Read-Inf $p
    $m = [regex]::Match($t, '(?ms)^\s*\[Manufacturer\]\s*$(.*?)(?=^\s*\[|\z)')
    $decs = @()
    if ($m.Success) {
        foreach ($l in $m.Groups[1].Value -split "`n") {
            $l = ($l -split ';')[0]
            if ($l -match '=') { $decs += @(($l -split '=', 2)[1] -split ',' | Select-Object -Skip 1 | ForEach-Object { $_.Trim() } | Where-Object { $_ }) }
        }
    }
    $cls = [regex]::Match($t, '(?mi)^\s*Class\s*=\s*"?([^"\s;]+)')
    [pscustomobject]@{
        Class = if ($cls.Success) { $cls.Groups[1].Value } else { '?' }
        Decorations = ($decs | Sort-Object -Unique) -join ' '
        Compatible = (-not $decs.Count) -or [bool](@($decs | Where-Object { Test-Decoration $_ }).Count)   # undecorated = any NT
    }
}

# 1. third-party driver packages in use by a device of this machine
$present = @{}
Get-PnpDevice -PresentOnly | ForEach-Object { $present[$_.InstanceId] = 1 }
$devs = Get-CimInstance Win32_PnPSignedDriver | Where-Object { $_.InfName -like 'oem*.inf' -and $present.ContainsKey($_.DeviceID) }
$pkgs = $devs | Group-Object InfName | Sort-Object { [int]($_.Name -replace '\D', '') }
"$(@($pkgs).Count) third-party driver packages bound to devices"

$stage = Join-Path $Out 'stage'
$drv = Join-Path $Out 'Drivers'
foreach ($d in $stage, $drv, "$Out\excluded") { if (Test-Path $d) { Remove-Item $d -Recurse -Force } }
New-Item -ItemType Directory -Force $stage, "$drv\pkg", "$Out\excluded" | Out-Null

# 2. export, check, sort
$rows = foreach ($g in $pkgs) {
    $oem = [IO.Path]::GetFileNameWithoutExtension($g.Name)
    $dst = Join-Path $stage $oem
    New-Item -ItemType Directory -Force $dst | Out-Null       # pnputil /export-driver needs an existing folder
    pnputil /export-driver $g.Name $dst | Out-Null
    $inf = Get-ChildItem $dst -Filter *.inf -ErrorAction SilentlyContinue | Select-Object -First 1
    $dev = ($g.Group | ForEach-Object { $_.DeviceName } | Sort-Object -Unique) -join '; '
    if (-not $inf) {
        [pscustomobject]@{ Oem = $g.Name; Inf = '?'; Class = '?'; Provider = $g.Group[0].DriverProviderName; Version = $g.Group[0].DriverVersion
            Devices = $dev; Install = 'no'; Reason = "export failed ($LASTEXITCODE)"; Decorations = '' }
        continue
    }
    $ii = Get-InfInfo $inf.FullName
    $name = [IO.Path]::GetFileNameWithoutExtension($inf.Name)
    $reason = ''
    if (-not $ii.Compatible) { $reason = 'no decoration for x64 build ' + $Build }
    elseif ($ii.Class -eq 'Firmware') { $reason = 'firmware/BIOS capsule, never installed by this script' }
    elseif ($ii.Class -eq 'Display' -and -not $IncludeDisplay) { $reason = 'display driver (use -IncludeDisplay)' }
    elseif ($ii.Class -in $SkipClass -and $ii.Class -notin $IncludeClass) { $reason = "class $($ii.Class) skipped (use -IncludeClass $($ii.Class))" }
    elseif ($name -in $Exclude -or $oem -in $Exclude) { $reason = 'excluded by -Exclude' }
    elseif (-not @($g.Group | Where-Object { $_.DeviceID -notlike 'ROOT\*' }).Count -and $name -notin $IncludeClass) {
        $reason = "only software-created ROOT\ devices (use -IncludeClass $name)" }
    $target = if ($reason) { Join-Path "$Out\excluded" "${oem}_$name" } else { Join-Path "$drv\pkg" "${oem}_$name" }
    Move-Item $dst $target
    [pscustomobject]@{ Oem = $g.Name; Inf = $inf.Name; Class = $ii.Class; Provider = $g.Group[0].DriverProviderName
        Version = $g.Group[0].DriverVersion; Devices = $dev; Install = $(if ($reason) { 'no' } else { 'yes' }); Reason = $reason
        Decorations = $ii.Decorations }
}
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
$rows | Export-Csv -NoTypeInformation -Encoding UTF8 "$drv\manifest.csv"
$rows | Format-Table Oem, Inf, Class, Install, Reason -AutoSize | Out-String -Width 160

# 3. guest-side files
Copy-Item (Join-Path $root 'compat\guest\catoid.reg') "$drv\catoid.reg"
Set-Content -Encoding ascii "$drv\install.cmd" @(
    '@echo off'
    'rem N18 F.9 driver installer, run as SYSTEM by the w10klog service while install.done is absent.'
    'setlocal EnableDelayedExpansion'
    'cd /d "%~dp0"'
    'set "LOG=%~dp0install.log"'
    '>>"%LOG%" echo ==== %DATE% %TIME% install.cmd start, user %USERNAME%'
    'reg import "%~dp0catoid.reg" >>"%LOG%" 2>&1'
    '>>"%LOG%" echo catoid.reg import exit !ERRORLEVEL!'
    'set OK=0'
    'set BAD=0'
    'for /d %%P in ("%~dp0pkg\*") do ('
    '  for %%I in ("%%~fP\*.inf") do ('
    '    >>"%LOG%" echo ---- %%~nxP\%%~nxI'
    '    pnputil /add-driver "%%~fI" /install >>"%LOG%" 2>&1'
    '    set RC=!ERRORLEVEL!'
    '    >>"%LOG%" echo ---- exit !RC!'
    '    set GOOD=0'
    '    if "!RC!"=="0" set GOOD=1'
    '    if "!RC!"=="259" set GOOD=1'
    '    if "!RC!"=="3010" set GOOD=1'
    '    if "!GOOD!"=="1" (set /a OK+=1) else (set /a BAD+=1)'
    '  )'
    ')'
    'pnputil /scan-devices >>"%LOG%" 2>&1'
    '>>"%LOG%" echo ==== %DATE% %TIME% done: ok !OK! failed !BAD!'
    '>"%~dp0install.done" echo ok !OK! failed !BAD!'
    'exit /b !BAD!'
)
"Drivers folder ready: $drv ($(@($rows | Where-Object Install -eq 'yes').Count) to install, $(@($rows | Where-Object Install -eq 'no').Count) excluded)"

# 4. optional: copy into the hybrid VHD
if ($Vhd) {
    $img = Mount-DiskImage -ImagePath (Resolve-Path $Vhd).Path -PassThru
    try {
        $vols = Get-Disk -Number ($img | Get-DiskImage).Number | Get-Partition | Get-Volume | Where-Object DriveLetter
        $W = $null
        foreach ($v in $vols) { if (Test-Path "$($v.DriveLetter):\Windows\System32\ntoskrnl.exe") { $W = "$($v.DriveLetter):"; break } }
        if (-not $W) { throw "no Windows volume found in $Vhd" }
        $wl = "$W\Windows\System32\w10klog.exe"
        $hasLauncher = (Test-Path $wl) -and ([Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($wl)) -match 'install\.done')
        if (-not $hasLauncher) { Write-Warning "$wl has no driver launcher; run C:\Drivers\install.cmd by hand as administrator in the hybrid." }
        robocopy $drv "$W\Drivers" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "robocopy to $W\Drivers failed ($LASTEXITCODE)" }
        Remove-Item "$W\Drivers\install.done", "$W\Drivers\install.log" -Force -ErrorAction SilentlyContinue
        "Copied to $W\Drivers inside $Vhd; the hybrid installs them on its next boot (log: C:\Drivers\install.log, W10KLogs\...\files\drivers_install.log)."
    } finally { Dismount-DiskImage -ImagePath (Resolve-Path $Vhd).Path | Out-Null }
}
