# N18 F.1 + F.2 on existing VHDs (no full restage). Claude, 2026-12-05.
#   apply_f2.ps1 -Vhds vm\w10k.vhd,E:\ISO\w10k.vhd   (mounts/dismounts each; never while a VM holds the disk)
# F.2: System32\dui70.dll (Win7) import UxTheme.dll -> uxthem7.dll (patchlist entry, tools\patch_import.py on the VHD's
#      own copy) + rebuilt compat\w7fwd\out\uxthem7.dll (dui70 theme classes from the Win7 uxtheme copy).
# F.1: minimal visual profile in the test user's NTUSER.DAT (same values as stage_w10k.ps1).
# Owner/ACL of replaced files is kept (TrustedInstaller). Idempotent: an already patched dui70 is left as is.
param([string[]]$Vhds = @(), [string]$Root = (Resolve-Path "$PSScriptRoot\..").Path)
$ErrorActionPreference = 'Stop'
if (Get-Process qemu-system-x86_64, vmware-vmx -ErrorAction SilentlyContinue) { throw 'a VM process is running - stop it first' }
$ux7 = Join-Path $Root 'compat\w7fwd\out\uxthem7.dll'
function Put-Acl($src, $dst) {
    $acl = Get-Acl -LiteralPath $dst
    takeown /f $dst /a | Out-Null; icacls $dst /grant '*S-1-5-32-544:F' | Out-Null
    Copy-Item $src $dst -Force; Set-Acl -LiteralPath $dst -AclObject $acl
}
foreach ($v in $Vhds) {
    $v = (Resolve-Path $v).Path; "== $v"
    Mount-DiskImage -ImagePath $v | Out-Null
    try {
        Start-Sleep 2
        $dn = (Get-DiskImage -ImagePath $v).Number
        $L = (Get-Partition -DiskNumber $dn | Where-Object { $_.Size -gt 5GB -and $_.DriveLetter } | Select-Object -First 1).DriveLetter
        $W = "${L}:"; $s32 = "$W\Windows\System32"
        # F.2 dui70
        $tmp = Join-Path $env:TEMP 'f2_dui70.dll'; Remove-Item $tmp -ErrorAction SilentlyContinue
        python -I (Join-Path $Root 'tools\patch_import.py') "$s32\dui70.dll" $tmp UxTheme.dll=uxthem7.dll
        if ($LASTEXITCODE -eq 0) { Put-Acl $tmp "$s32\dui70.dll"; "  dui70.dll patched (UxTheme -> uxthem7)" }
        elseif ($LASTEXITCODE -eq 2) { "  dui70.dll already patched" } else { throw "patch_import dui70 $LASTEXITCODE" }
        # F.2 uxthem7
        Put-Acl $ux7 "$s32\uxthem7.dll"; "  uxthem7.dll $((Get-Item "$s32\uxthem7.dll").Length) B"
        # F.1 profile
        $nu = "$W\Users\test\NTUSER.DAT"; $tmpU = Join-Path $env:TEMP 'f1_NTUSER.new'
        python -I (Join-Path $Root 'tools\hive_copy.py') $nu $nu $tmpU `
            'set:Control Panel\Desktop\UserPreferencesMask=bin:9012038010000000' `
            'set:Control Panel\Desktop\DragFullWindows=sz:0' 'set:Control Panel\Desktop\FontSmoothing=sz:2' `
            'set:Control Panel\Desktop\FontSmoothingType=dword:1' 'set:Control Panel\Desktop\WindowMetrics\MinAnimate=sz:0' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\VisualEffects\VisualFXSetting=dword:2' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced\ListviewAlphaSelect=dword:0' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced\ListviewShadow=dword:0' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced\TaskbarAnimations=dword:0' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced\EnableBalloonTips=dword:0' `
            'set:Software\Microsoft\Windows\DWM\EnableAeroPeek=dword:0' | Select-Object -Last 1
        if ($LASTEXITCODE) { throw 'hive_copy NTUSER failed' }
        attrib -h -s $nu; Copy-Item $tmpU $nu -Force; attrib +h $nu; Remove-Item $tmpU
        Get-ChildItem "$W\Users\test" -Force -Filter 'NTUSER.DAT.LOG*' | Remove-Item -Force -ErrorAction SilentlyContinue
        "  test NTUSER.DAT: F.1 visual profile"
    } finally { Dismount-DiskImage -ImagePath $v | Out-Null }
    if ($v -like 'E:*') { Write-VolumeCache E }
}
