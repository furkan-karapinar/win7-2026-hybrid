# Restore the Win7 VHD to its original 6.1 boot files (from install.wim index 4) and rebuild a clean BCD.
# Claude, 2026-11-26.
param([string]$Vhd = "$PSScriptRoot\..\vm\win7.vhd")
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
$src = Join-Path $root 'bin\pristine7\4'
$Vhd = (Resolve-Path $Vhd).Path

Mount-DiskImage -ImagePath $Vhd -StorageType VHD | Out-Null
Start-Sleep 2
$disk = Get-DiskImage -ImagePath $Vhd | Get-Disk
$part = $disk | Get-Partition | Where-Object { $_.Size -gt 1GB } | Select-Object -First 1
if (-not $part.DriveLetter -or $part.DriveLetter -eq [char]0) { $part | Add-PartitionAccessPath -AssignDriveLetter; $part = $part | Get-Partition }
$W = "$($part.DriveLetter):"
"mounted at $W"
try {
    $files = Get-ChildItem $src -Recurse -File
    foreach ($f in $files) {
        $rel = $f.FullName.Substring($src.Length + 1)
        $dst = Join-Path $W $rel
        if (Test-Path $dst) { takeown /f $dst /a | Out-Null; icacls $dst /grant '*S-1-5-32-544:F' | Out-Null }
        Copy-Item $f.FullName $dst -Force
        "restored $rel"
    }
    # files that only exist in 10.0 and were added by test_cycle
    # (msrpc.sys exists in Win7 too - it is restored from pristine7 above, never delete it)
    foreach ($n in 'clfs.sys','clipsp.sys','ntosext.sys','werkernel.sys') {
        $p = Join-Path $W "Windows\System32\drivers\$n"
        if (Test-Path $p) { takeown /f $p /a | Out-Null; icacls $p /grant '*S-1-5-32-544:F' | Out-Null; Remove-Item $p -Force; "removed drivers\$n" }
    }
    # extra kernels/winloads dropped by experiments
    Get-ChildItem "$W\Windows\System32" -File | Where-Object { $_.Name -match '^(ntos|winload|hal).*' -and $_.Name -notin 'ntoskrnl.exe','winload.exe','winload.efi','hal.dll','winresume.exe' } | ForEach-Object { "extra file left in place: $($_.Name)" }
    # fresh BCD from the target's own boot files
    if (Test-Path "$W\Boot\BCD") { attrib -s -h -r "$W\Boot\BCD"; Copy-Item "$W\Boot\BCD" (Join-Path $root "vm\BCD.before-restore.$(Get-Date -f yyyyMMddHHmmss)") -Force; Remove-Item "$W\Boot\BCD" -Force }
    bcdboot "$W\Windows" /s $W /f BIOS /l tr-TR
    attrib -s -h -r "$W\bootmgr"
    Copy-Item (Join-Path $src 'Windows\Boot\PCAT\bootmgr') "$W\bootmgr" -Force
    bcdedit /store "$W\Boot\BCD" /enum all
} finally {
    Dismount-DiskImage -ImagePath $Vhd | Out-Null
    'detached'
}
