# Win7 test diskini (win7.vmdk) host'a bağlar / ayırır, dosyaları kopyalar.
# Kullanim: mount_disk.ps1 -Mount | -Unmount | -Stage
param([switch]$Mount, [switch]$Unmount, [switch]$Stage)
$ErrorActionPreference = 'Stop'
$vmDir = Join-Path (Get-Location) 'vm'
$vhd = Join-Path $vmDir 'win7.vhd'
$drive = 'W'

function Attach-Vhd {
    @"
select vdisk file="$vhd"
attach vdisk
select partition 1
assign letter=$drive
"@ | Set-Content (Join-Path $vmDir 'disk_mount.txt') -Encoding ASCII
    diskpart /s (Join-Path $vmDir 'disk_mount.txt') | Out-Null
    Start-Sleep 2
}

function Detach-Vhd {
    @"
select vdisk file="$vhd"
detach vdisk
"@ | Set-Content (Join-Path $vmDir 'disk_unmount.txt') -Encoding ASCII
    diskpart /s (Join-Path $vmDir 'disk_unmount.txt') | Out-Null
}

switch ($true) {
    $Unmount {
        Detach-Vhd
        'ayrildi'
    }
    $Mount {
        Attach-Vhd
        "baglandi $drive"
    }
    $Stage {
        Attach-Vhd
        if (-not (Test-Path "${drive}:\Windows\System32")) { throw "surucu baglanmadi" }
        $sys = "${drive}:\Windows\System32"
        $b = Join-Path (Get-Location) 'bin'
        $x = Join-Path (Get-Location) 'iso_extract'
        Copy-Item (Join-Path $b 'ntoskrnl_x64_10.0.19041.2965.exe') (Join-Path $sys 'ntoskrnl.exe') -Force
        Copy-Item (Join-Path $b 'bootchain\hal_x64_10.0.19044.1288.dll') (Join-Path $sys 'hal.dll') -Force
        Copy-Item (Join-Path (Get-Location) 'out\winload_x64_6.1.7601.24545-shim.exe') (Join-Path $sys 'winload.exe') -Force
        foreach ($f in 'CI.dll','BOOTVID.dll','PSHED.dll','kdcom.dll','apisetschema.dll') {
            if (Test-Path (Join-Path $x $f)) { Copy-Item (Join-Path $x $f) (Join-Path $sys $f) -Force }
        }
        foreach ($f in Get-ChildItem (Join-Path $x 'drivers')) {
            Copy-Item $f.FullName (Join-Path $sys "drivers\$($f.Name)") -Force
        }
        'asamalandi:'
        Get-ChildItem $sys -Filter 'ntoskrnl*' | Select-Object Name, Length
        Get-ChildItem $sys -Filter 'hal.dll' | Select-Object Name, Length
        Detach-Vhd
        'ayrildi'
    }
    default { 'parametre ver (Mount/Unmount/Stage)' }
}
