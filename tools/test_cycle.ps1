# Test dongusu: VHD'yi asila (dosyalar + BCD), VMDK'yi yeniden uret, VM'i baslat.
param([switch]$StartVm = $true)
$ErrorActionPreference = 'Stop'
$root = Get-Location
$vhd = Join-Path $root 'vm\win7.vhd'
$vmdk = Join-Path $root 'vm\win7.vmdk'

if (Get-Process vmware-vmx -ErrorAction SilentlyContinue) { throw 'VM calisiyor, once kapat' }

@"
select vdisk file="$vhd"
attach vdisk
select partition 1
assign letter=W
"@ | Set-Content (Join-Path $root 'vm\cy_mount.txt') -Encoding ASCII
diskpart /s (Join-Path $root 'vm\cy_mount.txt') | Out-Null
Start-Sleep 2

$sys = 'W:\Windows\System32'
foreach ($f in 'ntoskrnl.exe','hal.dll','winload.exe','CI.dll','BOOTVID.dll','PSHED.dll','kdcom.dll','apisetschema.dll') {
    $p = Join-Path $sys $f
    takeown /f $p /a 2>&1 | Out-Null
    icacls $p /grant "*S-1-5-32-544:F" 2>&1 | Out-Null
}
foreach ($f in Get-ChildItem (Join-Path $root 'iso_extract\drivers')) {
    $p = Join-Path $sys "drivers\$($f.Name)"
    if (Test-Path $p) { takeown /f $p /a 2>&1 | Out-Null; icacls $p /grant "*S-1-5-32-544:F" 2>&1 | Out-Null }
}

Copy-Item (Join-Path $root 'bin\ntoskrnl_x64_10.0.19041.2965.exe') (Join-Path $sys 'ntoskrnl.exe') -Force
Copy-Item (Join-Path $root 'bin\bootchain\hal_x64_10.0.19044.1288.dll') (Join-Path $sys 'hal.dll') -Force
Copy-Item (Join-Path $root 'out\winload_x64_6.1.7601.24545-shim.exe') (Join-Path $sys 'winload.exe') -Force
foreach ($f in 'CI.dll','BOOTVID.dll','PSHED.dll','kdcom.dll','apisetschema.dll') {
    Copy-Item (Join-Path $root "iso_extract\$f") (Join-Path $sys $f) -Force
}
foreach ($f in Get-ChildItem (Join-Path $root 'iso_extract\drivers')) {
    Copy-Item $f.FullName (Join-Path $sys "drivers\$($f.Name)") -Force
}

bcdedit /store W:\Boot\BCD /set "{default}" nointegritychecks on | Out-Null
bcdedit /store W:\Boot\BCD /set "{default}" testsigning on | Out-Null

'asilanan:'
Get-ChildItem $sys -Filter 'ntoskrnl.exe' | Select-Object Name, Length, LastWriteTime
Get-ChildItem $sys -Filter 'hal.dll' | Select-Object Name, Length

@"
select vdisk file="$vhd"
detach vdisk
"@ | Set-Content (Join-Path $root 'vm\cy_detach.txt') -Encoding ASCII
diskpart /s (Join-Path $root 'vm\cy_detach.txt') | Out-Null

# VMDK'yi VHD'den yeniden uret (eskiyi sil)
if (Test-Path $vmdk) { Remove-Item $vmdk -Force }
$vdisk = 'C:\Program Files (x86)\VMware\VMware Workstation\vmware-vdiskmanager.exe'
& $vdisk -r $vhd -t 0 $vmdk | Select-Object -Last 1
'vmdk yenilendi'

if ($StartVm) {
    $vmx = (Resolve-Path (Join-Path $root 'vm\win7-2026.vmx')).Path
    Start-Process 'C:\Program Files (x86)\VMware\VMware Workstation\vmware.exe' -ArgumentList '-x', "`"$vmx`""
    'VM baslatildi'
}
