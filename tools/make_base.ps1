# Create a fresh Win7 SP1 x64 VHD straight from install.wim (index 4, Ultimate TR) with DISM. Claude, 2026-11-26.
param([string]$Out = "$PSScriptRoot\..\vm\win7_applied.vhd", [string]$Wim = 'E:\sources\install.wim', [int]$Index = 4, [int]$SizeMB = 40960)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
$Out = [IO.Path]::GetFullPath($Out)
if (Test-Path $Out) { throw "$Out exists" }
@"
create vdisk file="$Out" maximum=$SizeMB type=expandable
attach vdisk
create partition primary
format fs=ntfs quick label=Win7
active
assign letter=V
"@ | Set-Content "$root\vm\mk_base.txt" -Encoding ASCII
diskpart /s "$root\vm\mk_base.txt"
try {
    dism /Apply-Image /ImageFile:$Wim /Index:$Index /ApplyDir:V:\
    Copy-Item 'V:\Windows\Boot\PCAT\bootmgr' 'V:\bootmgr' -Force
    New-Item -ItemType Directory -Force 'V:\Boot' | Out-Null
    Copy-Item 'V:\Windows\Boot\PCAT\*' 'V:\Boot\' -Recurse -Force -Exclude 'bootmgr'
    Copy-Item 'V:\Windows\Boot\Fonts' 'V:\Boot\Fonts' -Recurse -Force
    & (Join-Path $PSScriptRoot 'make_bcd.ps1') -W 'V:'
    New-Item -ItemType Directory -Force 'V:\Windows\Panther' | Out-Null
    Copy-Item "$root\vm\unattend-win7.xml" 'V:\Windows\Panther\unattend.xml' -Force
    # MBR boot code (Win7 BIOS boot): bootsect from the Win7 media
    if (Test-Path 'E:\boot\bootsect.exe') { & 'E:\boot\bootsect.exe' /nt60 V: /mbr }
} finally {
    @"
select vdisk file="$Out"
detach vdisk
"@ | Set-Content "$root\vm\mk_base_d.txt" -Encoding ASCII
    diskpart /s "$root\vm\mk_base_d.txt" | Out-Null
    'detached'
}
