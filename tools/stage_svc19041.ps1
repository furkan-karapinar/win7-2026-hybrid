# N18 E.9-E.9d: 19041 driver store, network setup chain and Task Scheduler (UBPM) service stack for the w10k hybrid.
# Claude, 2026-12-05. Called by stage_w10k.ps1 (-UsbBoot / -Svc19041) with -W <mounted root, e.g. 'F:'>, or standalone on
# existing VHDs: stage_svc19041.ps1 -Vhds vm\w10k.vhd,E:\ISO\w10k.vhd (mounts/dismounts each; never while a VM holds the disk).
# Every step is idempotent. Only Microsoft-signed 19041 files and 19041 registry keys/values are copied.
param([string]$Root = (Resolve-Path "$PSScriptRoot\..").Path, [string]$W = '', [string[]]$Vhds = @())
$ErrorActionPreference = 'Stop'
if ($Vhds.Count) {
    foreach ($v in $Vhds) {
        $v = (Resolve-Path $v).Path; "== $v"
        Mount-DiskImage -ImagePath $v | Out-Null
        try {
            $dn = (Get-DiskImage -ImagePath $v).Number
            $L = (Get-Partition -DiskNumber $dn | Where-Object { $_.Size -gt 5GB -and $_.DriveLetter } | Select-Object -First 1).DriveLetter
            & $PSCommandPath -Root $Root -W "${L}:"
        } finally { Dismount-DiskImage -ImagePath $v | Out-Null }
        if ($v -like 'E:*') { Write-VolumeCache E }
    }
    return
}
if (-not $W) { throw 'stage_svc19041: -W <mounted root> or -Vhds required' }
$s32 = "$W\Windows\System32"; $cfg = "$s32\config"
$wim = Join-Path $Root '_scratch\wimmnt\Windows\System32'
$w10sys = "$wim\config\SYSTEM"; $w10sw = "$wim\config\SOFTWARE"
$hc = Join-Path $Root 'tools\hive_copy.py'; $hd = Join-Path $Root 'tools\hive_dump.py'
function Set-Hive($hive, [string[]]$KeyArgs, $src) {
    $tmp = Join-Path $env:TEMP 'svc19041_hive.new'
    if (-not $src) { $src = $hive }
    python -I $hc $src $hive $tmp @KeyArgs | Select-Object -Last 1
    if ($LASTEXITCODE) { throw "hive_copy $hive failed" }
    $h = (Get-Item -LiteralPath $hive -Force).Attributes; attrib -h -s $hive
    Copy-Item $tmp $hive -Force; (Get-Item -LiteralPath $hive -Force).Attributes = $h; Remove-Item $tmp
    Get-ChildItem (Split-Path $hive) -Force -Filter "$(Split-Path $hive -Leaf).LOG*" | Remove-Item -Force -ErrorAction SilentlyContinue
}
function Put-Signed($src, $dst) {   # keep the destination's ACL (TrustedInstaller owner) when replacing an inbox file
    try { [IO.File]::OpenRead($src).Close() } catch { "  $(Split-Path $src -Leaf): source unreadable (WIM mount), skipped"; return }
    if (Test-Path -LiteralPath $dst) {
        $acl = Get-Acl -LiteralPath $dst
        takeown /f $dst /a | Out-Null; icacls $dst /grant '*S-1-5-32-544:F' | Out-Null
        Copy-Item $src $dst -Force; Set-Acl -LiteralPath $dst -AclObject $acl
    } else { Copy-Item $src $dst }
    "  $(Split-Path $dst -Leaf) -> $((Get-Item $dst).VersionInfo.FileVersion)"
}

# --- E.9: 19041 driver store (FileRepository + DRIVERS hive + missing inbox INFs + their catalogs), DeviceInstall auto-start.
$x = Join-Path $Root '_scratch\drvstore19041\1\Windows'
$cr = 'CatRoot\{F750E6C3-38EE-11D1-85E5-00C04FC295EE}'
robocopy "$x\System32\DriverStore\FileRepository" "$s32\DriverStore\FileRepository" /E /B /XC /XN /XO /R:0 /W:0 /NFL /NDL /NP /NJH /NJS | Out-Null
if ($LASTEXITCODE -ge 8) { throw "E.9 robocopy store $LASTEXITCODE" }
robocopy "$x\INF" "$W\Windows\INF" *.inf /B /XC /XN /XO /R:0 /W:0 /NFL /NDL /NP /NJH /NJS | Out-Null
if ($LASTEXITCODE -ge 8) { throw "E.9 robocopy inf $LASTEXITCODE" }
$nc = 0; foreach ($c in Get-Content (Join-Path $Root 'vm\e9_needcats.txt')) {
    $d = "$s32\$cr\$c"; if (-not (Test-Path -LiteralPath $d)) { Copy-Item -LiteralPath "$wim\$cr\$c" $d; $nc++ } }
Get-ChildItem $cfg -Force -Filter 'DRIVERS*' | Remove-Item -Force
Copy-Item "$x\System32\config\DRIVERS" "$cfg\DRIVERS"
Set-Hive "$cfg\SYSTEM" @('set:CCS\Services\DeviceInstall\Start=dword:2')
"E.9: 19041 driver store + DRIVERS hive, $nc catalogs added, DeviceInstall Start=2"

# --- E.9b: 19041 network setup chain (netcfgx -> NetSetupShim -> NetSetupSvc/Engine/Api); the 19041 ndis needs the
# NetworkSetup2 property store that only the 19041 class installer/NetSetupSvc writes (Win7 netcfgx -> problem 31).
$n = Join-Path $Root '_scratch\net19041\1\Windows\System32'
foreach ($f in 'netcfgx.dll', 'NetSetupApi.dll', 'NetSetupEngine.dll', 'NetSetupShim.dll', 'NetSetupSvc.dll', 'en-US\netcfgx.dll.mui', 'en-US\NetSetupSvc.dll.mui') {
    Put-Signed "$n\$f" "$s32\$f" }
Set-Hive "$cfg\SYSTEM" @('CCS\Services\NetSetupSvc') $w10sys
$ns = (python -I $hd "$cfg\SOFTWARE" 'Microsoft\Windows NT\CurrentVersion\Svchost' | Where-Object { $_ -like 'netsvcs `[7`] = *' }) -replace '^netsvcs \[7\] = ', ''
if (-not $ns) { throw 'netsvcs group not found' }
$sw = @('set:Classes\CLSID\{5B035261-40F9-11D1-AAEC-00805FC1270E}\InProcServer32\=sz:C:\Windows\System32\NetSetupShim.dll')
if ($ns -notmatch '(^|;)NetSetupSvc(;|$)') { $sw += "set:Microsoft\Windows NT\CurrentVersion\Svchost\netsvcs=msz:$ns;NetSetupSvc" }
Set-Hive "$cfg\SOFTWARE" $sw
'E.9b: 19041 netcfgx/NetSetup*, Services\NetSetupSvc, CNetCfg -> NetSetupShim, netsvcs += NetSetupSvc'

# --- E.9c: Control\DevQuery (cfgmgr32 DevCreateObjectQuery; without it NetSetupSvc throws, hangs START_PENDING) and
# NetworkSetup2 interface property bags for already-installed physical adapters (ndis builds its interface list at boot).
Set-Hive "$cfg\SYSTEM" @('CCS\Control\DevQuery') $w10sys
$af = Join-Path $env:TEMP 'svc19041_netif.txt'
python -I (Join-Path $Root 'tools\netif_offline.py') "$cfg\SYSTEM" $af
if ($LASTEXITCODE) { throw 'netif_offline failed' }
if ((Get-Content $af | Where-Object { $_ }).Count) { Set-Hive "$cfg\SYSTEM" @("@$af") }
'E.9c: Control\DevQuery, NetworkSetup2 bags for installed NICs'

# --- E.9d: 19041 Task Scheduler (schedsvc + UBPM). 19041 services.exe registers service triggers through dabapi -> UBPM
# (inside Schedule); with the Win7 Schedule every registration fails (1722) and trigger-start services never start.
# Chain: Schedule -> SystemEventsBroker -> BrokerInfrastructure (+ TimeBrokerSvc, Resource Manager in PsmServiceExtHost).
foreach ($f in 'schedsvc.dll', 'ubpm.dll', 'dab.dll', 'BrokerLib.dll', 'SystemEventsBrokerServer.dll', 'SystemEventsBrokerClient.dll',
               'csystemeventsbrokerclient.dll', 'TimeBrokerClient.dll', 'TimeBrokerServer.dll', 'psmsrv.dll', 'bisrv.dll', 'bi.dll',
               'resourcepolicyclient.dll', 'PsmServiceExtHost.dll',
               'en-US\schedsvc.dll.mui', 'en-US\ubpm.dll.mui', 'en-US\dab.dll.mui', 'en-US\BrokerLib.dll.mui', 'en-US\SystemEventsBrokerServer.dll.mui') {
    Put-Signed "$wim\$f" "$s32\$f" }
#   bi.dll: delay-loaded BiEnumerateUserContexts (SEB 0x54f without it). PsmServiceExtHost.dll: RM RPC server for
#   CrmRegister (UbpmInitialize 1753). TimeBrokerServer.dll: TbCreateCEvent (UbpmInitialize throws 0x6d9).
Set-Hive "$cfg\SYSTEM" @('CCS\Services\Schedule', 'CCS\Services\SystemEventsBroker', 'CCS\Services\BrokerInfrastructure',
                         'CCS\Services\TimeBrokerSvc', 'CCS\Control\Ubpm') $w10sys
#   Control\Ubpm: UbpmInitialize -> RegOpenKeyEx(Control\Ubpm), missing on Win7 -> 2 -> Schedule bails out.
$hex = { param($s) ([Text.Encoding]::Unicode.GetBytes($s + [char]0) | ForEach-Object { $_.ToString('x2') }) -join '' }
$ip = & $hex '%SystemRoot%\system32\svchost.exe -k BrokerInfra -p'
$tp = & $hex '%SystemRoot%\system32\svchost.exe -k TimeBrokerGrp -p'
#   FullProcessInformationSID: psmsrv (BI) reads it; missing on Win7 -> c0000034 -> service error 2.
$sx = @('set:CCS\Control\Windows\FullProcessInformationSID=raw:3:0106000000000005500000005ef30fb18164ae04b14ca22914b14c21a6568656')
#   Start=2 (19041 default): UBPM must be up at boot so services.exe can register the service triggers.
foreach ($s in 'BrokerInfrastructure', 'SystemEventsBroker', 'Schedule') { $sx += "set:CCS\Services\$s\Start=dword:2" }
#   Own svchost groups: the brokers do not share the Win7-era DcomLaunch host; TimeBrokerSvc (LocalService) not in
#   Win7's LocalServiceNetworkRestricted host (eventlog/DHCP).
foreach ($s in 'BrokerInfrastructure', 'SystemEventsBroker') { $sx += "set:CCS\Services\$s\ImagePath=raw:2:$ip" }
$sx += "set:CCS\Services\TimeBrokerSvc\ImagePath=raw:2:$tp"
#   TimeBrokerSvc is RPC-trigger-started, but the trigger is handled by UBPM inside Schedule itself -> start it as a dependency.
$sx += 'set:CCS\Services\Schedule\DependOnService=msz:RPCSS;SystemEventsBroker;TimeBrokerSvc'
Set-Hive "$cfg\SYSTEM" $sx
#   NetworkServiceTriggers\Triggers: dab DabInitialize (SEB) opens+clears it; missing -> 0x54f.
#   BackgroundModel: BI brokered-event registry; TimeBroker {b5ccd5ef-4238-440b-bba0-999f828f1cfe} missing ->
#   BriCreateBrokeredEvent 1710 (RPC_S_OBJECT_NOT_FOUND) -> UbpmInitialize throws -> Schedule bails out.
Set-Hive "$cfg\SOFTWARE" @('Microsoft\Windows\CurrentVersion\NetworkServiceTriggers\Triggers', 'Microsoft\Windows NT\CurrentVersion\BackgroundModel') $w10sw
$sv = 'Microsoft\Windows NT\CurrentVersion\Svchost'
Set-Hive "$cfg\SOFTWARE" @("set:$sv\BrokerInfra=msz:BrokerInfrastructure;SystemEventsBroker", "set:$sv\TimeBrokerGrp=msz:TimeBrokerSvc")
'E.9d: 19041 Schedule/UBPM + SystemEventsBroker + BrokerInfrastructure + TimeBrokerSvc (Start=2, own svchost groups)'
