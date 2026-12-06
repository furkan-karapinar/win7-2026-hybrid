# Stage the Win10 (19041) kernel + boot chain onto a COPY of the pristine Win7 disk. Claude, 2026-11-26.
#   vm\win7_base.vhd  (pristine, never modified)  ->  vm\w10k.vhd (test disk)
# Boot chain: 10.0 PCAT bootmgr -> 10.0 winload.exe -> out\w10k\ntoskrnl.exe (6.1-ordered syscall table, test-signed)
param([string]$Base = "$PSScriptRoot\..\vm\win7_base.vhd", [string]$Test = "$PSScriptRoot\..\vm\w10k.vhd",
      [switch]$NoCopy, [switch]$W7Theme, [switch]$Debug, [switch]$BootDebug, [switch]$DwmBreak, [switch]$XmmTest, [string[]]$ExtraBcd = @(),
      [switch]$Net10,
      # N18 Faz E.1: home-user profile - services a home PC does not need (or that cost CPU/disk in this mix) off
      [switch]$HomeProfile,
      # N18 Faz E.2: native VHD boot from a USB disk (Ventoy vhdboot) on real hardware + offline-injected host drivers
      [switch]$UsbBoot, [switch]$Svc19041, [string]$AddDrivers = '',
      [switch]$Ntdll10, [switch]$Dwm7, [switch]$Lui7, [string[]]$RunAtLogon = @(), [string[]]$Dwm7Reg = @(), [string[]]$SoftReg = @(),[string]$Wim = "$PSScriptRoot\..\_scratch\wimmnt", [string[]]$Usr10 = @('smss.exe', 'csrss.exe', 'csrsrv.dll', 'basesrv.dll', 'winsrv.dll', 'sxssrv.dll',
                                 'win32k.sys', 'win32kbase.sys', 'win32kfull.sys', 'cdd.dll'),
      [string[]]$Csr10 = @('csrss.exe', 'csrsrv.dll', 'basesrv.dll', 'winsrv.dll', 'winsrvext.dll', 'sxssrv.dll', 'sxs.dll',
                           'kernel32.dll', 'kernelbase.dll', 'user32.dll', 'gdi32.dll', 'gdi32full.dll', 'win32u.dll',
                           'combase.dll', 'rpcrt4.dll', 'cfgmgr32.dll', 'msvcp_win.dll', 'ucrtbase.dll',
                           # N16s: 19041 gdi32full Uniscribe delay-loads ShapingGetGlyphs & co. from TextShaping.dll
                           # (absent on Win7) -> ScriptShape E_FAIL -> LpkDrawTextEx width 0 -> DrawText draws nothing
                           'textshaping.dll'),
      [string[]]$Core10 = @('wininit.exe', 'services.exe', 'advapi32.dll', 'userenv.dll', 'sspicli.dll', 'cryptbase.dll',
                            'bcryptprimitives.dll', 'wininitext.dll', 'gpapi.dll', 'wtsapi32.dll', 'kernel.appcore.dll', 'authz.dll',
                            'devobj.dll', 'dpapi.dll', 'eventaggregation.dll', 'msvcrt.dll', 'profapi.dll', 'sechost.dll', 'bcrypt.dll',
                            'crypt32.dll', 'cryptsp.dll', 'wintrust.dll', 'secur32.dll', 'winsta.dll', 'powrprof.dll', 'umpdc.dll',
                            # N18 F.6: 19041 wintrust's catalog-DB RPC client needs the 19041 CryptSvc + its catalog DB
                            # (cryptcatsvc, loaded via the CryptsvcDllCtrl key below); with the Win7 cryptsvc every catalog
                            # lookup failed 1717 -> UAC 'Publisher: Unknown', Control Panel Device Manager error 577
                            'cryptsvc.dll', 'cryptcatsvc.dll',
                            'ntmarta.dll', 'samlib.dll', 'samcli.dll', 'netutils.dll', 'logoncli.dll', 'srvcli.dll', 'dsrole.dll',
                            'ws2_32.dll', 'iphlpapi.dll', 'dnsapi.dll', 'dnsrslvr.dll', 'nrpsrv.dll', 'nsi.dll', 'wldap32.dll', 'msasn1.dll', 'devrtl.dll',
                            'spinf.dll', 'regapi.dll', 'rmclient.dll', 'profext.dll', 'usermgrcli.dll',
                            'lsass.exe', 'lsasrv.dll', 'samsrv.dll', 'msv1_0.dll', 'kerberos.dll', 'negoexts.dll', 'schannel.dll',
                            'wdigest.dll', 'tspkg.dll', 'pku2u.dll', 'cloudap.dll', 'msprivs.dll', 'scecli.dll', 'efslsaext.dll',
                            'cryptdll.dll', 'ncrypt.dll', 'ntlmshared.dll', 'shcore.dll',
                            'dpapisrv.dll', 'ntasn1.dll', 'sspisrv.dll', 'ntdsapi.dll', 'dsparse.dll', 'kdscli.dll', 'vaultcli.dll',
                            'wevtapi.dll', 'feclient.dll', 'mpr.dll', 'cryptngc.dll',
                            'scesrv.dll', 'esent.dll', 'setupapi.dll', 'wer.dll', 'policymanager.dll', 'wudfplatform.dll',
                            'dabapi.dll', 'capauthz.dll',
                            'kerbclientshared.dll', 'dsreg.dll', 'cldapi.dll', 'ngclocal.dll', 'httpprxc.dll', 'wldp.dll',
                            'firewallapi.dll', 'netprovfw.dll', 'dbgcore.dll', 'wintypes.dll', 'coml2.dll', 'mdmregistration.dll',
                            'efswrt.dll', 'deviceaccess.dll', 'etwrundown.dll',
                            'cabinet.dll', 'certpoleng.dll', 'clbcatq.dll', 'credui.dll', 'efscore.dll', 'fveapi.dll', 'imm32.dll',
                            'netlogon.dll', 'ole32.dll', 'oleaut32.dll', 'rpcrtremote.dll', 'winbio.dll', 'winhttp.dll', 'wkscli.dll',
                            'gmsaclient.dll', 'iertutil.dll', 'msvcp110_win.dll',
                            # N18 C.8b (dwm7bw): 19041 credui delay-loads its worker (ext-ms-win-security-credui-internal ->
                            # wincredui.dll); without it Win7 consent.exe exits 0x32 right after switching to the secure desktop
                            'wincredui.dll',
                            # N12e: Win7 copies lack exports the 19041 lsass chain delay-imports (C06D007F) - mixcheck.py
                            'dhcpcsvc.dll', 'dhcpcsvc6.dll', 'tbs.dll', 'imagehlp.dll', 'dbghelp.dll', 'efsutil.dll',
                            'netapi32.dll', 'wmiclnt.dll', 'edputil.dll',
                            # N12f: kerberos!KerbSetDomainName -> netprovfw!NetpProvDomainJoinLicensingCheck is a
                            # forwarder to JOINUTIL (bn80: lsasrv SpExceptionFilter fail-fast C06D007F)
                            'joinutil.dll',
                            # N12h: Win7 svchost cannot init COM on the 19041 combase, and Win7 umpnpmgr/rpcepmap import
                            # functions the Win10 kernel/ntdll no longer has -> DcomLaunch/RPCSS layer from 19041
                            'svchost.exe', 'rpcss.dll', 'umpnpmgr.dll', 'rpcepmap.dll', 'umpo.dll', 'umpoext.dll',
                            # N13: Win10 LSM is a DcomLaunch service (lsm.dll); 19041 winsta!WaitForLsmStart waits for
                            # its ready event (Win7 had lsm.exe started by the Win7 wininit)
                            'lsm.dll',
        # N13b: Win7 dwmapi imports user32!SfmDxBindSwapChain/SfmDxReleaseSwapChain (gone in 19041) -> lsm.dll load
        # failed in svchost (closure.py). 19041 dwmapi covers every named + ordinal import of the Win7 modules (ordcheck.py)
        'dwmapi.dll',
        # N14: 19041 win32k renders fonts in the session's User-Mode Font Driver host; every GUI process' user32 init
        # waits for it (GreWaitForTextReady). Launched + registered by compat\wlumfd (Win7 winlogon has no UMFD code).
        'fontdrvhost.exe',
        # N16: 19041 win32k presents the desktop only through DWM (no XDDM/CDD direct path); Win7 winlogon never starts
        # it. compat\wlumfd calls 19041 dwminit!DwmpCreateSessionProcess(session). Static closure: tools\deps10v.py
        'dwm.exe', 'dwminit.dll', 'udwm.dll', 'dwmcore.dll', 'dwmredir.dll', 'dwmghost.dll', 'ism.dll', 'ninput.dll',
        'wuceffects.dll', 'dcomp.dll', 'coremessaging.dll', 'coreuicomponents.dll', 'd2d1.dll', 'd3d11.dll',
        'd3d10warp.dll', 'dxgi.dll', 'd3dcompiler_47.dll',
        'windowscodecs.dll',  # bn114: Win7 WIC -> dwm exits 88982F0B WINCODEC_ERR_UNSUPPORTEDVERSION
        # N16l (tools\sysmap.py, reports\sysmap): 19041 d3d11 delay-loads dxcore.dll (adapter factory, D3DKMT wrappers)
        # which the Win7 image does not have; 19041 udwm delay-imports uxtheme!GetUserColorPreference /
        # GetColorFromPreference / GetThemeAnimation* / GetThemeTimingFunction, absent from the Win7 uxtheme. The 19041
        # uxtheme exports a strict superset of the Win7 one (export_loss.tsv: no Win7-only export).
        'dxcore.dll', 'uxtheme.dll',
        # N16m: theme subsystem must be 19041 as a whole. 19041 uxtheme forwards the ordinals the Win7 theme service
        # and uxinit bind to (#31 Remote_InitUserTheme, #77 LoadTheme, #78-83 ThemeSection_*) to SHUNIMPL (tools\ordmap.py),
        # so a Win7 Themes service cannot load any theme -> udwm!CDesktopManager::LoadTheme OpenThemeData("DWMWindow")
        # fails 80070490 (bn137). Win7 winlogon's uxinit ordinals 7-12 match the 19041 uxinit (#14 ThemesOnWinlogonSetup
        # is gone; only used in setup mode). The 19041 aero.msstyles (DWMWindow/DWMTouch/DWMPen classes) is put below.
        'uxinit.dll', 'themeservice.dll',
        # N16n: Win7 d3d9 needs user32!SfmDxGetSwapChainStats and binds dwmapi #125/#126 to other 19041 functions;
        # Win7 wow64 needs ntdll!LdrHotPatchRoutine and cannot drive the 19041 SysWOW64 ntdll staged above.
        'd3d9.dll', 'wow64.dll', 'wow64win.dll', 'wow64cpu.dll',
        # N18 Faz C.19b: Win7 ddraw opens the 19041 UMD (d3d10warp, Basic Render) itself and hands it a Win7-sized
        # D3DDDI_DEVICECALLBACKS; 19041 warp copies the full WDDM2 table and calls slot 0x8C (index 35) -> stack garbage
        # (32-bit dxdiag: call 0x2003 = D3D_UMD_INTERFACE_VERSION_WIN7 left on ddraw's stack). 19041 ddraw passes the full table.
        'ddraw.dll',
        # N18 Faz A.3 (dwm7h, d3dlog7): Win7 d3d10_1core/d3d10core create devices through dxgi!DXGID3D10CreateDevice /
        # DXGID3D10CreateLayeredDevice / DXGID3D10RegisterLayers, which the 19041 dxgi stubs to E_NOTIMPL -> every
        # D3D10CreateDevice1 (hardware, WARP, any level) fails 80004001 -> Win7 dwmcore 8898008D -> no composition.
        # The 19041 d3d10 family runs on d3d11 instead (same exports).
        'd3d10.dll', 'd3d10core.dll', 'd3d10_1.dll', 'd3d10_1core.dll'),
      [string[]]$Drv10 = @('npfs.sys', 'msfs.sys', 'dxgkrnl.sys', 'dxgmms2.sys', 'watchdog.sys', 'hidparse.sys',
        'monitor.sys',   # bn117: Win7 monitor.sys -> DISPLAY\Default_Monitor CM_PROB_FAILED_ADD C0000023, dwm 80070490
        # N18 E.1: Win7 processor power drivers on the 19041 kernel: amdppm!RegisterKernelCStates corrupts the kernel
        # RB tree (0x139/1d under WHPX, any AMD host). Same failure class expected for intelppm/processr -> all 19041.
        'amdppm.sys', 'intelppm.sys', 'processr.sys',
        # N18 E.8: Win7 CmBatt/battc on the 19041 kernel + acpi.sys (laptop): CmBatt 6.1 has no ACPI 4.0 _BIX support
        # and Win7 battc predates the in-kernel composite battery (Win8+) -> battery 0%/flag 0x6, AC 0, ~64
        # WM_POWERBROADCAST/s and one System thread ~80% of a core. Catalog-signed 19041 pair (same class as amdppm).
        'CmBatt.sys', 'battc.sys'))
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
$w10 = Join-Path $root 'bin\win10set\1\Windows'
if (-not $NoCopy) { if (Test-Path $Test) { attrib -r $Test }; Copy-Item (Resolve-Path $Base) $Test -Force; attrib -r $Test; "copied base -> $Test" }
$Test = (Resolve-Path $Test).Path
Mount-DiskImage -ImagePath $Test -StorageType VHD | Out-Null
Start-Sleep 2
$part = Get-DiskImage -ImagePath $Test | Get-Disk | Get-Partition | Where-Object { $_.Size -gt 1GB } | Select-Object -First 1
$W = "$($part.DriveLetter):"
"mounted at $W"
function Put($src, $dst) {
    if (Test-Path $dst) { attrib -s -h -r $dst; takeown /f $dst /a | Out-Null; icacls $dst /grant '*S-1-5-32-544:F' | Out-Null }
    try { Copy-Item $src $dst -Force -ErrorAction Stop }
    catch {   # N19a/E.4c: transient "Access denied" (scanner lock; consent.exe, fsdepends.sys): retry, then fail loudly
        for ($i = 1; $i -le 5; $i++) { Start-Sleep 2; try { Copy-Item $src $dst -Force -ErrorAction Stop; return } catch { if ($i -eq 5) { throw } } } }
}
try {
    $s32 = "$W\Windows\System32"
    # every 10.0 kernel-side file extracted from install.wim (consistent 19041.1288 set)
    Get-ChildItem "$w10\System32" -Recurse -File | ForEach-Object {
        $rel = $_.FullName.Substring("$w10\System32".Length + 1)
        Put $_.FullName (Join-Path $s32 $rel)
    }
    if ($Ntdll10) {
        # -Ntdll10: stock Microsoft-signed 19041 kernel (already copied above, 10.0 syscall numbers) + the signed
        # 19041 ntdll (x64 + WOW64) from install.wim. The 10.0 kernel accepts it; Win7 user mode runs on top of it.
        Put "$Wim\Windows\System32\ntdll.dll" "$s32\ntdll.dll"
        Put "$Wim\Windows\SysWOW64\ntdll.dll" "$W\Windows\SysWOW64\ntdll.dll"
        'Ntdll10: stock 19041 ntoskrnl + 19041 ntdll (System32, SysWOW64)'
        # Protected early processes need a Windows-signed image (Win7 ones are catalog-signed only):
        #   smss.exe: CI!CipReportAndReprieveUMCIFailure in StartFirstUserProcess -> 0x5A after continue.
        foreach ($f in $Usr10) { Put "$Wim\Windows\System32\$f" "$s32\$f"; "Ntdll10: 19041 $f" }
        # 19041 kernel drivers the 10.0 user-mode core needs:
        #   npfs/msfs: 10.0 smss SmpCreateProtectedPrefixes creates \Device\NamedPipe\ProtectedPrefix\... directories;
        #   Win7 npfs/msfs have no directory support -> C000000D -> 0xC000021A (Session Manager Initialization).
        foreach ($f in $Drv10) { Put "$Wim\Windows\System32\drivers\$f" "$s32\drivers\$f"; "Ntdll10: 19041 drivers\$f" }
        if ($UsbBoot) {
            # N18 E.2: 19041 boot path for VHD-on-USB (vhdmp + exFAT host volume + USB/UASP storage) and the laptop input
            # stack (I2C HID touchpad over AMD GPIO/I2C, PS/2 keyboard, USB HID). Win7 vhdmp/usbstor/i8042prt/HID class
            # drivers on the 19041 kernel are the same mismatch class as amdppm (E.1); uaspstor/hidi2c/SpbCx/GPIO are absent.
            foreach ($f in 'vhdmp.sys exfat.sys uaspstor.sys USBSTOR.SYS hidclass.sys hidi2c.sys hidusb.sys kbdhid.sys mouhid.sys kbdclass.sys mouclass.sys i8042prt.sys SpbCx.sys msgpioclx.sys msgpiowin32.sys acpiex.sys mssmbios.sys amdxata.sys usbccgp.sys fsdepends.sys' -split ' ') {
                Put "$Wim\Windows\System32\drivers\$f" "$s32\drivers\$f" }
            'UsbBoot: 19041 vhdmp/exfat/USB storage/HID/GPIO drivers' }
        if ($Net10) {
            # N18 Faz D.1: the Win7 network/SMB kernel stack on the 19041 kernel was the main incompatibility (TDI.SYS
            # 0x3B/0x50 bugchecks, MRxSmb10 C00000FB, srvnet 1077, ipconfig without adapters). Move the whole stack to
            # 19041 (closure: tools\netstack10.py; SMB1 srv/mrxsmb10 and wfplwf have no 19041 image, wfplwfs replaces
            # wfplwf under the same filter GUID, msquic is a new import of mrxsmb/srvnet/http) together with the
            # user-mode services that talk to it through IOCTLs/RPC (19041 nsi/iphlpapi/wkscli/srvcli were already staged
            # -> Win7 nsisvc answered "procedure number out of range"). Static closure: tools\deps10v.py (all 10.0 already).
            # Signatures: embedded or Package05* catalogs (copied below); csc.sys -> OfflineFiles catalog.
            $NetDrv10 = 'ndis netio tcpip tcpipreg fwpkclnt afd tdi tdx netbt netbios pacer wfplwfs nsiproxy lltdio rspndr ' +
                        'wanarp tunnel ndiswan ndistapi raspptp rasl2tp raspppoe rassstp agilevpn ndproxy mpsdrv mup rdbss ' +
                        'csc dfsc bowser mrxsmb mrxsmb20 srv2 srvnet http msquic'
            $NetUsr10 = 'nsisvc winnsi dhcpcore dhcpcore6 wkssvc srvsvc bfe fwpuclnt mpssvc httpapi fwbase fwpolicyiomgr wfapigp sscore sscoreext resutils clusapi netprofm netprofmsvc npmproxy nlasvc ncsi nlaapi'   # netprofm..nlaapi (N18 D.5): 19041 Network List/NLA services; 19041 mpssvc calls slot 29 of the 30-method INetworkListManagerPrivate (Win7 netprofm: 18 -> NULL -> AV, MpsSvc 1067). wfapigp: 19041 FWPolicyIOMgr loads it, it registers the GP lock fns via FWSetGPHelperFnPtrs (Win7 copy does not -> FWGPLock calls NULL, svchost AV, BFE+MpsSvc 1067, N18 D.4); fwbase/FWPolicyIOMgr: mpssvc delay-loads (MpsSvc svc exit 127); sscore: 19041 srvsvc GetProcAddress SsCore*Ex/*ForInstance (LanmanServer 127, N18 D.2): sscore delay-loads sscoreext; srvsvc GetProcAddress resutils!ClusterFileShare*; 19041 resutils imports 19041 clusapi
            $dd = "$Wim\Windows\System32\drivers"
            foreach ($f in $NetDrv10 -split ' ') {
                $src = Get-ChildItem $dd -Filter "$f.sys" | Select-Object -First 1   # case as in the image (FWPKCLNT.SYS)
                Put $src.FullName "$s32\drivers\$($src.Name)"
            }
            foreach ($f in $NetUsr10 -split ' ') {
                Put "$Wim\Windows\System32\$f.dll" "$s32\$f.dll"
                # en-US MUIs: wimmnt ones are unreadable placeholders (1920) -> 7-Zip extract in _scratch\w10x first.
                # Without bfe.dll.mui the 19041 BFE stops with 15100 (ERROR_MUI_FILE_NOT_FOUND) -> no MpsSvc.
                foreach ($mui in "$root\_scratch\w10x\1\Windows\System32\en-US\$f.dll.mui", "$Wim\Windows\System32\en-US\$f.dll.mui") {
                    if (Test-Path $mui) { try { Put $mui "$s32\en-US\$f.dll.mui"; break } catch { "  Net10: MUI skipped (unreadable): $mui" } }
                }
            }
            # N18 D.3: Win7 route/arp/ipconfig and the netsh 'interface ipv4/ipv6' helper (netiohlp) call NSI with Win7
            # struct sizes; nsi/iphlpapi/winnsi are 19041 here -> "The data area passed to a system call is too small"
            # (route print, netstat -r shells route, ipconfig /all, netsh int ipv4 show route). The 19041 builds have
            # 0 import gaps on this image and work with the Win7 netsh host.
            foreach ($f in 'route.exe arp.exe ipconfig.exe netiohlp.dll' -split ' ') {
                $src = Get-ChildItem "$Wim\Windows\System32" -Filter $f | Select-Object -First 1   # wim case: ROUTE.EXE
                $dst = Get-ChildItem $s32 -Filter $f | Select-Object -First 1
                Put $src.FullName "$s32\$(if ($dst) { $dst.Name } else { $f })"
                foreach ($mui in "$root\_scratch\w10x\1\Windows\System32\en-US\$f.mui", "$Wim\Windows\System32\en-US\$f.mui") {
                    if (Test-Path $mui) { try { Put $mui "$s32\en-US\$f.mui"; break } catch { "  Net10: MUI skipped (unreadable): $mui" } }
                }
            }
            Get-ChildItem "$Wim\Windows\System32\CatRoot\{F750E6C3-38EE-11D1-85E5-00C04FC295EE}" -Filter 'Microsoft-Windows-OfflineFiles-merged-Package*.cat' |
                ForEach-Object { Put $_.FullName "$s32\CatRoot\{F750E6C3-38EE-11D1-85E5-00C04FC295EE}\$($_.Name)" }
            "Net10: 19041 network/SMB stack ($(@($NetDrv10 -split ' ').Count) drivers, $(@($NetUsr10 -split ' ').Count) user-mode DLLs)"
        }
        # Many 19041 images carry no embedded signature (win32k trio, cdd, watchdog, hidparse, csrsrv/basesrv/winsrv/
        # sxssrv): they are signed through catalogs. Without the 19041 catalogs CI cannot verify them -> C0000428
        # (session smss Kmode load fails -> 0xC000021A). Add the Microsoft-signed 19041 catalogs (unique names, no Win7
        # catalog is replaced). Found with tools\cat_find.py.
        # 19041 user-mode core in System32: apiset-resolved hosts (kernelbase via api-ms-win-core-*) are always loaded
        # from System32, so a side-by-side csr10 directory cannot work (bn34: csr10\winsrv still got the Win7
        # SYSTEM32\kernelbase -> C0000138 ordinal 1). The Win7 shell/app layer stays on top of these.
        # N16n: side-by-side Win7 originals of DLLs the 19041 core replaces below, for the Win7 importers that need the
        # Win7 exports/ordinals (compat\w7fwd\patchlist.txt re-points them; same-length names, 0 unresolved imports).
        $sbs = [ordered]@{ 'wer.dll' = 'wr7.dll'; 'firewallapi.dll' = 'firewallap7.dll'; 'vaultcli.dll' = 'vaultcl7.dll';
                           'iertutil.dll' = 'iertutw7.dll'; 'gpapi.dll' = 'gpap7.dll'
                           # N19a: Win7 consent.exe -> 19041 credui!CredUIPromptForWindowsCredentialsWorker = 0x1f
                           # (ERROR_GEN_FAILURE, WPP GetConsent msg 27); the Win7 credui draws the Win7 consent UI itself
                           'credui.dll' = 'credu7.dll'
                           # N19a: ...which shows it through CLSID_AuthUICredUI {745a5add-..} = the Win7 authui (19041 has no
                           # such class; System32\authui.dll is the 19041 LogonUI one) -> SOFTWARE step re-points the CLSID
                           'authui.dll' = 'authu7.dll' }
        foreach ($k in $sbs.Keys) {
            if ((Get-FileHash "$s32\$k").Hash -ne (Get-FileHash (Join-Path $root "_scratch\w7bin\$k")).Hash) { throw "base $k is not the Win7 original" }
            Put "$s32\$k" "$s32\$($sbs[$k])"
        }
        Put (Join-Path $root '_scratch\w7cred\credui.dll.mui') "$s32\tr-TR\credu7.dll.mui"   # N19a: Win7 tr-TR strings
        Put (Join-Path $root '_scratch\w7cred\authui.dll.mui') "$s32\tr-TR\authu7.dll.mui"
        "Ntdll10: side-by-side Win7 $($sbs.Values -join ', ')"
        foreach ($f in $Csr10) { Put "$Wim\Windows\System32\$f" "$s32\$f" }
        "Ntdll10: 19041 user-mode core in System32 ($($Csr10.Count) files)"
        # wininit/services are PPL in 19041: a catalog-signed Win7 wininit fails CI (CipReportAndReprieveUMCIFailure,
        # C0000428 -> 0xC000021A, bn48), and every DLL a PPL loads must be Windows-signed too. 19041 wininit + services
        # + their static closure and common delay loads, + the 19041 LSA stack (Win7 lsasrv lacks ordinal 1 that the
        # 19041 lsass extension loader needs -> C0000138 in lsass, services.exe dies, bn51) (tools\deps10u.py).
        foreach ($f in $Core10) { Put "$Wim\Windows\System32\$f" "$s32\$f" }
        "Ntdll10: 19041 PPL core ($($Core10.Count) files)"
        # Matching en-US MUIs: 19041 lsasrv reads well-known SID names from lsasrv.dll.mui; the Win7 MUI lacks them ->
        # LsapDbInitializeWellKnownValues C0000089 -> LsapInitLsa fails (no security packages) -> services exits (bn61).
        $nm = 0
        foreach ($f in $Csr10 + $Core10) {
            $mui = "$Wim\Windows\System32\en-US\$f.mui"
            # some wimmnt files are unreadable placeholders (uxtheme.dll.mui: ERROR_CANT_ACCESS_FILE) - keep the Win7 MUI
            if (Test-Path $mui) { try { Put $mui "$s32\en-US\$f.mui"; $nm++ } catch { "  MUI skipped (unreadable): $f.mui" } }
        }
        "Ntdll10: 19041 en-US MUIs ($nm files)"
        # Display: 19041 dxgkrnl only drives WDDM miniports; the Win7 XDDM vga/vgapnp/VgaSave are invisible to it and
        # csrss hangs forever in Win32kBaseUserInitialize -> watchdog!SMgrNotifySessionChange -> dxgkrnl wait (bn45,
        # found with tools\qmp_threads.py). Add the in-box WDDM fallback BasicDisplay + BasicRender (DriverStore, signed
        # via Package0516 catalog); the hive part binds the QEMU std-VGA device to BasicDisplay.
        # No Services\BasicRender key on purpose: when it exists, dxgkrnl!DpiInitializeGlobalState makes the session
        # create (DpiSessionCreateCallback) also wait for the ROOT\BasicRender adapter, which cannot install on the Win7
        # hive (no DriverDatabase -> CM_PROB_FAILED_INSTALL C0000490) -> csrss waits forever.
        # N16: DWM (19041) needs the render adapter (WARP runs on BasicRender) - dwm.exe exited E0464645 without it (bn107).
        # The hive part now writes ROOT\BASICRENDER\0000 as an already-installed devnode (Service/Driver/ConfigFlags=0,
        # class key {4d36e97d}\0999), the same trick as the PCI VGA -> BasicDisplay binding, plus Services\BasicRender.
        $fr = "$s32\DriverStore\FileRepository"
        takeown /f $fr /a | Out-Null; icacls $fr /grant '*S-1-5-32-544:F' | Out-Null
        foreach ($d in 'basicdisplay.inf_amd64_65ab9a260dbf7467', 'basicrender.inf_amd64_df49c4daa6251397') {
            $src = "$Wim\Windows\System32\DriverStore\FileRepository\$d"; $dst = "$s32\DriverStore\FileRepository\$d"
            New-Item -ItemType Directory -Force $dst | Out-Null
            takeown /f $dst /a | Out-Null; icacls $dst /grant '*S-1-5-32-544:(OI)(CI)F' | Out-Null
            Get-ChildItem $src -File | ForEach-Object { Put $_.FullName "$dst\$($_.Name)" }
        }
        'Ntdll10: BasicDisplay + BasicRender (DriverStore)'
        # N16m: 19041 aero.msstyles + MUIs. The wimmnt copies are unreadable WIM reparse points (stale DISM mount), so
        # they come from _scratch\w10x (7-Zip extract of install.wim index 1, 19041.1288).
        $wx = Join-Path $root '_scratch\w10x\1\Windows'
        $th = "$W\Windows\Resources\Themes\aero"
        foreach ($d in $th, "$th\en-US") { takeown /f $d /a | Out-Null; icacls $d /grant '*S-1-5-32-544:F' | Out-Null }
        if ($W7Theme) {
            # N17j: the original Win7 aero.msstyles (same PACKTHEM_VERSION 4 as 19041; it has the Win7 shell classes
            # StartPanelComposited / StartMenuComposited / TaskBarComposited / TrayNotify*Composited / ShowDesktop /
            # AltTab and the Win7 DWMWindow frame). Its MUI is the Win7 tr-TR one (its checksum pairs with this file),
            # also placed as en-US because the 19041 MUI cannot pair with it.
            $w7t = Join-Path $root '_scratch\w7theme\Themes\Aero'
            if (-not (Test-Path "$th\tr-TR")) { New-Item -ItemType Directory -Force "$th\tr-TR" | Out-Null }
            takeown /f "$th\tr-TR" /a | Out-Null; icacls "$th\tr-TR" /grant '*S-1-5-32-544:F' | Out-Null
            Put "$w7t\aero.msstyles" "$th\aero.msstyles"
            Put "$w7t\tr-TR\aero.msstyles.mui" "$th\tr-TR\aero.msstyles.mui"
            Put "$w7t\tr-TR\aero.msstyles.mui" "$th\en-US\aero.msstyles.mui"
            'N17j: Win7 aero.msstyles + Win7 MUI'
        } else {
            Put "$wx\Resources\Themes\aero\aero.msstyles" "$th\aero.msstyles"
            Put "$wx\Resources\Themes\aero\en-US\aero.msstyles.mui" "$th\en-US\aero.msstyles.mui"
            # N17j hybrid: the system theme stays 19041 (dwm/udwm need its DWMWindow class: with the Win7 file as the
            # system theme dwm.exe crash-looped, black session). The Win7 aero.msstyles goes to its own folder;
            # compat\w7fwd\uxthem7 loads it privately (uxtheme #92 LoaderLoadTheme + #16 OpenThemeDataFromFile) for
            # Win7 explorer / shell32 / comctl32, with the 19041 theme as fallback per class.
            $w7t = Join-Path $root '_scratch\w7theme\Themes\Aero'; $a7 = "$W\Windows\Resources\Themes\aero7"
            foreach ($d in $a7, "$a7\tr-TR", "$a7\en-US") { if (-not (Test-Path $d)) { New-Item -ItemType Directory -Force $d | Out-Null } }
            Put "$w7t\aero.msstyles" "$a7\aero.msstyles"
            Put "$w7t\tr-TR\aero.msstyles.mui" "$a7\tr-TR\aero.msstyles.mui"
            Put "$w7t\tr-TR\aero.msstyles.mui" "$a7\en-US\aero.msstyles.mui"
            'N17j: Win7 aero.msstyles -> Resources\Themes\aero7 (private, uxthem7)'
        }
        Put "$wx\System32\en-US\uxtheme.dll.mui" "$s32\en-US\uxtheme.dll.mui"
        Put "$wx\System32\en-US\themeservice.dll.mui" "$s32\en-US\themeservice.dll.mui"
        'Ntdll10: 19041 aero.msstyles + theme MUIs'
        $cr = 'CatRoot\{F750E6C3-38EE-11D1-85E5-00C04FC295EE}'
        Get-ChildItem "$Wim\Windows\System32\$cr" -Filter 'Microsoft-Windows-Client-Desktop-Required-Package0*.cat' |   # N18 E.8c: all of them (0110 signs 19041 CmBatt.sys; was 0[45]* only -> c0000428)
            ForEach-Object { Put $_.FullName "$s32\$cr\$($_.Name)" }
        "Ntdll10: 19041 catalogs $(@(Get-ChildItem "$s32\$cr" -Filter 'Microsoft-Windows-Client-Desktop-Required-Package0*.cat').Count)"
        # N16y: 19041 smss builds \KnownDlls32 from the same KnownDLLs list, out of SysWOW64. The Win7 SysWOW64 copies are
        # only Win7-catalog signed -> CI CipValidateFileHash C0000428 (level 1 < Windows 12) -> smss "Verification of a
        # KnownDLL failed" -> 0xC000021A (SysWOW64\bcrypt.dll, found with tools\gdbret.py). Put the 19041 WOW64 core there:
        # the 32-bit KnownDLLs whose x64 twin is 19041 + their static closure (tools\deps10u.py) + the small delay loads
        # mirrored from $Core10/$Csr10. Win7 32-bit user32/gdi32 could not work on the 19041 kernel anyway (Win7 syscall
        # numbers). Source: _scratch\w10x (7-Zip of install.wim index 1; wimmnt has unreadable placeholders there).
        # Signed through the WOW64 catalogs (wldap32 has no embedded signature) -> copy those as well.
        $wow = "$W\Windows\SysWOW64"
        $Wow10 = 'advapi32 bcrypt bcryptprimitives cfgmgr32 clbcatq combase coml2 cryptbase cryptsp gdi32 gdi32full imagehlp imm32 ' +
                 'kernel.appcore kernel32 kernelbase msasn1 msvcp_win msvcrt nsi ole32 oleaut32 powrprof profapi rpcrt4 sechost setupapi ' +
                 'shcore sspicli textshaping ucrtbase umpdc user32 win32u wldap32 ws2_32'
        $nw = 0; $nwm = 0; New-Item -ItemType Directory -Force "$wow\en-US" | Out-Null
        foreach ($f in $Wow10 -split ' ') {
            Put "$wx\SysWOW64\$f.dll" "$wow\$f.dll"; $nw++
            if (Test-Path "$wx\SysWOW64\en-US\$f.dll.mui") { Put "$wx\SysWOW64\en-US\$f.dll.mui" "$wow\en-US\$f.dll.mui"; $nwm++ }
        }
        Get-ChildItem "$Wim\Windows\System32\$cr" -Filter 'Microsoft-Windows-Client-Desktop-Required-WOW64-Package*.cat' |
            ForEach-Object { Put $_.FullName "$s32\$cr\$($_.Name)" }
        "Ntdll10: 19041 WOW64 core in SysWOW64 ($nw files, $nwm MUIs) + $(@(Get-ChildItem "$s32\$cr" -Filter '*WOW64-Package*.cat').Count) WOW64 catalogs"
        # N16y: wininit (PPL) loads the keyboard layouts (KBDTUQ/KBDUS...); the Win7 ones are Win7-catalog signed ->
        # CiValidateImageHeader C0000428 -> wininit exits 0x1F -> 0xEF (masked by kd). Layout DLLs are pure data: use the
        # 19041 set (Package0518 catalog, copied above). Source: 7-Zip of install.wim index 1 into _scratch\w10x.
        $nk = 0
        foreach ($k in Get-ChildItem "$wx\System32" -Filter 'KBD*.DLL') { Put $k.FullName "$s32\$($k.Name)"; $nk++ }
        "Ntdll10: 19041 keyboard layouts ($nk)"
        # N16y: a PPL (services/lsass) loads the Winsock base provider mswsock.dll; Win7 one -> C0000428 (gdbret3).
        Put "$wx\System32\mswsock.dll" "$s32\mswsock.dll"; 'Ntdll10: 19041 mswsock.dll'
        # Compatibility layer (compat\): our own DLLs that sit between the Win7 userland and 19041 behaviour.
        #   wlumfd.dll + patched Win7 winlogon.exe (N14): winlogon's static import WINSTA.dll is renamed to WLUMFD.dll
        #   (tools\patch_winlogon.py); wlumfd forwards those imports to winsta.dll and hooks RegisterLogonProcess to
        #   launch fontdrvhost.exe and register it as the session's UMFD host via NamedEscape("UmfdHost", 0x13), what
        #   19041 winlogon does (LogonUI hung in GreWaitForTextReady, black screen, bn95).
        $cw = Join-Path $root 'compat\wlumfd\out'
        if (-not (Test-Path "$cw\wlumfd.dll") -or -not (Test-Path "$cw\winlogon.exe")) { & (Join-Path $root 'compat\wlumfd\build.ps1') | Out-Null }
        $w7wl = Join-Path $root '_scratch\w7bin\winlogon.exe'
        if ((Get-FileHash "$s32\winlogon.exe").Hash -ne (Get-FileHash $w7wl).Hash) { throw "base winlogon.exe differs from $w7wl (rebuild compat\wlumfd)" }
        Put "$cw\wlumfd.dll" "$s32\wlumfd.dll"
        # N16z: the patched Win7 winlogon is unsigned and the Win7 original is only Win7-catalog signed; the 19041 PPL smss
        # needs a Windows-level image for the session's winlogon section (CI C0000428 -> 0xC000021A "initial session
        # process", masked under kd). Use the 19041 winlogon (Package0516 catalog); it hosts UMFD itself, so wlumfd is
        # no longer in the path (kept on disk, harmless). Win7 original kept side by side as winlogon7.exe for reference.
        Put "$s32\winlogon.exe" "$s32\winlogon7.exe"
        Put "$wx\System32\winlogon.exe" "$s32\winlogon.exe"
        Put "$wx\System32\en-US\winlogon.exe.mui" "$s32\en-US\winlogon.exe.mui"
        'Ntdll10: 19041 winlogon.exe (+mui)'
# N17: the 19041 winlogon starts LogonUI.exe /flags /state0 /state1 and drives it through the Logon UI Controller
# (CLSID {0bdc6fc7-...} = logoncontroller.dll); the Win7 LogonUI does not speak that and exits 0 (black screen).
# 19041 LogonUI + controller + ConsoleLogon (XAML-free console UX: the controller falls back to
# Windows.Internal.UI.Logon.Controller.ConsoleLogonUX when the XAML LogonUX class is not registered,
# LogonController FUN_1800119a8) + credential provider stack. Their static imports resolve against the Win7
# propsys/shlwapi/slc/sppc (impgap/ordcheck clean), so those stay Win7. Registry: see the SOFTWARE step (N17).
# N17g: the w10x extraction has no en-US MUIs for the logon stack; without ConsoleLogon.dll.mui its
# NativeString::Initialize (LoadString) fails E_FAIL in BasicTextControl and the console stays empty (bt34).
# Fallback: same-build MUI from the mounted wim ($Wim, identical file versions); unreadable placeholders are skipped.
function PutMui10($f) {
    foreach ($src in "$wx\System32\en-US\$f.mui", "$Wim\Windows\System32\en-US\$f.mui") {
        if (Test-Path $src) { try { Put $src "$s32\en-US\$f.mui"; return } catch { "  MUI skipped (unreadable): $src" } }
    }
}
$Logon10 = 'LogonUI.exe LogonController.dll ConsoleLogon.dll credprovs.dll credprovhost.dll CredProvDataModel.dll authui.dll Windows.Internal.UI.Logon.ProxyStub.dll'.Split(' ')
foreach ($f in $Logon10) {
    Put "$wx\System32\$f" "$s32\$f"
    PutMui10 $f
}
"Ntdll10: 19041 logon UI stack ($($Logon10.Count) files)"
# N18 Faz C.12: -Lui7 = Win7 LogonUI under the 19041 winlogon. compat lui7.exe becomes System32\LogonUI.exe: it serves the
# 19041 LogonUI RPC interface (f3f09ffd, LogonController NDR formats) and forwards to the Win7 authui (authu7.dll, 24019106).
# The 19041 LogonUI stays as LogonUI10.exe (lui7 falls back to it when the bridge cannot start).
if ($Lui7) {
    $lui = Join-Path $root 'compat\w7fwd\out\lui7.exe'; if (-not (Test-Path $lui)) { throw 'Lui7: build compat\w7fwd first' }
    Put "$wx\System32\LogonUI.exe" "$s32\LogonUI10.exe"; Put $lui "$s32\LogonUI.exe"
    "Lui7: LogonUI.exe = compat lui7 (19041 one -> LogonUI10.exe)"
}
# N17h: userinit.exe is in the 19041 kernel's hard-coded SeMsMinTCBList (with winlogon/lsass/autochk) at signing
# level 0x0C (Windows): SepIsMinTCB -> SeQuerySigningPolicy gives it required level 0x0C, CI cannot find the Win7
# userinit's hash in a Windows-level catalog (CipFindFileHash C000022D) -> NtCreateUserProcess C0000428 (bt41-bt45).
# By-design kernel policy (not bypassed): ship the 19041 userinit, like winlogon. Its children (the Win7 Shell)
# take the SeQuerySigningPolicy path with level 0 like LogonUI/dwm.
foreach ($f in 'userinit.exe', 'userinitext.dll') {   # userinitext = ext-ms-win-session-userinit (delay import)
    Put "$wx\System32\$f" "$s32\$f"
    PutMui10 $f
}
'Ntdll10: 19041 userinit.exe + userinitext.dll'
# N17e: logoncontroller delay-loads the input-language stack; absent, its delay-load helper fails the call with
# 0x8007007F and ConsoleLogon's StartCredProvsIfNecessary stops before CredProvDataModel.InitializeAsync (bt32).
# (impgap DELAY=1; their static imports are all 19041 already)
foreach ($f in 'bcp47langs.dll', 'winlangdb.dll', 'globinputhost.dll') {
    Put "$wx\System32\$f" "$s32\$f"
    PutMui10 $f
}
'Ntdll10: 19041 bcp47langs + winlangdb + globinputhost'
# N17b: 19041 kernelbase AllocConsole/console launch goes through \Device\ConDrv + 19041 conhost.exe (ConhostV1 for
# legacy mode); the Win7 base has neither (Win7 conhost talks to the csrss ConServer that the 19041 winsrv no longer
# has). ConsoleLogon (above) calls AllocConsole: without condrv LogonUI stayed up with nothing drawn (bt26).
# condrv.sys is embedded-signed (+Package0511); conhost/ConhostV1 are in Package0515. Service key: SYSTEM step.
Put "$wx\System32\drivers\condrv.sys" "$s32\drivers\condrv.sys"
foreach ($f in 'conhost.exe', 'ConhostV1.dll') {
    Put "$wx\System32\$f" "$s32\$f"
    PutMui10 $f
}
'Ntdll10: 19041 condrv.sys + conhost.exe + ConhostV1.dll'
if ($UsbBoot) {
    # N18 E.2: driver-package install path. Win7 pnputil -a -> 19041 setupapi -> Win7 drvstore.dll: "The Plug and Play
    # service is not available on the remote machine" (the 19041 umpnpmgr/cfgmgr32 already run). 19041 driver store
    # client + installers instead; drvsetup.dll is new in 10.0.
    foreach ($f in 'drvstore.dll', 'drvsetup.dll', 'newdev.dll', 'drvinst.exe', 'pnputil.exe') {
        Put "$Wim\Windows\System32\$f" "$s32\$f"
        PutMui10 $f
    }
    'UsbBoot: 19041 drvstore/drvsetup/newdev/drvinst/pnputil'
}
        #   ntdl7.dll / krnl32w7.dll (N15): Win7 modules importing Win7-only ntdll ordinals 1..7 or kernel32 names that
        #   19041 moved to kernelbase -> C0000138/C0000139 hard error (LogonUI hung in LdrpSnapModule, bn97). The modules
        #   in compat\w7fwd\patchlist.txt get their import renamed to the forwarder (tools\patch_import.py).
        $cf = Join-Path $root 'compat\w7fwd\out'
        if (-not (Test-Path "$cf\ntdl7.dll") -or -not (Test-Path "$cf\krnl32w7.dll")) { & (Join-Path $root 'compat\w7fwd\build.ps1') | Out-Null }
        foreach ($d in Get-ChildItem "$cf\*.dll") { Put $d.FullName "$s32\$($d.Name)" }   # N16n: + cfgmgr7w, dnsap7, ...
        $np = 0; $tmp = Join-Path $env:TEMP 'w7fwd_patch.bin'
        foreach ($ln in Get-Content (Join-Path $root 'compat\w7fwd\patchlist.txt')) {
            if ($ln -match '^\s*(#|$)') { continue }
            $f = ($ln -split '\s+')[0]; $pairs = @(($ln -split '\s+')[1..99] | ? { $_ })
            $fp = "$s32\$f"; if (-not (Test-Path $fp)) { $fp = "$W\Windows\$f" }   # N16w: explorer.exe lives in \Windows
            if (-not (Test-Path $fp)) { "  w7fwd: $f missing"; continue }
            python -I (Join-Path $root 'tools\patch_import.py') $fp $tmp @pairs | Out-Null
            if ($LASTEXITCODE -eq 0) { Put $tmp $fp; $np++ } else { "  w7fwd: $f not patched ($LASTEXITCODE)" }
        }
        Remove-Item $tmp -EA SilentlyContinue
        "Ntdll10: compat ntdl7.dll + krnl32w7.dll, $np Win7 modules re-pointed"
        # N18 Faz C.19: WOW64 twin of the layer above. 32-bit Win7 modules hit the same gaps against the 19041 x86 core
        # (tools\impgap.py over Win7 SysWOW64 + 19041 core -> kdlogs\impgap_wow.txt): x86 builds of ntdl7/krnl32w7/dwmap7
        # (+ shfold7) from compat\w7fwd\out32 go to SysWOW64 and compat\w7fwd\patchlist32.txt re-points the importers.
        # The 32-bit DirectX set is 19041 like the 64-bit one (Win7 x86 d3d9/dxgi/d3d10* need the user32 SfmDx* and
        # dxgi DXGID3D10* paths 19041 no longer has); 19041 userenv + RpcRtRemote: Win7 ones need kernelbase!Bem*.
        $cf32 = Join-Path $root 'compat\w7fwd\out32'
        if (Test-Path "$cf32\ntdl7.dll") {
            foreach ($d in Get-ChildItem "$cf32\*.dll") { Put $d.FullName "$wow\$($d.Name)" }
            # ntmarta: 19041 x86 advapi32 delay-loads api-ms-win-security-provider (SetEntriesInAclW...) -> ntmarta; the Win7
            # one lacks those names (32-bit dxdiag: LdrpRedirectDelayloadFailure). x64 has it in $Core10.
            # C.19b: ddraw + the Win7 x86 DDI clients that drive the 19041 d3d10warp UMD directly (d3d8, d3dim, d3dim700)
            # are 19041 too - the Win7 ones pass a Win7-sized device callback table (32-bit dxdiag EIP=0x2003 crash).
            $Dx32 = 'dwmapi d3d9 d3d11 d3d10 d3d10core d3d10_1 d3d10_1core dxgi d3d10warp dxcore d3dcompiler_47 userenv RpcRtRemote ntmarta ddraw d3d8 d3dim d3dim700'
            foreach ($f in $Dx32 -split ' ') {
                Put "$wx\SysWOW64\$f.dll" "$wow\$f.dll"
                if (Test-Path "$wx\SysWOW64\en-US\$f.dll.mui") { Put "$wx\SysWOW64\en-US\$f.dll.mui" "$wow\en-US\$f.dll.mui" }
            }
            $np32 = 0
            foreach ($ln in Get-Content (Join-Path $root 'compat\w7fwd\patchlist32.txt')) {
                if ($ln -match '^\s*(#|$)') { continue }
                $f = ($ln -split '\s+')[0]; $pairs = @(($ln -split '\s+')[1..99] | ? { $_ })
                $fp = "$wow\$f"
                if (-not (Test-Path $fp)) { "  w7fwd32: $f missing"; continue }
                python -I (Join-Path $root 'tools\patch_import.py') $fp $tmp @pairs | Out-Null
                if ($LASTEXITCODE -eq 0) { Put $tmp $fp; $np32++ } else { "  w7fwd32: $f not patched ($LASTEXITCODE)" }
            }
            Remove-Item $tmp -EA SilentlyContinue
            "WOW64: compat out32 + 19041 x86 DirectX/userenv ($(($Dx32 -split ' ').Count)), $np32 Win7 SysWOW64 modules re-pointed"
        } else { 'WOW64: compat\w7fwd\out32 not built - 32-bit compat layer skipped' }
        if ($Dwm7) {
            # N18 Faz A (reports\dwmport): Win7 DWM stack in \Windows\dwm7 (app directory wins over System32 for its
            # own modules), imports re-pointed to the compat layer: USER32->user7w (DwmStart/StopRedirection ->
            # DwmKernelStartup/Shutdown, SfmDx* stubs), GDI32->gdi7w (#1011), dwmredir->dwmtrans (protocol logger).
            # System32\dwm.exe = compat dwmlnch (dwminit starts it as DWM-n): Win7 DWM first, 19041 DWM (\Windows\dwm10)
            # if it dies within 60 s. HKLM\SOFTWARE\dwm7 Enable=0 switches straight to 19041.
            $d7 = "$W\Windows\dwm7"; $d10 = "$W\Windows\dwm10"; $src7 = Join-Path $root '_scratch\w7dwm'
            New-Item -ItemType Directory -Force $d7, "$d7\en-US", $d10, "$d10\en-US" | Out-Null
            $tmp = Join-Path $env:TEMP 'dwm7_patch.bin'
            foreach ($f in 'dwm.exe', 'dwmcore.dll', 'dwmredir.dll', 'uDWM.dll', 'dwmapi.dll') {
                $pairs = @('USER32.dll=user7w.dll', 'GDI32.dll=gdi7w.dll')
                if ($f -in 'dwm.exe', 'uDWM.dll') { $pairs += 'dwmredir.dll=dwmtrans.dll' }
                if ($f -eq 'dwm.exe') { $pairs += 'ntdll.dll=uxsm7.dll' }   # N18 Faz A.2: in-process \UxSmsApiPort
                if ($f -eq 'dwmcore.dll') { $pairs += 'd3d10_1.dll=d3dlog7.dll' }   # N18 Faz A.3: D3D10CreateDevice1 logger
                if ($f -eq 'uDWM.dll') { $pairs += 'UxTheme.dll=uxtdwm7.dll' }   # N18 Faz B: Win7 uxtheme copy (w7uxthm.dll) + Win7 aero.msstyles
                python -I (Join-Path $root 'tools\patch_import.py') "$src7\$f" $tmp @pairs | Out-Null
                if ($LASTEXITCODE -eq 0) { Put $tmp "$d7\$f" } else { "  dwm7: $f not patched ($LASTEXITCODE)"; Put "$src7\$f" "$d7\$f" }
                $mui = "$s32\en-US\$f.mui"     # still the Win7 MUI unless a 19041 one was staged over it
                if ((Test-Path $mui) -and (Get-Item $mui).VersionInfo.FileVersion -like '6.1*') { Put $mui "$d7\en-US\$f.mui" }
            }
            Remove-Item $tmp -EA SilentlyContinue
            Put "$cf\dwmtrans.dll" "$d7\dwmtrans.dll"
if (Test-Path "$cf\dsktest.exe") { Put "$cf\dsktest.exe" "$s32\dsktest.exe" }   # N18 Faz C.8 desktop switch test tool
if (Test-Path "$cf\dsktest.kd") { Put "$cf\dsktest.kd" "$s32\dsktest.kd" }     # marker: dsktest breaks into kd once (state dump)
            Put "$cf\uxsm7.dll" "$d7\uxsm7.dll"
            Put "$cf\d3dlog7.dll" "$d7\d3dlog7.dll"
            Put "$cf\uxtdwm7.dll" "$d7\uxtdwm7.dll"
            Put "$src7\uxtheme.dll" "$d7\w7uxthm.dll"   # original Win7 uxtheme, unmodified (uxtdwm7 answers its \ThemeApiPort)
            Put "$wx\System32\dwm.exe" "$d10\dwm.exe"
            if (Test-Path "$wx\System32\en-US\dwm.exe.mui") { Put "$wx\System32\en-US\dwm.exe.mui" "$d10\en-US\dwm.exe.mui" }
            Put "$cf\dwmlnch.exe" "$s32\dwm.exe"
            "N18 Faz A: Win7 DWM (patched) -> Windows\dwm7, launcher -> System32\dwm.exe, 19041 dwm -> Windows\dwm10"
        }
    } else {
    Put (Join-Path $root 'out\w10k\ntoskrnl.exe') "$s32\ntoskrnl.exe"
    # 10.0 CI rejects the catalog-signed Win7 ntdll in PspLocateSystemDll (0x6B C0000428, 3). Embedding a test
    # signature did not help (bq5). Superseded by -Ntdll10.
    $cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object Thumbprint -eq '843B5C17840A6081590BC6E4C68B8B087834C346'
    foreach ($nt in "$s32\ntdll.dll", "$W\Windows\SysWOW64\ntdll.dll") {
        $tmpd = Join-Path $env:TEMP ("sig_" + (Split-Path (Split-Path $nt) -Leaf) + '_ntdll.dll')
        Copy-Item $nt $tmpd -Force
        $sig = Set-AuthenticodeSignature -FilePath $tmpd -Certificate $cert -HashAlgorithm SHA256
        if (-not $sig.SignerCertificate) { throw "signing $nt failed: $($sig.StatusMessage)" }
        Put $tmpd $nt; "signed $nt"
    }
    }
    # 10.0 Errata Manager (EmInitSystem) rejects the Win7 errata.inf/drvmain.sdb -> bugcheck 0x32 (C0000225, 8)
    Put "$w10\INF\errata.inf" "$W\Windows\INF\errata.inf"
    Put "$w10\AppPatch\drvmain.sdb" "$W\Windows\AppPatch\drvmain.sdb"
    Put "$w10\Boot\PCAT\bootmgr" "$W\bootmgr"
    attrib +s +h +r "$W\bootmgr"
    # 10.0 bootmgr verifies its own MUI/fonts/bootres.dll: the Win7 \Boot files fail with 0xc0000428
    Get-ChildItem "$w10\Boot\PCAT" -Recurse -File | Where-Object Name -ne 'bootmgr' | ForEach-Object {
        $dst = Join-Path "$W\Boot" $_.FullName.Substring("$w10\Boot\PCAT".Length + 1)
        New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null; Put $_.FullName $dst }
    foreach ($sub in 'Fonts','Resources') { New-Item -ItemType Directory -Force "$W\Boot\$sub" | Out-Null
        Get-ChildItem "$w10\Boot\$sub" -File | ForEach-Object { Put $_.FullName "$W\Boot\$sub\$($_.Name)" } }
    # N16x: 10.0 winload loads its boot-graphics library from the OS volume (\Windows\Boot\Resources\bootres.dll,
    #   + en-US MUI, \Windows\Boot\Fonts). The Win7 image has no bootres.dll -> "BGFX_ERR: Failed to load the resource
    #   library (0xc000000f)" and winload returns 0xc000000f to bootmgr on every non-debug boot.
    takeown /f "$W\Windows\Boot" /a | Out-Null; icacls "$W\Windows\Boot" /grant '*S-1-5-32-544:(OI)(CI)F' | Out-Null
    foreach ($sub in 'Fonts','Resources') {
        if (Test-Path "$W\Windows\Boot\$sub") { takeown /f "$W\Windows\Boot\$sub" /a | Out-Null; icacls "$W\Windows\Boot\$sub" /grant '*S-1-5-32-544:(OI)(CI)F' | Out-Null }
        Get-ChildItem "$w10\Boot\$sub" -Recurse -File | ForEach-Object {
            $dst = Join-Path "$W\Windows\Boot\$sub" $_.FullName.Substring("$w10\Boot\$sub".Length + 1)
            New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null; Put $_.FullName $dst } }
    $extra = @('testsigning on') + $ExtraBcd
    & (Join-Path $PSScriptRoot 'make_bcd.ps1') -W $W -Extra $extra -Debug:$Debug -Locale en-US -BootDebug:$BootDebug
    if ($Debug) {
        bcdedit /store "$W\Boot\BCD" /create '{dbgsettings}' 2>$null | Out-Null
        bcdedit /store "$W\Boot\BCD" /set '{dbgsettings}' debugtype serial | Out-Null
        bcdedit /store "$W\Boot\BCD" /set '{dbgsettings}' debugport 1 | Out-Null
        bcdedit /store "$W\Boot\BCD" /set '{dbgsettings}' baudrate 115200 | Out-Null
    }
    bcdedit /store "$W\Boot\BCD" /enum all
    # SYSTEM hive: add the keys the 10.0 kernel needs and Win7 lacks (offline, via offreg; reg load fails here)
    #   Control\Notifications     : WNF well-known state name security descriptors (else ZwUpdateWnfStateData
    #                               -> C0000034 -> bugcheck 0x67 (1,1A) in CmFcInitSystem2)
    #   Control\FeatureManagement : feature-configuration store
    #   ExcludeFromKnownDlls (N15): the compat-patched Win7 modules and the forwarders are not Windows-signed any more;
    #   the protected smss (SmpInitializeKnownDlls) would CI-validate them as KnownDLL sections and sweep every catalog
    #   (hung > 2 min in CI.dll, bn98). Excluded, processes load them from System32 like any DLL.
    $w7xk = ((@('ntdl7.dll', 'krnl32w7.dll') + (Get-Content (Join-Path $root 'compat\w7fwd\patchlist.txt') | Where-Object { $_ -notmatch '^\s*(#|$)' } |
        ForEach-Object { ($_ -split '\s+')[0] })) | Where-Object { $_ -like '*.dll' -and $_ -notlike '*\*' }) -join ';'
    # N16x KnownDLLs aligned with 19041: the protected 19041 smss creates every KnownDLL section at a Windows signing
    #   level and bugchecks 0xC000021A ("Verification of a KnownDLL failed.", C0000428) when one fails - the Win7 LPK.dll
    #   did (bt6; a kernel debugger hides it, CI only reports then). Keep only the 19041 list's entries whose file on the
    #   volume is the 19041 build; Win7-only entries (LPK, USP10, URLMON, WININET, IERTUTIL) and Win7-build files leave the
    #   list and are loaded from System32 like any DLL.
    $kd19 = [ordered]@{ _wow64cpu='wow64cpu.dll'; _wowarmhw='wowarmhw.dll'; _xtajit='xtajit.dll'; advapi32='advapi32.dll'; clbcatq='clbcatq.dll'
        combase='combase.dll'; COMDLG32='COMDLG32.dll'; coml2='coml2.dll'; DifxApi='difxapi.dll'; gdi32='gdi32.dll'; gdiplus='gdiplus.dll'
        IMAGEHLP='IMAGEHLP.dll'; IMM32='IMM32.dll'; kernel32='kernel32.dll'; MSCTF='MSCTF.dll'; MSVCRT='MSVCRT.dll'; NORMALIZ='NORMALIZ.dll'
        NSI='NSI.dll'; ole32='ole32.dll'; OLEAUT32='OLEAUT32.dll'; PSAPI='PSAPI.DLL'; rpcrt4='rpcrt4.dll'; sechost='sechost.dll'
        Setupapi='Setupapi.dll'; SHCORE='SHCORE.dll'; SHELL32='SHELL32.dll'; SHLWAPI='SHLWAPI.dll'; user32='user32.dll'; WLDAP32='WLDAP32.dll'
        wow64='wow64.dll'; wow64win='wow64win.dll'; WS2_32='WS2_32.dll' }
    $w7kd = 'clbcatq','ole32','advapi32','COMDLG32','gdi32','IERTUTIL','IMAGEHLP','IMM32','kernel32','LPK','MSCTF','MSVCRT','NORMALIZ','NSI',
        'OLEAUT32','PSAPI','rpcrt4','sechost','Setupapi','SHELL32','SHLWAPI','URLMON','user32','USP10','WININET','WLDAP32','WS2_32','DifxApi'
    $kdArgs = @($w7kd | ForEach-Object { "del:CCS\Control\Session Manager\KnownDLLs\$_" })
    foreach ($n in $kd19.Keys) {
        $f = "$W\Windows\System32\$($kd19[$n])"
        $f32 = "$W\Windows\SysWOW64\$($kd19[$n])"   # N16y: the list also drives \KnownDlls32 - a Win7 SysWOW64 twin fails CI
        if ((Test-Path $f32) -and ((Get-Item $f32).VersionInfo.FileVersion -notmatch '19041|WinBuild')) { "KnownDLLs: $n dropped (SysWOW64 copy is not 19041)"; continue }
        if ((Test-Path $f) -and ((Get-Item $f).VersionInfo.FileVersion -match '19041|WinBuild')) { $kdArgs += "set:CCS\Control\Session Manager\KnownDLLs\$n=sz:$($kd19[$n])" }
        else { "KnownDLLs: $n dropped (missing or not the 19041 build)" } }
    # N19 live agent: compat\w7fwd\out\w7agent.exe -> System32, LocalSystem auto-start service, host talks to it on
    # COM2 (qrun.ps1 adds the port, tools\agent.py is the client). COM1 belongs to kd, so the Win7 devnode of COM1
    # (ACPI\PNP0501\1, serial.sys + serenum) is duplicated as instance 2 = COM2 - no PnP install needed in this mix.
    $agentExe = Join-Path $root 'compat\w7fwd\out\w7agent.exe'
    if (Test-Path $agentExe) {
        Put $agentExe "$W\Windows\System32\w7agent.exe"
        $kdArgs += 'set:CCS\Services\w7agent\Type=dword:16', 'set:CCS\Services\w7agent\Start=dword:2',
            'set:CCS\Services\w7agent\ErrorControl=dword:0', 'set:CCS\Services\w7agent\ImagePath=sz:C:\Windows\System32\w7agent.exe',
            'set:CCS\Services\w7agent\ObjectName=sz:LocalSystem', 'set:CCS\Services\w7agent\DisplayName=sz:Win7 live agent (COM2)',
            'dup:CCS\Enum\ACPI\PNP0501\1=>CCS\Enum\ACPI\PNP0501\2',
            'set:CCS\Enum\ACPI\PNP0501\2\Device Parameters\PortName=sz:COM2',
            'set:CCS\Enum\ACPI\PNP0501\2\FriendlyName=sz:Communications Port (COM2)',
            # N18 E.1: no serenum upper filter on COM1/COM2 (serial PnP mice/modems only). Under WHPX its enumeration
            # corrupted the kernel pool (0x139 RtlRbInsertNodeEx <- serenum!SerenumDoEnumProtocol, earlier 0xA).
            'del:CCS\Enum\ACPI\PNP0501\1\UpperFilters', 'del:CCS\Enum\ACPI\PNP0501\2\UpperFilters'
        "Agent: w7agent.exe staged, service + COM2 devnode" }
    # N18 E.6: w10klog diagnostic logger (compat\w7fwd\w10klog.c): LocalSystem auto-start service, logs processes,
    # services, devices, display/DPI state, mouse clicks (no keyboard) to C:\W10KLogs\boot-<stamp> and mirrors them to
    # <volume holding \ISO\w10k.vhd>:\W10KLogs (the Ventoy USB) so a laptop run can be read on the host afterwards.
    $logExe = Join-Path $root 'compat\w7fwd\out\w10klog.exe'
    if (Test-Path $logExe) {
        Put $logExe "$W\Windows\System32\w10klog.exe"
        $kdArgs += 'set:CCS\Services\w10klog\Type=dword:16', 'set:CCS\Services\w10klog\Start=dword:2',
            'set:CCS\Services\w10klog\ErrorControl=dword:0', 'set:CCS\Services\w10klog\ImagePath=sz:C:\Windows\System32\w10klog.exe',
            'set:CCS\Services\w10klog\ObjectName=sz:LocalSystem', 'set:CCS\Services\w10klog\DisplayName=sz:W10K diagnostic logger'
        "Logger: w10klog.exe staged + service" }
    $kdArgs += 'set:CCS\Hardware Profiles\0001\Software\Fonts\LogPixels=dword:96'   # N18 E.6: pin 96 DPI (see NTUSER)
    # N18 E.8: Win7-only legacy drivers that cannot bind to the 19041 kernel (boot hard-error popups, System log 26):
    #   RDPCDD/RDPENCDD/RDPREFMP need Win7 VIDEOPRT (-> watchdog!DMgrReleaseDisplayOwnership, gone in 19041), discache
    #   needs ExRegisterAttributeInformationCallback (gone since Win8). Disabled, not replaced.
    foreach ($sv in 'RDPCDD', 'RDPENCDD', 'RDPREFMP', 'discache') { $kdArgs += "set:CCS\Services\$sv\Start=dword:4" }
    if ($UsbBoot) {
        # N18 E.2: service keys from the 19041 hive; storage path of a VHD on a USB exFAT disk boot-start (Start 0) so
        # winload loads it whatever BootFlags it decides on. stornvme off: the laptop's own NVMe disks (host Windows,
        # Fast Startup hibernated volumes) stay invisible to this image.
        # N18 E.4: USBXHCI/Ucx01000/USBHUB3/usbccgp/EhStorClass were missing here -> the Win7 hive had no (or Win7) keys and
        # the Start=0 sets below created keys with no Type/ImagePath -> no USB stack at boot -> 0x7B C000000E (reproduced
        # in VMware UEFI with the RTL9210 passed through; on the laptop it looked like a reset at the spinner).
        # N18 E.4c: 7B C000000E also on a VMware SATA disk (not USB-specific): the 19041 kernel binds new STORAGE\Volume
        # devnodes to the 'volume' service (Win8+, volume.sys); the Win7 hive has no such key, so the Ventoy host volume never
        # starts and vhdmp cannot open the VHD. spaceport/FsDepends: same VHD/volume boot path, 19041 key values.
        $kdArgs += @('DeviceInstall volume spaceport FsDepends vhdmp exfat UASPStor USBSTOR USBXHCI Ucx01000 USBHUB3 usbccgp EhStorClass hidi2c SpbCx GPIOClx0101 msgpiowin32 acpiex HidUsb kbdhid mouhid kbdclass mouclass i8042prt' -split ' ' | ForEach-Object { "CCS\Services\$_" })
        foreach ($sv in 'vhdmp exfat UASPStor USBSTOR USBXHCI Ucx01000 USBHUB3' -split ' ') { $kdArgs += "set:CCS\Services\$sv\Start=dword:0" }
        # 19041 values: winload loads the BootFlags 0x4/0x10 (USB, USB3) and 0x2 (VHD) drivers; the kernel waits up to 30 s
        # for the boot partition of a USB disk to show up.
        $kdArgs += 'set:CCS\Control\BootDriverFlags=dword:0x1c', 'set:CCS\Control\PnP\PollBootPartitionTimeout=dword:30000'
        # N18 E.4b: the 19041 kernel finds the driver of a NEW boot-critical device (the laptop's/VMware's xHCI, the UAS
        # disk) in SYSTEM\DriverDatabase (DeviceIds -> DriverPackages -> Configurations -> Service), not in the Win7
        # CriticalDeviceDatabase. The Win7 hive has no DriverDatabase -> still 0x7B C000000E after the 30 s poll.
        # QEMU booted only because its IDE/atapi devnodes were installed back when the Win7 image was built.
        $kdArgs += 'DriverDatabase'
        $kdArgs += 'set:CCS\Services\stornvme\Start=dword:4'
        # N18 E.3: real-hardware boot reset at the spinner -> keep the stop screen (no auto reboot, show parameters)
        $kdArgs += 'set:CCS\Control\CrashControl\AutoReboot=dword:0', 'set:CCS\Control\CrashControl\DisplayParameters=dword:1'
        "UsbBoot: boot-start USB/VHD storage, internal NVMe hidden" }
    if ($HomeProfile) {
        # N18 Faz E.1 (home profile). 4 = disabled: Windows Search indexer, Superfetch (SysMain), Win7 Defender (no
        # signature updates), Windows Update (Win7 updates would overwrite the 19041 files of this mix), .NET 2.0 ngen,
        # Offline Files, Distributed Link Tracking, Program Compatibility Assistant, IPv6 transition tunnels (iphlpsvc).
        # 3 = manual: BITS, Security Center (would only report Defender/Update as off).
        foreach ($sv in 'WSearch SysMain WinDefend wuauserv clr_optimization_v2.0.50727_32 clr_optimization_v2.0.50727_64 CscService TrkWks PcaSvc iphlpsvc' -split ' ') {
            $kdArgs += "set:CCS\Services\$sv\Start=dword:4" }
        $kdArgs += 'set:CCS\Services\BITS\Start=dword:3', 'set:CCS\Services\wscsvc\Start=dword:3'
        "Home: 10 services disabled, 2 manual" }
    if ($Net10) {
        # N18 Faz D.1 registry: new 19041 services (msquic, WfpLwfs); the Win7 WFP filter component {B70D6460-...}
        # (FilterRunType=1 = mandatory: without a running filter driver no adapter binds) now names WfpLwfs, which
        # registers the same UniqueName; SMB1 pieces without a 19041 image off; dependencies as in 19041;
        # mrxsmb20 back on (the 19041 one, not the Win7 one that left an ERESOURCE behind -> 0xD4, N4).
        $nc = 'CCS\Control\Network\{4d36e974-e325-11ce-bfc1-08002be10318}\{B70D6460-3635-4D42-B866-B8AB1A24454C}\Ndi'
        $kdArgs += 'CCS\Services\msquic', 'CCS\Services\WfpLwfs',
            "set:$nc\Service=sz:WfpLwfs", "set:$nc\CoServices=msz:WfpLwfs",
            'set:CCS\Services\WfpLwf\Start=dword:4', 'set:CCS\Services\mrxsmb10\Start=dword:4', 'set:CCS\Services\srv\Start=dword:4',
            'set:CCS\Services\mrxsmb20\Start=dword:3',
            'set:CCS\Services\mrxsmb\DependOnService=msz:rdbss;msquic', 'set:CCS\Services\srvnet\DependOnService=msz:msquic',
            'set:CCS\Services\HTTP\DependOnService=msz:MsQuic',
            'set:CCS\Services\LanmanWorkstation\DependOnService=msz:Bowser;MRxSmb20;NSI',
            'set:CCS\Services\LanmanServer\DependOnService=msz:SamSS;Srv2'
        # 19041 NDIS no longer reads the netcfg Linkage keys: it takes protocol/filter bindings and the filter classes
        # from Control\NetworkSetup2 (written by the Win10 netsetupsvc, absent on Win7) -> the Win7-installed e1q NIC
        # failed AddDevice (CM_PROB 31, service 1077) and only the loopback interface existed. Copy the 19041
        # component data (Filters/Protocols/Services/Clients/...) and synthesize Interfaces\{NIC}\Kernel from the Win7
        # class key 0007 (ndis!FUN_1c010ac98: ProtocolList = REG_MULTI_SZ; FUN_1c0103c64: FilterList = REG_BINARY of
        # 18-byte entries = filter GUID + USHORT instance). Filters as in the Win7 Linkage\FilterList: Psched, WFP upper.
        $ns2 = 'CCS\Control\NetworkSetup2'; $nic = '{11722A71-10CB-4508-955F-62198876DE9D}'
        $fl = (@('{B5F4D659-7DAA-4565-8E41-BE220ED60542}', '{B70D6460-3635-4D42-B866-B8AB1A24454C}') |
               ForEach-Object { (([guid]$_).ToByteArray() + [byte[]](0, 0) | ForEach-Object { $_.ToString('x2') }) -join '' }) -join ''
        $nk = "$ns2\Interfaces\$nic\Kernel"
        $kdArgs += "$ns2\Filters", "$ns2\Protocols", "$ns2\Services", "$ns2\Clients", "$ns2\Parameters", "$ns2\BindRules",
            "set:$nk\IfType=dword:6", "set:$nk\MediaType=dword:0", "set:$nk\PhysicalMediaType=dword:14",
            "set:$nk\Characteristics=dword:0x84", "set:$nk\NetLuidIndex=dword:6",
            "set:$nk\IfAlias=sz:Ethernet", "set:$nk\IfDescr=sz:Intel(R) 82574L Gigabit Network Connection",
            "set:$nk\ProtocolList=msz:Tcpip;Tcpip6;rspndr;lltdio", "set:$nk\FilterList=bin:$fl"
        # Faz D.1 (kd, boot d1e): ndisPnPAddDevice -> ndisIfReadInterfaceAddDeviceParameters returned C0000034:
        # it opens NetworkSetup2\Interfaces\{NIC}\Properties and reads NetSetupPropertyBag properties, one subkey
        # per property "{fmtid}\%04x" (ndis!GetPkeyName) whose default value has a DEVPROP type in the low word of
        # a 0xFFFF00xx registry type (UINT32 0xFFFF0007/size 4, UINT64 0xFFFF0009/8, BOOLEAN 0xFFFF0011/1).
        # Missing ones are fatal unless in ndis' implied-property table -> write the ones AddDevice reads.
        # NetLuid (fmtid a111f1f4 pid 4) = IfType<<48 | NetLuidIndex<<24; the flags/booleans = 0 (default).
        $np = "$ns2\Interfaces\$nic\Properties"; $f4 = '{a111f1f4-5923-47c0-9a68-d0bafb577901}'
        $luid = ([BitConverter]::GetBytes([uint64](6 * [math]::Pow(2, 48) + 6 * [math]::Pow(2, 24))) | ForEach-Object { $_.ToString('x2') }) -join ''
        # pid 0xE (UINT32, read into creation config +2C, flag +28) is optional for ndisIfRead...Parameters but
        # ndisAddDevice fails NDIS>=6 miniports without it (C000014D, boot d1g/d1h).
        # The interface block itself is built at boot by ndisIfInitializePhase2 -> netsetupEnumerateObjectIds ->
        # ndisLoadNetworkInterfaceFromPersistedState -> Ndis::BindRegistry::ReadNetworkInterfaceV2 (boot d1k: C0000034,
        # so ndisIfFindInterfaceByInterfaceGuid found nothing and AddDevice failed C00002F0). It reads, in order:
        # STRING (0xFFFF0012) pid 0x10, 0x12; UINT32 pid 0x0A (stored as USHORT = IfType), 0x0C, 0x0E (the same order
        # as the Kernel values IfType/MediaType/PhysicalMediaType -> 0x0E = PhysicalMediaType 14), UINT64 pid 4
        # (NetLuid), BOOL 0x1E and {a111f1f0} 0x14; the rest (0x4C, network GUID 0x46/0x48, Current/PermanentAddress,
        # 0x154..0x15A) are optional.
        $str = { param($s) ([Text.Encoding]::Unicode.GetBytes($s + [char]0) | ForEach-Object { $_.ToString('x2') }) -join '' }
        $kdArgs += "set:$np\$f4\0010\=raw:ffff0012:$(& $str 'Ethernet')",
            "set:$np\$f4\0012\=raw:ffff0012:$(& $str 'Intel(R) 82574L Gigabit Network Connection')",
            "set:$np\$f4\000a\=raw:ffff0007:06000000", "set:$np\$f4\000c\=raw:ffff0007:00000000",
            "set:$np\$f4\000e\=raw:ffff0007:0e000000",
            "set:$np\$f4\0004\=raw:ffff0009:$luid",
            "set:$np\{a111f200-5923-47c0-9a68-d0bafb577901}\0006\=raw:ffff0007:00000000",
            "set:$np\$f4\0020\=raw:ffff0011:00", "set:$np\$f4\001e\=raw:ffff0011:00", "set:$np\$f4\0022\=raw:ffff0011:00",
            "set:$np\{a111f1f0-5923-47c0-9a68-d0bafb577901}\0014\=raw:ffff0011:00"
        # N18 D.4: 19041 MpsSvc stopped 1066/2: FwMoneisInitialize -> fwpolicyiomgr!FwOpenAppCDbPolicyStore
        # 0x80070002 (no MpsSvc\Parameters\AppCs etc. in the Win7 hive); created with an inherited ACL -> 1066/5,
        # these keys grant write only to NT SERVICE\MpsSvc -> copy them with their 19041 security descriptors.
        $fp = 'CCS\Services\SharedAccess\Parameters\FirewallPolicy'
        $kdArgs += 'sd:CCS\Services\MpsSvc\Parameters\AppCs', 'sd:CCS\Services\MpsSvc\Parameters\ACService',
            "sd:$fp\RestrictedServices\AppIso", "sd:$fp\Mdm", "sd:$fp\RestrictedInterfaces"
        # N18 D.4: MpsSvc in its own svchost (19041 group name, -p): the 19041 mpssvc still needs the 30-method
        # INetworkListManagerPrivate of the 19041 netprofm service (Win7 netprofm: 18 methods -> NULL vtable slot -> AV);
        # sharing LocalServiceNoNetwork took DPS/PLA/BFE/WwanSvc/CoreMessagingRegistrar down with it (1067).
        $mpsImg = (([Text.Encoding]::Unicode.GetBytes('%SystemRoot%\system32\svchost.exe -k LocalServiceNoNetworkFirewall -p' + [char]0) | ForEach-Object { $_.ToString('x2') }) -join '')
        $kdArgs += "set:CCS\Services\MpsSvc\ImagePath=raw:2:$mpsImg"
        # N18 D.5: 19041 service config for the 19041 netprofm (ServiceDll netprofmsvc.dll, -k LocalService -p) and NlaSvc
        $kdArgs += 'CCS\Services\netprofm', 'CCS\Services\NlaSvc'
        # N18 D.6: not needed on this home image -> disabled instead of fixed. WAN miniports (built-in PPTP/L2TP/SSTP/
        # IKEv2 VPN, PPPoE dial-up; problem 31 on the 19041 stack): ConfigFlags 1 = CONFIGFLAG_DISABLED. SSDP/UPnP
        # discovery (SSDPSRV 1068 via HTTP, upnphost depends on it): Start 4.
        foreach ($wm in 'AGILEVPN L2TP NDISWANBH NDISWANIP NDISWANIPV6 PPPOE PPTP SSTP' -split ' ') {
            $wn = if ($wm -like 'NDISWAN*') { "MS_$wm" } else { "MS_$($wm)MINIPORT" }
            $kdArgs += "set:CCS\Enum\ROOT\$wn\0000\ConfigFlags=dword:1" }
        $kdArgs += 'set:CCS\Services\SSDPSRV\Start=dword:4', 'set:CCS\Services\upnphost\Start=dword:4'
        "Net10: hive edits ($nc -> WfpLwfs, SMB1 off, msquic/WfpLwfs services, NetworkSetup2 for NIC $nic)" }
    $cfg = "$W\Windows\System32\config"
        # N18 E.5: dxgkrnl creates the fallback ROOT\BasicDisplay\0000 (no PCI VGA bound, e.g. VMware SVGA / laptop iGPU)
        # and the 19041 kernel installs it without DeviceDesc -> DpiFdoInitializeFdo: IoGetDeviceProperty(DeviceDescription)
        # C0000034 -> CM_PROB_FAILED_ADD -> no adapter, csrss waits in DpiSessionCreateCallback. Pre-install it (0998).
        # N18 E.5: WDF class extensions (Win8+) are found via Control\Wdf\Kmdf\<Class>\Versions\<n>\<m>\Service; the Win7 hive has
        # only KmdfLibrary -> FxStubBindClasses class Ucx C0000034 -> USBXHCI fails (USB3 boot disk on the laptop), same for SpbCx/GPIOClx.
    $tmp = Join-Path $env:TEMP 'w10k_SYSTEM.new'
    python -I (Join-Path $PSScriptRoot 'hive_copy.py') (Join-Path $root 'bin\win10hives\SYSTEM.19041') "$cfg\SYSTEM" $tmp `
        'CCS\Control\Notifications' 'CCS\Control\FeatureManagement' 'CCS\Control\NetworkProvider\ProviderOrder' `
        'delkeys:CCS\Enum\Root\LEGACY_*' `
        'delkeys:CCS\Enum\Root\COMPOSITE_BATTERY*' 'del:CCS\Control\Class\{72631e54-78a4-11d0-bcf7-00aa00b7b32a}\Installer32' `
        'CCS\Services\storahci' 'CCS\Services\stornvme' 'CCS\Services\condrv' `
        'set:CCS\Control\WMI\Autologger\SQMLogger\Start=dword:0' `
        'set:CCS\Services\storahci\Start=dword:0' `
        'CCS\Control\ServiceGroupOrder' 'set:CCS\Services\pcw\Group=sz:System Reserved' `
        'set:CCS\Services\mrxsmb20\Start=dword:4' `
        'CCS\Control\Session Manager\SubSystems' 'CCS\Services\DXGKrnl' `
        'CCS\Services\BasicDisplay' 'CCS\Control\GraphicsDrivers' 'CCS\Control\Wdf\Kmdf' 'CCS\Control\LsaExtensionConfig' `
        'CCS\Control\Lsa\CentralizedAccessPolicies' 'CCS\Control\Lsa\ComponentUpdates' 'CCS\Control\Lsa\DPL' `
        'CCS\Control\Lsa\OfflineLSA' 'CCS\Control\Lsa\OfflineSAM' 'CCS\Control\Lsa\OSConfig' 'CCS\Control\Lsa\SSO' `
        'CCS\Control\Cryptography\Configuration' 'CCS\Control\Cryptography\Providers' `
        'CCS\Services\DcomLaunch' 'CCS\Services\PlugPlay' 'CCS\Services\Power' 'CCS\Services\RpcSs' 'CCS\Services\RpcEptMapper' 'CCS\Services\LSM' `
        'CCS\Control\SCMConfig' `
        'set:CCS\Control\EarlyStartServices=msz:RpcSs;Power;BrokerInfrastructure;SystemEventsBroker;DcomLaunch;RpcEpMapper;LSM;AppIdSvc' `
        'set:CCS\Enum\PCI\VEN_1234&DEV_1111&SUBSYS_11001AF4&REV_02\3&11583659&0&08\Service=sz:BasicDisplay' `
        'set:CCS\Services\VgaSave\Start=dword:4' `
        'CCS\Services\BasicRender' 'CCS\Services\CoreMessagingRegistrar' 'CCS\Services\monitor' `
        'set:CCS\Enum\Root\BASICRENDER\0000\HardwareID=msz:ROOT\BASICRENDER' `
        'set:CCS\Enum\Root\BASICRENDER\0000\Service=sz:BasicRender' `
        'set:CCS\Enum\Root\BASICRENDER\0000\Class=sz:System' `
        'set:CCS\Enum\Root\BASICRENDER\0000\ClassGUID=sz:{4d36e97d-e325-11ce-bfc1-08002be10318}' `
        'set:CCS\Enum\Root\BASICRENDER\0000\Driver=sz:{4d36e97d-e325-11ce-bfc1-08002be10318}\0999' `
        'set:CCS\Enum\Root\BASICRENDER\0000\ConfigFlags=dword:0' `
        'set:CCS\Enum\Root\BASICRENDER\0000\Capabilities=dword:0' `
        'set:CCS\Enum\Root\BASICRENDER\0000\DeviceDesc=sz:Microsoft Basic Render Driver' `
        'set:CCS\Enum\Root\BASICRENDER\0000\Mfg=sz:Microsoft' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0999\DriverDesc=sz:Microsoft Basic Render Driver' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0999\ProviderName=sz:Microsoft' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0999\InfPath=sz:basicrender.inf' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0999\InfSection=sz:BasicRender' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0999\MatchingDeviceId=sz:root\basicrender' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0999\DriverVersion=sz:10.0.19041.1' `
        'set:CCS\Enum\Root\BasicDisplay\0000\HardwareID=msz:ROOT\BasicDisplay' `
        'set:CCS\Enum\Root\BasicDisplay\0000\Service=sz:BasicDisplay' `
        'set:CCS\Enum\Root\BasicDisplay\0000\Class=sz:System' `
        'set:CCS\Enum\Root\BasicDisplay\0000\ClassGUID=sz:{4d36e97d-e325-11ce-bfc1-08002be10318}' `
        'set:CCS\Enum\Root\BasicDisplay\0000\Driver=sz:{4d36e97d-e325-11ce-bfc1-08002be10318}\0998' `
        'set:CCS\Enum\Root\BasicDisplay\0000\ConfigFlags=dword:0' `
        'set:CCS\Enum\Root\BasicDisplay\0000\Capabilities=dword:0' `
        'set:CCS\Enum\Root\BasicDisplay\0000\DeviceReported=dword:1' `
        'set:CCS\Enum\Root\BasicDisplay\0000\DeviceDesc=sz:Microsoft Basic Display Driver' `
        'set:CCS\Enum\Root\BasicDisplay\0000\Mfg=sz:Microsoft' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0998\DriverDesc=sz:Microsoft Basic Display Driver' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0998\ProviderName=sz:Microsoft' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0998\InfPath=sz:basicdisplay.inf' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0998\InfSection=sz:MSBDD_Fallback' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0998\MatchingDeviceId=sz:root\basicdisplay' `
        'set:CCS\Control\Class\{4d36e97d-e325-11ce-bfc1-08002be10318}\0998\DriverVersion=sz:10.0.19041.868' `
        "set:CCS\Control\Session Manager\ExcludeFromKnownDlls=msz:$w7xk" `
        'set:CCS\Control\Session Manager\Debug Print Filter\DEFAULT=dword:0xffffffff' `
        'set:CCS\Control\Session Manager\SubSystems\Windows=sz:%SystemRoot%\system32\csrss.exe ObjectDirectory=\Windows SharedSection=1024,20480,768 Windows=On SubSystemType=Windows ServerDll=basesrv,1 ServerDll=winsrv:UserServerDllInitialization,3 ServerDll=sxssrv,4 ProfileControl=Off MaxRequestThreads=16' `
        'set:CCS\Enum\PCI\VEN_8086&DEV_2922&SUBSYS_11001AF4&REV_02\3&11583659&0&FA\Service=sz:storahci' `
        'dup:CCS\Enum\IDE\DiskQEMU_HARDDISK___________________________2.5+____\5&1b479836&0&0.0.0=>CCS\Enum\SCSI\Disk&Ven_QEMU&Prod_HARDDISK\4&35424867&0&000000' `
        @kdArgs
    #   NetworkProvider\ProviderOrder (N18 C.8b, dwm7bu): Win10 key (provider name -> DWORD rank) next to Win7's Order/HwOrder;
    #   19041 mpr!MprDllInit opens it and fails DllMain without it (LoadLibrary mpr = 1114) -> Win7 shell32 delay-load
    #   of WNetGetConnectionW (AicpExpandMappedDrive) returned 127 -> "runas"/UAC failed before the appinfo RPC.
    #   LsaExtensionConfig: 19041 lsass loads its interfaces (lsasrv 1001, dpapisrv 1002) from here; without it LSA
    #   init stops before LsapActivateRpcServer -> LSA_RPC_SERVER_ACTIVE never set -> services hangs in ScGenerateServiceDB (N12).
    #   Lsa\CentralizedAccessPolicies(+CAPs/CAPEs) etc.: Win8+ subkeys; 19041 LsapInitializeCAPs->LsapOpenCapDb NtOpenKey fails
    #   without them -> LsapInitLsa stops before LoadPackages (no msv1_0/kerberos) -> scesrv RPC auth fails -> services exits.
    #   (JD/Skew1/GBG/Data = Win7 syskey, never copied.)
    #   Cryptography\Configuration: 19041 CNG registrations (AES-CMAC etc.); lsasrv LoopbackLibrary::Initialize opens
    #   AES-CMAC -> C0000225 with the Win7 list -> LoadPackages fails (bn62).
    #   DcomLaunch/PlugPlay/Power/RpcSs/RpcEptMapper: 19041 service config for the 19041 DcomLaunch/RPCSS layer
    #   (PlugPlay Parameters\ServiceMain=PlugPlayServiceMain, Power needs SeSystemEnvironmentPrivilege) (bn83).
    #   SubSystems: 19041 csrss/winsrv layout (no ConServer in winsrv; conhost replaces it), Kmode=win32k.sys (19041 trio).
    #   DXGKrnl: 19041 has Start=1 (Video Init). With Win7's config it is first pulled in as a DLL import of win32k,
    #   then the later driver load fails with C000019D (IMAGE_ALREADY_LOADED_AS_DLL) -> session smss -> 0xC000021A.
    #   storahci reports the disk as a NEW instance (SCSI\Disk&Ven_QEMU...); Win7 only knew it via IDE\ -> reuse
    #   the IDE disk instance (Service=disk, DiskDrive class) for it, else no driver binds (no DriverDatabase match).
    #   pcw: 10.0 nt!PcwRegister needs pcw.sys loaded first ("System Reserved" group, before "Base"); with the
    #   Win7 Group=Base, KSecDD's KsecPerfCountersInitGlobal gets C0000002 -> KSecDD fails -> 0x5A (KSecDD).
    #   mrxsmb20 (Win7): fails init and unloads leaving an ERESOURCE in the global list -> 0xD4 in
    #   ExInitializeResourceLite (Ntfs). Disabled for now (SMB2 client; TODO).
    #   q35 AHCI: Win7 bound it to msahci (PCIIDEX/ataport); under the 10.0 PCIIDEX its IDEChannel children never
    #   start -> no disk, empty \ArcName -> 0x7B. Rebind to the 10.0 storahci (StorPort miniport), boot-start.
    #   SQMLogger off: 10.0 EtwRegister calls the enable callback synchronously -> Win7 tcpip
    #   TcpStartSqm runs before its timers exist -> 0xA in NETIO!NetioSqmCallback
    if ($LASTEXITCODE -ne 0) { throw 'hive_copy failed' }
    Copy-Item $tmp "$cfg\SYSTEM" -Force
    Remove-Item "$cfg\SYSTEM.LOG", "$cfg\SYSTEM.LOG1", "$cfg\SYSTEM.LOG2" -Force -ErrorAction SilentlyContinue  # new hive is clean
    # SOFTWARE: svchost group membership for the 19041 DcomLaunch services (N13: LSM must be in the DcomLaunch group,
    # or the 19041 svchost refuses to host it).
    $tmpS = Join-Path $env:TEMP 'w10k_SOFTWARE.new'
    # -DwmBreak (kd runs only): DWM 'MilInstrumentationBreak' asks kd (bgpt?) on every unexpected HRESULT (dwm.exe/dwmcore
    # debugbreak.cpp reads HKLM\Software\Microsoft\Avalon.Graphics\DisableInstrumentationBreaking; DWORD 0 = break). Without a
    # debugger it would int3-crash dwm, so never in normal stages.
    $dwmBreakArgs = @(); if ($DwmBreak) { $dwmBreakArgs += 'set:Microsoft\Avalon.Graphics\DisableInstrumentationBreaking=dword:0' }
    # N18 Faz A.3c (dwm7i): Win7 dwmcore!CComposition::Channel_RequestTier reads WinSAT\VideoMemoryBandwidth and
    # VideoMemorySize (REG_DWORD, written by the Win7 OOBE WinSAT run, absent here) into its caps; dwm!DoAssessment ->
    # dwmapi!Assessor rejects 0/0 -> 0x40002338. Model (dwmapi 6.1.7601): poly(x)*4 layers*30 fps/(BW/1000*2^20) <= 0.65,
    # x = 1024 at 1024x768 -> BW >= ~362000 for the blended path (~674000 at 1080p); VRAM >= ~16 MB. Declared values,
    # not measured (Basic Render = CPU rasterizer): BW 1000000, size 256 MB.
    if ($Dwm7) { $dwmBreakArgs += 'set:Microsoft\Windows NT\CurrentVersion\WinSAT\VideoMemoryBandwidth=dword:1000000'
                 $dwmBreakArgs += 'set:Microsoft\Windows NT\CurrentVersion\WinSAT\VideoMemorySize=dword:268435456'
                 # N18 Faz C.3: with a DWM running the 19041 logoncontroller builds the XAML LogonUX (dcomp/d3d11),
                 # which the Win7 DWM cannot host -> CLogonController::DoModal waits forever (dwm7w). Autologon without UI.
                 # N18 C.11 (lg1): the hang is avoided by dwmlnch DelayUntilShell (C.3), so the welcome status screen
                 # (ConsoleLogon "test / Welcome") can be shown again: 0 = visible (was 1 = hidden).
                 $dwmBreakArgs += 'set:Microsoft\Windows NT\CurrentVersion\Winlogon\HideAutoLogonUI=dword:0'
                 $dwmBreakArgs += 'set:Microsoft\Windows NT\CurrentVersion\Winlogon\HideFirstLogonAnimation=dword:0' }
# N18 Faz C.4: test windows with visible client content (e.g. -RunAtLogon notepad.exe,calc.exe), HKLM Run
# N18 Faz C.6: HKLM\SOFTWARE\dwm7 values for the shims (e.g. -Dwm7Reg DropHwnd=dword:65540)
# N18 Faz C.12: the Win7 LogonUI (-Lui7) does not use the 19041 XAML LogonUX that needed DelayUntilShell (C.3), and the
# 19041 win32k presents nothing without a DWM (N16) -> start the Win7 DWM right away.
if ($Lui7) { $Dwm7Reg = @('DelayUntilShell=dword:0') + $Dwm7Reg }
foreach ($dr in $Dwm7Reg) { $dwmBreakArgs += "set:dwm7\$dr" }
# N18 Faz C.8b: any HKLM\SOFTWARE value for a test boot, e.g. loader snaps for one image:
#   -SoftReg 'Microsoft\Windows NT\CurrentVersion\Image File Execution Options\consent.exe\GlobalFlag=dword:2'
foreach ($sr in $SoftReg) { $dwmBreakArgs += "set:$sr" }
# N18 E.2: 19041 DeviceInstall service (umpnpmgr.dll, svchost -k DcomLaunch) - driver package adds/installs run there;
# without it pnputil /add-driver: "The Plug and Play service is not available on the remote machine". Service key: -UsbBoot SYSTEM step.
if ($UsbBoot) { $dwmBreakArgs += 'set:Microsoft\Windows NT\CurrentVersion\Svchost\DcomLaunch=msz:DcomLaunch;PlugPlay;Power;LSM;DeviceInstall' }
$ri = 0; foreach ($ra in $RunAtLogon) { $dwmBreakArgs += "set:Microsoft\Windows\CurrentVersion\Run\w7test$ri=sz:$ra"; $ri++ }
    # Source = 19041 SOFTWARE hive (install.wim): Microsoft\SecurityManager (TransientObjects = SDDL of broker ALPC
    # ports/events read by QueryTransientObjectSecurityDescriptor; CoreMessagingRegistrar failed fast D0000034 on
    # \AlpcPort\WM_RegistrarServer without it, bn113).
    # N17: COM/WinRT registrations of the 19041 logon UI stack (controller CLSID, credential provider CLSIDs, proxy/stub
    # interfaces, ActivatableClassIds incl. ConsoleLogonUX), the 19041 PasswordProvider {60b78e88-..} (the Win7 one
    # {6f45dc1e-..} lived in the Win7 authui and is disabled). The wim hive has ConsoleLogon's DllPath as X:\..., fixed.
    $logonKeys = @(python -I (Join-Path $PSScriptRoot 'hive_comscan.py') "$Wim\Windows\System32\config\SOFTWARE" `
        logoncontroller.dll consolelogon.dll credprovs.dll credprovhost.dll authui.dll credprovdatamodel.dll windows.internal.ui.logon.proxystub.dll)
    if ($LASTEXITCODE -ne 0 -or $logonKeys.Count -lt 20) { throw "hive_comscan failed ($($logonKeys.Count) keys)" }
    $cpk = 'Microsoft\Windows\CurrentVersion\Authentication\Credential Providers'
    $rt = 'Microsoft\WindowsRuntime\ActivatableClassId'
    $logonKeys += "$cpk\{60b78e88-ead8-445c-9cfd-0b87f74ea6cd}"
    if ($Lui7) {
        # N18 Faz C.12 (lui11): the Win7 LogonUI host enumerates the credential providers itself. The 19041 PasswordProvider
        # (credprovs.dll) needs the 19041 host (IAutoLogonManager etc.): in the Win7 host it shows a bare key tile and
        # autologon never submits (RequestCredentials waits until winlogon's Abort). The Win7 PasswordProvider lives in
        # the Win7 authui = side-by-side authu7.dll (System32\authui.dll is the 19041 one) -> re-point and enable it.
        $logonKeys += "set:$cpk\{6f45dc1e-5384-457a-bc13-2cd81b0d28ed}\Disabled=dword:0"
        $logonKeys += 'set:Classes\CLSID\{6f45dc1e-5384-457a-bc13-2cd81b0d28ed}\InProcServer32\=sz:C:\Windows\System32\authu7.dll'
        $logonKeys += "set:$cpk\{60b78e88-ead8-445c-9cfd-0b87f74ea6cd}\Disabled=dword:1"
    } else {
        $logonKeys += "set:$cpk\{6f45dc1e-5384-457a-bc13-2cd81b0d28ed}\Disabled=dword:1"
    }
    # (X:\ paths - ConsoleLogon DllPaths, the logon ProxyStub PSFactoryBuffer InProcServer32 - are rewritten to C:\ by
    #  hive_comscan's set: lines; the bad ProxyStub path broke all 192 logon interface proxies, bt27)
    # N17c: Win7 has no WinRT class registry at all; the 19041 WRL async base activates
    # Windows.Foundation.Diagnostics.AsyncCausalityTracer on every async Start (bt29: 0x80040154). Register the
    # combase/wintypes-hosted WinRT classes only (their COM CLSIDs stay on Win7 ole32).
    $rtKeys = @(python -I (Join-Path $PSScriptRoot 'hive_comscan.py') "$Wim\Windows\System32\config\SOFTWARE" --winrt combase.dll)
    if ($LASTEXITCODE -ne 0 -or $rtKeys.Count -lt 20) { throw "hive_comscan --winrt failed ($($rtKeys.Count))" }
    $logonKeys += $rtKeys
    # N17f: WinTypes.dll (new in Win7 terms, no conflicts) in full: its WinRT classes and Ptype_PSFactory etc. - the
    # proxy/stubs of the Windows.Foundation interfaces (IAsyncActionCompletedHandler...). Without them ConsoleLogon's
    # put_Completed on the CredProvDataModel init action failed 0x80040155 REGDB_E_IIDNOTINREG (bt33).
    $wtKeys = @(python -I (Join-Path $PSScriptRoot 'hive_comscan.py') "$Wim\Windows\System32\config\SOFTWARE" wintypes.dll)
    if ($LASTEXITCODE -ne 0 -or $wtKeys.Count -lt 100) { throw "hive_comscan wintypes failed ($($wtKeys.Count))" }
    $logonKeys += $wtKeys
    if ($Net10) {   # N18 D.5: 19041 Network List COM server + npmproxy interfaces (INetworkListManagerPrivate: 30 methods)
        $npmKeys = @(python -I (Join-Path $PSScriptRoot 'hive_comscan.py') "$Wim\Windows\System32\config\SOFTWARE" netprofm.dll npmproxy.dll)
        if ($LASTEXITCODE -ne 0 -or $npmKeys.Count -lt 10) { throw "hive_comscan netprofm failed ($($npmKeys.Count))" }
        $logonKeys += $npmKeys }
    # N18 F.9: wintrust ASN.1 decoders for the catalog attributes Windows 10 catalogs use (CatMemberInfo2, sealing). Win7's
    # SOFTWARE lacks them, so a 19041 CryptCATOpen lists 0 members, every INF-in-catalog check fails and pnputil /
    # drvinst stop with 0xE0000247 (driver packages of the laptop's Windows 11 could not be added).
    $catOids = '#2010', '#2011', '#2012', '#2223', '1.3.6.1.4.1.311.12.2.3', '1.3.6.1.4.1.311.2.4.2', '1.3.6.1.4.1.311.2.4.3', '1.3.6.1.4.1.311.2.4.4'
    $logonKeyFile = Join-Path $env:TEMP 'w10k_logon_keys.txt'   # via @file: 600+ args overflow the command line
    [IO.File]::WriteAllLines($logonKeyFile, [string[]]$logonKeys)
    "N17:$($logonKeys.Count) logon UI registry items ($(@($logonKeys | Where-Object { $_ -like 'set:*=sz:C:*' }).Count) X:-path fixes)"
    python -I (Join-Path $PSScriptRoot 'hive_copy.py') "$Wim\Windows\System32\config\SOFTWARE" "$cfg\SOFTWARE" $tmpS `
        'Microsoft\SecurityManager' "@$logonKeyFile" 'Microsoft\PolicyManager\default' `
        'set:Microsoft\Windows NT\CurrentVersion\Svchost\DcomLaunch=msz:DcomLaunch;PlugPlay;Power;LSM' `
        'set:Microsoft\Windows NT\CurrentVersion\Svchost\LocalServiceNoNetwork=msz:DPS;PLA;BFE;mpssvc;WwanSvc;CoreMessagingRegistrar' `
        'set:Microsoft\Windows NT\CurrentVersion\Svchost\LocalServiceNoNetworkFirewall=msz:mpssvc' 'Microsoft\Windows NT\CurrentVersion\Svchost\LocalServiceNoNetworkFirewall' `
        'set:Microsoft\Windows\DWM\DisableSessionTermination=dword:1' `
        'set:Microsoft\Cryptography\OID\EncodingType 0\CryptsvcDllCtrl\DEFAULT\Dll=msz:C:\Windows\System32\cryptcatsvc.dll' `
        'Microsoft\SystemCertificates\ROOT\Certificates' 'Microsoft\SystemCertificates\AuthRoot\Certificates' `
        @($catOids | ForEach-Object { "Microsoft\Cryptography\OID\EncodingType 1\CryptDllDecodeObject\$_"
                                      "Microsoft\Cryptography\OID\EncodingType 1\CryptDllEncodeObject\$_" }) `
        'set:Microsoft\Windows NT\CurrentVersion\FontDPI\LogPixels=dword:96' `
        'set:Policies\Microsoft\WindowsMediaPlayer\GroupPrivacyAcceptance=dword:1' 'set:Wow6432Node\Policies\Microsoft\WindowsMediaPlayer\GroupPrivacyAcceptance=dword:1' `
        'set:Classes\CLSID\{745a5add-6a71-47b9-9bb9-31dd3a6913d4}\InProcServer32\=sz:C:\Windows\System32\authu7.dll' @dwmBreakArgs
    # ^ N18 F.6/F.7: CryptsvcDllCtrl = 19041 CryptSvc loads its catalog DB (cryptcatsvc); without it every catalog lookup
    #   failed 1717. ROOT/AuthRoot certificates from 19041: Microsoft Root CA 2010/2011, which 19041-signed files chain to
    #   (Win7 RTM store lacks them -> CERT_E_CHAINING). SYSTEM: delkeys LEGACY_* (stale Win7 legacy devnodes).
    #   Battery class: no Win7 batt.dll class installer (19041 has none); it created ROOT\COMPOSITE_BATTERY for Win7 compbatt.sys,
    #   but the 19041 battc does the composite battery in-kernel -> no driver match -> 'Unknown device' on the laptop.
    # ^ N18 E.8c: WMP 'Do not show first use dialog' policy: the Win7 setup_wm.exe first-run wizard (WOW64) died
    #   c000041d on the laptop (boot-20261205-032104) and took WerSvc down with it.
    # ^ N19a: AuthUICredUI (Win7 consent -> credu7 -> UAC dialog) from the side-by-side Win7 authui
    # ^ N18 D.4: Svchost\LocalServiceNoNetworkFirewall = own process for MpsSvc (its -Net10 ImagePath; see Net10 hive edits)
    # ^ N18 D.4: PolicyManager\default = the 19041 policy definitions (policytype/default/GP blocking key) that
    #   policymanager!PolicyManager_GetPolicy* look up; without them 0x80070002 -> MpsSvc FwHttpProxyLoadGroupPolicyConfig
    #   (NetworkIsolation\EnterpriseProxyServers...) failed and the service stopped 1066/2.
    # ^ N16o (bn142): a dwm exit set DwmCatastrophicShutdown -> LSM TerminateAllProcessesInSession -> smss built a new
    #   session whose dwm died C0000142. With this the session survives and compat\wlumfd restarts dwm in place.
    # N16 (bn112): dwmcore -> CoreUISessionCreate -> RemoteRegistrarClient::WaitForServiceStartup fails fast with
    # 80070424 (ERROR_SERVICE_DOES_NOT_EXIST) -> dwm.exe exits E0464645. 19041 hosts CoreMessagingRegistrar
    # (coremessaging.dll) in svchost -k LocalServiceNoNetwork; service config is copied from the 19041 SYSTEM hive.
    if ($LASTEXITCODE -ne 0) { throw 'hive_copy SOFTWARE failed' }
    Copy-Item $tmpS "$cfg\SOFTWARE" -Force
    Remove-Item "$cfg\SOFTWARE.LOG", "$cfg\SOFTWARE.LOG1", "$cfg\SOFTWARE.LOG2" -Force -ErrorAction SilentlyContinue
    # N16t: user 'test' was left on "Windows 7 Basic" (Themes\CurrentTheme = Ease of Access\basic.theme) -> the Win7
    # shell picks the Basic look. Point it at the Aero theme (ThemeManager already loads Aero.msstyles NormalColor).
    $nu = "$W\Users\test\NTUSER.DAT"
    if (Test-Path -LiteralPath $nu -PathType Leaf) {
        $tmpU = Join-Path $env:TEMP 'w10k_NTUSER.new'
        # -XmmTest (N16u, 0x3B investigation): compat\xmmtest\xmmtest.exe runs at logon, reports "XMMT:" lines to kd
        $xmmArgs = @()
        if ($XmmTest) { Put (Join-Path $root 'compat\xmmtest\xmmtest.exe') "$W\Windows\xmmtest.exe"
                        $xmmArgs += 'set:Software\Microsoft\Windows\CurrentVersion\Run\xmmtest=sz:C:\Windows\xmmtest.exe' }
        python -I (Join-Path $PSScriptRoot 'hive_copy.py') $nu $nu $tmpU `
            'set:Software\Microsoft\Windows\CurrentVersion\Themes\CurrentTheme=sz:C:\Windows\resources\Themes\aero.theme' `
            'set:Software\Microsoft\Windows\CurrentVersion\ThemeManager\ThemeActive=sz:1' `
            'set:Software\Microsoft\Windows\DWM\Composition=dword:1' `
            'set:Control Panel\Desktop\LogPixels=dword:96' 'set:Control Panel\Desktop\Win8DpiScaling=dword:1' `
            'set:Control Panel\Desktop\WindowMetrics\AppliedDPI=dword:96' `
            'set:Control Panel\Desktop\UserPreferencesMask=bin:9012038010000000' `
            'set:Control Panel\Desktop\DragFullWindows=sz:0' 'set:Control Panel\Desktop\FontSmoothing=sz:2' `
            'set:Control Panel\Desktop\FontSmoothingType=dword:1' 'set:Control Panel\Desktop\WindowMetrics\MinAnimate=sz:0' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\VisualEffects\VisualFXSetting=dword:2' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced\ListviewAlphaSelect=dword:0' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced\ListviewShadow=dword:0' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced\TaskbarAnimations=dword:0' `
            'set:Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced\EnableBalloonTips=dword:0' `
            'set:Software\Microsoft\Windows\DWM\EnableAeroPeek=dword:0' @xmmArgs | Out-Null
        # ^ N18 F: minimal visual profile ("best performance"): no menu/tooltip fades, animations, shadows; standard
        #   (non-ClearType) font smoothing - ClearType glyphs were corrupted on menu/layered surfaces; balloons showed
        #   "Empty". Verified live in QEMU (tools\guest\fxoff.c) and via fxprof.cmd in an overlay.
        # ^ N18 E.6: the laptop panel (15.6" 1920x1080) gets 150 % (144 DPI) recommended; the Win7 DWM cannot do the
        #   19041 DPI scaling (dwmcore 80070032, Explorer hung, offset clicks, oversized desktop) -> pin 96 DPI.
        if ($LASTEXITCODE -ne 0) { throw 'hive_copy NTUSER failed' }
        attrib -h -s $nu
        Copy-Item $tmpU $nu -Force; attrib +h $nu
        Get-ChildItem "$W\Users\test" -Force -Filter 'NTUSER.DAT.LOG*' | Remove-Item -Force -ErrorAction SilentlyContinue
        'N16t: test NTUSER.DAT -> aero.theme'
    }
    # N18 F.8: the Win7 DWM composes at the session-initial DPI, which comes from .DEFAULT (and the systemprofile),
    # not from the user hive. On the laptop .DEFAULT had AppliedDPI 120 (19041 recommended 125 %) while the user hive
    # was 96 -> desktop scaled ~1.25 (taskbar off-screen, right edge cut, clicks offset). Reproduced and fixed in QEMU.
    foreach ($dh in @("$W\Windows\System32\config\DEFAULT", "$W\Windows\System32\config\systemprofile\NTUSER.DAT")) {
        if (-not (Test-Path -LiteralPath $dh -PathType Leaf)) { continue }
        $tmpD = Join-Path $env:TEMP 'w10k_DEFDPI.new'
        python -I (Join-Path $PSScriptRoot 'hive_copy.py') $dh $dh $tmpD `
            'set:Control Panel\Desktop\LogPixels=dword:96' 'set:Control Panel\Desktop\Win8DpiScaling=dword:1' `
            'set:Control Panel\Desktop\WindowMetrics\AppliedDPI=dword:96' | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "hive_copy DPI $dh failed" }
        $hid = (Get-Item -LiteralPath $dh -Force).Attributes
        attrib -h -s $dh
        Copy-Item $tmpD $dh -Force
        (Get-Item -LiteralPath $dh -Force).Attributes = $hid
        Get-ChildItem (Split-Path $dh) -Force -Filter "$(Split-Path $dh -Leaf).LOG*" | Remove-Item -Force -ErrorAction SilentlyContinue
        "N18 F.8: 96 DPI pinned in $dh"
    }
    if ($AddDrivers) {
        # N18 E.2: host hardware drivers (pnputil /export-driver). Offline DISM /Add-Driver cannot be used: it fails to
        # RegLoadKey the offreg-written hives ("Failed to mount the remote registry", 0x80070057). The packages are
        # copied to C:\Drivers instead and installed in the guest by C:\Drivers\install.cmd (pnputil, log install.log).
        # N18 F.9: -AddDrivers is the Drivers folder made by tools\export_drivers.ps1 (pkg\*, catoid.reg, install.cmd);
        # the w10klog service runs install.cmd as SYSTEM on the first boot (until install.done exists).
        if (-not (Test-Path "$AddDrivers\install.cmd")) { throw "AddDrivers: $AddDrivers has no install.cmd - make it with tools\export_drivers.ps1" }
        robocopy $AddDrivers "$W\Drivers" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "AddDrivers: robocopy $LASTEXITCODE" }
        Remove-Item "$W\Drivers\install.done", "$W\Drivers\install.log" -Force -ErrorAction SilentlyContinue
        "AddDrivers: $(@(Get-ChildItem "$W\Drivers\pkg" -Recurse -Filter *.inf).Count) INF -> C:\Drivers (install.cmd at first boot)" }
    if ($UsbBoot -or $Svc19041) {
        # N18 E.9-E.9d: 19041 driver store + network setup chain + Task Scheduler/UBPM service stack (see the script header).
        & "$PSScriptRoot\stage_svc19041.ps1" -Root (Resolve-Path "$PSScriptRoot\..").Path -W $W
    }
} finally {
    Dismount-DiskImage -ImagePath $Test | Out-Null
    'detached'
}



