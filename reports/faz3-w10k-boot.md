# Faz 3: Win7 diskinde Win10 (19041) çekirdeği boot günlüğü (Claude, 2026-11-27)

Zincir: 10.0 PCAT bootmgr → 10.0 winload → yamalı 10.0 ntoskrnl (6.1 sıralı SSDT, test imzalı) → Win7 kullanıcı modu.
Araçlar: `tools\stage_w10k.ps1 -Debug -BootDebug`, `tools\qrun.ps1 -Disk vm\w10k.vhd -Inst 1 -KdPipe -Snapshot`, `tools\kd.ps1`.

## Host güvenliği (RAM dolması)
- Kök neden: kd.exe'nin stdin'i dosyadan yönlendirilince EOF'ta sürekli okuma yapıyor; her okuma nonpaged pool'da IRP bırakıyordu
  (8 sn'de 2M okuma / ~940 MB; bir seferde 16 GB). Win11'in çökmesinin sebebi buydu.
- Çözüm: `tools\kdhost.ps1` kd'yi açık bir stdin borusuyla başlatıyor (kd bekliyor, dönmüyor) + bekçi:
  nonpaged pool > 3 GB veya boş RAM < 2 GB ise ya da QEMU kapanınca kd/QEMU'yu öldürür. Log: `kdlogs\kdwatch.log`.
- kd bağlantısı TCP'ye alındı (QEMU COM1 → 127.0.0.1:5555+N, `com:ipport=`).
- VM: 2 GB RAM, 1 çekirdek, düşük öncelik. WSL: 4 GB / 4 çekirdek (`.wslconfig`, yedek `.wslconfig.bak`).
- `tools\kdleak_test.ps1`: kd taşıma türlerinin pool etkisini ölçer.

## Aşılan duraklar
| # | Hata | Kök neden | Çözüm |
|---|------|-----------|-------|
| 1 | 0xc0000428 ntoskrnl (testsigning ile de) | 10.0 winload test imzalı çekirdeği kabul etmiyor | `bootdebug on` (boot debugger açıkken izin veriyor) |
| 2 | 0x67 (1, 1A, C0000034) CmInitSystem1 | `CmFcInitSystem2` → `ZwUpdateWnfStateData` C0000034: WNF iyi bilinen ad güvenlik tanımlayıcıları `Control\Notifications` Win7'de yok | 19041 SYSTEM'den `Control\Notifications` (+`FeatureManagement`) kopyalandı. BBI/DRIVERS/ELAM hive'ları eklendi |
| 3 | 0x32 (C0000225, 8) Phase1InitializationDiscard | `EmInitSystem` Win7 `errata.inf`/`drvmain.sdb`'yi reddediyor | 19041 sürümleri |
| 4 | 0xA NETIO!NetioSqmCallback | 10.0 `EtwRegister` enable callback'i eşzamanlı çağırıyor; Win7 SQMLogger açık → tcpip SQM erken çalışıyor | `Autologger\SQMLogger\Start=0` |
| 5 | 0x7B (C0000034) PnpBootDeviceWait | Kök ACPI aygıtı `CM_PROB_NOT_CONFIGURED / STATUS_PNP_NO_COMPAT_DRIVERS`. Win7 diski QEMU donanımında hiç kurulmamış (Enum boş). Win10 PnP yeni aygıtı DriverDatabase'den kuruyor, install.wim DRIVERS hive'ı ise çekirdek paketleri (acpi/machine/mshdc) içermeyen bir taslak | Devam ediyor: Win7 kendi çekirdeğiyle QEMU'da bir kez kuruluyor (`vm\win7_enum.vhd`), sonra stage bu diskten yapılacak |

## Win7'yi QEMU q35 donanımında kurma (0x7B için ön koşul)
| # | Engel | Kök neden | Çözüm |
|---|-------|-----------|-------|
| K1 | "Kurulum aygıtları kuruyor" 20+ dk takılı, %100 CPU, disk G/Ç yok | `whpx,kernel-irqchip=off`: her `mov cr8` (IRQL) QEMU'ya çıkış | `qrun.ps1 -IrqOn` (`kernel-irqchip=on`) → birkaç dakikada %98 |
| K2 | Kurulum sırasında QEMU'yu yeniden başlatmak kurulumu bozdu | Benim hatam (qrun eski örneği öldürüyor) | Kurulum sürerken o örneğe dokunulmuyor |
| K3 | "Windows Kur, Windows'u bu bilgisayarın donanımı üzerinde çalışacak şekilde yapılandıramadı" | `oobe\setup.exe` 0x1f ile çıktı (Panther: `InstallWindows:Error Type = 3211266`) | Çevrimdışı hive: `Setup\Status\ChildCompletion\setup.exe = 3` |
| K4 | "Windows yüklemeyi tamamlayamadı", `0x8030000c` | `SysprepStatus\GeneralizationState = 6` (başarısız durum) | `GeneralizationState = 7` → OOBE geçti, `test` kullanıcısı oluştu |
| K5 | Her zorla kapatmada uzun CHKDSK | Kirli NTFS | Beklendi (~10 dk); gereksiz zorla kapatmadan kaçınılıyor |

Sonuç (2026-11-28): Kurulum tamamlandı (`SystemSetupInProgress=0`). Enum dolu: PCI\VEN_8086&DEV_29C0 (host bridge), 2918 (LPC),
2922 (AHCI), 2930 (SMBus), 1234:1111 (ekran), ACPI, IDE, USB. Yeni temiz taban: `vm\win7_q35.vhd` (salt okunur).
Araç: `tools\hive_enum.py <SYSTEM>` (Enum veri yolları + kurulum durumu).

## İlerleme günlüğü
- 2026-11-28: `stage_w10k.ps1 -Base vm\win7_q35.vhd -Debug -BootDebug` → `vm\w10k.vhd` hazır.
- 2026-11-28: Dolu Enum ile hâlâ 0x7B (C0000034). `!devnode 0 1`: ACPI→PCI ağacı artık kuruluyor (önceki kök düğüm sorunu
  çözüldü), ama AHCI (8086:2922) Win7 `msahci`'ye bağlı; 10.0 PCIIDEX altında `IDEChannel` çocukları hiç başlamıyor → disk yok.
  Çözüm 1: Enum'da AHCI `Service=storahci` + `storahci Start=0` → storahci başladı, `SCSI\Disk&Ven_QEMU&Prod_HARDDISK` çıktı
  ama sürücüsüz (yeni örnek). Çözüm 2: `dup:` ile Win7'nin `IDE\DiskQEMU…` disk örneği bu SCSI yoluna kopyalandı
  (Service=disk, DiskDrive sınıfı). **0x7B GEÇİLDİ.** (`hive_copy.py` yeni: `dup:A=>B`.)
- 2026-11-28: Yeni durak 0x6B (C0000428, 3) `nt!PspLocateSystemDll`: 10.0 CI, Win7 `ntdll.dll`'nin imzasını doğrulayamıyor
  (katalog imzalı, katalog boot'ta yok).
  - Denendi: `patch_sysdll.py` (PspLocateSystemDll `or esi,2` → `or esi,0`): sonuç değişmedi (bm16).
  - Denendi: Win7 ntdll'e (System32 + SysWOW64) gömülü test imzası (stage_w10k): sonuç değişmedi (bq5).
  - kd izi: C0000428 `MmCreateSpecialImageSection` → `MiCreateSection` → `MiCreateImageOrDataSection` zincirinden geliyor.
  - Durum: bu yolda durduruldu. Çekirdeğin imza denetimini devre dışı bırakmaya yönelik çalışma bu oturumda sürdürülmüyor;
    ilerleme için meşru bir yol seçilmesi gerekiyor (aşağıdaki "Açık karar").

## Win10 ntdll yolu (`stage_w10k.ps1 -Ntdll10`, 2026-11-28; kullanıcı kararı)
Orijinal Microsoft imzalı 19041 ntoskrnl (yamasız, 10.0 syscall numaraları) + 19041 ntdll (System32 + SysWOW64).
`tools\ntdll_gap.py`: Win7'nin 1276 x64 ikilisinden yalnızca 2 içe aktarma eksik (`NtGetPlugPlayEvent`→umpnpmgr,
`LdrHotPatchRoutine`→wow64), WOW64'te 1 (`LdrWx86FormatVirtualImage`→32 bit KernelBase). Testler en fazla 2 dk bekliyor.
| # | Durak | Kök neden | Çözüm |
|---|-------|-----------|-------|
| N1 | 0x6B (C0000428) | Win7 ntdll imzası | **Geçildi**: 19041 ntdll |
| N2 | CI kırılması smss.exe → 0x5A | Korumalı ilk süreç Windows imzası istiyor | 19041 `smss.exe` (`-Usr10`) |
| N3 | 0x5A (KSecDD, C000038E) | `PcwRegister` C0000002: Win7 hive'ında pcw `Group=Base`, KSecDD'den önce yüklenmiyor | pcw `Group=System Reserved` + 19041 `ServiceGroupOrder` |
| N4 | 0xD4 (Ntfs `ExInitializeResourceLite`) | Win7 `mrxsmb20` başlatmada başarısız, kaldırılırken ERESOURCE'u listede bırakıyor | `mrxsmb20 Start=4` (SMB2 istemcisi, sonra) |
| N5 | 0xC000021A (C000000D) "Session Manager Initialization" | `SmpCreateProtectedPrefixes` `\Device\NamedPipe\ProtectedPrefix\…` ve mailslot dizinlerini oluşturuyor; Win7 npfs/msfs dizin desteklemiyor | **Geçildi**: 19041 `npfs.sys`, `msfs.sys` (`-Drv10`) |
| N6 | 0xC000021A (C0000428) "initial session process … terminated" | Ana smss → autochk (eax=0) → session smss (eax=0). Session smss Kmode olarak Win7 `win32k.sys`'i yüklüyordu | 19041 win32k üçlüsü (`win32k/win32kbase/win32kfull.sys`) + `cdd.dll` + `dxgkrnl/dxgmms2/watchdog/hidparse.sys` + csrss yığını (`csrss/csrsrv/basesrv/winsrv/sxssrv`) + 19041 `SubSystems` anahtarı. Sonuç: win32k yüklemesi artık başarılı (`NtSetSystemInformation(0x26)` → 0), **ama durak aynı**: csrss için hiç `NtCreateUserProcess` çağrılmadan C0000428. Açık |
Durum: çekirdek aşaması tamamen geçiyor; ana smss, autochk ve session smss çalışıyor. Ertelenenler: mrxsmb20, hwpolicy (C000025E), MRxSmb10.

### N6 notları (2026-11-28)
- kd izleme yöntemi (seri hat yavaş, 2 dk sınırı): `-KdExtra '-b'`, komutlar `g` ile başlar. `gu` yerine dönüş adresine tek seferlik
  breakpoint kullanılıyor: `bp nt!NtCreateUserProcess ".echo CP; dS poi(@rsp+48)+60; bp /1 @$ra \".echo RET; r eax; g\"; g"`.
  Bütün sürücü yüklemelerini (`MmLoadSystemImage`) loglamak 2 dakikaya sığmıyor. 19041'de session yüklemeleri `MmLoadSystemImageEx` üzerinden gidiyor.
- `NtTerminateProcess` için edx==C0000428 koşullu breakpoint hiç tetiklenmedi: C0000428, session smss'in kendi çıkış kodu olarak değil,
  ana smss'e iletilen bir durum olarak geliyor.
- Sıradaki hipotezler: (1) session smss csrss'i `RtlCreateUserProcess` (`NtCreateSection` + `NtCreateProcessEx`) ile açıyor ve bölüm
  oluşturma sırasında bir imaj reddediliyor; (2) korumalı csrss (PPL) Win7 `KnownDLLs` (kernel32/user32/gdi32…) bölümlerini
  kabul etmiyor. 19041 `winsrvext.dll` → user32/gdi32/kernelbase/win32u gerektiriyor; bunların Win7 sürümleriyle çakışmaması için
  csrss'e özel dizin + KnownDLLs düzenlemesi düşünülüyor (imza denetimine dokunmadan).
- Mimari not: Win7 user32/gdi32 doğrudan Win7 win32k syscall numaralarını kullanıyor. 19041 win32k ile çalışmaları için
  NtUser*/NtGdi* stub numaralarını isimle 19041 numaralarına eşleyen bir yeniden-numaralandırma adımı gerekecek (sonraki faz).

### N6 kök neden (REA + statik analiz, 2026-11-28)
- REA/Ghidra ile 19041 `smss.exe`: `SmscpLoadSubSystemsForMuSession` (0x140004080) önce her Kmode girişi için
  `NtSetSystemInformation(0x26)` çağırıyor; başarısız olursa döngüyü kırıp hata dönüyor (hata satırı 0x37d) ve csrss'e
  (`SmpExecuteCommand` → `SmpLoadSubSystem` → `SmpExecuteImage` → `RtlCreateUserProcessEx`) hiç geçmiyor. kd'de csrss için
  `NtCreateUserProcess` görülmemesi bununla uyumlu: **win32k yüklemesi C0000428 ile başarısız**.
- `tools\apiset_dump.py`: 19041 apiset şeması (win32k `ext-ms-*` → win32kbase/win32kfull/dxgkrnl, werkernel → werkernel.sys).
  Apiset çözümlemeli bağımlılık kapanışında eksik ya da Win7'de kalan dosya yok.
- Gömülü imza denetimi (PE security directory): `win32k/win32kbase/win32kfull.sys`, `cdd.dll`, `watchdog.sys`, `hidparse.sys`,
  `csrsrv/basesrv/winsrv/sxssrv.dll` **gömülü imzasız, katalogla imzalı**. Win7 diskinde 19041 katalogları yok → CI doğrulayamıyor.
- `tools\cat_find.py` (Authenticode SHA1/SHA256 karması ile katalog arama): gerekli kataloglar
  `Microsoft-Windows-Client-Desktop-Required-Package0510/051020/0511/0516/0519~…~10.0.19041.1288.cat`.
- Çözüm (stage_w10k): `Microsoft-Windows-Client-Desktop-Required-Package05*.cat` (17 adet, Microsoft imzalı, adları benzersiz,
  hiçbir Win7 kataloğu değişmiyor) diskteki CatRoot'a kopyalanıyor. **Test bekliyor.** Host RAM'i başka bir iş (video render)
  tarafından dolu olduğu için açılış henüz denenmedi.

### N6 → N11 ilerleme (2026-11-28, ikinci oturum)
Sonuç: açılış artık **System, Registry, smss, csrss ×2, wininit, winlogon, services, lsass** aşamasına kadar hatasız ilerliyor
(bn52). Ekran siyah (BasicDisplay 1024×768), henüz svchost/LogonUI yok.

| # | Engel | Kök neden | Çözüm (stage_w10k.ps1) |
|---|---|---|---|
| N6 | session smss C0000428 | 19041 win32k/csrss imajları katalog imzalı, Win7 diskinde 19041 katalogları yok | 17 adet `…Required-Package05*.cat` (test: geçti) |
| N7 | C000019D (IMAGE_ALREADY_LOADED_AS_DLL) | dxgkrnl, win32k'nın DLL içe aktarımı olarak önce yükleniyor; sonra sürücü olarak yüklenemiyor | 19041 `Services\DXGKrnl` (Start=1, "Video Init") |
| N8 | csrss C0000138 "ordinal 1 … kernelbase.dll" | apiset ile çözülen host DLL'ler (kernelbase vb.) **her zaman System32'den** yükleniyor; `csr10` yan dizini + ExcludeFromKnownDlls işe yaramadı (bn34) | 19041 kullanıcı modu çekirdeği (`$Csr10`: kernel32, kernelbase, user32, gdi32, gdi32full, win32u, combase, rpcrt4, …) doğrudan System32'ye; csr10 ve ExcludeFromKnownDlls kaldırıldı |
| N9 | csrss sonsuz bekleme (siyah ekran, hata yok) | `Win32kBaseUserInitialize → DrvNotifySessionStateChange → watchdog!SMgrNotifySessionChange → dxgkrnl!DpiSessionCreateCallback` `DpGlobals+0x60` olayını bekliyor. Olay yalnızca bir WDDM ekran adaptörü `DpiFdoHandleStartDevice` aldığında set ediliyor. Win7'nin XDDM vga/vgapnp/VgaSave'i 19041 dxgkrnl için görünmez. Ayrıca `Services\BASICRENDER` varsa (`DpiInitializeGlobalState`) ROOT\BasicRender adaptörü de bekleniyor; o da Win7 hive'ında kurulamıyor (CM_PROB_FAILED_INSTALL C0000490) | BasicDisplay + BasicRender DriverStore klasörleri, `Services\BasicDisplay`, QEMU std-VGA `Enum\PCI\VEN_1234&DEV_1111…&11583659&0&08\Service=BasicDisplay`, `VgaSave Start=4`. **`Services\BasicRender` bilerek eklenmiyor** (TODO: render adaptörü) |
| N10 | wininit C0000428 → 0xC000021A | 19041 smss wininit'i PPL olarak başlatıyor; Win7 wininit yalnızca katalog imzalı (`CipReportAndReprieveUMCIFailure`). Bir PPL'nin yüklediği her DLL de Windows imzalı olmalı | `$Core10`: 19041 wininit, services + statik kapanış + yaygın gecikmeli yüklemeler (advapi32, sechost, sspicli, crypt32, …) + Package04 kataloğu (advapi32) |
| N11 | lsass C0000138 "ordinal 1 … lsasrv.dll", ardından services.exe (kritik) ölüyor | 19041 lsass `LsapLoadExtensions` Win7 lsasrv'de olmayan ordinal'i istiyor | 19041 LSA yığını: lsass, lsasrv, samsrv, msv1_0, kerberos, negoexts, schannel, wdigest, tspkg, pku2u, cloudap, msprivs, scecli, efslsaext, cryptdll, ncrypt, ntlmshared, shcore (bn52: geçti) |

Mimari sonuç: **çekirdek kullanıcı katmanı (ntdll → kernel32/kernelbase → user32/gdi32 → csrss/wininit/services/lsass) 19041**.
Win7 kabuk/uygulama katmanı (explorer, winlogon UI, uygulamalar) bunun üstünde çalışacak. Bu, kullanıcının "Win10 ntdll'i kullan"
kararının doğal devamı: korumalı (PPL) süreçler ve yükledikleri DLL'ler Windows imzalı olmak zorunda; imza denetimine dokunulmuyor.

Platform notu: 19041 çekirdeği boştayken Hyper-V "guest idle" MSR'ı (0x400000F0, `PpmIdleGuestExecute`) kullanıyor. QMP'de
`RFL IF=0, HLT=1` örnekleri görüldü, ama KUSER_SHARED_DATA InterruptTime/TickCount ilerliyor: sistem donmamış, boşta bekliyor.
kd ile **yeniden bağlanma (reattach + `-b`) bu kurulumda çalışmıyor**; geç kırılma için sayaçlı breakpoint (MiWorkingSetManager,
KiTimerExpiration, KeClockInterruptNotify) de tetiklenmedi.

Yeni araç: **`tools\qmp_threads.py`**: kd olmadan QEMU monitörü (QMP `x`) üzerinden misafir çekirdek belleğini okuyor.
PsActiveProcessHead'i yürüyor, istenen süreçlerin thread'lerini (durum, WaitReason, trap frame) listeliyor ve çekirdek yığınında yüklü
modüllere düşen dönüş adreslerini tarıyor (19041 ofsetleri). Adresler `cdb -z <imaj> -y srv*…` ile çözülüyor. N9 bununla bulundu.
Not: breakpoint'lerle kırılmış bir hedefte CPU kdcom içinde görünür; ölçümü bp'siz boot'ta yapın.

Sıradaki (N12): services.exe ana thread'i (tid 568) ve Win7 winlogon ana thread'i (tid 492) UserRequest beklemesinde;
svchost başlamıyor. Kullanıcı modu yığını için süreç CR3'ü ile sayfa yürüyüşü (qmp_threads'e ekleme) ya da kd ile
`NtWaitForSingleObject` koşullu izleme yapılacak. Win7 winlogon önceki denemede C0000145 ile düşmüştü (bn48); şimdi ayakta.

### N12: services → lsass → svchost (2026-11-28, üçüncü oturum)
Her düzeltme bir sonraki engeli açtı (kdlogs\bn55–bn82):

| # | Belirti | Kök neden | Düzeltme (`stage_w10k.ps1`) |
|---|---------|-----------|------------------------------|
| a | services `LSA_RPC_SERVER_ACTIVE` olayını sonsuza dek bekliyor | 19041 lsass arayüzlerini `Control\LsaExtensionConfig`'ten yüklüyor; Win7 hive'ında yok | hive_copy: `LsaExtensionConfig` |
| b | services `TerminateProcess(-1,0)` | `ScExtInitializeTerminateSCE` → scesrv `RpcServerRegisterAuthInfoW` LSA paketleri olmadan başarısız; asıl sorun lsass init'in düşmesi | (lsass düzeltmeleri) |
| c | lsasrv errinfo `C0000089` | 19041 lsasrv iyi bilinen SID adlarını kendi MUI'sinden okuyor | 19041 en-US MUI'leri kopyalanıyor (şimdi 62 dosya) |
| d | `C0000225` LoadPackages | `BCryptOpenAlgorithmProvider("AES-CMAC")`; CNG kayıtları Win7'de eksik | hive_copy: `Cryptography\Configuration`, `Cryptography\Providers`, `Lsa\CentralizedAccessPolicies` vb. |
| e | lsass exit `C06D007E` | delay-load edilen Win8+ DLL'ler yok | $Core10'a ~50 19041 DLL |
| f | lsass exit `C06D007F` | Win7 kopyalarında eksik export'lar (dhcpcsvc, tbs, imagehlp, netapi32…) | $Core10'a 9 DLL |
| g | hâlâ `C06D007F` | `kerberos!KerbSetDomainName` → `netprovfw!NetpProvDomainJoinLicensingCheck` **JOINUTIL'e forwarder**, joinutil.dll yok (bn80) | `joinutil.dll` |
| h | **lsass ayakta, svchost'lar başlıyor**; ama Win7 svchost.exe `ExitProcess(1)` ile döngüde kapanıyor (bn82) | Win7 svchost `CallPerInstanceInitFunctions` → `InitializeSecurity` (CoInitializeEx/CoInitializeSecurity) 19041 combase ile başarısız | 19041 `svchost.exe`, `rpcss`, `umpnpmgr`, `rpcepmap`, `umpo`, `umpoext` |
| i | 19041 svchost ayakta ama DcomLaunch grubunda servis thread'i yok; services `ScStartEarlySetOfServices`'te bekliyor, WER başlatıyor (bn83) | Win7 servis kayıtları: 19041 PlugPlay `Parameters\ServiceMain=PlugPlayServiceMain` istiyor, Power ise `SeSystemEnvironmentPrivilege` | hive_copy: `Services\DcomLaunch`, `PlugPlay`, `Power`, `RpcSs`, `RpcEptMapper` |
| j | **auto-start servisler yükleniyor** (9+ svchost, spoolsv); `mscorsvw.exe` (.NET NGEN) C0000139 ile düşüyor; LogonUI henüz yok (bn84) | açık | sıradaki |

Neden (h) ayrı bir katman: Win7 servis DLL'leri Win10 çekirdeği/ntdll ile **statik olarak yüklenemiyor**:
`umpnpmgr.dll` (Win7) Win10'da kaldırılmış `ntdll!NtGetPlugPlayEvent` ve `user32!DeviceEventWorker`'ı, `rpcepmap.dll` (Win7)
kaldırılmış `kernelbase!BemCreateContractFrom`'u istiyor. Plan: DcomLaunch/RPCSS katmanını (svchost.exe, rpcss, umpnpmgr,
rpcepmap, umpo) 19041'den almak. Bu, "tüm Win10 sürücüleri" hedefi için zaten gerekli, çünkü PnP yöneticisi 19041 olmalı.
Win7 kabuk ve uygulamaları bu katmanın üstünde kalıyor. (i) ve (j) ile uygulandı: services erken seti geçiyor.

Sıradaki (N13): LogonUI neden başlamıyor? Win7 winlogon hangi olayı ya da servisi bekliyor? `qmp_ustack` ile winlogon
yığınına bakılacak (VM `stop` edildikten sonra). Ayrıca TERMX tuzağıyla düşen diğer servisler izlenecek.

Bu oturumun dersleri:
- **Kullanıcı modu exception'ları kd'ye düşmez.** `RaiseException` önce user-mode'da dispatch ediliyor; kernel ancak
  dispatch başarısız olursa görüyor. `sxe` ve `NtGlobalFlag` soe işe yaramadı. Doğru tuzak:
  `bp nt!NtTerminateProcess "j ((@rcx==0xffffffffffffffff) & (@edx!=0)) '.echo TERMX; r edx; !process -1 0; .reload /user; kn 40; gc' ; 'gc'"`.
  Fail-fast/UEF süreci kapatırken yığın hâlâ sağlam, hatayı atan delay-load thunk'ı görünüyor (bn80).
- bp komutlarında `.if {}` ve iç içe `\"` kaçışı kd'yi durduruyor; `j (koşul) '...' ; 'gc'` güvenli.
- **HMP `x`/`xp` çalışan WHPX guest'ini bozuyor.** Her çağrı vCPU durumunu senkronize ediyor; aktif boot sırasında
  sık okuma `0x50` bugcheck'ine (adres -8) yol açtı (bn75/76). Çalışan guest için QMP `pmemsave` (fiziksel, senkronizasyonsuz)
  kullanılmalı; `x` yalnızca VM `stop` iken kullanılmalı.

Yeni araçlar:
- `tools\mixcheck.py`: karışık 19041/Win7 System32 için import kapanışı. Statik ve delay import'ları, eksik DLL ve export'ları,
  **forwarder zincirlerini** denetliyor. `--rev` ile Win7 modüllerinin 19041 export'larına bağımlılıklarını da denetliyor.
  Win7 System32, `vm\win7_q35.vhd` salt okunur bağlanarak veriliyor.
- `tools\qmp_ustack.py`: QMP ile süreç sayfa tablosu yürüyüşü, PEB modül listesi ve user-stack taraması.
- `tools\lsa_errinfo.py`: lsasrv `LsapSetErrorInfo` dizisinin dökümü.
- `tools\lsawatch.py`: boot sırasında lsass'ı pmemsave ile izliyor, hata anında VM'i durdurup döküm alıyor.

### N13: winlogon → LSM → LogonUI (2026-11-28, dördüncü oturum)
| # | Engel / gözlem | Kanıt | Çözüm | Durum |
|---|---|---|---|---|
| a | Win7 winlogon ana thread'i `WinStationWaitForConnect` → winsta (19041) `WaitForLsmStart` içinde sonsuza kadar LSM'in hazır olayını bekliyor | qmp_ustack: `WINSTA+0xb2ea/0xb1b1` (bn85/86) | Win10'da LSM bir DcomLaunch servisi (`lsm.dll`); Win7 hive'ında yok | çözüldü (b–d) |
| b | LSM servis tanımı yok | 19041 hive dökümü (`hive_dump.py`) | `lsm.dll` stage + `Services\LSM` kopyası + SOFTWARE `Svchost\DcomLaunch = DcomLaunch;PlugPlay;Power;LSM` (hive_copy artık Select'siz hive'ları da işliyor) | uygulandı |
| c | Win10 SCM erken başlatma listesi eksik | 19041 hive: `Control\EarlyStartServices = RpcSs;Power;BrokerInfrastructure;SystemEventsBroker;DcomLaunch;RpcEpMapper;LSM;AppIdSvc` | `set:` ile eklendi, `Control\SCMConfig` kopyalandı | uygulandı |
| d | **svchost lsm.dll'yi yükleyemiyor**: bellekte `c:\windows\system32\lsm.dll` yolu ve SxS yoklaması var, modül listesinde yok | `procscan.py` (bn91). `closure.py`: lsm kapanışındaki tek Win7 modül `dwmapi.dll`; Win7 dwmapi, 19041 user32'de olmayan `SfmDxBindSwapChain/SfmDxReleaseSwapChain`'i import ediyor | 19041 `dwmapi.dll` stage edildi. `ordcheck.py`: Win7 modüllerinin dwmapi'den ad ve ordinal ile yaptığı tüm import'lar karşılanıyor | çözüldü |
| e | **LogonUI.exe başladı** ve ayakta (TERMX yok); ekran siyah | bn92 NEWPROC listesi, QMP screendump (`kdlogs\bn92.png`) | — | sıradaki: görüntü |

Elenen hipotezler (kayıt için): SCM'nin farklı ControlSet'i okuması (Select\Current=1, PlugPlay düzeltmesi 001'de çalışıyor),
offreg ile yeni yaratılan anahtarın ACL'si (LSM ve PlugPlay SD'leri aynı, `ORGetKeySecurity`), sayfası "transition" olan heap
(transition PTE desteği eklendi, sonuç değişmedi). bn86'daki "LSM kaydı yok" sonucu yanlış bir tarama desenine dayanıyordu.
Asıl sorun (d) idi.

Dersler:
- `ba e1 /p` (kullanıcı modu donanım kesme noktası) WHPX altında services.exe'yi kilitledi (bn90). Kullanıcı modu teşhisinde
  durdurulmuş VM üzerinde bellek taraması (`procscan.py`) daha güvenli.
- kd bp komut dizgisinde `$$<dosya` kullanılırken yol `\\` ile yazılmalı. Tırnaklı dizgide `\` kaçış karakteri ve
  `$$<`/`$$><` satırın geri kalanını dosya adı olarak okuyor (bn87–89: Win32 error 2).

Uyumluluk katmanı kararı (kullanıcı, 2026-11-28): gerektiğinde ince shim/forwarder DLL'leri yazılabilir ("bu fonksiyon artık
şurada, şu adla"). Burada 19041 dwmapi tüm Win7 import'larını karşıladığı için shim gerekmedi. Win7 user32/gdi32 → Win10 win32k
çizim yolunda büyük olasılıkla gerekecek.

Yeni araçlar: `tools\hive_dump.py` (offline hive anahtar dökümü), `tools\procscan.py` (durmuş VM'de süreç belleğinde
UTF-16/hex arama, transition sayfaları dahil), `tools\closure.py` (statik import kapanışı ve her modülün kaynağı: 19041/Win7),
`tools\ordcheck.py` (bir DLL değiştirildiğinde Win7 modüllerinin ordinal import'ları karşılanıyor mu).

Sıradaki (N14): LogonUI ayakta ama ekran siyah. Görüntü yolu incelenecek: hangi ekran sürücüsü yüklü (BasicDisplay/BasicRender,
QEMU std-vga), LogonUI ve Win7 user32/gdi32'nin 19041 win32k ile çizip çizemediği, gerekirse shim katmanı.

### N14: siyah ekran = oturum 1'de UMFD (fontdrvhost) yok (2026-11-28, beşinci oturum)
**Teşhis (bn95).** Ekran sürücüsü sorun değil: LogonUI `GreWaitForTextReady` →
`UmfdHostLifeTimeManager::WaitForSessionRasterizerInitialization` içinde, winlogon'un `FontLoaderWorkerCallback` iş parçacığı
`NtUserCallOneParam(LW_LoadFonts)` içinde, csrss'in `GdiAddInitialFontsThread`'i `s_SessionRasterizerOnHostReadyEvent` üzerinde
bekliyordu. 19041 win32kfull fontları süreç dışında (User-Mode Font Driver host, `fontdrvhost.exe`) işliyor. Her oturumun host'unu
o oturumun **winlogon**'u başlatıp kaydediyor:
- 19041 winlogon: `CreatePrimaryTerminal` → `RegisterLogonProcess` → `LaunchUmfdHostWithVirtualAccountAsync`. Fallback:
  `LaunchUmfdHostWithCurrentTokenUnconditional` = `CreateProcessW(fontdrvhost.exe, CREATE_SUSPENDED…, lpDesktop
  "Winsta0\Default")` → `NamedEscape(NULL, L"UmfdHost", 0x13, 16, {DWORD cmd=0; DWORD 0; HANDLE hProcess}, …)` → `ResumeThread`.
- win32kfull `NtGdiExtEscape(hdc NULL)` bunu yalnızca `gpidLogon` sürecinden kabul ediyor → `UmfdDispatchWinLogonEscape`
  (void, dönüş değeri yok) → `InitializeUmfdAndRegisterHost` (GenId++, Launched = Ready = 1, WinlogonCallbackEvent).
  fontdrvhost `UmfdHostReady` → `OnHostReady` → csrss `AddInitialFonts` devam eder → Initialized = 1 →
  `s_InitialFontsAddedEvent`; `GreWaitForTextReady` bu son olayı bekliyor.
- Oturum 0'da 19041 wininit bunu yapıyor (çalışıyor). Oturum 1'de Win7 winlogon'un UMFD kodu yok → tüm globaller 0.

**İlk deneme (başarısız): `uxinit.dll` shim'i.** Win7 winlogon'da uxinit tek Win7'ye özgü DLL olsa da delay-load ediliyor
(ilk çağrı `ThemesOnCreateSession`). Durum makinesi ondan önce `WluiDisplayStatus` (LogonUI sunucusunu bekler) ve LW_LoadFonts'ta
kilitlendiği için shim hiç yüklenmedi. Kaldırıldı.

**Çözüm: `compat\wlumfd` + yamalı Win7 winlogon.exe.**
- `tools\patch_winlogon.py`: winlogon'un statik import adı `WINSTA.dll` → `WLUMFD.dll` (aynı uzunluk). Bound-import dizini
  temizlenir, PE checksum yeniden hesaplanır. Winlogon PPL değil, kullanıcı modu imajı için UMCI yok. Çekirdek imza denetimine
  dokunulmuyor.
- `wlumfd.dll` (CRT'siz, yalnızca kernel32): winlogon'un aldığı 10 winsta fonksiyonunu `winsta.dll`'ye forward eder. DllMain'de
  (import'lar zaten bağlanmış) exe IAT'indeki `USER32!RegisterLogonProcess` girişini `hk_RegisterLogonProcess`'e yönlendirir:
  gerçek çağrı (winlogon artık gpidLogon), ardından eşzamanlı olarak fontdrvhost başlatma + `UmfdHost` escape + ResumeThread.
- `stage_w10k.ps1`: hash kontrolü (taban winlogon = `_scratch\w7bin\winlogon.exe`), ardından `wlumfd.dll` + yamalı winlogon.
- Yeni araçlar: `tools\umfd_state.py` (bir oturumun UMFD globallerini QMP ile döker), `tools\qmp_threads.py` okunamayan sayfa
  düzeltmesi.

**Sonuç (bn96).** winlogon'dan hemen sonra oturum 1 fontdrvhost'u (pid 552) başladı. Oturum 1: GenId = 1, Launched = Ready = 1,
OnHostReady = 1, RasterizerInitialized = 1. LogonUI süreci de oluştu. Ama ekran hâlâ siyah:
- `s_InitialFontsAddedEvent` = 0. LogonUI ve winlogon `GreWaitForTextReady`'de bu olayı bekliyor.
- csrss `AddInitialFonts` → `UmfdQueryFont` → `UmfdClientSendAndWaitForCompletion` içinde fontdrvhost'un yanıtını bekliyor;
  2 dakika arayla alınan iki ölçümde aynı yerde.
- fontdrvhost'un bir `ServerRequestLoop` işçisi (tid 600) `RtlClearThreadWorkOnBehalfTicket` → `NtSetInformationThread`'de
  **Ready** durumda kalmış. Oturum 0 host'unda da aynı tablo var.
- CPU o anda kdcom seri port yoklamasında (COM1 0x3fd). Kesme noktaları (her `NtTerminateProcess` kd'ye düşüyor) yavaşlatıyor
  olabilir.
- bn97 (kesme noktasız deneme) geçersiz: kd, `Start-Job` onu başlatan araç çağrısı bitince öldü, log oluşmadı. kd işi ile
  bekleme aynı çağrıda olmalı.

Sonuç (bn97, kesme noktasız; kd işi ile bekleme aynı çağrıda): oturum 1 UMFD olayları dahil hepsi 1, `InitialFontsAdded=1`.
bn96'daki "kilitlenme" kesme noktası yavaşlığıydı; font yığını hazır. Sıradaki engel LogonUI'nin yükleyici hard error'ları (N15).

### N15: LogonUI yükleyici hatalarından DirectUI mesaj döngüsüne (2026-11-28, altıncı oturum)
| # | Engel | Kanıt | Çözüm | Durum |
|---|---|---|---|---|
| a | LogonUI ana thread'i `LdrpSnapModule → NtRaiseHardError` (C0000138/C0000139) | bn97 yığın string'leri | — | teşhis |
| b | Win7 modülleri Win7 ntdll'in NONAME sıra numaralarını 1..7 (Ait/Sbt telemetrisi) içe aktarıyor; 19041 ntdll sıra tabanı 8 | `tools\impgap.py` (1828 Win7 modül taraması, `kdlogs\impgap97.txt`) | `compat\w7fwd\ntdl7.dll`: tüm 19041 ntdll isimleri + #8 yönlendirme, #1..7 no-op stub | çözüldü |
| c | Win7 shell32 `KERNEL32!WerpNotifyUseStringResource` istiyor (19041'de kernelbase'de) | impgap | `compat\w7fwd\krnl32w7.dll`: kernel32 yönlendirmeleri + bu isim | çözüldü (e) |
| d | Yamalı modüller içe aktarma adını aynı uzunlukta değiştirerek yönlendiriciye bağlanıyor | — | `tools\patch_import.py` (ad değiştirir, bound import'u siler, checksum'ı yeniden hesaplar), `compat\w7fwd\patchlist.txt` (31 modül), `stage_w10k.ps1` | çözüldü |
| e | smss, KnownDLL'leri CI ile doğruluyor; yamalı/imzasız dosyada uzun katalog taraması = asılma (bn98) | smss yığını `SmpRandomizeDllList → LdrVerifyImageMatchesChecksumEx` | `Session Manager\ExcludeFromKnownDlls` (yamalı modüller + ntdl7/krnl32w7) | çözüldü |
| f | WHPX `-cpu max` CET sunuyor; 19041 çekirdeği `wrussq` ile 0x50 bugcheck (bn99) | `nt+0x458c83`, IA32_PL3_SSP=0 | `tools\qrun.ps1` varsayılanı `-cpu max,-cet-ss,-cet-ibt` | çözüldü |
| g | bn100: kernelbase'e yönlendirme yine hard error | — | `WerpNotifyUseStringResource` krnl32w7 içinde no-op stub (0 döner) | çözüldü |
| h | bn101: hard error'u veren asıl modül **WinSxS comctl32 v6** (Win7, manifest ile yükleniyor; impgap WinSxS'i taramıyordu) | yığında ANSI ad işaretçisi `COMCTL32+0x19a176` | patchlist'e `..\WinSxS\...6.0.7601.17514...\comctl32.dll KERNEL32.dll=krnl32w7.dll`; WinSxS impgap taraması: başka eksik yok | çözüldü |
| i | bn102: LogonUI `C0000005` ile çöküyor, `comctl32v6!Edit_Create+0xbb` `jmp [ped->pLpkEditCallout]` = NULL | `UnhandledExceptionFilter` yığınındaki istisna kaydı | Win7 comctl32 tabloyu `GetModuleHandleW(L"LPK")` ile alıyor; 19041'de lpk.dll yüklenmiyor, tablo gdi32'de (19041 comctl32 de `L"GDI32"` kullanıyor). `patch_import.py wstr:LPK=GDI32`: `lea rcx` int3 dolgusuna yazılan `L"GDI32"`'ye çevrildi | çözüldü |
| j | **bn103: LogonUI çökmeden DirectUI mesaj döngüsünde** (authui → DUI70 → DUser → `NtUserGetMessage`), 75 modül; **userinit.exe başladı**; ekran hâlâ siyah | `qmp_ustack`, `kdlogs\bn103b.png` | — | sıradaki: görüntü/sunum |

Notlar:
- Açılış süresi değişken: bn101'de LogonUI ~110 sn'de, bn103'te ~150 sn'de (ilk 115 sn'de yoktu).
- İnceleme yardımcıları: yığındaki UNICODE_STRING ve ANSI işaretçileri ile istisna kayıtlarını tarayan küçük betikler (geçici).

Sıradaki (N16) → aşağıdaki N16 tablosu.

## N16: siyah ekran → DWM (2026-11-28/29)

19041 win32k masaüstünü yalnızca DWM üzerinden sunuyor (XDDM/CDD doğrudan yolu yok). Win7 winlogon DWM'i hiç başlatmıyor.
Çözüm hattı: `compat\wlumfd` (winlogon'a enjekte), `RegisterLogonProcess` kancasında 19041 `dwminit!DwmpCreateSessionProcess`'i çağırıyor.
DWM kümesi `$Core10`'a eklendi (`dwm.exe, dwminit, udwm, dwmcore, dwmredir, dwmghost, ism, ninput, wuceffects, dcomp,
coremessaging, coreuicomponents, d2d1, d3d11, d3d10warp, dxgi, d3dcompiler_47, windowscodecs`). Kapanış: `tools\deps10v.py`
(sürüm duyarlı; aynı adlı Win7 dosyasını "eksik" sayar).

| # | Belirti (bn) | Kök neden | Çözüm |
|---|---|---|---|
| a | dwm hiç yok (bn104) | `DwmpCreateSessionProcess(arg)`: argüman oturum değil, **değiştirilen eski DWM'in pid'i**. 1 verilince eski süreç aranıyor, yok → hemen dönüş | `pCreate(0)`. `gDwmFirstLaunch=0` olduğu için `Global\LSA_SUBSYSTEM_INITIALIZED` bekleme işi wlumfd'de |
| b | dwm C0000142, USER32 DllMain (bn106) | dwm "Window Manager\DWM-1" sanal hesabıyla (grup S-1-5-90-0) çalışıyor. Win7 winlogon'un WinSta0/masaüstü DACL'lerinde bu grup yok | wlumfd `grant_dwm_access()`: WinSta0 + Default/Winlogon/Disconnect masaüstlerine S-1-5-90-0 izin ACE'si (Get/SetSecurityInfo, SetEntriesInAcl). build.ps1: user32+advapi32 |
| c | dwm E0464645 (bn107/108) | dwm `ModuleFailFastForHRESULT` → `RaiseFailFastException`. Ayrıca render adaptörü yoktu (BasicRender bilerek kapalıydı, N9) | `Enum\Root\BASICRENDER\0000` hive'a **kurulu düğüm olarak** yazıldı (Service/Driver/ConfigFlags=0, sınıf `{4d36e97d}\0999`) + `Services\BasicRender`. Sonuç: düğüm DeviceNodeStarted, csrss beklemesi yok |
| d | dwm E0464645, hr **80070424** (bn112) | `dwmcore!CPartitionVerticalBlankScheduler::Initialize → CoreUISessionCreate → RemoteRegistrarClient::WaitForServiceStartup`: CoreMessagingRegistrar servisi yok | 19041 `Services\CoreMessagingRegistrar` + SOFTWARE `Svchost\LocalServiceNoNetwork` grubuna eklendi |
| e | Registrar fail-fast, hr **D0000034** (bn113) | `coremessaging!AlpcServerAdapter::GetPortSecurityDescriptor → QueryTransientObjectSecurityDescriptor`: Win7 SOFTWARE'de `Microsoft\SecurityManager\TransientObjects` yok (`\AlpcPort\WM_RegistrarServer` SDDL'i) | SOFTWARE hive kopyasının kaynağı 19041 install.wim SOFTWARE oldu, `Microsoft\SecurityManager` (79 alt anahtar) kopyalanıyor |
| f | dwm çıkış **88982F0B** (bn114) | WINCODEC_ERR_UNSUPPORTEDVERSION: Win7 `windowscodecs.dll` 19041 WIC SDK sürümünü reddediyor | 19041 `windowscodecs.dll` (`$Core10`; eski SDK sürümlerini de kabul ediyor) |
| g | dwm çıkış **80070490** (bn115/117), bir çalıştırmada ayakta ama render cihazı yok (bn116, `d3d10warp` yüklenmemiş) | `!devnode`: BasicRender ve BasicDisplay Started, ama `DISPLAY\Default_Monitor` Win7 `monitor.sys` ile **CM_PROB_FAILED_ADD C0000023**. Monitör yok → görüntü yolu yok | 19041 `monitor.sys` (`$Drv10`) + `Services\monitor`. Sonuç: monitör düğümü Started (bn118) |
| h | dwm E0464645, hr **80070006** (bn119) | dwm artık D3D cihazıyla kare işliyor (`CComposition::PreRender`, `ProcessFrame`). `Partition_RegisterForNotifications → CInternalMilCmdConnection::PostMessageToClient → CChannelTable::GetMasterTableEntry`: istemci kanal tutamacı tabloda yok | **Açık**. Statik analiz: `NotifyHelper` CComposition+0x188 listesindeki (sayaç +0x1A0) her CChannelContext'e tip-5 mesajı yayınlıyor. Bağlam +0x10 tutamaç, +0x20 bağlantı. Bayat/geçersiz kayıtlı kanal şüphesi |
| i | Sonuç deterministik değil: aynı imajla 80070490 / 80070006 / dwm ayakta (bn118–122). DWM kapanınca ekran kalıcı siyah | REA `dwminit`: `DwmpCreateSessionProcess` yalnız `CreateProcessAsUser(dwm.exe)` yapıyor ve tutamacı kendinde tutuyor (ilk açılışta ayrı thread'de). **Çocuğu izlemiyor.** Win10'da winlogon DWM'in bitmesini bekleyip `DwmpCreateSessionProcess(<eski pid>)` ile yeniden başlatıyor. Çok sık çökmede dwminit `\Sessions\<n>\Windows\DwmCatastrophicShutdown` olayını işaretliyor (`ForceBasicDisplayAdapterOnDWMRestart`) | wlumfd: DWM bekçisi. `find_dwm()` (Toolhelp, oturum eşleşmesi, ilk açılışta 30 sn bekleme) → `WaitForSingleObject` → 1 sn → `pCreate(pid)`, en fazla 10 kez. bn124: e0464645 sonrası yeniden başlatma tetiklendi |
| j | dwm çöküşünden sonra **winlogon 0 ile çıkıyor** (bn121, bn124), LogonUI de kapanıyor | Bekçiden bağımsız (bn121'de bekçi yoktu). Kim kapatıyor: bn125'te winlogon içindeki `NtTerminateProcess` yığını için kesme noktası kuruldu; bu çalıştırmada dwm çökmediği için tetiklenmedi | **Açık** |
| k | bn125: dwm + LogonUI ayakta, ekranda **fare imleci** var (1024×768), arka plan siyah | dwm modülleri: dxgi, d3d11, d2d1, dcomp, dwmcore yüklü, ama **`d3d10warp.dll` yok** (BasicRender UMD'si). DWM henüz bir D3D cihazı oluşturmamış. basicrender.inf sınıf anahtarına özel değer eklemiyor, eksik o değil | **Açık** |

Teşhis yöntemleri (N16):
- Fail-fast HRESULT: kd `bp nt!NtRaiseException ".if (dwo(@rcx)==0xe0464645) { .printf ... dwo(@rcx+0x20); .reload /user; k 40; gc } .else { gc }"`.
  `KiDispatchException` üzerindeki kesme noktası açılışı durduruyor. Kesme noktası içinden `$$><betik` ise kd bağlantısını kilitliyor.
- Aygıt durumu: `bp nt!PspInsertProcess` içinde userinit oluşunca (`dwo(@rcx+0x5a8)==0x72657375`) `!devnode 0 1 <servis>`.
- Kernel modül listesi: QMP + `PS_MODULES` (scratchpad `kmods.py`); ekran görüntüsü: `tools\qmp.py` `screendump` (port 4445).

- `-DwmBreak` (stage_w10k): SOFTWARE `Microsoft\Avalon.Graphics\DisableInstrumentationBreaking=0`. REA: dwm.exe'nin MilInstrumentation
  işleyicisi bu değer 0 iken "Assertion failed: Unexpected HRESULT…" basıp kd'ye `DbgPrompt("bgpt?")` soruyor (b=int3, g=devam).
  Debugger yoksa int3 ile çöker, bu yüzden varsayılan kapalı. bn122: 80070490 bu yoldan **geçmedi** (soru gelmedi).
- winlogon sonlanması: `bp nt!NtTerminateProcess ".if (dwo(@$proc+0x5a8)==0x6c6e6977) { ...; .reload /user; k 40; gc } .else { gc }"`.

### N16 bulguları (bn126–136, 2026-11-29)
- **Oturumu LSM kapatıyor (j'nin kökü).** Zincir: `lsm!CSessionTerminateHandler::StartWait` → `dwminit!DwmpCreateSessionShutdownEvent` →
  `\Sessions\<n>\Windows\DwmCatastrophicShutdown` event'i bekleniyor → set edilince `CTSSession::OnSessionTerminated` →
  `CUtils::TerminateAllProcessesInSession` (winlogon + LogonUI ölür). Event'i dwminit set ediyor:
  - yeni dwm WaitForInputIdle sonrası ölüyse;
  - eski süreç beklenemiyorsa;
  - crash-loop kontrolü tetiklenirse (60 sn'de 6'dan fazla çöküş, ya da `ForceBasicDisplayAdapterOnDWMRestart`);
  - yeniden başlatmada token/CreateProcess hatası olursa.

  `HKLM\Software\Microsoft\Windows\DWM\DisableSessionTermination=1` crash-loop kontrolünü atlatır (hive'da yok). bn136'da da görüldü:
  "Session 1 is terminating … winlogon.exe still alive".
- Yeniden başlatılan dwm C0000142 ile asılı kalıyordu (bn126). Win7 winlogon kullanıcı oturumunda WinSta0/Default DACL'lerini yeniden yazıyor.
  Düzeltme: wlumfd her yeniden başlatmadan önce `grant_dwm_access()` çağırıyor.
- dwm'in kök hatası: ana thread `udwm!DwmClientStartup → CDesktopManager::Create` hata yolunda (`Create+0x291e3`). Temizlikte
  `~CDesktopManager → CCompositor::Shutdown → dwmcore!CChannel::Destroy` bazen kritik bölümde kilitleniyor (bn131: siyah ekran, meşgul imleç).
  Diğer durumlarda dwm 80070490 ile çıkıyor. Bir de e0464645/80070006 kanal failfast'i var.
- bn125'te bir kez bugcheck 0x3B (`nt!CmpComputeComponentHashes+0x76`). Çağıran bilinmiyor.
- Teknik: kullanıcı modu DLL'ine kd kesmesi için `!gflag +ksl` + `sxe ld:udwm.dll` kullan.
  - Kesmede `@rdx` = KD_SYMBOLS_INFO, `poi(@rdx)` = DLL tabanı.
  - Ardından `ba e1 <taban>+RVA "..."` kur (donanım kesmesi, sayfa yüklü olmasa da çalışır).
  - `bu`/`bp /p` burada çözülmüyor (bn133). `ba /p` sözdizimi kd'de reddedildi (bn134).
  - bn135'te kesmeler kuruldu: `MilInstrumentationCheckHR` 0x14 ile iki kez geldi, Return_Hr gelmedi, dwm o açılışta çökmedi (rastgele).

### N16l: Sistem haritası (tools\sysmap.py, 2026-11-29)
Tek tek kd seansı yerine tüm imajın modül/export/import haritası. Komut:
`python -I tools\sysmap.py <staged System32> <Win7 System32> <Win10 System32> reports\sysmap`.
VHD'ler `Mount-DiskImage -Access ReadOnly` ile bağlanır.
- Her x64 kullanıcı modu PE için kökeni belirler: `10`, `7` veya `compat` (hash karşılaştırması).
- Static ve delay import'ları yükleyici gibi çözer: api-set'ler staged `apisetschema.dll` ile (istemciye göre istisnalar dahil), forwarder'lar ve WinSxS (gdiplus, comctl32 v6, VC80/90 CRT) dahil.
- Çıktılar:
  - `modules.tsv`
  - `unresolved.tsv`
  - `worklist.tsv`: uyumluluk katmanının sağlaması gereken (host, sembol) çiftleri, kullanan modül sayısına göre sıralı.
  - `export_loss.tsv`: aynı dosyanın Win7 ve Win10 sürümleri arasındaki export farkları.
  - `summary.md`

İlk sonuç (bn135 imajı):
- 2392 modül (10=176, 7=2181, compat=35).
- 1222 çözülemeyen import (static 505, delay 717).
- Statik import'u çözülemediği için **hiç yüklenemeyecek 55 modül**.
- DWM zinciri için bulunanlar:
  - 19041 `d3d11` delay-load ile `dxcore.dll` istiyor; imajda yoktu.
  - 19041 `uDWM` Win7 `uxtheme`'de olmayan 5 export'u delay-import ediyor: `GetUserColorPreference`, `GetColorFromPreference`, `GetThemeAnimation*`, `GetThemeTimingFunction`.
  - `dwmcore` için `d3d12` ve `hologramcompositor` yok (isteğe bağlı yollar).
  - `dwminit` için `ext-ms-onecore-comp-dwmmonitor` api-set'i eşlenmemiş.
- 19041 uxtheme, Win7 uxtheme export'larının tam üst kümesi (Win7'ye özgü export yok).

Düzeltme denemesi:
- stage `$Core10`'a `dxcore.dll` + `uxtheme.dll` eklendi.
- `wimmnt`'teki `uxtheme.dll.mui` okunamıyor (ERROR_CANT_ACCESS_FILE); stage artık okunamayan MUI'yi atlıyor.
- bn136 sonucu: dwm yine **80070490** ile çıktı (iki kez), oturum LSM tarafından kapatıldı, `d3d10warp` hiç yüklenmedi, siyah ekran.

Yani bu iki eksik tek başına sebep değil. 80070490 (ERROR_NOT_FOUND) `CDesktopManager::Initialize` içinde bir yerde. bn117'deki monitor.sys / DISPLAY\Default_Monitor bulgusuyla aynı kod. Aday: monitör/ekran yolu bulunamıyor (DisplayConfig / CCD).

### N16m: 80070490'ın kaynağı bulundu, tema alt sistemi (bn137–138)
- **bn137:** `sxe ld:udwm.dll` sonrası `ba e1` ile `udwm!MilInstrumentationCheckHR_MaybeFailFast`'a (RVA 0x39dc) kesme kuruldu.
  - İmza: ecx = bayrak, r8d = satır, r9d = HRESULT, `[rsp]` = çağıran.
  - Yakalanan zincir (hepsi `hr=80070490`):
    - `CDesktopManager::LoadTheme+0x10c93` (ilk kaynak)
    - `CDesktopManager::Initialize+0x287ba`
    - `CDesktopManager::Create+0x291e3`
- **LoadTheme ne yapıyor:**
  - `OpenThemeData(…, "DWMWindow" / "DWMTouch" / "DWMPen" / "Animations" / "TimingFunction")` çağırıyor.
  - Hata olunca `HRESULT_FROM_WIN32(GetLastError())` dönüyor: 0x490 ERROR_NOT_FOUND.
  - Sonra `GetCurrentThemeName` + `aero.msstyles` kontrolü yapıyor.
  - Bu sınıflar Win8+ aero.msstyles'ında; Win7'de DWM çerçeveleri udwm'in kendi kaynaklarındaydı.
- **Ordinal anlam kontrolü (`tools\ordmap.py`):** Ordinal'i iki sürümde PDB adına çevirir. sysmap yalnızca ordinal'in var olduğunu kontrol ediyordu; bu araç anlamını da karşılaştırır.
  - Win7 `themeservice`/`uxinit`'in uxtheme'den aldığı ordinal'ler: #31 `Remote_InitUserTheme`, #77 `LoadTheme`, #78–83 `ThemeSection_*`.
  - 19041 uxtheme'de bunlar `SHUNIMPL`'e forward ediliyor (uygulanmamış). Yani Win7 Themes servisi, 19041 uxtheme ile hiçbir temayı yükleyemez.
  - Win7 winlogon → uxinit ordinal'leri: #7–12 (`ThemesOn*`) 19041 uxinit'te aynı fonksiyonlar. #14 `ThemesOnWinlogonSetup` 19041'de yok; yalnız kurulum modunda kullanılıyor (açık nokta, gerekirse compat stub).
- **Düzeltme:** Tema alt sistemi bütün olarak 19041 yapıldı.
  - `$Core10`: `uxtheme.dll`, `uxinit.dll`, `themeservice.dll`.
  - 19041 `Resources\Themes\aero\aero.msstyles` + `aero.msstyles.mui`, `uxtheme.dll.mui`, `themeservice.dll.mui`.
  - Kaynak `_scratch\w10x`: `_scratch\bc\win10.iso` → install.wim index 1 (19041.1288), 7-Zip ile çıkarıldı. `wimmnt` bir DISM bağlaması ve durumu "Invalid"; içindeki bazı dosyalar okunamayan WIM reparse noktaları.
  - Bedeli: Win7 uygulamaları Win10 görsel stilini alır. İleride Win7 sınıfları + Win10 DWM sınıflarını birleştiren bir compat msstyles düşünülebilir.
- **bn138 sonucu:** 80070490 hiç oluşmadı, dwm çıkmadı, oturum sonlanmadı. Ekran yine siyah, imleç meşgul.
  - QMP yığınları: dwm ana thread'i ve LogonUI ana thread'i `user32!_UserClientDllInitialize → gdi32full!GdiDllInitialize → win32u!NtGdiInit` içinde bekliyor. Bu N14'teki UMFD "text ready" beklemesi.
  - dwm henüz udwm `LoadTheme`'e gelmemiş: uxtheme/d3d10warp yüklü değil.
  - Oturumda **iki fontdrvhost** var. Biri wlumfd'nin başlattığı ve çalışan (thread'leri meşgul); ikincisi dwm'den sonra geliyor ve tek thread'le bekliyor.
  - Önceki açılışlarda (bn131 vb.) dwm bu noktayı geçiyordu, yani yarış/yavaşlık olabilir.

Sıradaki:
1. NtGdiInit beklemesi:
   - İkinci fontdrvhost'u kim başlatıyor (19041 dwminit/lsm/winlogon?) ve oturumun UMFD kaydını mı değiştiriyor?
   - `win32kfull!GreWaitForTextReady` / UMFD durumunu kd ile oku.
2. Hata ayıklarken oturum ölmesin diye `DisableSessionTermination=1`.
3. sysmap worklist'inden yüklenemeyen 55 modülü kademeli kapatmak (WerFault c0000139 ve `wer.dll!WerpOpenUserQueue` dahil).
   Ordinal import'ları da `ordmap.py` ile anlam açısından taramak (Win7 modül → 19041 DLL).

Ayrıca svchost (WerSvcGroup) c0000005 ve WerFault c0000139 hâlâ açık.

### N16n: 55 yüklenemeyen modül kapatıldı + sessiz ordinal hataları (bn139, 2026-11-29)
**Sonuç:** sysmap'e göre yüklenemeyen modül sayısı 56 → **1** (statik çözülemeyen import 506 → 1). Kalan tek modül `uxlib.dll → WDSUTIL.dll` (yalnız kurulumda kullanılıyor, bilinçli olarak bırakıldı).

**Yeni araç `tools\ordscan.py`:**
- Win7 kopyasıyla aynı olan bir modül, 19041/compat ile değişmiş bir DLL'den ordinal ile import ediyorsa bunu listeliyor. Her satır `ordmap.py`'ye verilerek fonksiyon anlamı karşılaştırılıyor.
- Sonuçlar `reports\sysmap\ordscan.tsv` ve `reports\sysmap\ordmap\*.txt` içinde.
- Yükleyici hata vermeden **yanlış fonksiyona bağlanan** importlar bulundu:

| DLL | ordinal | Win7 anlamı | 19041'de bağlandığı | importer |
|---|---|---|---|---|
| gpapi | 111 | TranslateNameXForest | AreThereVisibleShutdownScriptsInternalWorker | **gpsvc** (açılışta çalışır), gpedit |
| dwmapi | 115 | DwmpStartupViaUserInit | DllGetClassObject | **userinit** |
| dwmapi | 120 | DwmpSetAssessmentUsage | DwmEnableMMCSS | themeui |
| dwmapi | 125/126 | DwmpDxBind/UnbindSwapChain | DwmGetCompositionTimingInfo/... | d3d9 |
| dwmapi | 129/130 | DwmpDxgiDisable/EnableRedirection | DwmGetGraphicsStream.../DwmGetTransportAttributes | d3d9, ddraw |
| uxtheme | 4 / 13 | ApplyTheme / DrawNCPreview | SHUNIMPL | sethc / themeui |
| user32 | 1554/1555/2500/2502 | DwmHintDxUpdate/SfmGetLogicalSurfaceBinding/SendGestureInput/RegisterDefaultGestureHandler | başka fonksiyonlar | rdpd3d, wisptis, UIHub (**açık**, açılış yolunda değil) |

- Aynı anlamda kalanlar: cabinet, d2d1, oleaut32 (203 ordinal), profapi, userenv, wldap32, ws2_32, advapi32.

**Düzeltmeler** (`compat\w7fwd`; 62 yeni patchlist satırıyla toplam 93 modül yeniden yönlendirildi):
1. **Yan yana Win7 orijinalleri:** stage bunları Win7 tabanından aynı uzunlukta adlarla kopyalıyor ve hash'i `_scratch\w7bin` ile doğruluyor. Hepsinde staged sete karşı 0 çözülmeyen import var.
   - `wr7.dll` (wer): DWWIN, WerFault, werconcpl, wercplsupport, wermgr, werui
   - `firewallap7.dll` (FirewallAPI): MPSSVC, FirewallControlPanel, authfwcfg, cmifw, fwcfg, nshipsec, wfapigp
   - `vaultcl7.dll` (vaultcli): Vault, VaultCmd
   - `iertutw7.dll` (iertutil): iertutil'i import eden **tüm** Win7 modülleri (20 IE modülü: wininet, urlmon, mshtml, ieframe…). IE yığını tek bir iertutil ile tutarlı kalıyor.
   - `gpap7.dll` (gpapi): gpsvc, gpedit, gpupdate, hnetcfg, wfapigp
2. **Forwarder + stub DLL'leri:** yeni `fwd.py`, 19041 DLL'in bütün export'larını **kendi ordinalinde** forward ediyor. Stub'lar `.c` dosyalarında.
   - `cfgmgr7w`: `CMP_RegisterNotification(h, tip, -, filtre, all, &out)` → `RegisterDeviceNotificationW(h, filtre, tip|(all?4:0))`. Çağrı biçimi Win7 user32!RegisterDeviceNotificationWorker'dan çıkarıldı. Importer'lar audiosrv, bdesvc, srvsvc.
   - `dnsap7`: `DnsLog*` no-op (dnsrslvr).
   - `setupap7`: `pSetup*DriverPackage*` → NO_ERROR (drvinst). İmza denetimi driver store'da ve kernel CI'da hâlâ yapılıyor.
   - `regap7`: `Reg*AllowDWM` → FALSE/no-op (tscfgwmi).
   - `uxthem7`: #4 ve #13 → E_NOTIMPL (sethc, themeui).
   - `dwmap7`: Win7 özel ordinalleri 115/120/129/130 → S_OK, 125/126 → E_NOTIMPL. Aynı numaralı 19041 isimleri yalnız adla forward ediliyor (userinit, themeui, ddraw).
   - `krnl32w7` ekleri: `NlsEventDataDescCreate`, `NlsWriteEtwEvent`, `IsTimeZoneRedirectionEnabled` (FALSE), `RegKrnGetGlobalState`.
   - `ntdl7`: ntdll #1 kullanan 8 modül eklendi (bitsadmin, mapi32, msxml6, qedit…).
3. **19041 sürümleri:**
   - `d3d9.dll`: Win7 d3d9, user32!SfmDxGetSwapChainStats ve dwmapi #125/126 gerektiriyor. 19041 d3d9'un `api-ms-win-shell-shellfolders-l1-1-0` importu (windows.storage yok) 40 karakterlik `w7shellfolders-compat-forwarder-l1-1.dll` ile Win7 shell32!SHGetKnownFolderPath'e yönlendiriliyor.
   - `wow64.dll`, `wow64win.dll`, `wow64cpu.dll`: Win7 wow64 `LdrHotPatchRoutine` istiyor, oysa staged SysWOW64 ntdll zaten 19041.
4. **`tools\patch_import.py`** artık **delay-import** tanımlayıcılarını da yeniden adlandırıyor (themeui uxtheme/dwmapi'yi delay yüklüyor).
5. **Yapılan düzeltmeler:**
   - sysmap: msvcp80 (SxS) ve `.sys` importer yanlış pozitifleri giderildi.
   - sysmap'e check modu eklendi: `sysmap.py ... <ekstra PE>` verilen PE'leri staged sete karşı bağlıyor.

**bn139 (2 dk):**
- Akış winlogon → wlumfd → dwm → ikinci fontdrvhost → svchost şeklinde ilerliyor.
- c000013x/yükleyici hard error yok, regresyon yok.
- Ekran yine siyah ve imleç meşgul: N16m'deki NtGdiInit/UMFD beklemesi sürüyor.
- Bu turda yapılanlar Win7 servis/uygulama katmanını yüklenebilir hale getirdi. Siyah ekran engeli bundan bağımsız.

Sıradaki:
1. NtGdiInit/UMFD beklemesi. İkinci fontdrvhost'u kimin başlattığı ve `GreWaitForTextReady` durumu.
2. `DisableSessionTermination=1`.
3. user32 #1554/1555/2500/2502 için bir `usr32w7` ordinal forwarder'ı (wisptis/UIHub/rdpd3d).
4. Delay import tarafındaki 609 kayıt; çoğu windows.storage, staterepository ve WinRT api-set'leri. İsteğe bağlı yollar, açılışı engellemiyor.

### N16o: NtGdiInit beklemesi bir yapaydı; dwm 80070490 yeniden (bn140–145, 2026-11-29)
- **bn140 (kesme noktasız):** UMFD, session 1'de tamamen hazır.
  - N16m/bn139'daki "NtGdiInit/GreWaitForTextReady beklemesi", kesme noktalarının boot'u yavaşlatmasından kaynaklanan bir yapaydı (bn96/97'de de aynısı olmuştu).
  - Kural: zamanlama gözlemleri yalnızca `-Cmds g -KdExtra ''` (kesmesiz) boot'larda geçerli.
- **bn141/142:** C0000145/C0000142, ardından session yeniden yaratılıyor.
  - Sebep: dwm çıkınca LSM DwmCatastrophicShutdown → `TerminateAllProcessesInSession` yolunu işletiyor.
  - Ek sorun: wlumfd'nin `OpenWindowStationW` çağrısı çok erken başarısız oluyordu.
- **Düzeltmeler:**
  - SOFTWARE `Microsoft\Windows\DWM\DisableSessionTermination=1`.
  - wlumfd OpenWindowStation'ı 40×250 ms deniyor ve dwm çıkış kodunu logluyor (`WLUMFD: dwm.exe pid N exited 0x...`).
  - SYSTEM `Debug Print Filter\DEFAULT=0xffffffff`: OutputDebugString kesme noktası olmadan kd'ye ulaşıyor.
- **bn144:** explorer çalışıyor ama dwm **0x80070490** ile çıkıyor.
  - Yani bn138'deki "80070490 düzeldi" sonucu **yanlıştı**: o boot'ta yavaşlayan dwm LoadTheme'e hiç ulaşmamıştı.
- **bn145 (yalnızca dwm, donanım bp: udwm `MilInstrumentationCheckHR_MaybeFailFast` +0x39dc):**
  - `MIL fl=14 hr=80070490`, ra=udwm+0x56d7b = `CDesktopManager::LoadTheme`, satır 0x2BB.
  - Sonraki zincir: Initialize → Create → DwmClientStartup.
  - Başarısız çağrı: `OpenThemeData(NULL, L"DWMWindow")` NULL döndürüyor ve GetLastError=ERROR_NOT_FOUND. Session'da yüklü bir tema bölümü yok.

### N16p: uxinit oturum oluşturma ayrımı → LOGON EKRANI GÖRÜNDÜ (bn146, 2026-11-29)
**Kök neden (cdb + sembol karşılaştırması):**
- Win7 winlogon uxinit'i ordinal ile **delay-import** ediyor: #7 CreateSession, #8–12, #14 WinlogonSetup.
- #1 ve #3–12 ordinallerinin anlamı 19041'de de aynı. Ancak 19041 oturum oluşturmayı ikiye bölmüş:
  - `#13 ThemesOnEarlyCreateSession`: `CreateNamedSection` + `Remote_InitUserRegistry` + WaitForServiceReady.
  - `#7 ThemesOnCreateSession`: WaitForServiceReady + ThemeWatchForStart + `SendPendingVisualStyleToService`.
- #7 tek başına çağrılınca named section yok, dolayısıyla Themes servisine hiçbir şey gönderilmiyor ve session'a tema yüklenmiyor.
- 19041 winlogon önce #13'ü çağırıyor; Win7 winlogon ise hiç çağırmıyor. Win7'de #13'ün anlamı da farklı: `ThemesOnCreateSessionWithPID`.
- Win7 winlogon #7'nin dönüş değerini yok sayıyor (WLGeneric_NotifyCreateSession_Execute).

**Düzeltme:** `compat\w7fwd\uxini7.c` ("uxinit.dll" ile aynı uzunlukta).
- #7 = 19041 Early + Create.
- #13 (WithPID) = aynısı; pid yok sayılıyor.
- #14 = S_OK.
- Diğer tüm exportlar 19041 uxinit'e kendi ordinalinde forward ediliyor (fwd.py, skip `ThemesOnCreateSession`, `#13`).
- build.ps1, `.def` dosyasından `uxinit.lib` üretiyor.
- patchlist: `winlogon.exe uxinit.dll=uxini7.dll` (delay import). 94 modül yeniden yönlendirildi.

**bn146 (kesmesiz):**
- Session 1'in ilk dwm'i (712) hâlâ 80070490 ile çıkıyor (t≈48 s), muhtemelen Themes servisi henüz hazır olmadığı için.
- Ardından session 1 sonlandırılıyor (winlogon/LogonUI/fontdrvhost "still alive" mesajları). Session 2 kuruluyor.
- dwm 1588 de çıkıyor. wlumfd'nin yeniden başlattığı dwm 1648 **ayakta** kalıyor.
- **Windows 7 Ultimate logon ekranı** (kullanıcı kutucuğu, TR dil, Erişim Kolaylığı ve kapatma düğmeleri) ekranda: `kdlogs\bn146b.png`, t≈130 s.

Açık kalanlar:
1. İlk dwm'in tema yarışı. dwm başlatılmadan önce Themes servisinin hazır olmasını beklemek (wlumfd'de `ThemeWatchForStart` olayı/servis durumu) session 1'in yıkılmasını önleyebilir.
2. DisableSessionTermination olmasına rağmen session 1 neden sonlandırılıyor (winlogon kaynaklı mı?).
3. svchost -k NetworkService içinde NULL yazma AV'si (00007FFB236D7FFA, eski p1=...7ffa ile aynı nokta).
4. dwm 1648'de 163 thread var (thread pool şişmesi?). Logon sonrası masaüstü test edilmedi.

### N16q: masaüstünde/LogonUI'de yazı yok (bn147–158, 2026-11-29)
Belirti: "Hoş geldiniz" yazısı, kullanıcı adı, masaüstü simge etiketleri ve tepsi saati görünmüyor (`kdlogs\bn147a.png`, `bn158a/b.png`).

**Fontlar sorunsuz** (wlumfd'deki tanı probu, winlogon içinde her 10 s'de bir):
- 460–601 font ailesi yüklü.
- Segoe UI, Tahoma ve System için CreateFont, glyph, ölçüm ve TextOutW 32bpp DIB'e mürekkep basıyor.
- 19041 zinciri (`LoadLocalFonts` → `xxxLW_LoadFonts` → `xxxLoadPermanentFonts`) çalışıyor.
- bn149'daki "fontlar yavaş" gözlemi kd kesmesi kaynaklıydı: RIP örnekleri kdcom'daydı.

**Teşhis 1: tema sırası.**
- bn153: RegisterLogonProcess t=8343, dwm bu anda başlıyor.
- Win7 winlogon'un uxinit #7 çağrısı (`UXINI7: CreateSession`) ise t=21062'de geliyor, yani dwm ve LogonUI'den ~13 s sonra.

**Düzeltme (N16q):**
- `wlumfd!init_session_theme`: uxini7 #7'yi (19041 Early + Create) çağırıyor, ardından en fazla 30 s `IsThemeActive` bekliyor.
- Bu `dwm_thread` içinde, LSA olayı ve masaüstü ACE'lerinden sonra, ilk `DwmpCreateSessionProcess`'ten önce yapılıyor.
- uxini7 #7 artık idempotent (`g_done`). winlogon'un geç çağrısı "already done" yazıp çıkıyor.
- İlk deneme (bn156/157) çağrıyı doğrudan `hk_RegisterLogonProcess` içinde yapıyordu. O anda WinSta0 ve masaüstleri henüz yok → **0x3B** (win32k'da C0000005, yığında uxini7). Çağrı bu yüzden dwm thread'ine taşındı.
- bn158: `theme init t=9109 active=1 after 1828 ms` → `DwmpCreateSessionProcess ok`. Bugcheck yok, dwm'in 80070490 ile çıkması yok.

**Teşhis 2 (asıl engel, açık):** sıra düzeldi ama yazılar hâlâ yok.
- explorer t≈9 s'den çok sonra başlıyor, yine de tema uygulanmamış (klasik görev çubuğu).
- winlogon'daki prob: `IsThemeActive=1`, ama `OpenThemeData(NULL,"WINDOW")` = NULL (le=ERROR_NOT_FOUND) ve `GetCurrentThemeName` = 80070490.
- `DrawThemeTextEx(NULL…)` = E_HANDLE, mürekkep 0.
- Yani Themes servisi temayı "aktif" sayıyor, fakat istemci tarafı uxtheme (Win7 uygulamaları → uxthem7 → 19041 uxtheme) tema bölümüne (section) ulaşamıyor.
- Win7 temalı metinlerin tümü DrawThemeTextEx/OpenThemeData'dan geçtiği için yazılar çizilmiyor.
- Sonraki adım: 19041 uxtheme'in istemci tarafında tema bölümünü nereden aldığını (servis RPC'si / win32k) REA ile çıkarmak. Ardından hangi çağrının ERROR_NOT_FOUND döndüğünü bulmak.

**N16r (static analysis, cdb + Microsoft symbols + REA):**
- Client side:
  - 19041 `uxtheme!CUxThemeFile::GetGlobalTheme` opens the `\Sessions\%d\Windows\ThemeSection` root section with NtOpenSection.
  - If the theme-section name at offset +0 or +0x208 is empty, it returns **80070490**.
  - So the root section exists (created by uxinit Early), but the theme was never written into it.
- Loading chain (uxinit, inside winlogon): `WaitForServiceReady` → `CThemeServerClient::InitializeUserTheme` → `CThemeServicesInit::LoadCurrentTheme` (HKCU ThemeManager registry) → `LoadThemeAsSystem` → `LoadTheme`.
  - `LoadTheme` runs `LoadThemeLibrary`, `CVSCache`, `CheckThemeFileSignature` (CryptoAPI, the msstyles' embedded signature), `LoaderLoadTheme` and `SendAcquireOrAddTheme`.
  - The 19041 themeservice is only an ALPC server (`Execute_SessionCreate/UserLogon/AcquireOrAddTheme`); it writes the names into the root section.
- To find which step fails: wlumfd `hook_uxinit()` patches uxinit's (delay-)IAT and logs CreateFileW / LoadLibraryExW / RegOpenKeyExW / RegQueryValueExW / CryptAcquireContextW / CryptCreateHash as `UXH:` lines.
  - `dump_root_section()` logs the two names after theme init.
  - Built (2026-11-29 20:38). **Not yet restaged or boot-tested.**

**N16s — eksik yazıların kök nedeni: TextShaping.dll (2026-11-29, bn159–171) — ÇÖZÜLDÜ**
- Tema ve font zinciri sağlam çıktı (bn161: LogonUI'de OpenThemeData, GetCurrentThemeName ve kök bölüm adları başarılı; imza da sorun değil).
- Asıl belirti: 19041 `user32!DrawTextW` her formatta **genişlik 0** döndürüyordu, yükseklik doğruydu. Bu LogonUI'de, explorer'da ve yeni bir bellek DC'sinde aynıydı.
  - Win7 dui70 öğe boyutunu bu genişlikten hesapladığı için metin kırpılıp hiç çizilmiyordu ("Hoş Geldiniz", masaüstü etiketleri, saat).
- İzleme (krnl32w7'ye eklenen geçici K7 probu; IAT kancaları + user32 `fpLpkDrawTextEx` işaretçisi):
  - GetTextExtentPoint32W/ExPointW, GetCharABCWidths*, GetCharWidth*, GetGlyphIndicesW ve GetFontData hepsi doğruydu. Win7 usp10'un `ScriptStringAnalyse`'ı da doğruydu (75x45).
  - bn169: `fpLpkDrawTextEx` = `gdi32full!LpkDrawTextEx` → `LpkCharsetDraw` her çağrıda 0 döndürüyordu. Dönüş değeri, gdi32full'ün kendi `ScriptStringAnalyse` sonucundaki genişlik (+0x1a8); SSA başarısız olunca 0.
  - bn170: gdi32full'ün Uniscribe'ında `ScriptItemize` başarılı, **`ScriptShape` E_FAIL**.
  - `ShlShapeOT` → `__imp_load_ShapingGetGlyphs`: gdi32full şekillendirmeyi **TextShaping.dll**'den delay-load ediyor (ShapingGetGlyphs, ShapingGetGlyphPositions, ShapingCreateFontCacheData…). Win7 diskinde bu dosya yok, delay-load sessizce başarısız oluyordu.
- Düzeltme: `tools\stage_w10k.ps1` `$Csr10` listesine 19041 `textshaping.dll` eklendi. Yalnızca çekirdek api-ms setlerine ve msvcrt'ye bağımlı.
- Sonuç:
  - bn171: gdi32full ScriptShape/Place başarılı, `DrawTextW(CALCRECT)` w=218, LpkDrawTextEx gerçek genişlikleri döndürüyor (68/75/180…).
  - Masaüstünde simge etiketi ("Geri Dönüşü…") ve saat/tarih görünüyor (`kdlogs\bn171a.png`).
- Kalan (ayrı konular): duvar kağıdı siyah, görev çubuğu Aero/cam değil (Basic görünüm); DWrite.dll de gdi32full'ün delay-import'u ve Win7 sürümü bazı exportları içermeyebilir.
- Temizlik: krnl32w7'deki K7 probu ve build.ps1 `/ENTRY:K7Main` kaldırıldı (yedek: `%TEMP%\krnl32w7_n16s_diag.c`). wlumfd'deki font_probe/UXH teşhisleri hâlâ yerinde.

**N16t — siyah duvar kağıdı: Win8+ win32k duvar kağıdı çizmiyor → user7w.dll (2026-11-29, bn172–177) — ÇÖZÜLDÜ**
- Kök neden (19041 win32kfull/udwm/dwmcore statik incelemesi):
  - `xxxSetDeskWallpaper` yalnızca dosya adını saklıyor (`SetGlobalWallpaperSettings`) ve kabuğa/DWM'e haber veriyor (`xxxNotifyShellOfWallpaperChange`, `DwmAsyncNotifyWallpaperChange`).
  - `xxxInternalPaintDesktop` yalnızca arka plan rengini dolduruyor. udwm, dwmcore ve dwmredir'de duvar kağıdı kodu yok: Win8+ explorer resmi kendisi çiziyor.
  - Win7 shell32 `CDesktopBrowser::PaintWallpaper` ise win32k'nın çizdiğini varsayıyor. Pencere DC'sinde `user32!PaintDesktop`, listview çift tamponunda (bellek DC'si; asıl çalışma alanı) monitör başına `user32!PaintMonitor(hmon, hdc, monitör∩klip)` çağırıyor. Sonuç: siyah masaüstü.
  - bn175/176: yalnızca `PaintDesktop`'u sarmak yetmedi. O yol sadece görev çubuğu altındaki şerit için çağrılıyordu (klip [0,728,1024,768]); çalışma alanı `PaintMonitor`'dan geçiyor.
- Uyumluluk katmanı `compat\w7fwd\user7w.c` (adı "USER32.dll" ile aynı uzunlukta):
  - fwd.py ile 19041 user32'nin tüm exportları kendi ordinallerinde yönlendiriliyor.
  - `PaintDesktop` (#2186) ve `PaintMonitor` (#2188) önce özgün 19041 fonksiyonunu çağırıyor, ardından duvar kağıdını çiziyor.
  - Ayarlar: `SPI_GETDESKWALLPAPER` (yoksa `HKCU\Control Panel\Desktop\Wallpaper`), `WallpaperStyle` (0 orta, 2 uzat, 6 sığdır, 10 doldur, 22 yay→doldur) ve `TileWallpaper`.
  - Resim WIC ile çözülüyor (dinamik `WICCreateImagingFactory_Proxy` → 32bppBGR DIB). Yol, dosya zamanı ve hedef boyuta göre önbellekte tutuluyor, HALFTONE ölçeklemesi bir kez yapılıyor. CRT ve kayan nokta kodu yok (`_fltused` tanımlı).
  - `patchlist.txt`: `shell32.dll ... USER32.dll=user7w.dll`.
- Tema: kullanıcı `test` "Windows 7 Basic" temasındaydı (`Themes\CurrentTheme` = Ease of Access\basic.theme). ThemeManager zaten Aero.msstyles/NormalColor'dı.
  - `stage_w10k.ps1` artık `Users\test\NTUSER.DAT`'ı offreg ile yamalıyor: CurrentTheme = aero.theme, ThemeActive=1, DWM\Composition=1.
- Sonuç (bn177, `kdlogs\bn177a.png`): Win7 duvar kağıdı (TranscodedWallpaper.jpg 1920×1200, doldur) tam ekran çiziliyor. Görev çubuğu saydam, arkasında duvar kağıdı görünüyor.
- Sınırlar ve kalanlar:
  - Gerçek Win7 bulanık cam (blur-behind) 19041 DWM'de yok; en fazla saydamlık beklenmeli.
  - Bildirim alanının arka planı beyaz/düz. → N16w'de çözüldü.
  - user7w'de bn175/176 teşhisleri kaldırıldı; yalnızca iki tek seferlik `U7W:` satırı kaldı.
- **Kararlılık notu, bn173 — bugcheck 0x3B (çözülmedi):**
  - explorer.exe'de `NtOpenKeyEx` → `CmpDoParseKey+0x20a` → `nt!CmpComputeComponentHashes+0x1d3` C0000005.
  - Açılan anahtar: `\REGISTRY\USER\<SID>_Classes\CLSID\{B056521A-…}\InProcServer32`. RemainingName geçerliydi.
  - Bileşen yuvası `[rsp+30h]`, `movaps xmm0,[rsp+30h]` ile `movdqa [rsp+30h],xmm0` arasında sıfırlanmış: xmm0 bozulmuş görünüyor. Olası neden QEMU WHPX register senkronu veya kesme/XSAVE yolu (`-cpu max,-cet-ss,-cet-ibt`, `kernel-irqchip=on`).
  - ~~bn156/157'deki 0x3B'ler muhtemelen aynı sınıftan.~~ Düzeltme (N16u): bn156/157 farklıydı (win32k'da, eski uxini7 çağrısı; N16p'de giderildi). Aynı fonksiyondaki diğer çökme **bn125** (`CmpComputeComponentHashes+0x76`).

**N16u — 0x3B (CmpComputeComponentHashes) incelemesi (2026-11-30, bn178–179) — yeniden üretilemedi, XMM hipotezi desteklenmedi**
- İki çökme aynı fonksiyonun iki noktasında:
  - **+0x76 (bn125):** `rdi=[rsp+28h]`; bu değer girişte `movups xmm6,[rcx]` ile kopyalanan RemainingName'in Buffer alanı.
  - **+0x1d3 (bn173):** `r10=[rsp+38h]`; bileşen kopyası `xmm0` üzerinden yazılıyor.
  - Her ikisinde de patlayan işaretçi, birkaç komut önce XMM üzerinden kopyalanan bir UNICODE_STRING.Buffer.
- Değerlendirme: XMM durumu rastgele kaybolsaydı çökmeler çekirdeğin pek çok yerine (memcpy vb.) dağılırdı; ikisinin de aynı fonksiyonda olması aleyhte bir kanıt. "Hatalı veya yarış durumundaki RemainingName" olasılığı en az onun kadar güçlü.
- Test aracı `compat\xmmtest` (yalnızca `stage_w10k.ps1 -XmmTest` ile kuruluyor; oturum açılışında Run anahtarından başlıyor, kd'ye "XMMT:" satırları yazıyor):
  - 3 iş parçacığı xmm0–15'e farklı desenler yüklüyor, spin ediyor ve karşılaştırıyor (`xmmchk.asm`).
  - 1 iş parçacığı önbelleksiz disk okuması yapıyor (AHCI MMIO VM-exit'leri).
  - 2 iş parçacığı registry açıyor: bn173 anahtarı, HKCU\Software\Classes sembolik bağlantısı (reparse) ve 8'den fazla bileşenli yollar (CmpExpandPathInfo dalı).
- Sonuç (mevcut QEMU ayarlarıyla: `-cpu max,-cet-ss,-cet-ibt`, WHPX `kernel-irqchip=on`):
  - bn178: 178 sn, 1030 XMM turu, **0 bozulma**, ~12 bin disk okuması, ~105 bin registry açılışı, çökme yok.
  - bn179: 111 sn, 625 tur, **0 bozulma**, ~275 bin registry açılışı, çökme yok.
  - Kullanıcı modunda hipervizör kaynaklı XMM kaybı görülmedi; çökme yolu yük altında da tetiklenmedi.
- Host: AMD Ryzen 7 7735HS (AVX-512/AMX yok), QEMU 11.1.0 geliştirme sürümü.
- Açık kalanlar:
  - Çekirdek modunda XMM kaybı bu testle dışlanamaz.
  - Çökmeler yalnızca açılışta (explorer başlarken) ve ~%4 oranında görüldü.
  - Bir sonraki 0x3B'de bağlam kaydını yakalamak için kd yakalama komutu hazır (`kd.ps1 -Cmds` ile `.foreach (.bugcheck Arg3) .cxr …`, bkz. bn179 komutu). Ancak kd komut dosyası **ilk** kırılmada tükeniyor (aşağıdaki svchost kırılması).
- **Yeni bulgu: `svchost.exe -k NetworkService` her açılışta erişim ihlaliyle düşüyor.**
  - `00007FFCBA9F7FFA` adresinde NULL'a yazma; bn174–179'da açılış başına 1–3 kez.
  - kd altında `RtlUnhandledExceptionFilter2` int3'üyle kırılıyor. Komut dosyası tükendiyse VM kd'de donup kalıyor (bn179'da ikinci kırılma).
  - Modül henüz belirlenmedi. Ayrı iş. → N16v'de çözüldü.

**N16v — svchost -k NetworkService çökmesi: Win7 DNS istemcisi + 19041 dnsapi (2026-11-30, bn180–181) — ÇÖZÜLDÜ**
- Yakalama (bn180; kd ilk kırılmada `.reload /user; kn`) — Mcast_Thread iş parçacığı:
  `dnsrslvr!Mcast_Thread → Mcast_Initialize → GrabNetworkInfo → dnsapi!NetInfo_Build+0x8a` (NULL'a yazma).
  - Adres her açılışta farklıydı (ASLR) ama düşük 16 bit hep `7FFA` = `dnsapi!NetInfo_Build+0x8a` (RVA 0x17FFA).
- Kök neden: dahili export'un imzası değişmiş.
  - Win7 `dnsrslvr!GrabNetworkInfo` `NetInfo_Build(0)` diye tek argümanla çağırıyor (dnsap7 yönlendiricisi üzerinden 19041 dnsapi'ye gidiyor).
  - 19041 sürümü `NetInfo_Build(DWORD flags, DWORD *pStatus)`; girişte `*pStatus = 0` yazıyor (`mov [rbx],r15d`), rdx=0 olunca erişim ihlali.
  - Ayrıca Win7 dnsrslvr NETINFO yapısının alanlarına doğrudan erişiyor (+1Ch, +20h). İstemci tarafı (19041 dnsapi) çözümleyiciyle 19041 RPC arayüzüyle konuşuyor. Bu yüzden tek fonksiyonu sarmalamak yerine DNS istemcisi bütün olarak 19041 yapıldı (tema alt sistemindeki gibi).
- Düzeltme:
  - `stage_w10k.ps1` `$Core10` listesine `dnsrslvr.dll` ve `nrpsrv.dll` (NRPT) eklendi; MUI'ler aynı döngüyle geliyor.
  - `patchlist.txt`'ten `dnsrslvr.dll DNSAPI.dll=dnsap7.dll` satırı kaldırıldı (93 Win7 modülü yeniden yönlendiriliyor).
  - 19041 dnsrslvr exportları (`ServiceMain`, `SvchostPushServiceGlobals`) Win7 Dnscache servis kaydıyla uyumlu.
- Sonuç (bn181): masaüstüne kadar **0 erişim ihlali, 0 kırılma**; önceki altı açılışta 1–3 kez vardı. Duvar kağıdı ve masaüstü normal.

**N16w — beyaz bildirim alanı, gri "Masaüstünü göster", saat: Win7 explorer tema sınıfları 19041 msstyles'ta yok (2026-11-30, bn182–187) — ÇÖZÜLDÜ**
- Belirti (bn181b): bildirim alanı neredeyse beyaz (244,255,255), "Masaüstünü göster" düğmesi klasik gri.
- Kök neden (Win7 explorer disassembly + host'ta uxtheme sondası):
  - `CTrayNotify::_OpenTheme` → `OpenThemeData(hwnd, "TrayNotify")`; 19041'de yalnız `TrayNotifyHoriz::TrayNotify` / `TrayNotifyVert::TrayNotify` var → NULL → `_Paint` `FillRect(COLOR_BTNFACE)`. GDI alfa=0 yazar; bileşik görev çubuğunda DWM 240,240,240'ı camın üstüne ekliyor (4+240, 88+240→255 …) → beyaz.
  - `CShowDesktopButton`: `SetWindowTheme(hwnd, "ShowDesktop"|"VerticalShowDesktop")` + `OpenThemeData(hwnd, "Button")`; `ShowDesktop::Button` yok → düz Win10 gri buton.
  - `CClockCtl`: `OpenThemeData(hwnd, "Clock")` (subapp "TrayNotifyComposited") → NULL → `SHExtTextOutW(ETO_OPAQUE)`; tray düzelince yazı beyaz kutular içinde "delik" olarak göründü (bn182–184).
  - 19041'in `TrayNotify`, `TaskbarShowDesktop`, `TaskBar` arka plan parçaları opak beyaz yer tutucu dolgu (Win10 explorer bunları çizmiyor) — yalnız sınıf adını eşlemek yetmez.
- Düzeltme — `compat\w7fwd\uxthem7.c` (explorer.exe artık `UxTheme.dll=uxthem7.dll`):
  - `OpenThemeData`: "TrayNotify" → `TrayNotifyHoriz::TrayNotify`; ShowDesktop pencerelerinde "Button" → `TaskbarShowDesktop`; "Clock" → `TrayNotify::Clock` (hwnd'siz; pencerenin subapp'ı bunu da gizliyor). Tutamaçlar izleniyor, `CloseThemeData` siliyor.
  - `SetWindowTheme`: ShowDesktop/VerticalShowDesktop pencerelerini kaydediyor.
  - `DrawThemeBackground`: tray → cam + ince oyma ayraç; ShowDesktop → yarı saydam cam şerit (normal/hot/pressed), premultiplied `GdiAlphaBlend`; saat arka planı çizilmiyor.
  - `DrawThemeText` (saat): beyaz `DrawThemeTextEx(DTT_COMPOSITED)`, hr=0.
  - `tools\stage_w10k.ps1`: patchlist girdisi System32'de yoksa `\Windows\` altında aranıyor (explorer.exe). 94 modül yeniden yönlendiriliyor.
- Sonuç (bn187, `kdlogs\bn187a.png`): bildirim alanı cam, saat beyaz, "Masaüstünü göster" cam şerit; 0 erişim ihlali, bugcheck yok. Hover/tıklama durumları görsel olarak denenmedi.
- Doğrulanmadı: DNS çözümlemesinin gerçekten çalıştığı (ağ testi yapılmadı). 19041 dnsrslvr'ın gecikmeli yüklediği dhcpcsvc/dhcpcsvc6 Win7 sürümünde kalıyor.
- Yan fayda: kd komut dosyası artık bu kırılmada tükenmiyor, yani bir sonraki 0x3B'de N16u'daki yakalama komutu işe yarayabilir.

Not: bn154/155'te önyükleme çekirdeğin en başında kdcom'da (COM1 MSR 0x3FE yoklaması) takıldı. Bunun nedeni kd'nin yanıt vermemesiydi. Aynı imajla bn156 normal açıldı; değişiklikle ilgisi yok.

### Araç: REA (2026-11-28)
REA MCP bağlanamıyordu: `~/.claude.json` kaydı silinmiş bir npx önbelleğini gösteriyordu (`config_drift`). `npm i -g rea-agents@6.4.0` +
`rea setup --client claude_code --yes` ile düzeltildi (yedek: `~/.claude.json.rea.backup`). Ghidra 12.1.4 sağlayıcısı sağlıklı.
MCP araçları için oturumun yeniden başlatılması gerekiyor. CLI olarak hemen kullanılabilir (`rea decompile`, `rea analyze`).
Yeni araç: `tools\deps10.py` (19041 imajlarının içe aktarma kapanışı; hangi bağımlılığın hâlâ Win7 olacağını gösterir).

## Açık karar (2026-11-28)
0x6B'yi aşmak için Win7 kullanıcı modunun çekirdek tarafından doğrulanabilen bir sistem DLL'iyle başlaması gerekiyor.
İmza denetimini atlatmadan seçenekler: (a) 19041'in kendi imzalı `ntdll.dll`'sini kullanıp Win7 kullanıcı modu ile
uyumu üst katmanda sağlamak, (b) bu yolu bırakıp Win7 çekirdeği + sürücü uyumluluk katmanı yaklaşımına dönmek.

Hive düzenleme: `reg load` bu makinede çalışmıyor → `tools\hive_copy.py` (offreg.dll ile çevrimdışı anahtar kopyalama ve `set:` ile DWORD yazma).
Teşhis yöntemi: kd `-b` ile ilk kırılma + `bu` + `.for { pc; u @rip L1; p; r rax }` ile hangi alt çağrının hata döndüğü bulunuyor (`wt` çekirdekte desteklenmiyor).

## N16x: debug olmayan boot (2026-11-30)
- 0xc000000f: 19041 winload, OS biriminden `\Windows\Boot\Resources\bootres.dll` (+en-US MUI, Fonts) ve debug kapalıyken `system32\kd.dll` istiyor. İkisi de stage'e eklendi. BCD: `recoveryenabled No`.
- Debug modu üç hatayı gizliyordu: (1) winload PE checksum atlıyor (bayrak 0x10000), (2) kd.dll yerine kdcom yükleniyor, (3) hata ayıklayıcı bağlıyken CI ihlali yalnızca raporlanıyor, engellenmiyor.
- bt5: 0x4E/0x9A PFN 0x7c801. Yığın: Phase1Initialization > MmInitSystem > MiInitializeCacheFlushing > ExFreePool > MiFreeLargePageMemory > MiReadyLargePageToFree > MiBadRefCount. Büyük sayfa 0x7c800 aktif, ama kuyruk PFN'lerin ref değeri 0 (2 olmalı). Sürücü yok. Her açılışta oluşmuyor, AÇIK. Ek bulgu: bugcheck sırasında KiBugCheckDebugBreak istisna döngüsüne girip yığını taşırıyor (double fault).
- bt6: 0xC000021A "Verification of a KnownDLL failed." LPK.dll, 0xC0000428. KnownDLLs listesi Win7 hive'ından geliyor; Win7'ye özgü girdiler (LPK, USP10, URLMON, WININET…) 19041 listesinde yok. Öneri: listeyi 19041 listesiyle hizala. CI atlatılmayacak.
- Yeni araçlar: tools\qmp_bcstack.py, tools\qmp_bcwatch.py (QMP ile bugcheck izleme ve yığın tarama).
- KnownDLLs hizalandı (stage_w10k.ps1 + hive_copy.py `del:`): yalnızca 19041 listesinde olan ve diskte 19041 sürümü bulunan 22 girdi kaldı. LPK hatası gitti, ama bt7-bt14'te her açılışta FARKLI bir geçerli 19041 dosyası düşüyor: clbcatq, MSVCRT, bcrypt, KERNELBASE, WS2_32 (hepsi C0000428).
  - Dosyalar WIM ile birebir aynı ve imzalı (gömülü imza, sayfa hash'leri var, "Windows System Component Verification" EKU).
  - smss (REA, FUN_140007c70): `LdrVerifyImageMatchesChecksumEx` C0000428 döndürünce `RtlAppxIsFileOwnedByTrustedInstaller` başarısızsa veya dosya TI'ye aitse 0xC000021A. Sıranın rastgele olması paralel doğrulamaya işaret ediyor; büyük olasılıkla CI, smss (PPL) için bütün KnownDLL bölümlerini reddediyor.
  - WHPX'e bağlı değil: `-cpu Skylake-Client-v4`, `-xsave` ve TCG'de de oluşuyor. (Ayrı bulgu: `-cpu max` ile QEMU stderr'de "failed to get xsave state"; `-xsave` ile kayboluyor.)
  - Debug boot'ta `ci!CipReportAndReprieveDriverAndProtectedImageFailure` kesme noktası denendi, kd "Refreshing KD connection"da takıldı (ci1.txt). AÇIK.

### N16y — Statik + gdb CI analizi: KnownDLL hatasının gerçek kaynağı (2026-11-30)
- `tools\gdbci.py` (TCG, kd yok): smss.exe içinde `CI!CipReportAndReprieveUMCIFailure` vuruluyor; çağıran `CiValidateImageHeader+0xcf5`,
  o da `nt!SeValidateImageHeader` <- `MiValidateSectionCreate` (KnownDLL section oluşturma). UMCI fonksiyonu yalnızca raporlayıcı;
  yığın argümanları: istenen seviye 0x0C (Windows), elde edilen 1 (Unsigned), durum C0000428.
- `tools\gdbret.py` (yeni; giriş + dönüş değeri izleme): smss'in tüm KnownDLL doğrulamaları geçiyor, TEK başarısız olan
  `CipValidateImageHash -> CipValidateFileHash -> C0000428` ve FILE_OBJECT adı **`\Windows\SysWOW64\bcrypt.dll`**.
- Neden: 19041 smss aynı `KnownDLLs` listesinden `\KnownDlls32`'yi de kuruyor (SysWOW64). x64 tarafı 19041'e hizalandı ama
  SysWOW64'te bu isimlerin hepsi hâlâ Win7 (6.1.7600/7601). Win7 katalog imzalı dosyalar 19041 CI'da "Windows" seviyesini
  geçemiyor (eski LPK hatası da aynı sebep). Önceki "rastgele" dosyalar (MSVCRT, KERNELBASE, WS2_32, clbcatq, bcrypt) 32-bit kopyalardı.
- Elenenler: VHD'deki x64 KnownDLL'ler wimmnt ile birebir aynı (hash); hepsi gömülü imzalı + Package04/05* kataloglarında
  (`tools\cat_find.py`, yeni). CPU modeli (max / Skylake / Westmere-TCG) sonucu değiştirmiyor. `Control\CI` (19041) eklemek
  çözmüyor (VHD'ye elle eklendi, restage ile gider; max+WHPX'te bir kez winload ntoskrnl 0xc0000221 verdi, Skylake'te vermedi — açık nokta).
- Çözüm adayı (CI'ı atlatmadan): SysWOW64'e 19041 WOW64 çekirdek DLL'lerini koymak (KnownDLL seti + bağımlılık kapanışı:
  kernelbase, win32u, gdi32full, msvcp_win, ucrtbase, bcryptprimitives, cryptbase, sspicli, combase...). Zaten Win7 32-bit
  user32/gdi32 19041 çekirdeğinde Win7 syscall numaralarıyla çalışamaz; x64 stratejisiyle de tutarlı.
- Araç düzeltmeleri: gdbci.py `-I` altında PYTHONIOENCODING'i yok saydığı için stdout utf-8'e alındı; qmp_bcwatch.py HMP kısmi yanıtına dayanıklı.

### N16z — SysWOW64 hizalaması ve debug'sız boot'taki maskeli CI redleri (2026-11-30)
- stage_w10k.ps1: SysWOW64'e 19041 WOW64 çekirdeği (36 dosya: KnownDLL'ler + statik kapanış + küçük delay-load'lar) ve 11
  `...-WOW64-Package*.cat` kataloğu. Kaynak `_scratch\w10x` (install.wim index 1, 7-Zip). KnownDLLs filtresi artık SysWOW64 ikizi
  19041 olmayan isimleri de düşürüyor (COMDLG32, DifxApi, MSCTF, NORMALIZ, PSAPI, SHELL32, SHLWAPI; zaten x64'te Win7'ydi).
- Sonuç (bt18): **0xC000021A (KnownDLL) gitti**. Sıradaki: 0xEF, wininit.exe çıkış 0x1F.
- gdbret2: wininit (PPL) klavye düzenlerini yüklüyor; Win7 KBDTUQ.DLL / KBDUS.DLL -> C0000428. Çözüm: 208 KBD*.DLL'nin 19041 sürümü
  (Package0518 kataloğu, zaten kopyalanıyor). stage'e eklendi.
- bt19: 0xC000021A "initial session process ... terminated" C0000428. gdbret3 (smss/csrss/wininit/winlogon/services/lsass):
  - `\Windows\System32\winlogon.exe`: N14'te yamalanmış Win7 winlogon (import WINSTA->WLUMFD) **imzasız**. PPL smss oturum için
    winlogon section'ını oluştururken "Windows" seviyesi isteniyor. CI'ı kapatmadan bu dosya bu haliyle çalışamaz.
  - `mswsock.dll` (Win7) -> 19041 mswsock stage'e eklendi.
- Deneme (VHD'ye elle, stage'de değil): 19041 winlogon.exe (+mui) + mswsock -> bt21: **110 sn bugcheck yok**, ama ekran siyah +
  fare imleci (oturum açma ekranı yok). (bt20'de aralıklı 0x4E PFN, 8.9 s — ayrı, açık sorun.)
- Karar noktası: Win7 winlogon (yamalı/yamasız) 19041 PPL smss altında CI'dan geçemez (Win7 katalog = seviye 1). Seçenek: 19041
  winlogon'u kullanıp Win7 LogonUI/userinit/explorer ile uyumu sağlamak (wlumfd gereksizleşir; UMFD'yi 19041 winlogon kendisi yapar).
- Araçlar: `tools\gdbret.py` artık FILE_OBJECT adını basıyor ve virgüllü süreç listesi alıyor.

### N16z2 — 19041 winlogon ve LogonUI sözleşmesi; Win7 kernel sürücüleri (2026-11-30)
- stage: 19041 winlogon.exe (+mui) kalıcı (Win7 hali winlogon7.exe olarak yanında); `compat\w7fwd\patchlist.txt`'teki winlogon
  yaması kapatıldı (imzayı bozardı). mswsock + 208 KBD*.DLL 19041. Kaynak `_scratch\w10x` artık install.wim index 1'in
  System32 üst düzey dll/exe'leri (3881 dosya) + SysWOW64'ü içeriyor.
- Temiz restage + debug'sız boot (bt24): 90 sn bugcheck yok. Süreçler: smss, csrss x2, wininit, services, lsass, winlogon,
  fontdrvhost x2, dwm, svchost'lar, spoolsv. **LogonUI.exe (Win7) çıkış 0**, ekran siyah + imleç.
- Neden: sözleşme farkı. Win7 winlogon `"LogonUI.exe" /flags:0x%lx`; 19041 winlogon `/flags /state0 /state1` ile başlatıp
  LogonUI'yi LogonController (WinRT) protokolüyle sürüyor. Win7 LogonUI bunu konuşamıyor. AutoAdminLogon=1 (test) zaten açık ama
  19041 winlogon yine LogonUI'yi bekliyor.
- 19041 LogonUI statik kapanışı 31 dosya (eksikler: logoncontroller, windows.ui.logon, wincorlib, slc, sppc, shlwapi[Win7]);
  asıl yük dinamik: Windows.UI.Logon (XAML) WinRT etkinleştirmesi (SOFTWARE\Microsoft\WindowsRuntime kayıtları,
  Windows.UI.Xaml, kimlik sağlayıcıları).
- Ayrı bulgu (bt23): aralıklı **0x3B c0000005 TDI.SYS+0x24ad** (svchost). Yüklü ~60 kernel modülü hâlâ Win7: tüm ağ yığını
  (ndis, NETIO, tcpip, afd, tdi, tdx, netbt, pacer, wfplwf...), mup, ks, srv/srv2/srvnet, rdbss/mrxsmb, csc, dfsc, termdd,
  msahci, kbdclass/mouclass/i8042prt, Fs_Rec, CompositeBus, umbus, peauth, spldr... Aralıklı 0x4E PFN bozulmasının da adayı.
- Araç: `tools\qmp_ps.py` (QMP süreç listesi: pid/ppid/oturum/çıkış kodu).

### N17 — 19041 LogonUI yığını (konsol UX) ve ConDrv (2026-11-30)
- REA (19041 LogonUI.exe `FUN_140001010`): LogonUI `/flags /state0 /state1 /testclientprocessid` okuyup
  `CoCreateInstance({0bdc6fc7-83e3-46a4-bfa0-1bc14dbf8b38} = Logon UI Controller, logoncontroller.dll)` çağırıyor.
- REA (LogonController `FUN_1800119a8`): önce `Windows.Internal.UI.Logon.Controller.LogonUX` (XAML, Windows.UI.Logon.dll)
  etkinleştiriliyor; başarısız olursa (ör. REGDB_E_CLASSNOTREG) **`ConsoleLogonUX`'e (ConsoleLogon.dll) düşüyor**.
  Yani XAML/Windows.UI.Xaml gerekmiyor; LogonUX kaydı bilerek eklenmedi.
- Statik kapanış (`tools\closure_guest.py`, NODELAY=1): eksik 8 modül = LogonUI, logoncontroller, ConsoleLogon, credprovs,
  credprovhost, CredProvDataModel, authui, Windows.Internal.UI.Logon.ProxyStub. Win7 propsys/shlwapi/slc/sppc bunların
  isim+ordinal import'larını karşılıyor (impgap/ordcheck temiz) → paylaşılan DLL'ler Win7 kaldı.
- Kayıt (`tools\hive_comscan.py` → hive_copy, 227 öğe): 16 CLSID, 192 Interface (proxy/stub), 13 ActivatableClassId;
  19041 PasswordProvider {60b78e88-..} eklendi, Win7 {6f45dc1e-..} Disabled=1; wim hive'ındaki ConsoleLogon
  `DllPath=X:\...` → `C:\Windows\System32\ConsoleLogon.dll`.
- bt25: aralıklı 0x3B TDI.SYS+0x24ad yine (afd.sys yolundan, 32 sn) — Win7 ağ yığını.
- bt26: bugcheck yok; **LogonUI (19041) artık çıkmıyor**, logoncontroller + ConsoleLogon yüklü; ConsoleLogon thread'i mesaj
  döngüsünde, winlogon RPC thread'i bekliyor; ekran hâlâ siyah. Sebep: ConsoleLogon `AllocConsole` çağırıyor; 19041
  kernelbase bunu `\Device\ConDrv` + 19041 conhost ile yapar, guest'te **condrv.sys yok, conhost Win7**.
  → N17b: condrv.sys (gömülü imza, install.wim'den 7z ile) + conhost.exe + ConhostV1.dll (Package0515) + Services\condrv.
  (Bu, tüm 19041-kernelbase konsol uygulamaları için de gerekli.)
- bt27 (N17b): **ilk görünür 19041 logon UI** — conhost.exe LogonUI'nin çocuğu olarak çalışıyor, "C:\Windows\system32\LogonUI.exe"
  başlıklı konsol penceresi ekranda. Ama konsol boş, Enter tepkisiz.
  - winlogon: `WLGeneric_Request_Logon_Credz → RequestCredentials → WluiRequestCredentials → WluiiWaitForServer` (bekliyor).
  - LogonUI: `CLogonController::RequestCredentials` → `WaitForCompletion<RequestCredentialsData>`; ConsoleLogon
    `LogonViewManager::RequestCredentialsUIThread` (RVA 0x274bc) kimlik UI'sini kuruyor (`FUN_18002a7a4`).
  - Yüklü: CredProvDataModel.dll; **yüklü değil: credprovs.dll, credprovhost.dll** → sağlayıcı/döşeme yok.
  - Sebep adayı: wim'in çevrimdışı SOFTWARE hive'ında logon ProxyStub PSFactoryBuffer
    {864A9449-05B7-4A4F-B2FB-7CBACA74A5B1} `InProcServer32 = X:\Windows\System32\Windows.Internal.UI.Logon.ProxyStub.dll`
    (kurulum anı sürücüsü). Bu CLSID'ye bağlı 192 logon arabiriminin apartmanlar arası proxy'si kurulamıyor →
    veri modeli / Credential Provider Framework (credprovhost {7a872d34-..}) asenkron başlatması tamamlanamıyor.
  → N17c: `hive_comscan.py` artık seçtiği her CLSID InProcServer32 ve WinRT DllPath değerindeki `X:\` yolunu bulup
    `set:...=sz:C:\...` düzeltmesi üretiyor (5 düzeltme: ProxyStub + 4 ConsoleLogon DllPath); stage'deki elle yazılmış
    ConsoleLogon düzeltmeleri kaldırıldı.
- bt28 (N17c, X: düzeltmeleriyle): görüntü aynı (boş konsol). Sembollerle: ConsoleLogon UI thread'i boşta (mesaj döngüsü);
  `RequestCredentialsUIThread` çoktan döndü (yığındaki +0x440 eski çerçeve). Çağırdığı `FUN_18002a7a4` =
  **`LogonViewManager::StartCredProvsIfNecessary`** (REA): `Windows.Internal.UI.Logon.CredProvData.CredProvDataModel`
  fabrikası → InitializeAsync → Completed işleyicisi. CredProvDataModel tarafında `CFrameworkInitAsyncAction` →
  `CFrameworkInitBase::_Initialize/_OnStart` sağlayıcı çerçevesini başlatıyor; ama credprovhost hiç yüklenmiyor.
- Yeni araç `tools\gdbuser.py`: TCG + gdbstub ile kullanıcı-modu API giriş→dönüş izi (winlogon PEB'inden paylaşılan DLL
  tabanları; süreç CR3 ile eşleniyor — bu QEMU `info registers` KernelGSbase vermiyor). Argüman çözücüler clsid/hstr/wstr.
- bt29 izi (LogonUI; combase!CoCreateInstance, combase!RoGetActivationFactory, kernelbase!LoadLibraryExW):
  logoncontroller CoCreate {0bdc6fc7} = 0 → ConsoleLogon yüklendi → CredProvDataModel fabrikası = 0;
  **`RoGetActivationFactory(Windows.Foundation.Diagnostics.AsyncCausalityTracer) = 0x80040154`** (her async Start'ta) ve
  ardından çerçeve için hiçbir CoCreateInstance yok. Win7 hive'ında WinRT sınıf kaydı hiç yok.
  → N17d: `hive_comscan.py --winrt combase.dll wintypes.dll` (yalnız ActivatableClassId, 33 sınıf + X: düzeltmeleri;
  COM CLSID'leri Win7 ole32'de kalıyor).
- bt30 (N17d, WinRT combase sınıfları): `AsyncCausalityTracer` artık 0; ama yine çerçeve etkinleştirmesi yok, ekran aynı.
  Sembollerle bekleme zinciri: logoncontroller `CLogonController::RequestCredentials` → `_BlockOnCompletionAndGetResultsWithAbort`
  → `WaitForCompletion<RequestCredentialsData>` (ConsoleLogon'un async işlemi; kimlik girilince tamamlanır).
- bt31/bt32 (gdbuser geç-modül modu: LoadLibraryExW dönüşünde ConsoleLogon/CredProvDataModel'e kesme noktası):
  ConsoleLogon wil hata raporlayıcısı (`FUN_18000cce0`, satır/hr) dört kez **0x8007007F (ERROR_PROC_NOT_FOUND)**:
  satır 0x26c (CDispatchEvent<lambda>::Dispatch), 0x17c (UIThreadHostThreadProc), **0x4be** (StartCredProvsIfNecessary:
  `param_1[0x1f]->vtbl[9](&langid)` — ushort döndüren dil/klavye çağrısı) ve 0x2c3 (RequestCredentialsUIThread).
  Yani CredProvDataModel.InitializeAsync hiç çağrılmıyor; CredProvDataModel tarafında yalnızca RuntimeClassInitialize = 0.
- 0x8007007F = delay-load yardımcısının eksik DLL/export için döndürdüğü kod. `tools\impgap.py` DELAY=1 modu eklendi
  (delay-import dizini, 32 bayt tanımlayıcı): logoncontroller → **bcp47langs.dll, winlangdb.dll, globinputhost.dll
  (ext-ms-win-globalization-input) guest'te yok**; ayrıca COMCTL32!HIMAGELIST_QueryInterface (Win7 comctl32).
  (authui → Win7 DUI70/DUser eksik export'ları ve credprovs → cflapi, credprovhost → DeviceCredential: sonraki adaylar.)
  → N17e: bu üç DLL (statik import'ları zaten 19041) stage'e eklendi.
- bt33 (N17e, dil DLL'leriyle): **credprovhost.dll + credprovs.dll yüklendi**, Credential Provider Framework {7a872d34}
  oluşturuldu, sağlayıcılar (Password {60b78e88}, Smartcard, Bio, Cert, Vault...) CoCreate = 0. Kalan:
  - ConsoleLogon 0x4d3 = **0x80040155 REGDB_E_IIDNOTINREG**: StartCredProvsIfNecessary'de init async action'a Completed
    işleyicisi bağlanırken (apartmanlar arası) IAsyncActionCompletedHandler {a4ed5c81-..} proxy'si yok →
    19041'de ProxyStubClsid32 = {11659a23} Ptype_PSFactory (WinTypes.dll).
    → N17f: `hive_comscan.py wintypes.dll` tam (4 CLSID + 312 Interface + WinRT sınıfları; Win7'de çakışma yok).
  - ConsoleLogon 0x273: CoCreate {b9bc2a50-..} (InputSwitch.dll) = REGDB_E_CLASSNOTREG (ölümcül olup olmadığı bakılacak).

### N17f — WinTypes proxy kaydı + hive_copy @argfile (bt34)
- Engel: 614 logon anahtarı tek komut satırında 32K sınırını aşıyordu; SOFTWARE hive_copy hiç çalışmadan stage exit 1.
  Çözüm: `hive_copy.py` artık `@dosya` (satır başına bir anahtar) kabul ediyor; stage `$env:TEMP\w10k_logon_keys.txt` yazıp onu veriyor.
- WinTypes.dll'in tüm CLSID/Interface kayıtları (Ptype_PSFactory {11659a23}) eklendi.
- bt34 sonucu: **0x80040155 kalktı.** CredProvDataModel InitializeAsync tamamlanıyor, tüm sağlayıcılar (Vault, Smartcard, Bio, Cert, RAS PLAP) yükleniyor,
  Completed handler → ShowCredentialView → ShowUserSelection çalışıyor. LogonUI konsol penceresi açıldı (kdlogs\bt34.png) ama boş.
- Yeni engel: `UserSelectionView::RuntimeClassInitialize` → `BasicTextControl::RuntimeClassInitialize` satır 0x1c E_FAIL:
  `NativeString::Initialize(hInstance=ConsoleLogon, id)` = LoadString başarısız → **ConsoleLogon.dll.mui yok**. w10x\1 çıkarımında logon yığınının
  en-US MUI'leri hiç yok; aynı sürüm MUI'ler `_scratch\wimmnt` içinde (dosya sürümleri birebir aynı). Döngü: her UI denemesi aynı hatayla düşüp tekrar ediyor.

### N17g — logon yığını MUI'leri (bt35)
- stage: `PutMui10` yardımcı fonksiyonu; önce w10x\1, yoksa wimmnt en-US MUI'si (okunamayan yer tutucular atlanır). Logon10, N17e ve conhost döngüleri bunu kullanıyor.
- bt35: wimmnt'teki MUI'ler okunamayan yer tutucu çıktı ("Sistem dosyaya erişemiyor") → hiçbiri kopyalanmadı, döngü sürdü.
  Ayrıca hive_setdw eski `%TEMP%\sys_ar.hiv` varken ORSaveHive 80 (ERROR_FILE_EXISTS) verdi; artık önce siliniyor.
- Çözüm: 7-Zip ile `install.wim` index 1'den 8 en-US MUI `_scratch\w10x\1\...\en-US` altına çıkarıldı
  (LogonController, ConsoleLogon, credprovs, credprovhost, authui, winlangdb, conhost, ConhostV1; MUI sürümü .1 — CU'lar MUI'yi güncellemiyor, normal).
- bt36: **E_FAIL döngüsü bitti** (yalnız 3 wil hatası: InputSwitch CLASSNOTREG, zararsız). Sağlayıcılar yükleniyor, LogonUI sonra çıkıyor;
  {317d06e8} WICImagingFactory2 CLASSNOTREG (Win7 windowscodecs; kullanıcı resmi, ölümcül değil). Ekran siyah + meşgul imleç, winlogon wlrmdr.exe başlatmış.
  Sebep: test imajında AutoAdminLogon=1 (kullanıcı `test`) — LogonUI kimlik bilgisini otomatik geçiriyor.
- bt37 (winlogon izi): `LogonUI.exe /flags:0x2` → **LsaLogonUser = 0 (BAŞARILI)** → `CreateProcessInternalW userinit.exe` = **0 (BAŞARISIZ)** → wlrmdr.
  => 19041 LogonUI/ConsoleLogon + credprov zinciri çalışıyor, oturum açılıyor. Sıradaki engel: kullanıcı oturumunda userinit.exe (Win7 6.1) oluşturulamıyor.
- bt38: `NtCreateUserProcess(userinit.exe)` → **C0000428 (STATUS_INVALID_IMAGE_HASH)**. LogonUI/dwm/wlrmdr (19041) are created without problems.
- bt39/bt40 (`gdbuser` new `psattr:N` decoder, NtCreateUserProcess arg 10): userinit attributes are only ImageName(0x20005), ClientId(0x10003),
  ImageInfo(6), Token(0x60002), StdHandleInfo(0x2000a), Chpe(0x6001a) → **no mitigation/protection/signature attribute**.
  No IFEO\userinit.exe either. EPROCESS (19041: SignatureLevel 0x878, Protection 0x87a, MitigationFlags 0x9d0):
  winlogon sig=0c prot=00 mit=0x21 → it has no signature policy to pass on to its child. Win7 svchost/spoolsv (catalog-signed, same DllChars 0x8140) run without problems
  as services.exe children. => The rejection is not from the parent policy; which CI check in the kernel (SeValidateImageHeader/CiValidateImageHeader) and why
  must be found with a kernel return trace (gdbret.py). Per the rules, no CI bypass/self-signing; solution options: catalog/signing-level cause or using the 19041 userinit.

### N17h — userinit C0000428: kernel MinTCB list (bt41–bt46) → **Win7 desktop is up**
- bt41 (ci.dll return trace): `CiGetActionsForImage(...,0x10,0xc)` → 0xb; `CipFindFileHash` → C000022D; `CipValidateFileHash` → C0000428.
  For userinit only, the required signing level is **0x0C (Windows)**; LogonUI/dwm/wlrmdr get 0.
- bt42 (nt): only for userinit, `SeGetImageRequiredSigningLevel(file, 0x10, 0x0C)`. Static chain: NtCreateUserProcess `[rbp+6]` →
  MmCreateSpecialImageSection → MiCreateSection → MiCreateNewSection → SeGetImageRequiredSigningLevel.
- `[rbp+6]` is filled by `SeQuerySigningPolicy` (when the `[rbp+1A4h]&0x20` flag is set; it is set for all winlogon children).
  `SeILSigningPolicy`/`...Runtime` are 0 in the live VM (read via QMP) → not the source.
- gdbret.py gained a **probe mode** (a `#label` at any address prints rax/rbx/…/r13 and the `[rbp+1a4]`, `[rbp+4..7]` frame fields).
  bt45: right after SeQuerySigningPolicy, `[rbp+6]=0c` for userinit and 00 for fontdrvhost/dwm/LogonUI.
- Root cause: `SeQuerySigningPolicy` → `SepIsMinTCB` → `SepIsImageInMinTcbList(SeMsMinTCBList)`. **A hard-coded list in the 19041 kernel**
  (\Windows\System32\ prefix): smss, werfaultsecure, csrss, services, sppsvc, genvalobj, wininit (protection 0x61/0x62/0x52),
  lsass, **userinit**, winlogon, autochk (**level 0x0C**), securityhealthservice, sgrmbroker, SIHClient.
  So userinit.exe must carry a catalog signature at the Windows level. Also, the Win7 userinit was being patched by
  `compat\w7fwd\patchlist.txt` (dwmapi→dwmap7) → its hash is in no catalog → CipFindFileHash C000022D → C0000428.
- Fix (kernel/CI policy not bypassed): stage `N17h` → **19041 userinit.exe + userinitext.dll** (`ext-ms-win-session-userinit`
  delay import) + MUI; the userinit line in patchlist.txt is commented out. Children of userinit (Win7 explorer) are not on the MinTCB list → level 0.
- bt46: userinit.exe (19041) → **Win7 explorer.exe** started; at ~3.5 min under TCG **the Win7 Aero desktop, taskbar, Start button, Recycle Bin**
  are on screen (kdlogs\bt46b.png). A tray balloon says "Empty" (a minor issue to investigate).
- Note: in this run the AutoReboot=0 hive step was skipped (the Mount-VHD cmdlet is not on this host); it did not affect the test.
- Remaining: the tray "Empty" balloon; Win7 kernel drivers (TDI 0x3B, ~60 drivers).

### N17i — Taskbar flicker: user32 ordinal 2000 mismatch → endless desktop repaint (bt47–bt59)
- Symptom: at intervals the whole taskbar turns opaque black (alpha ignored), for anything from 1 frame to 15+ s.
  `tools\qmp_burst.py` measures it (taskbar crop mean ≈ (14,16,15) = black, ≈ (27,125,188) = translucent).
- Ruled out:
  - explorer blur/composition API calls (bt48/bt52: no calls during a flicker);
  - SWCA timing; the wlrmdr "Empty" balloon (a separate issue);
  - dwmapi/uxtheme ordinals (explorer UxTheme #86 = IsValidShakeWindow in both Win7 and 19041; shell32 #47 = DrawThemeBackgroundEx in both);
  - TDR / driver reset (bt55: 0 TDR calls during 5 black events);
  - a dwm restart (PID unchanged).
  → **Not a driver issue.** The msstyles content is static and both states have identical content (only alpha differs) → msstyles is not the primary cause.
- bt57–bt59 (gdbuser `ra` decoder): the explorer desktop listview (hwnd 100da) is in an **endless repaint loop**, ~7/s:
  listview paint → WM_PRINTCLIENT(0x318)/WM_ERASEBKGND to Progman (100d6) → `CDesktopBrowser::_WndProcBS` → SendMessage(DefView, 0x34)
  → `CDefView::WndProc+0x8c0` → `CDefView::_SetViewColors` → colour "changed" → `InvalidateRect(listview)` (shell32+33e25) → paint again.
- Root cause: inside `_SetViewColors`, Win7 shell32 imports **USER32 ordinal 2000** (`DesktopHasWatermarkText`, BOOL with no args; Win7 user32 NONAME @2000).
  Shell32's USER32 import goes to `user7w.dll` (N16t). `fwd.py` forwards every 19041 export at its own ordinal, and in 19041 **@2000 = `GetWindowProcessHandle(HWND, DWORD)`**.
  → It gets called with stale rcx/rdx and returns an unpredictable "watermark" answer → the listview colours (CLR_NONE ↔ solid) change on every call → endless invalidate.
  (A scan of the Win7 binaries in w7wp found the only user32/uxtheme ordinal mismatch is #2000.)
- Fix (compatibility layer): `compat\w7fwd\user7w.c` → `DesktopHasWatermarkText` @2000 NONAME = `W7DesktopHasWatermarkText` (returns FALSE;
  19041 has no such export, win32k draws the watermark itself). In `build.ps1`, user7w skip gets `'#2000'` → GetWindowProcessHandle
  is exported by name only (at a free ordinal, 2186). Rebuilt (vcvars needs vswhere: the `Microsoft Visual Studio\Installer` dir has to be on PATH).
  Restaged: `kdlogs\stage_n17i.txt`.
- **Not tested yet**: the boot + `qmp_burst` measurement after the fix. Expectations: the desktop repaint loop stops (bt59 pattern:
  no recurring `SetViewColors` calls) and, if the taskbar flicker came from this load, it stops too. If the flicker continues, next suspect:
  19041 aero.msstyles lacking the Win7 taskbar classes (the N16w uxthem7 mapping) / alpha handling.
- New tools: `tools\qmp_burst.py`, `tools\exprva.py`, gdbuser `ra`/`wca` decoders + `EARLY |= mods`.

#### N17i (continued) — Test results and the second cause (bt60–bt63)
- bt60/bt61 (ordinal 2000 fix only): `DesktopHasWatermarkText` returns a stable 0 now (trace `DHWT -> 0`) **but the desktop loop continues**.
  Detail: `_SetViewColors` calls `InvalidateRect` **on every call** (ebx = success of the IListView `+0x28` call); that is normal Win7 behaviour.
  The real problem is that `_SetViewColors` gets called on every paint.
- bt61 (probe `!label` mode added to gdbuser: mid-function/entry print, no return tracking): message 0x34 (wParam 6) is sent
  **inside the 19041 user32 `PaintDesktop` call** (between W7PaintDesktop entry and PaintDesktop return) by win32k to the shell window (Progman).
  Win7 `CDesktopBrowser::_WndProcBS` forwards 0x34 to DefView → `_SetViewColors` → InvalidateRect → repaint →
  `PaintDesktop` → 0x34 … the loop.
- Fix 2 (`compat\w7fwd\user7w.c`): `W7PaintDesktop` no longer calls the 19041 `PaintDesktop`; it fills the clip box itself with
  `GetSysColorBrush(COLOR_DESKTOP)`, then draws the wallpaper as before. (`PaintMonitor` does not send 0x34, so it is unchanged.)
- bt62 (300 s): `SetViewColors` 3 calls (only during startup), **0x34 never seen**, W7PaintDesktop 2 calls → **the desktop loop is gone**.
- Taskbar measurement (`qmp_burst`, 150 frames):

  | Run | Duration | Black frames |
  |---|---|---|
  | bt47–bt56, before the fix | 77 s | 5 black events |
  | bt61, ordinal fix only | 94 s | 0/150 |
  | bt63, both fixes | 105 s | 0/150 |

  In bt63 there were 3 distinct frames, all from the clock changing. kdlogs\bt63b_128.png: wallpaper, desktop and translucent taskbar are correct.
- **Conclusion:** the taskbar flicker came from neither the drivers nor the msstyles. It came from **the UI-drawing layer (Win7 shell32 ↔ 19041 user32/win32k
  contract)**: (1) the user32 NONAME ordinal 2000 mismatch, (2) 19041 PaintDesktop's 0x34 shell notification. The desktop
  repainting itself constantly broke DWM's composition of the taskbar from time to time, especially under slow TCG.
  (Under bt61, with only the ordinal fix, no black frames were seen in 94 s; the second fix removes the repaint load completely.)
- Remaining: the tray "Empty" balloon (wlrmdr); the Win7 kernel drivers.

#### N17j — Win7 look: Start menu / windows (Win7 aero.msstyles)
- User report (3 GB / 4 cores): Start menu does not open, windows do not look like Win7.
- Cause: the 19041 aero.msstyles does not have the Win7 shell classes. Class comparison (both PACKTHEM_VERSION 4):
  Win7 257 classes, 19041 329. Only in Win7: `StartMenuComposited::*`, `StartPanelComposited::StartPanelPriv`,
  `StartPanelCompositedBottom::StartPanelPriv`, `TaskBarComposited::*`, `TaskBar2*`, `TrayNotify*Composited::*`,
  `ShowDesktop::Button`, `AltTab`, `TopMatch*`, `StartMenuKeyBoard/Hover::TreeView`, `TaskBand2Composited::ScrollBar`.
  For Win7 explorer the Start menu panes get NULL theme handles and draw the classic/empty way.
- Attempt 1 (bt64, `-W7Theme`): the Win7 aero.msstyles as the system theme -> **black screen**, dwm.exe crash-loops
  (pid 1568 -> 968 ...), explorer never starts. 19041 udwm cannot work with the Win7 `DWMWindow` class (Win7 frame).
  Result: the system theme must stay 19041.
- Hybrid solution (static analysis of 19041 uxtheme, symbols + REA/Ghidra):
  - `#92 LoaderLoadTheme(hFile, hInst, path, color, size, &hShared, name, cch, &hNonShared, name, cch, pfnCreate, &hReuse, dpi, w, hc)`
    -> `CThemeLoader::LoadTheme`; `LoadThemeLibrary` only accepts PACKTHEM_VERSION==4 (Win7 = 4); with pfnCreate=NULL
    `CUxThemeFile::CreateFileW` creates two **anonymous** sections (nothing global changes, no signature bypass).
  - `CUxThemeFile` layout (ctor / OpenFromHandle / ValidateObj): `"thmfile"`, pShared, hShared, pNonShared, hNonShared, -1, `"end"`.
  - `#16 OpenThemeDataFromFile(pThemeFile, hwnd, classList, fNoProp)` -> a normal HTHEME bound to that file (all other APIs work).
  - `compat\w7fwd\uxthem7.c`: OpenThemeData / OpenThemeDataEx / OpenThemeDataForDpi first try the private Win7 file
    (`Windows\Resources\Themes\aero7\aero.msstyles`, loaded once per process), and fall back to the 19041 theme for missing classes.
    Off in logonui/dwm/winlogon/consent/csrss; if the file is missing the feature turns itself off.
  - `patchlist.txt`: shell32 (delay import) and Win7 comctl32 v6 also -> `UxTheme.dll=uxthem7.dll` (explorer/themeui/sethc already were).
  - `stage_w10k.ps1`: system theme 19041; the Win7 aero.msstyles + MUI to `Resources\Themes\aero7`.
- Expected limit: window frames are drawn by DWM (19041 udwm) from the system theme -> they stay Win10-style; Win7
  controls/Start menu/taskbar come from the Win7 theme. A Win7 frame needs separate work (udwm + Win7 DWMWindow).

### N17j — bt65 sonucu (2026-11-30)
- Hibrit çözüm çalışıyor: sistem teması 19041'de kaldı (DWM sağlam). Win7 aero.msstyles, uxthem7 üzerinden explorer, shell32 ve comctl32'ye özel olarak yükleniyor.
- Görev çubuğu artık Win7 görünümünde. Başlat menüsü Win7 düzeniyle açılıyor (`bt65_start2.png`, `bt65_start3.png`).
- Kalan sorunlar:
  - Başlat menüsünün sağ paneli beyaz; cam yok, çerçeve ve kapatma düğmesi eksik. Sebebi: Win7 explorer camı `DwmEnableBlurBehindWindow` ile istiyor, 19041 DWM bunu bulanıklık olarak çizmiyor.
  - Pencere çerçeveleri Win10 görünümünde, çünkü 19041 uDWM çiziyor.
- Planlanan düzeltme (ertelendi): explorer'ın dwmapi içe aktarmasını dwmap7'ye yönlendirmek ve BlurBehind çağrısını `SetWindowCompositionAttribute` accent bulanıklığına çevirmek.

## N18 — Win7 DWM portu: tam harita (2026-11-30)
Ayrıntılar `reports\dwmport\README.md` dosyasında, ham tablolar aynı klasörde. Araçlar: `tools\dwmmap.py`, `tools\dwmsys.py`, `tools\dwmproto.py`.

- **Engel (çözüldü):**
  - Sorun: dwmsys.py'nin ilk sürümü her servise "W32pServiceTable" adını veriyordu.
  - Sebep: Win7 x64 disk üstü servis tablosu `offset<<4` değil, 64-bit mutlak işaretçi tutuyor.
  - Çözüm: `dqs` ile okundu. Ayrıca belirsiz semboller nedeniyle yürüyüş adres bazlı yapıldı ve tail-`jmp` desteği eklendi.
- **Kullanıcı modu:** 143 servisten 19041'de eksik olan 12 tane:
  - DwmStart/StopRedirection,
  - 7×SfmDx*,
  - UpdateWindowTransform,
  - CheckDesktopByThreadId,
  - ValidateHandleSecure (gereksiz).

  Ayrıca gdi32 #1000–#1011 var; bunlar NtGdiHLSurf{Get,Set}Information üzerine ince sarmalayıcılar.
- **Kritik bulgu:** 19041 çekirdeği, DWM ile hâlâ Win7'deki aynı LPC protokolüyle konuşuyor (`DwmApiPort`, `DwmAsync*` / `DwmSync*`, SFMLOGICALSURFACE). `NtUserDwmKernelStartup`, aynı `zzzDwmStartRedirection`'ı çağırıyor. Ancak mesaj kimlikleri yeniden numaralanmış ve yükler büyümüş; örneğin ChildCreate Win7'de 0x40000010 / 0x5C bayt, 19041'de 0x40000011 / 0x98 bayt. 83 rutinden 33'ü iki tarafta ortak, 10'u yalnız Win7'de, 40'ı yalnız 19041'de.
- **D3D:** dwmcore yalnızca genel D3D10.1/DXGI ve 6 D3DKMT çağrısı kullanıyor; hepsi 19041'de var. Win7 dxgi/d3d10 taşınmayacak.
- **Kimlik:** 19041 dwminit, dwm.exe'yi DWM-n hesabıyla başlatıyor; çekirdek `CheckDwmProcessSecurityIdentifier` ve `g_pepDwm` ile denetliyor.
- **Tasarım:**
  - user7dwm.dll
  - gdi7dwm.dll
  - dwmtr7.dll: dwmredir vekili; `DwmRedirectionManagerDispatchMessage` üzerinde protokol çevirisi yapar.
  - dwmlnch.exe: yedek olarak 19041 dwm'yi başlatabilen başlatıcı.
  - Aşamalar: Faz A bağlantı ve log, Faz B çeviri, Faz C D3D, büyüteç ve Flip3D.

### N18 Faz A — ilk deneme (dwm7a, 2026-11-30)

**Ne yapıldı**
- `compat\w7fwd`:
  - `user7w.c`: DwmStartRedirection → DwmKernelStartup, DwmStopRedirection → DwmKernelShutdown, CheckDesktopByThreadId, UpdateWindowTransform ve 7×SfmDx* saplamaları (log öneki `DWM7U:`).
  - `gdi7w.c`: #1011 NtGdiSfmGetNotificationTokens → 0 (log öneki `DWM7G:`).
  - `dwmtrans.c`: dwmredir vekili; şimdilik yalnızca protokol kaydı tutuyor (log öneki `DWMTR7:`).
  - `dwmlnch.c`: System32\dwm.exe başlatıcısı. Önce Win7 DWM'i çalıştırıyor; 60 sn içinde ölürse 19041 DWM'e geçiyor (log öneki `DWMLNCH:`).
- `stage_w10k.ps1 -Dwm7`:
  - `_scratch\w7dwm`'deki Win7 dwm.exe/dwmcore/dwmredir/uDWM/dwmapi dosyaları `Windows\dwm7`'ye kondu. Import'ları patch_import ile yönlendirildi: USER32 → user7w, GDI32 → gdi7w; dwm.exe ve uDWM'de ayrıca dwmredir → dwmtrans.
  - 19041 dwm.exe `Windows\dwm10`'a, dwmlnch `System32\dwm.exe`'ye kondu.
- impgap (statik ve gecikmeli): Win7 DWM yığınının 19041'de çözülemeyen tüm statik import'ları user7w kapsamında. Kalan tek açık gecikmeli import'lar: COMCTL32 #345 ve #381.
- Test: `stage_w10k.ps1 -Ntdll10 -Dwm7 -Debug`, ardından `qrun -KdPipe` ve `kd.ps1` (`kdlogs\dwm7a.txt`).

**Sonuç**
- `DWMLNCH: Win7 DWM exited early code=d0000022` = HRESULT_FROM_NT(STATUS_ACCESS_DENIED).
- Hiç `DWM7U:` veya `DWMTR7:` satırı yok, yani çökme DwmStartRedirection'dan önce.
- Ardından 19041 DWM (`dwm10`) başladı, ama 2 dk içinde ekran siyah kaldı (yalnızca imleç görünüyor; `kdlogs\dwm7a_desk2.png`).

**Engel 1: Win7 dwm.exe UxSms'e bağımlı (cdb)**
- Çağrı zinciri: `WinMain` → `CDwmAppHost::Initialize` → `InitializeSessionPort`. Burada:
  - `CSessionPort::InitializePort` (`Dwm-%04X-ApiPort-%04X`),
  - ardından `CPortClient::ConnectWithName(L"\UxSmsApiPort")`,
  - ardından `SendComplexSyncRequest` (SESSION_INIT).
- Win7'de UxSms servisi (uxsms.dll, LocalSystem) dwm.exe'yi **kendisi başlatır**. `CSessionAnchor::IsPrivilegedLpcClient(pid)` şu kontrolleri yapar:
  - Oturum çapası yoksa `D0000225` döner.
  - İstemci PID'i çapadaki dwm PID'ine eşit mi, ya da istemcinin ebeveyn PID'i (PROCESS_BASIC_INFORMATION.InheritedFromUniqueProcessId) bu PID mi?
- `LpcRequestSessionInit` istemciyi OpenProcess ile açıp DuplicateHandle yapar.
- 19041'de dwm'i dwminit (winlogon) başlatıyor. UxSms bu oturum için çapa kurmamış; ayrıca DWM-n hesabının sürecine erişemiyor. Sonuç: erişim reddi.
- `d0000022`'nin bağlanma aşamasında mı (port DACL) yoksa LpcRequestSessionInit'teki OpenProcess'te mi doğduğu henüz ölçülmedi.

**Engel 2: başlatıcının arkasındaki 19041 DWM ekran vermedi**
- dwm10 süreci çalışıyor (çıkış kaydı yok), ama masaüstü/LogonUI görünmedi.
- Şüphe: dwminit/LSM, DWM'i başlattığı PID ile tanıyor (başlatıcı PID'i ≠ gerçek dwm PID'i). Ya da çocuk süreç job'da olduğu için etkileniyor.
- Doğrulanmadı (`-Debug` açılışı daha yavaş da olabilir).
- Geçici çözüm: `HKLM\SOFTWARE\dwm7 Enable=0` yetmez, çünkü başlatıcı yine araya giriyor. Taban kurulum `-Dwm7` olmadan staging yapılınca değişmeden kalıyor.

**Sonraki adım (Faz A.2)**
- Başlatıcı yerine şu iki yaklaşımdan biri:
  - (a) Win7 dwm.exe'nin ntdll import'unu bir shim'e yönlendirmek. Shim, `\UxSmsApiPort` bağlantısını ve SESSION_INIT yanıtını süreç içinde taklit eder; böylece UxSms gerekmez.
  - (b) dwminit'in başlattığı süreci Win7 dwm.exe'nin kendisi yapmak (System32\dwm.exe = yamalı Win7 dwm). Bunun bedeli: 19041 yedeği olmaz.
- Önce SESSION_INIT yapısını (`CSessionPort::SetSessionInitInfo`, uxsms `ProcessSessionInit`) çıkarmak gerekiyor.

## N18 Faz A.2 — süreç içi UxSms (uxsm7.dll), 2026-11-30

**Ne yapıldı**
- `compat\w7fwd\uxsm7.c` → `uxsm7.dll`. Win7 dwm.exe'nin `ntdll.dll` import'u staging'de `uxsm7.dll`'e çevrildi (aynı uzunluk). dwm'in 41 ntdll import'unun 36'sı doğrudan 19041 ntdll'e forward. Değiştirilenler:
  - `NtConnectPort(L"\UxSmsApiPort")`: gerçek port yok; isimsiz bir event tutamacı sahte port olarak döner.
  - `NtRequestWaitReplyPort` cmd 1 (SESSION_INIT): yanıt `{0, ebeveyn pid, ebeveyn sürecin SYNCHRONIZE tutamacı}` (ebeveyn = dwmlnch; dwminit dwm'i öldürünce dwmlnch ölür, `TerminateIfOrphaned` tetiklenir). Diğer sync komutlar E_NOTIMPL, async olanlar düşürülüyor (loglanıyor).
  - `NtClose`: sahte port tutamacını temizler.
  - `NtReplyWaitReceivePort`: dwm'in kendi portlarına gelen ilk 40 mesajı loglar (tanı).
  - Tanı thread'i: SESSION_INIT sonrası 5/20/45/90 s'de dwm global'lerini okuyup kd'ye yazar (yalnızca okuma; dwm.exe TimeDateStamp 4a5bc541 = 6.1.7600 kontrolü).
- uxsms analizi: uxsms dwm'in ApiPort'una yalnızca sonlandırmak için bağlanıyor (`EnsureSessionPortConnection` tek çağıranı `TerminateSessionProcess`). Kompozisyonu UxSms başlatmıyor.

**Sonuç (dwm7c / dwm7d, `kdlogs\dwm7d.txt`)**
- D0000022 çözüldü: Win7 dwm.exe ayakta kalıyor (`DWMLNCH: Win7 DWM alive after 60 s`).
- `rcv ... cmd=40000039` (NotifyPolicyChange → ProcessModeChange) ve `cmd=4000002f` (len 16) geliyor; ikisi de dwm'in kendisinden. **win32k'dan hiç mesaj yok.**
- Tanı: `proto=0 themed=1 prefs=3 pol=0 enByPol=1 rtFail=0 remote=0 ... shouldEn=0` (90 s boyunca değişmedi).
  - Tema (OpenThemeData "DWMWindow") 19041 uxtheme ile **başarılı**, politika kompozisyona **izin veriyor**.
  - `CRedirectionState+0x18A` (= `ShouldEnableComposition` sonucu) = 0. ProcessInput(0) → HandlePolicyOrModeChange → ShouldEnableComposition yolu çalıştı.
- Ekran siyah, yalnızca imleç (`kdlogs\dwm7d_2.png`).

**Engel 3: Win7 DWM grafik yeteneğini reddediyor**
- `ShouldEnableComposition` statik analiz: enByPol=1 iken 0 dönmesinin tek yolu `GetGraphicsCapabilities` (0x1d50, dwmcore/MIL kanalı üzerinden D3D yetenek değerlendirmesi) başarısızlığı. Ardından `NotifyOnDisqualification` → büyük olasılıkla gördüğümüz 0x4000002F.
- QEMU std VGA + 19041 Microsoft Basic Display/Render: Win7 dwmcore WARP'a düşmez; donanım D3D9 (WDDM) ister. Hangi alanın düştüğü (sürücü modeli, PS sürümü, bellek, mod listesi) henüz ölçülmedi.
- Not (Faz B): 19041 `NtUserRegisterSessionPort` tek argümanlı, `xxxDwmProcessStartup` → `SetDwmApiPort` yapıyor. Win7 dwm'in beklediği kernel-mode 0x40000032 (protocol change, DataLength 8) mesajını göndermiyor; ama `s_protocolType` başlangıçta 0 (konsol) olduğu için şu an engel değil.

**Sonraki adım**
- (1) `GetGraphicsCapabilities` çıktı yapısını (GraphicsCapabilities, `VerifyGraphicsCapabilities` / `VerifyDisplayModesViaMIL` / `DoAssessment`) loglayıp hangi kontrolün düştüğünü ölçmek.
- (2) Düşen kontrol yazılımsal ise (ör. WDDM sürüm/sürücü adı) dwmcore'un D3D import katmanında (Faz C) uyumluluk eklemek. Donanım D3D9 gerçekten yoksa Win7 DWM bu VM'de (std VGA) kompozisyon yapamaz; o durumda 19041 DWM yedeğine (Engel 2) dönmek gerekiyor.

## N18 Faz A.3 — grafik yeteneği reddinin ölçümü (dwm7e/f/g), 2026-11-30

**Ölçüm yöntemi** (hepsi salt okuma, `uxsm7.dll` tanı thread'i + `user7w` logu):
- `CRedirectionState` (dwm RVA 0x1a3b0): +0x18C GraphicsCapabilities (0x2C bayt), +0x1B4 red olay kodu, +0x1B8 önbellek, +0x1B9 nitelikli.
- dwmcore 6.1.7601 (4ce7c62d) hata halkası: `g_nCurrentStackCaptureIndex` RVA d9040, `g_StackCaptureFrames` RVA dfac0 (256 × {hr, tid, satır, 3 dönüş adresi}).
- `user7w!EnumDisplayDevicesW` sarmalayıcı (yalnızca `\dwm7\` sürecinde): gerçek StateFlags'i loglar.

**Bulgular**
- Red kodu **0x4000232F**, ekran 1024x768, 1 aygıt (`caps: 0 400 300 0 0 1 c0000`).
- `VerifyGraphicsCapabilities` = GDI kontrolü → MIL kontrolü → WinSAT değerlendirmesi:
  - GDI (`VerifyDisplayModesViaGDI`): bağlı aygıt REMOTE/MIRRORING olmamalı, 32 bpp, frekans > 10, konsolda StateFlags 0x800000.
  - 19041 bayrakları `00900005`; 0x800000 zaten var → **GDI geçiyor**. İlk tahminim yanlıştı; sarmalayıcı bayrağı değiştirmiyor, sadece logluyor.
  - MIL (`VerifyDisplayModesViaMIL`): dwmcore'un yetenek mesajında (tip 4) +0x14 = 0 → 0x4000232F. Bu alan `CDisplay+0x300`; yalnızca `CD3DDeviceTable::GetDeviceCapsForAdapter` başarılı olunca 1 yapılıyor.
- dwmcore hata halkası (3 kayıt, aynı thread):
  1. `CD3DDeviceTable::CreateD3DDevice` satır 381 (0x17D), hr **0x8898008D**
  2. `CreateAdapterDevicePair` satır 154
  3. `GetDeviceCapsForAdapter` satır 80 ← `CDisplay::ReadGraphicsAccelerationCaps` ← `CDisplaySet::ReadGraphicsAccelerationCaps`
- `CreateD3DDevice` FL 10.1 / 10.0 / 9.3 / 9.2 / 9.1 için sırayla `D3D10CreateDevice1(adapter, HARDWARE, NULL, 0x99, FL, SDK 0x20)` deniyor (üst sınır `CheckForBadDx10Drivers`'tan).
- Her deneme E_NOINTERFACE (0x80004002) ya da DXGI_ERROR_UNSUPPORTED (0x887A0004) döndü: bu ikisi sessizce atlanıyor, başka bir hata olsaydı satır 0x174 kaydı olurdu. Sonunda 0x8898008D "donanım D3D aygıtı yok" dönüyor.

**Engel 3 (kesinleşti)**
- Win7 dwmcore, 19041 DXGI'nin verdiği bağdaştırıcıda (QEMU std VGA → Microsoft Basic Display/Render) **hiçbir D3D10.1 HARDWARE aygıtı oluşturamıyor**. Bu yüzden "hızlandırma yok" → 0x4000232F → kompozisyon yok → siyah ekran.
- Belirsiz: hatanın kaynağı ne? Olasılıklar:
  - (a) Basic Render bağdaştırıcısının D3D10.1 HARDWARE'ı reddetmesi;
  - (b) Win7 dwmcore'un `CDXGIEnumeration`'ının 19041 dxgi'den aldığı bağdaştırıcının d3d10_1 tarafından beklenen arayüzü vermemesi (E_NOINTERFACE bunu düşündürüyor);
  - (c) bayrak 0x99'un (SINGLETHREADED | PREVENT_INTERNAL_THREADING | ALLOW_NULL_FROM_MAP | 0x80) reddedilmesi.

**Sonraki adım (Faz C girişi)**
- dwmcore'un `d3d10_1.dll` import'unu loglayan bir vekil DLL'e çevirip her FL denemesinin HRESULT'unu, bağdaştırıcı açıklamasını (`IDXGIAdapter::GetDesc`) ve bayrakları ölçmek.
- (b)/(c) çıkarsa vekilde düzeltilebilir. (a) çıkarsa: Win7 dwmcore'a WARP (D3D10_DRIVER_TYPE_WARP) aygıtı vermek ya da sanal GPU (virtio-gpu/QXL WDDM) gerekecek.

### N18 Faz A.3b — d3d10_1 vekili ile ölçüm (dwm7h), 2026-11-30
- **Yeni katman:** `compat\w7fwd\d3dlog7.c` → `d3dlog7.dll`.
  - Win7 dwmcore'un tek d3d10_1 import'u (`D3D10CreateDevice1`) `patch_import.py` ile `d3d10_1.dll` → `d3dlog7.dll` olarak yeniden adlandırıldı (aynı uzunluk).
  - Vekil, çağrıyı System32'deki d3d10_1'e değiştirmeden iletiyor. Argümanları, HRESULT'u ve bağdaştırıcıyı (`GetDesc`, `CheckInterfaceSupport`) logluyor.
  - Hata olunca tanı amaçlı ek denemeler yapıyor (flags=0, BGRA, NULL bağdaştırıcı, WARP). Bu denemelerin aygıtları hemen bırakılıyor.
- **Ölçüm:**
  - Bağdaştırıcı: `Microsoft Basic Render Driver` ven=1414 dev=008c, paylaşımlı bellek 1.5 GB.
  - `CheckInterfaceSupport(ID3D10Device)` = S_OK, UMD 10.0.19041.546. Bağdaştırıcı tarafı sağlam.
  - `D3D10CreateDevice1(HARDWARE, flags=0x99, FL 10.1, SDK 0x20)` → **0x80004001 E_NOTIMPL**.
  - flags=0, BGRA, NULL bağdaştırıcı ve **WARP** denemelerinin hepsi de 80004001.
  - dwmcore E_NOTIMPL'de sonraki seviyeyi denemiyor; doğrudan 8898008D dönüyor.
  - Önceki çıkarım (E_NOINTERFACE/UNSUPPORTED) yanlıştı.
- **Kök neden (statik doğrulandı):**
  - System32'de Win7 `d3d10_1.dll` (6.1.7600) ve `d3d10_1core.dll` (6.1.7601) kalmış. Win7 d3d10_1core aygıtı `dxgi!DXGID3D10CreateDevice`, `DXGID3D10CreateLayeredDevice` ve `DXGID3D10RegisterLayers` üzerinden oluşturuyor.
  - 19041 dxgi'de bu üç dışa aktarım `mov eax,80004001; ret` koçanı. `DXGID3D10GetLayeredDeviceSize` ise 0 dönüyor.
  - 19041'in d3d10 ailesi bunun yerine d3d11 üzerinde çalışıyor.
  - Sonuç: Win7 d3d10/d3d10_1 bu sistemde hiçbir süreçte aygıt oluşturamıyor. Yalnızca DWM değil, Win7 D3D10 uygulamaları da etkileniyor.
- **Düzeltme:** `stage_w10k.ps1` Usr10 listesine 19041 `d3d10.dll`, `d3d10core.dll`, `d3d10_1.dll` ve `d3d10_1core.dll` eklendi. Win7 dışa aktarımlarının hepsi 19041 sürümlerinde de var (kontrol edildi).
- **Doğrulama (dwm7i):**
  - `D3D10CreateDevice1(HARDWARE, 0x99, FL 10.1)` → **S_OK**; aygıt ilk denemede oluştu.
  - dwmcore hata halkası boş (index=255, hiç hata yok).
  - Yetenek mesajı artık `1 400 300 2000 2000 1 c0000`, `qual=1`. **MIL kontrolü geçiyor; Engel 3 çözüldü.**
- **Engel 4 (yeni):** red kodu **0x40002338**, `VerifyGraphicsAssesment`. Statik inceleme:
  - `dwm!CDwmAppHost::DoAssessment` → Win7 `dwmapi!DwmpGetAssessment` (gecikmeli import) → `Assessor::GetAssessmentInternal`.
  - Bu bir WinSAT dosya okuması değil, bir **hesap modeli**: `CheckVideoMemory`, `CheckSystemMemory`, `EvaluateCompositionAssessment`; sabitler `c_gpuBudget`, `c_targetFramesPerSecond`, `c_assumedAspectRatio`.
  - Şüphe: Basic Render özel VRAM'i 0 bildiriyor (paylaşımlı 1.5 GB), bu yüzden `CheckVideoMemory` reddediyor olabilir.
  - Sonraki ölçüm: `DWM_ASSESSMENT_INPUT` girdisini ve hangi `Check*` fonksiyonunun false döndüğünü loglamak. dwm.exe'nin `dwmapi` import'u zaten patch_import ile değiştirilebilir.

### N18 Faz A.3c — Assessor reddi 0x40002338 (dwm7i/j), 2026-11-30
- **Statik inceleme:**
  - `dwm!CDwmAppHost::VerifyGraphicsAssesment` → `DoAssessment(c[5] monitör, c[2] yükseklik, c[1] genişlik, c[6] piksel, c[7], c[8])` → Win7 `dwmapi!DwmpGetAssessment` → `Assessor::GetAssessmentInternal` / `EvaluateCompositionAssessment`.
  - GPU modeli: `(a·x²+b·x+c) · 4 katman · 30 fps / (c[7]/1000 · 2²⁰) ≤ 0.65` (`c_gpuBudget`). 4:3 ekranda x = genişlik, aksi halde √(g·y·4/3). Polinom indeksi = (monitör>1 ? 2 : 0) | karışım.
  - `CheckVideoMemory`: `c[8]` bayt ≥ (piksel·3 + karışım·2·g·y)·4 ≈ 16 MB (1024x768).
  - `CheckSystemMemory`: fiziksel bellek > 512 MB.
- **Kök neden:** c[7]/c[8] dwmcore yetenek mesajının +0x34/+0x38 alanları. Kaynakları `dwmcore!CComposition::Channel_RequestTier` → `RegGetHKLMDword(HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\WinSAT, VideoMemoryBandwidth / VideoMemorySize)`.
  - Bunları Win7'de OOBE'deki WinSAT çalışması yazıyor; bu imajda yok. 0/0 → sonsuz maliyet → 0x40002338.
- **Düzeltme:** `stage_w10k.ps1` (yalnızca `-Dwm7`) SOFTWARE hive'ına `VideoMemoryBandwidth=1000000` ve `VideoMemorySize=268435456` (256 MB) yazıyor.
  - Bunlar beyan edilen değerler, ölçülmüş değil: Basic Render bir CPU rasterlayıcı.
  - Eşik 1024x768'de ~362000, 1080p'de ~674000.
- **dwm7j:**
  - Bu ölçümün sonucu: `caps: 1 400 300 2000 2000 1 c0000 f4240 10000000 1`, `qual=1`, **reason=0**, `assess=2`, **shouldEn=1**, `res=1`.
  - dwmcore hata halkası boş. **Grafik nitelik zinciri (GDI → MIL → Assessor) tamamen geçiyor.**
- **Kalan engel (Faz B):**
  - `CRedirectionState state=0`, `chan=0`, `s_protocolType=0`; ekran hâlâ siyah + imleç (`kdlogs\dwm7j.png`).
  - Win7 dwm, yönlendirmeyi kernel'den (win32k) gelen protokol değişimi datagramı 0x40000032 (yalnızca kernel modu, len 8) ile başlatıyor.
  - 19041 win32k bu Win7 portuna böyle bir mesaj göndermiyor. Gelen tek mesajlar dwm'nin kendi 0x40000039'u ve 0x4000002F.
  - Sonraki iş:
    - 0x40000032'nin ne zaman ve hangi içerikle geldiğini Win7 win32k'den çıkarmak;
    - dwm'nin `\Sessions\n\...` portuna kullanıcı modundan eşdeğer bir uyarı vermenin yolunu (uxsm7 içinde) ya da 19041 `DwmStartRedirection` eşleşmesini tasarlamak.

### N18 Faz B — Yönlendirme neden başlamıyor (dwm7k..n, 2026-12-01)
- **0x40000032 engel değil.** Konsolda `s_protocolType` zaten 0; `HandleProtocolChange` yalnız değer değişince iş yapıyor.
  `ProcessModeChange` → `SwitchRedirectionState(..., 0)` mesaj göndermeden doğrudan `ProcessInput(0)` → `HandlePolicyOrModeChange`
  → `StartTransport` → `StartRedirection` → `StartDesktopComposition` zincirini çağırıyor.
- **dwm halkası boş olsa da hata var:** `MilInstrumentationCheckHR(5, beklenenListe, ...)` listedeki ("beklenen") HRESULT'ları
  halkaya yazmıyor. `StartDesktopComposition`'daki uDWM #101 çağrısının listesi {0x80070032, 0x88980701}.
- **Ölçüm araçları:**
  - `dwmtrans.c` artık `DwmInitializeTransport`, `DwmShutdownTransport`, `DwmVersionCheck`, `DwmRedirectionManager{Initialize,
    LockMemoryAllocations,Shutdown,EnableMMCSS}` için geçişli loglayıcılar içeriyor ("DWMTR7:").
  - `uxsm7.c` lisans değerlerini (`SLGetWindowsInformationDWORD` / `NtQueryLicenseValue`) ve uDWM hata halkasını
    (indeks RVA 0x4a3e4, kayıtlar RVA 0x4a500; uDWM beklenen HRESULT'ları da yazıyor) döküyor.
- **dwm7m sonucu:**
  - `DwmVersionCheck`, `DwmInitializeTransport` ve `DwmRedirectionManagerInitialize` hepsi S_OK.
  - `...-Core-CompositionAllowed` = 1 (Win7 ProductPolicy blob'u 19041 çekirdeğinde de okunuyor). Lisans engeli yok.
- **dwm7n — kök neden (uDWM halkası + cdb sembolleri):**
  - Hata: `0x80070490` (ERROR_NOT_FOUND).
  - Çağrı zinciri: `CDesktopManager::Initialize → UpdateSettings → LoadTheme → CTopLevelWindow::EnsureImages →
    CreateBitmapsFromAtlasImageStrip`, satır 683.
  - Başarılı adım: `GetThemeRect(TMT_ATLASRECT=8002)`.
  - Başarısız adım: `GetThemeMargins(..., TMT_SIZINGMARGINS=3601)` → bulunamadı.
  - Neden: Win7 uDWM, `DWMWindow` sınıfını **sistem temasından (19041 aero.msstyles)** açıyor. Win10 atlasının parça/özellik
    düzeni Win7'ninkinden farklı.
  - Sonuç: uDWM #101 başarısız oluyor; dwm `StopDesktopComposition` → `StopTransport` ile state=0'a dönüyor.
- **Düzeltme (uyumluluk katmanı, imza atlatma yok):**
  - `stage_w10k.ps1`: Win7 `uDWM.dll` için `UxTheme.dll=uxthem7.dll`.
  - `uxthem7.c`: `\dwm7\` altındaki dwm için özel Win7 aero.msstyles yüklemesi açık. Diğer dwm/logonui/winlogon süreçlerinde
    kapalı kalıyor.
  - Yeni `GetCurrentThemeName` sarmalayıcısı (yalnız `\dwm7\` sürecinde) aero7 yolunu döndürüyor. Gerekçe: uDWM `LoadTheme`
    bu dosyayı datafile olarak yükleyip `GetThemeStream(TMT_ATLASIMAGE)` için hInst olarak veriyor; akış ofsetleri aynı dosyaya
    ait olmalı.
- **dwm7o sonucu:**
  - uDWM artık uxthem7'den geçiyor.
  - Ama Win7 aero.msstyles özel yüklemesi `LoaderLoadTheme` → `0x80070715` (ERROR_RESOURCE_TYPE_NOT_FOUND) ile başarısız; uDWM 19041 temasına düşüp aynı satır-683 hatasını veriyor.
  - Host'ta (26100 ve 19041 uxtheme, tr-TR UI) aynı hata yeniden üretildi; dil/MUI sorunu değil.
- **Neden (REA, 19041 uxtheme `FUN_171b5528c`):**
  - 19041 tema yükleyicisi `GetPtrToResource(hInst, "AMAP", "AMAP")` (Win8+ animasyon haritası) arıyor ve hatayı yukarı iletiyor.
  - Win7 aero.msstyles'ta AMAP yok. Kaynak türleri: BCMAP CMAP IMAGE MINCOLORDEPTH MUI PACKTHEM_VERSION RMAP STREAM VARIANT VMAP.
  - Sonuç: **19041 uxtheme Win7 msstyles'ı hiçbir yoldan (servis ya da özel yükleme) yükleyemiyor.**
  - Not: N17j "hibrit" özel yüklemesi de bu yüzden muhtemelen hiç devreye girmedi. Kayıtlı bir başarı satırı ("private load hr=0") bulunamadı; görünen Win7 görünüm başka düzeltmelerden geliyor olabilir. Doğrulanmadı.
- **dwm7p (`-W7Theme`, kullanıcı önerisi — orijinal Win7 aero.msstyles sistem teması):**
  - dwm `themed=0` görüyor (`OpenThemeData("DWMWindow")` sistem temasında başarısız). Kompozisyon değerlendirmesine bile girmiyor.
  - Bu, 19041 tema servisinin de dosyayı yükleyemediğini doğruluyor. bt64'teki siyah ekranın da asıl nedeni muhtemelen bu.
  - Win7 dwm 60 s ayakta kaldı (çökme yok).
- **Önerilen sonraki adım:**
  - Yalnız Win7 DWM sürecinde uDWM'nin tema çağrılarını **Win7 uxtheme.dll**'nin özel bir kopyasına yönlendirmek: import yeniden adlandırma + tema dosyası açma.
  - Win7 uxtheme Win7 msstyles'ı kendi biçimiyle okuyor ve imzayı Microsoft anahtarıyla doğruluyor (CryptVerifySignatureW). İmza atlatma yok.
  - Yapılması gereken: Win7 uxtheme'in istemci tarafındaki tema bölümü bağımlılığını ve `OpenThemeFile` yolunu REA ile çıkarmak.

## N18 Faz B — Win7 uxtheme kopyası ile uDWM teması (dwm7q, 2026-12-01)

**Engel (dwm7n-p):** Win7 uDWM `CTopLevelWindow::EnsureImages` DWMWindow sınıfında parça başına TMT_SIZINGMARGINS istiyor. 19041 uxtheme Win7 aero.msstyles'ı yükleyemiyor (AMAP kaynağı yok → 0x80070715); 19041 DWMWindow'da Win7 parça kimlikleri yok (0x80070490).

**Çözüm — `compat\w7fwd\uxtdwm7.c` (uxtdwm7.dll):**
- uDWM'nin `UxTheme.dll` importu → `uxtdwm7.dll` (aynı uzunlukta ad, yalnızca import tablosu yönlendirmesi).
- uDWM'nin kullandığı 8 fonksiyon, orijinal ve değiştirilmemiş Win7 uxtheme kopyasından (`dwm7\w7uxthm.dll`) sunuluyor:
  - `#2 OpenThemeFile(aero7\aero.msstyles)`
  - `#16 OpenThemeDataFromFile`
  - GetThemeInt/Color/Stream/Margins/Rect, CloseThemeData
  - GetCurrentThemeName açılan dosyanın yolunu döndürüyor.
- **Neden port emülasyonu:** Win7 `CThemeServices::LoadTheme` önce `ConnectedToService()` (NtConnectPort `\ThemeApiPort`) ister, yoksa hemen başarısız olur. Dosyayı kendisi işler, sonra bölümü (section) Win7 tema servisine API 7 ile gönderir:
  - İstek: req+0x60 = section.
  - Yanıt: +0x28 status, +0x30 HRESULT, +0x38 section handle.
- 19041'de bu servis yok. Bu yüzden kopyanın ntdll IAT'sindeki iki giriş (NtConnectPort, NtRequestWaitReplyPort) yalnızca bu süreçte, bellekte uxtdwm7'ye yönlendiriliyor:
  - API 7, istemcinin oluşturduğu bölümün DuplicateHandle kopyasıyla yanıtlanıyor.
  - Diğer portlar değişmeden ntdll'e gidiyor.
- msstyles imza doğrulaması (`CThemeSignature::Verify`) olduğu gibi çalışıyor.
- `g_fUxthemeInitialized` DllMain → GlobalsStartup içinde kendiliğinden ayarlanıyor.
- **Host doğrulaması (26100):** OpenThemeFile=S_OK, DWMWindow parça 1..11,16,33,35-39 için SIZINGMARGINS geldi.
- **Stage:** `w7uxthm.dll` = `_scratch\w7dwm\uxtheme.dll`, değiştirilmeden kopyalandı.

**Sonuç (kdlogs\dwm7q.txt):**
- `UXTDWM7: \ThemeApiPort connect emulated` → `LoadTheme -> section dup=1` → `Win7 OpenThemeFile hr=00000000 aero7=1` → `OpenThemeData(0) -> 10000`.
- `DwmRedirectionManagerLockMemoryAllocations -> 0` → `DwmStartRedirection -> DwmKernelStartup=1`.
- **uDWM #101 artık başarılı. Yönlendirme başladı (Faz B hedefi).** uDWM ve dwmcore halkaları boş, dwm ayakta, 19041'e geri dönüş yok.

**Yeni engel — Faz C (çekirdek ↔ Win7 dwmredir protokolü):**
- 19041 win32k mesaj göndermeye başladı (UxSmsApiPort, type 8003).
- **Başarılı:** 4000002f, 40000022, 4000000e, 40000005, 40000023, 40000003.
- **0x80070018 (ERROR_BAD_LENGTH):**

  | cmd | len |
  |---|---|
  | 40000011 | 112 |
  | 40000015 | 64 |
  | 40000012 | 32 |
  | 40000002 | — |
  | 40000006 | — |
  | 40000016 | — |

- **0x80004001 (desteklenmiyor):** 40000035, 4000000d, 40000052, 40000081.
- Bunlar pencere yönlendirme bildirimleri (oluştur/güncelle). 19041 yapı boyutları Win7 dwmredir'in beklediğinden farklı.
- **Sonraki adım:** her cmd için 19041 ve Win7 yapı düzenini çıkarmak (19041 dwmredir/dwm ile Win7 dwmredir), sonra dwmtrans'ta bu mesajları Win7 düzenine çevirmek.

## N18 Faz C — 19041 çekirdek → Win7 dwmredir mesaj çevirisi (dwm7r, 2026-12-01)

**Kaynak (iki dağıtıcı yan yana, REA + sembol):**
- 19041 dwmredir `CWindowManager::ProcessKernelOnlyAsyncLpc` ↔ Win7 dwmredir `DwmProcessKernelOnlyAsyncMessage` / `CWin32Redirection::*`.
- Offsetler, PORT_MESSAGE+0x28'deki komut DWORD'üne göredir.

| 19041 cmd/uzunluk | Win7 cmd/uzunluk | Dönüşüm |
|---|---|---|
| 02 CreateSprite 0xb4 | 02 0x54 | +0x28'e kadar aynı; S+20/S+24 aynı; Win7 S+28 bool ← 19041 S+2c |
| 06 UpdateSprite 0xc4 | 06 0x5c | +4..+3c aynı; +3c ← +9c (0xc); +48 ← +a8 (yüzey); +50/54/58 ← +b0/b4/b8 (fmt, cx, cy) |
| 11 ChildCreate 0x70 | 10 0x34 | +4..+30 aynı, +30 bayrağı = 0 |
| 12 ChildLink 0x20 | 11 0x1c | +1c (ek alan) atılır |
| 13 / 14 / 15 / 16 | 12 / 13 / 14 / 15 | yalnızca numara (Unlink, Destroy, RectsChange→MoveSize, Style) |
| 35 Owner, 3a DxBindSwapChain | 37, 3f | yalnızca numara |
| 03 / 04 / 05 / 07 / 0c | aynı | — |

- Bir Win7 komutuyla çakışan, yalnız 19041'de olan kimlikler (10, 29, 34, 38, 3f, 43-45) S_OK ile atlanıyor.
- Uygulama: `compat\w7fwd\dwmtrans.c` `xlate()`. Çeviri yerinde yapılıyor (Win7 biçimi hep daha kısa) ve yalnızca çekirdekten gelen (Type & 0x8000) 0x4… komutlarına uygulanıyor.

**Sonuç (kdlogs\dwm7r.txt):**
- Çevrilen 02, 06, 11, 12, 13(→12), 15, 16, 35 mesajlarının hepsi Win7 dwmredir'den `hr=0` döndü; 0x80070018 tamamen kalktı.
- Yalnızca 0d, 52 (DPI), 81 (VisRgn) E_NOTIMPL veriyor; bunlar zararsız.
- UpdateSprite yüzeyleri:
  - `surf=0x1205b9 23x24` (imleç boyutu)
  - `surf=0x1205ba 1024x768` (masaüstü)
  - `fmt=1`
- dwmcore: tek hata `0x800705AD` line 313. uDWM halkası boş.
- Ekran (kdlogs\dwm7r.png): **siyah, yalnızca imleç var.** Kompozisyon açık ama pencere yüzeyleri çizilmiyor.

**Sonraki engel — yüzey modeli:** 19041 win32k'nin UpdateSprite'ta verdiği yönlendirme yüzeyi tutamacının (+a8) Win7 dwmcore'un açabildiği türden olup olmadığı belirsiz (Win7: paylaşımlı DX yüzeyi; 19041: muhtemelen bileşim yüzeyi / CompositionSurface).
- İlk adım: dwmcore 0x800705AD line 313'ün hangi çağrı olduğunu bulmak.
- Sonra Win7 `CMilWindowManager::UpdateSprite` → dwmcore'un tutamacı nasıl açtığını izlemek.
- Gerekirse yüzeyi 19041 tarafında açılabilir bir biçime çeviren bir köprü eklemek.

## N18 Faz C.2 — yüzey araştırması (2026-12-02)

- **Düzeltme:** gdi7w #1011 `NtGdiSfmGetNotificationTokens` artık TRUE ve 0 token döndürüyor. Önceden 0 döndüğü için dwmcore `GetPresentHistory` 0x800705AD (satır 313) hatası veriyordu.
- **#1000-#1010:** bunlar artık loglayan pass-through thunk'lar.
- **Yüzey yolu çalışıyor:** `DwmGetSurfaceData` başarılı oluyor. Masaüstü sprite'ının bölümü (sec 0x2d4) dwmcore içinde `NtMapViewOfSection` ile 3 MB olarak eşleniyor. Bunu d3dlog7'deki IAT kancası doğruladı.
  - Format sorunu yok: 0x57/0x58.
  - Win7 ve 19041 `GetInformation` eşlemesi birebir aynı.
- **Masaüstü bölümünün içeriği tamamen 0.** Win8 ve sonrasında bu normal: DWM altında masaüstü penceresi boyanmaz, explorer olmadan ekran siyah kalır.
- Sadece 2 sprite var: imleç ve masaüstü.
- OpenSharedResource, CreateSwapChain ve Present çağrıları hiç loglanmadı. Yani ekranın siyah görünmesinin asıl nedeni çizilecek bir pencerenin olmaması.
- **Asıl engel: oturum açılmıyor.** Süreç listesinde LogonUI.exe (396, ebeveyni winlogon) asılı duruyor. userinit ve explorer yok. DWM olmadan (bt37) AutoAdminLogon çalışıyordu. 19041 dwm10 ile de aynı belirti görülmüştü.
- **kd (QMP inject-nmi) LogonUI yığını:** yalnızca 2 thread var.
  - Ana thread `logoncontroller!CLogonController::DoModal+0x23d` içinde bir SynchronizationEvent bekliyor, 3:17 dakikadır.
  - Diğeri boş bir TppWorker.
  - UI (LogonUX) thread'i yok.
- **Çıkarım:** 19041 logoncontroller UI'ı `Windows.Internal.UI.Logon.Controller.LogonUX` (XAML) ile kuruyor. Bunun için `dcomp.dll`, d3d11 ve dwmapi gerekiyor. Win7 DWM, DirectComposition'ı (Win8+ DComp kanalı) sağlamıyor. Bu yüzden LogonUX kurulamıyor ve DoModal sonsuza dek bekliyor.
  - DWM yokken LogonUI başka bir yoldan ilerliyor.
  - Bu çıkarım henüz doğrulanmadı. dcomp hatasının logu yok.
- **Aday çözümler:**
  1. Winlogon `HideAutoLogonUI=1` ve `HideFirstLogonAnimation=1` (logoncontroller dizgelerinde var): otomatik oturum açmada UI gösterilmez.
  2. LogonUI süreci için bir shim, DComp/DWM'yi "yok" gösterir ve DWM'siz yola düşürür.
  3. Logon bitene kadar Win7 dwm'yi geciktirmek (userinit'ten başlatmak).

## N18 Faz C.3 — LogonUI takılması aşıldı (2026-12-02)

- **Deneme 1 (dwm7x):** Winlogon'a `HideAutoLogonUI=1` ve `HideFirstLogonAnimation=1` eklendi (stage `-Dwm7`). Sonuç değişmedi: LogonUI yine DoModal'da kaldı. Ayar zararsız olduğu için yerinde bırakıldı.
- **Deneme 2 (dwm7y/dwm7z):** `dwmlnch.exe` (System32\dwm.exe), Win7 dwm'yi ancak `userinit.exe` veya `explorer.exe` görüldükten sonra başlatıyor.
  - Ayar: `HKLM\SOFTWARE\dwm7 DelayUntilShell` (varsayılan 1).
  - En fazla 15 dakika bekliyor, 500 ms aralıklarla bakıyor.
  - İlk sürümde oturum filtresi vardı (`ProcessIdToSessionId`). DWM-n sanal hesabı kullanıcının süreçlerini açamadığı için explorer hiç bulunamadı (dwm7y). Filtre kaldırıldı.
- **Sonuç (dwm7z):**
  - Kabuk 13 s içinde görüldü ve Win7 dwm başladı (pid 1880). 60 s sonra hâlâ çalışıyor ("Win7 DWM alive after 60 s").
  - Süreç listesinde userinit, explorer, SearchIndexer, wlrmdr ve mobsync var. **Oturum açıldı.**
  - Ekranda ilk gerçek **Win7 Aero kompozisyonu** görüldü: ConsoleLogon conhost penceresinin ("C:\Windows\system32\LogonUI.exe") Win7 cam başlık çubuğu ve düğmeleri uDWM tarafından çiziliyor (`kdlogs\dwm7z.png`).
- **Kalan sorunlar:**
  - Pencere istemci alanları siyah.
  - Explorer'ın görev çubuğu ve masaüstü görünmüyor.
  - LogonUI'ın conhost penceresi açık kalıyor.
  - Masaüstü section'ı hâlâ tamamen 0.
  - Sıradaki iş: pencere yönlendirme yüzeylerinin (GDI sprite) içeriği gerçekten doluyor mu, yoksa dwmcore bunları mı çizmiyor?

## N18 Faz C.4 — pencere içeriği araştırması (2026-12-02)

- **Çökme (dwm7af):** dwmtrans'ın sentetik DirtySprite mesajları Win7 dwmcore `CMilGdiSpriteBitmap::NotifyDirty` → gdi #1007 `DwmHLSurfGetDirtyRgn` yolunu ilk kez çalıştırdı ve Win7 dwm, 19041 `gdi32full!DwmHLSurfGetDirtyRgn` içinde AV ile öldü.
  - Neden: imza farkı. Win7: `(hlsurf, in, HRGN* rgn1, HRGN* rgn2, DWORD* upd)`, NtGdiHLSurfGetInformation class 4 (0x20 bayt). 19041: 9 argüman, `(…, ULONG64* upd, x6, x7, DWORD* x8, DWORD* x9)`; x6 NULL değilse class 9 (0x38 bayt). Win7 dwmcore'un yığın çöpü x6..x9 oluyordu.
  - Uyumluluk katmanı: `gdi7w.dll` #1007 artık ayrı bir adaptör (`W7Gdi1007`): 19041 #1007'yi 9 argümanla çağırır, `upd` qword'ünü Win7 DWORD'üne daraltır. Sonuç (dwm7ag): çökme yok, #1007 TRUE dönüyor.
- **Kirli bölge yok (dwm7ag):** 19041 çekirdeği bu (eski tip) tüketici için kirli bölge biriktirmiyor; rgn1 hep NULL. Win7 dwmcore NULL'da hiç `AddDirtyRect` yapmıyor → bitmap hiç yeniden yüklenmiyor.
  - Katman: rgn1 NULL ise adaptör tam yüzey bölgesi döndürüyor (`CreateRectRgn(0,0,0x7fff,0x7fff)`; `AddDirtyRect` bitmap boyutuna kırpıyor; HRGN'yi dwmcore siliyor — handle indeksleri yeniden kullanılıyor, sızıntı yok).
  - Sonuç (dwm7ah): görev çubuğunun alfa içeren üst parlama çizgisi ilk kez ekrana geldi (ilk istemci pikselleri).
- **Test pencereleri:** `stage_w10k.ps1 -RunAtLogon notepad.exe,calc.exe` (HKLM Run, `w7testN`). dwm7ai: Not Defteri ve Hesap Makinesi Win7 Aero çerçeveleriyle çiziliyor, istemci alanları siyah.
- **Ana bulgu (dwm7ai, d3dlog7):** notepad (768×526), calc (228×322), görev çubuğu (1024×40) ve masaüstü (1024×768) yönlendirme yüzeyleri **GDI section değil, DX paylaşımlı doku** (`OpenSharedResource`, fmt 87 B8G8R8A8, misc SHARED). Yalnızca LogonUI'ın conhost'u ve imleç sysmem section (info bit1).
  - Win7 dwmredir iki ayrı yol: section için `CMilWindowContext::ChooseSurfacePixelFormat` (info bit0 → X8), DX için `UpdateIgnoreAlphaChannel` (alfa yalnızca bit0 **temizken** yok sayılıyor; ayrıca `+0xAB==1` ya da `+0x180!=0` ise kullanılır).
  - dwmtrans düzeltmesi: bit0 yalnızca `info & 2` (section) olan sprite'lara. Konsol penceresi kayboldu, görev çubuğu parlaması da (artık opak siyah).
- **Kalan engel (dwm7aj/ak):** DX dokuların içeriği siyah. #1007'yi 19041'in class 9 yoluyla çağırmak (x6..x9 gerçek tamponlar) da kirli bölge vermiyor (masaüstü yüzeyinde x8=1, diğerleri 0).
  - Çıkarım (doğrulanmadı): 19041'de GDI önce sistem belleğine çiziyor; paylaşımlı dokuya aktarma, 19041 DWM'nin kullandığı protokolle (DwmHLSurfSetSignalOnDirty / SetUpdatedId / OpenCompositorRef, #1000/#1002/#1009) tetikleniyor ve Win7 dwmcore bunu yapmıyor.
  - Sıradaki iş: 19041 dwmcore'un bu çağrıları hangi sırayla yaptığını rea ile çıkarmak; dokuyu bir staging kopyasıyla örneklemek (içi gerçekten boş mu?).
- Yan bilgi: d3dlog7 örnekleyicisinin `KERNEL32+15ad1/15afe` EXC'leri `IsBadReadPtr` içindeki korunan okumalar, zararsız.

## N18 Faz C.5 — DX paylaşımlı dokular: sentetik GDI present-history token'ları (2026-12-02, dwm7an)

**Sonuç: Not Defteri, Hesap Makinesi ve görev çubuğu içerikleriyle birlikte Win7 DWM altında görünüyor** (`kdlogs\dwm7an.png`). Masaüstü (duvar kağıdı/simgeler) hâlâ siyah.

Bulgular (cdb, Win7 dwmcore):
- `CMilRedirectedGDISurface::GetInformation(2)`, ham `DwmGetSurfaceData` tip 2'yi zaten dwmcore tip 3'e ("device bitmap") çeviriyor. Format 0x57; tek giriş = {ham+0x20 = adaptör LUID (0x6740), ham+0x28 = paylaşımlı handle}. 19041'in tip-2 düzeni Win7 ile aynı, yani burada çeviri gerekmiyor (C.4'teki (a) hipotezi yanlıştı).
- `CMilGdiSpriteBitmap::CreateDeviceBitmap` → `CBitmapOfDeviceBitmaps::Create` + `EnsureTextures` dokuyu açıyor. Ancak içerik yalnızca present-history token'larındaki update rect'leri için "geçerli" sayılıyor: `CMilGdiSpriteBitmap::ProcessPresentHistoryToken` → `CBitmapOfDeviceBitmaps::AddUpdateRect` → `DeviceBitmapInfo::AddValidRect`.
- Bu token'ları Win7 win32k üretiyordu. 19041 çekirdeği bu tüketici için hiç üretmiyor ve #1011 0 token dönüyordu. Sonuç: doku GDI piksellerini içeriyor (C.4 örneklemesi) ama hiç "geçerli" olmadığı için siyah çiziliyor.
- Token biçimi (`CSurfaceManager::ProcessPresentHistoryTokenInternal`, model 1 = REDIRECTED_GDI):

  | Ofset | Alan | Not |
  |---|---|---|
  | +0 | Model | |
  | +4 | TokenSize | |
  | +8 | hLogicalSurface | = HLSURF. `CMilGdiSpriteBitmap::ProcessUpdate` → `CreateLogicalSurfaceEntry([sprite+0x90])` |
  | +0x10 | hSurface | = paylaşımlı handle (`DeviceBitmapInfo`, `LookupSurfInfoByHANDLE`). Eşleşmeyen girdiye `SubtractValidRect` uygulanır. |
  | +0x18 | NumRects | |
  | +0x1C | RECT[] | |

- `CMilSurfaceManager::GetPresentHistory`, #1011 token'larını 32 baytlık slot olarak sayıyor (`count<<5`). `CPresentHistory::ProcessPresentHistory` ise token'ları TokenSize ile yürüyor ve 0 token gelene kadar tekrar çağırıyor.

Uyumluluk düzeltmesi (`compat\w7fwd\gdi7w.c`):
- #1003 thunk'ı her tip-2 yüzeyi tabloya yazıyor (HLSURF, paylaşımlı handle, w, h; en çok 32 girdi; resize'da yenileniyor).
- #1007, gördüğü yüzeyi "kirli" olarak işaretliyor.
- #1011 `W7SfmGetNotificationTokens`, kirli olan ya da 1 saniyedir raporlanmamış her DX yüzeyi için tam yüzey rect'li bir model-1 token (0x30) ve ardından model-0 dolgu token'ı (0x10) yazıyor. Toplam 2 slot ediyor. Model 0 yok sayılıyor. Aynı geçişte bir yüzey tekrar raporlanmadığı için sonsuz döngü oluşmuyor.

Ölçüm (dwm7an, `-RunAtLogon notepad.exe,calc.exe`):
- Token'lar akıyor (`DWM7G: #1011 token hl=… sh=…`). DWM kararlı.
- Notepad (768x526), calc (228x322) ve görev çubuğu doğru görünüyor. Notepad'in alfa=0 olmasına rağmen beyaz görünüyor; UpdateIgnoreAlphaChannel yolu çalışıyor.

Açık kalanlar:
- **Masaüstü siyah.** Doku dolu (`002eb2f4`, alfa 0) ve token gidiyor. Ancak masaüstü sprite'ının bayrakları farklı: `fl 0000000f` (notepad/calc'te `0000000b`). Muhtemelen alfa yolu ya da masaüstüne özel bir işleme var; araştırılacak.
- 19041 cmd 0x0d, 0x52 ve 0x81 hâlâ E_NOTIMPL dönüyor.
- `DWMTR7: EXC c0000005 KERNEL32+15afe/15ad1` yakalanan istisnaları kaynağı belirsiz; etkisi görülmedi.

## N18 Faz C.6 — Siyah masaüstü: kök masaüstü penceresinin sprite'ı (2026-12-02)

**Belirti:** Win7 DWM altında notepad, calc ve görev çubuğu çiziliyor; masaüstü (duvar kâğıdı ve simgeler) siyah.

**Ölçüm 1 — dwm7ao, d3dlog7 `full_stats`:** Masaüstü dokusu (1024×768, Progman) tam dolu.
- rgbNZ=786432/786432 ve duvar kâğıdı renkleri (002eb2f4 …) var.
- a0=784486, yani alfa neredeyse tamamen 0.
- 5. turda alfa zorla FF yapıldı (`DIAG alpha forced to ff`). Ekran yine siyah kaldı.
- Notepad dokusunda da a0 çoğunlukta, ama notepad çiziliyor.
- **Sonuç:** sebep alfa değil.

**Ölçüm 2 — dwm7ap, dwmtrans `TR` günlüğü:** CreateSprite, DestroySprite, ZorderSprite ve ShowSprite pencere sınıfıyla birlikte günlüğe alındı.
- 19041 CreateSprite düzeni: +4 HSPRITE, +c hwnd, +14 RECT, +24 fl.
- 19041 win32k ilk iş olarak kök masaüstü penceresine (#32769, hwnd 0x10004) bir sprite veriyor: `070f00e4`, rc 0,0,1024,768, fl 0x15. Yüzeyi GDI section'ı ve içi siyah.
- **Win7 win32k bu pencere için sprite hiç oluşturmazdı.**
- Progman ise sonra gelir ve `ZorderSprite(insertAfter=0)` alır.
- Win7 udwm `CWindowList::ZOrder` listesinde bunun sonucu: #32769 Progman'ın üstünde kalıyor ve onu örtüyor. Yalnızca sonradan z-sıralanan pencereler (uygulamalar, görev çubuğu) #32769'un üstüne çıkıyor.

**Deney — dwm7aq:** `-Dwm7Reg DropHwnd=dword:65540` ile hwnd 0x10004'ün CreateSprite mesajı düşürüldü. Duvar kâğıdı, simgeler ve Geri Dönüşüm Kutusu göründü.

**Düzeltme — dwmtrans.c `xlate`:**
- Sınıf adı `#32769` olan pencerenin CreateSprite mesajı Win7 DWM'e iletilmiyor (`GetClassNameA(hwnd +c)`).
- O sprite için sonraki her mesaj `LookupContext`'te zararsızca düşüyor.
- Kapatma anahtarı: HKLM\SOFTWARE\dwm7 `KeepRootSprite`=1.
- dwmtrans artık advapi32'ye de bağlanıyor.
- stage_w10k.ps1'e `-Dwm7Reg name=type:val` parametresi eklendi (HKLM\SOFTWARE\dwm7 değerleri için).
- d3dlog7'deki alfa zorlama tanısı kapatıldı; `full_stats` istatistikleri kaldı.

**Doğrulama — dwm7ar:** Günlükte `root desktop window sprite 070f00e4 (hwnd 00010004, #32769) not passed to the Win7 DWM` satırı var. Ekran görüntüsü `kdlogs\dwm7ar.png`: duvar kâğıdı, simgeler, notepad, calc ve görev çubuğu bir arada; Win7 Aero çerçeveleri doğru.

**Açık kalanlar:**
- Masaüstünde `C:\Windows\system32\LogonUI.exe` başlıklı boş bir üst-düzey pencere görünüyor. Önceden #32769'un arkasında kaldığı için görünmüyordu. 19041 DWM'de muhtemelen gizleme (cloak) ya da LogonUI'nin konsol penceresi olarak saklanıyor. Win7 DWM'in E_NOTIMPL verdiği 0x0d, 0x52 (NotifySpriteDPIChange) ve 0x81 (UpdateVisRgn) komutları da incelenecek.
- `TR` tanı günlüğü 400 satırla sınırlı ve yerinde bırakıldı.

## N18 Faz C.7 — LogonUI konsol penceresi: başka masaüstünün sprite'ları (2026-12-02)

**Belirti (dwm7ar):** Faz C.6 sonrasında masaüstünde `C:\Windows\system32\LogonUI.exe` başlıklı boş bir pencere görünüyordu. Sınıfı `ConsoleWindowClass`, hwnd 0x10040, rc 25,25..1001,543.

**Ölçüm (dwm7as):** dwmtrans'a ham CreateSprite ve 0x0d içeriği günlüğü eklendi.
- 19041 dwmredir `CWindowManager::CreateSprite`, `ctx+0xE8` = `S+0x30` = komut+0x58 alanını saklıyor. Bu 8 baytlık bir **masaüstü kimliği** (`CWindowContext::GetDesktopId`).
- 0x0d = `DwmAsyncDesktopCreate`: +c indeks, +10 kimlik. Üç masaüstü duyuruluyor: 4 (Default), 3 ve 2 (Winlogon).
- Masaüstü 4'te: Progman, Shell_TrayWnd, notepad, calc ve diğerleri.
- Masaüstü 2'de: LogonUI'nin ConsoleWindowClass penceresi, #32769 (hwnd 0x10004) ve imleç sprite'ı (hwnd 0).
- Gösterilecek masaüstünü senkron `DwmSyncDesktopSwitch` mesajı seçiyor (`ProcessKernelOnlySyncLpc` → `CWindowManager::DesktopSwitch`). 19041 DWM yalnızca etkin masaüstünü birleştiriyor.
- **Win7 DWM'de masaüstü kavramı yok.** Win7 win32k yalnızca DWM'in kendi masaüstünü yönlendirirdi. Bu yüzden Winlogon masaüstündeki pencereler Default'un üstüne çiziliyordu. C.6'daki #32769 de aslında Winlogon masaüstünün köküydü; Default'un kökü 0x10010.

**Düzeltme (dwmtrans.c `xlate`, CreateSprite):**
- Penceresi DWM'in kendi masaüstünde olmayan sprite Win7 DWM'e iletilmiyor.
- Ölçüt: `GetAncestor(hwnd, GA_PARENT)`, yani üst-düzey pencerenin masaüstü kök penceresi, `GetDesktopWindow()` ile aynı değilse sprite düşüyor.
- Penceresiz sprite'lar (imleç, hwnd 0) geçiyor.
- #32769 kuralı da duruyor: aynı masaüstündeki kök sprite'ı yakalıyor.
- Kapatma anahtarları: HKLM\SOFTWARE\dwm7 `KeepAllDesktops`=1 ve `KeepRootSprite`=1.
- Tanı için `RAW` günlüğü eklendi (CreateSprite ve 0x0d içeriği, 40 satırla sınırlı).

**Doğrulama (dwm7at):**
- Günlükte `own desktop root window 00010010`, `sprite 000f0648 (hwnd 0001003e) is on another desktop (root 00010004, id 00000002:a71b8057) - not composed` ve `root desktop window sprite 070f00e4 ... not passed` satırları var.
- Ekran görüntüsü `kdlogs\dwm7at.png`: duvar kâğıdı, simgeler, notepad, calc, görev çubuğu ve imleç görünüyor; LogonUI penceresi yok.

**Sınırlama / açık kalanlar:**
- Masaüstü geçişi henüz desteklenmiyor: UAC güvenli masaüstü ve Ctrl+Alt+Del ekranı. Bunlar için Win7 DWM'e o masaüstünün pencereleri hiç gelmiyor.
- `DwmSyncDesktopSwitch`, Win7 dwmredir'e nasıl ulaşıyor? Bu ve geçişte sprite kümesini değiştirme yöntemi ayrı iş olarak bekliyor.
- 0x52 (NotifySpriteDPIChange) ve 0x81 (UpdateVisRgn) hâlâ E_NOTIMPL veriyor; görünür bir etkileri yok.

## N18 Faz C.8 — masaüstü geçişi (2026-12-02, TAMAM)
Engel: dsktest'in SwitchDesktop çağrıları sessizce reddediliyor (gle bayat, SetLastError yok); çekirdek DWM'ye hiç DwmSyncDesktopSwitch göndermedi.
Bulgular (kd, dwm7ay/az/bb/bd):
- win32kbase!gbDesktopLocked = 0 (RemoteDisableScreen değil). grpdeskRitInput = **Winlogon**: oturum açıldıktan sonra giriş masaüstü hiç Default'a geçmemiş. Win7 DWM yalnız kendi masaüstünü (Default) çizdiği için ekran normal görünüyor, ama klavye girdisi uygulamalara gitmiyor (qkeys ile notepad'e yazı gelmedi). Güvenli masaüstünden yalnız winlogon geçiş yapabildiği için (xxxSwitchDesktop +0xa5f, gpidLogon kontrolü) dsktest reddediliyor.
- xxxSwitchDesktop bp: yalnız csrss/wininit/winlogon -> Winlogon; Default'a hiç çağrı yok.
- Win7 winlogon: CSession::PerformDelayedSwitchToApplicationDesktop, explorer'ın ShellDesktopSwitchEvent'ini (CTray::_SignalShellDesktopSwitchEvent) bekliyor; olay hiç işaretlenmemişti, elle işaretlemek de yetmedi.
- **Kök neden (dwm7bd yığınları):** winlogon ana iş parçacığı WLGeneric_DwmControl_Enter -> 19041 dwminit!DwmpNotifyUserLogon -> RtlAcquireSRWLockShared'de; kilidi tutan dwminit!DwmpCreateSessionProcessWorker, System32\dwm.exe (dwmlnch) için WaitForInputIdle(INFINITE)'da. dwmlnch mesaj kuyruğunu hiç yoklamadığı için asla "input idle" olmuyor -> winlogon durum makinesi kilitleniyor, Default'a geçiş ve ShellDesktopSwitch adımları hiç gelmiyor.
Düzeltme (dwm7bf/bg ile doğrulandı): dwmlnch.c açılışta PeekMessage(PM_NOREMOVE) + çocuk beklemeleri MsgWaitForMultipleObjects ile (wait_pump).
Diğer değişiklikler: dsktest.c (SwitchDesktop hata kodu, giriş masaüstü sondası log_input, ShellDesktopSwitchEvent deneyi, System32\dsktest.kd varsa kd kırılması), stage_w10k.ps1 (dsktest.kd işaretçisi), tools\qkeys.ps1.
Sonuç dwm7bf: dwmlnch düzeltmesiyle giriş masaüstü Default'a geçiyor, LogonUI çıkıyor, DwmSyncDesktopSwitch geliyor (type 0x8001, cmd 0x4000000f, len 0x10, +8 = masaüstü sırası: Winlogon 2, Default 4, yeni masaüstleri 5..; CreateSprite +0x58'in alt DWORD'u ile aynı). Win7 dwmredir 0x4000000f'e E_NOTIMPL dönüyor, zararsız. dsktest'in SwitchDesktop'u artık başarılı, ama ekran Default'ta kalıyordu (dwmtrans diğer masaüstlerinin sprite'larını atıyordu).
dwm7bg: dsktest olayı 60 sn işaretlemeden bekledi; giriş masaüstü kendiliğinden Default oldu ve olay işaretlendi. Yani ShellDesktopSwitchEvent sorunu da kilitlenmenin yan etkisiydi, ayrı uyumluluk düzeltmesi gerekmiyor.
Geçiş çevirisi (dwmtrans.c, desk_create/desk_show/desk_switch): her pencere sprite'ı artık Win7 DWM'ye gidiyor (#32769 kök sprite'ları yine atılıyor), sprite başına masaüstü sırası, çekirdeğin göster durumu (CreateSprite fl bit0, sonra ShowSprite +c) ve Win7'ye söylenen durum tutuluyor. Etkin olmayan masaüstündeki sprite'ın ShowSprite'ı "gizli" olarak iletiliyor, görünür yaratılmışsa hemen sentetik ShowSprite(0) gönderiliyor. 0x4000000f gelince (önce Win7'ye geçiliyor, sonra) farkı olan her sprite için sentetik ShowSprite (0x40000007, len 0x10, düzen iki sürümde aynı) g_fake/g_tmpl yoluyla gönderiliyor. Pencere'siz sprite'lar (imleç) yönetilmiyor. İlk geçişe kadar gösterilen masaüstü DWM'nin kendisininki (ilk kendi-masaüstü sprite'ından öğreniliyor: 4). HKLM\SOFTWARE\dwm7 "KeepAllDesktops"=1 yönetimi kapatır.
Test dwm7bg: "desktop 4 is the DWM's own"; LogonUI konsol sprite'ı gizli tutuldu; tur 1: "desktop switch 4 -> 5: 0 shown, 6 hidden, 0 failed" -> ekranda yalnız yeşil dsktest penceresi, Aero çerçeveli, siyah arka plan (kdlogs\dwm7bg_sw.png); geri dönüş "5 -> 4: 6 shown" -> masaüstü, notepad, görev çubuğu geri geldi (kdlogs\dwm7bg_back.png). Hata/istisna yok.
Açık kalan: (gerçek UAC ve Ctrl+Alt+Del artık çalışıyor, bkz. C.8b.) Geçiş animasyonu/soluklaşma yok (Win7 DWM'nin kendi masaüstü kavramı olmadığı için anlık geçiş).

## N18 Faz C.8b — gerçek UAC ve Ctrl+Alt+Del (2026-12-02, TAMAM)
Hedef: Win7 consent.exe'nin güvenli masaüstünde (Winlogon, sıra 2) onay penceresi göstermesi ve Ctrl+Alt+Del ekranı.
Engeller ve çözümler (sırayla):
1. **shell32 ShellExecuteEx -> 127 (PROC_NOT_FOUND):** Win7 shell32, `GetProcAddress(kernel32, "PrivIsDllSynchronizationHeld")` çağırıyor; 19041 kernel32'de yok. Çözüm: krnl32w7.c'ye PrivIsDllSynchronizationHeld eklendi; patchlist'te shell32'ye `wstr:kernel32.dll=krnl32w7.dll` (patch_import, LEA ile gösterilen geniş dizgeyi yeniden yönlendiriyor; yer yoksa yerinde yazan yedek yol eklendi).
2. **Hâlâ 127:** AicpCreateBindingHandle 0, AicpGetCurrentDesktop 0, AicpExpandMappedDrive 0x7f döndü; yani appinfo'ya RPC hiç yapılmamıştı. 19041 mpr.dll'nin DllMain'i (MprDllInit), `CCS\Control\NetworkProvider\ProviderOrder` (ve HwOrder) açılamazsa başarısız oluyor (LoadLibrary mpr = 1114); bu yüzden gecikmeli yükleme 127 veriyordu. Çözüm: stage, ProviderOrder'ı 19041 hive'ından kopyalıyor. Sonuç: WNetGetConnectionW(C:) = 2250, doğru değer.
3. **consent çıkış kodu 0x32:** `LdrpProcessWork ERROR: Unable to load DLL wincredui.dll, Parent credui.dll`. 19041 credui çalışanını (ext-ms-win-security-credui-internal) wincredui'de arıyor. Çözüm: 19041 wincredui.dll stage listesine eklendi.
4. **consent çıkış kodu 0x1f (ERROR_GEN_FAILURE, "A device attached to the system is not functioning"):**
   - Teşhis yeni canlı agent (N19) ile, VM'i kapatmadan yapıldı. consent'in WPP izi açıldı: UACLog denetim GUID'i `{cbb61b6d-a2cf-471a-9a58-a4cd5c08ffba}`, consent!WPP_ThisDir_CTLGUID_UACLog'dan okundu. Komut: `logman start ... -ets`.
   - TMF olmadan .etl'deki ham mesaj numaraları ve argümanlar çözüldü (geçici betik wppraw.py). Mesaj numaraları, disasm'deki `mov edx,N` + `lea r8,[mesaj GUID]` çiftleriyle eşlendi.
   - Bulunan yer: consent!GetConsent msg 0x1b = `CredUIPromptForWindowsCredentialsWorker` sonucu 0x1f.
   - 19041 credui/wincredui yolu Win7 consent'in istediği arayüzü veremiyor.
   - Win7 credui de UI'yi `CoCreateInstance(CLSID_AuthUICredUI {745a5add-6a71-47b9-9bb9-31dd3a6913d4})` ile Win7 authui.dll'den alıyor. 19041'de bu sınıf yok, System32\authui.dll ise LogonUI için 19041 sürümü. Bu yüzden onu da 0x1f'e götürüyor.
   - Çözüm (yalnız Win7 modülleri, patchlist mekanizması):
     - Yan yana Win7 kopyaları: `credui.dll -> credu7.dll`, `authui.dll -> authu7.dll` ($sbs, kaynak `_scratch\w7bin`, orijinal VHD'den 7z ile çıkarıldı). tr-TR MUI'leri `credu7.dll.mui` ve `authu7.dll.mui` olarak eklendi.
     - patchlist: `consent.exe credui.dll=credu7.dll` (gecikmeli import) ve `credu7.dll Secur32.dll=sechost.dll`. Win7 credui'nin 19041'deki tek eksiği CredParseUserNameWithType; o da 19041 sechost'ta var.
     - SOFTWARE: `Classes\CLSID\{745a5add-...}\InProcServer32 = C:\Windows\System32\authu7.dll`. 19041 bu CLSID'i kullanmadığı için LogonUI etkilenmiyor.
   - Not: guest'teki WinSxS kopyaları System32 ile hardlink; stage'in Put'u 19041 dosyasını yazınca WinSxS'teki "Win7" credui de 19041 oldu. Win7 orijinali yalnız taban VHD'de kaldı.
   - Not: elevated/SYSTEM COM, HKU\S-1-5-18\Software\Classes kaydını yok sayıyor. HKLM anahtarı TrustedInstaller'a ait; canlı test için yeniden stage gerekti.
   - Not: stage'de consent.exe yazımı bir kez geçici "Access denied" verdi (muhtemelen tarayıcı kilidi). Put artık bir kez yeniden deniyor.
5. **Arka plan istekleri:** agent'ın `run` ile başlattığı istek ön planda değilse consent "arka plan isteği" yoluna gidiyor (CuipShouldConfirmBeforeAutoSwitchDesktop -> görev çubuğunda yanıp sönen kalkan düğmesi). Bu Win7'nin normal davranışı. QEMU'da fare tıklamaları bu VM'de işlemiyor; Win+T, oklar ve Enter ile etkinleştirilebiliyor.

Doğrulama (kdlogs\uac2.txt):
- `dsktest uac 1` çalıştırıldı. Günlükte "desktop switch 4 -> 2" görüldü ve güvenli masaüstünde Win7 "Kullanıcı Hesabı Denetimi" penceresi açıldı: Program adı cmd.exe, Evet/Hayır, Ayrıntıları göster (kdlogs\uac2_a.png).
- Shift+Tab ve Enter ile Evet seçildi. Ardından "2 -> 4", `DSKTEST: UAC ShellExecuteEx -> ok=1`, `elevated pid 340` geldi. Ekranda "Yönetici: elevated cmd" penceresi var (kdlogs\uac2_c.png).
- Ctrl+Alt+Del: "4 -> 2", LogonUI güvenlik seçenekleri açıldı (Change a password / Lock / Sign out / Switch User / Task Manager / Cancel), kdlogs\uac2_cad.png. Esc ile "2 -> 4", masaüstüne dönüldü.

Açık kalanlar:
- Güvenli masaüstünün arka planı siyah; Win7 consent'in soluk masaüstü görüntüsü (CuipGetUserDesktopSnapshot) yok.
- "Yayımcı: Bilinmiyor": Win7 cmd.exe'nin katalog imzası doğrulanamıyor.
- Ctrl+Alt+Del ekranı 19041 ConsoleLogon'un metin arayüzü; Win7 görünümlü değil. Metin İngilizce çünkü MUI en-US.

## N19 — canlı inceleme katmanı: w7agent (2026-12-02)
Amaç: sorun ararken her seferinde VM'i kapatıp diske dosya koymak yerine, çalışan sistemde gerçek zamanlı inceleme yapıp komut verebilmek.
- **Guest:** `compat\w7fwd\out\w7agent.exe`, CRT'siz.
  - LocalSystem servis olarak oturum 0'da çalışıyor; servis değilse doğrudan da çalışabiliyor.
  - COM2'yi (`\\.\COM2`, 115200 8N1) dinliyor. Her yanıt `@@END <kod>` ile bitiyor; olaylar `@@EVT` satırları olarak geliyor.
- **Stage:** w7agent.exe System32'ye kopyalanıyor. Servis kaydı oluşturuluyor (Start=2). COM2 aygıt düğümü, ACPI\PNP0501\1'in kopyası olarak 2 numarayla ekleniyor (PortName=COM2).
- **QEMU:** `qrun.ps1` ikinci seri portu `tcp:127.0.0.1:(6666+Inst)` olarak açıyor. Bu port yalnız localhost'a bağlı.
- **Host istemcisi:** `python -I tools\agent.py [-i N] <komut>`. Tek komut verilebiliyor ya da etkileşimli kullanılabiliyor; stdin'den betik de okunuyor.
- **Komutlar:**
  - Süreçler: `ping`, `ps`, `mods <pid>`, `threads <pid>`, `kill <pid>`.
  - Çalıştırma: `exec <sn> <komut>` (SYSTEM, çıktı akışı), `run <komut>` (oturumdaki kullanıcı jetonu, winsta0\default), `runsys`.
  - Dosya: `put` / `get` (base64), `dump <pid> <yol>` (MiniDump).
  - Diğer: `desk`, `watch on|off` (süreç başlama/bitiş olayları).
  - İstemci yardımcıları: `x <cmd>` (= exec 60 cmd /c) ve `selfupdate` (yeni agent'ı yükleyip servisi yerinde yeniden başlatır).
- **Akış denetimi:** UART'ta akış denetimi yok. Meşgul guest'te serial.sys 190 KB'lik bir yüklemenin yarısını düşürdü. Önlemler:
  - put artık her satırdan sonra `@@A` onayı bekliyor (`@@READY ack`).
  - Eski agent için istemci yavaşlatıyor.
  - SetupComm ile 64 KB alım tamponu ayrıldı.
  - Hız yaklaşık 8–14 KB/s; 1.9 MB yaklaşık 134 sn sürüyor.
  - `watch on` TCG altında CPU yiyor, büyük aktarımdan önce kapatılmalı.
- **Kodlama:** guest konsol çıktısı çoğunlukla ANSI (cp1254). İstemci, boru çıktısını UTF-8 yazıyor (PowerShell 65001 okuyor). cmd yerleşik komutları OEM yazdığı için bazı satırlar hâlâ bozuk görünebilir.
- **Kullanım örneği (C.8b'de):**
  - `logman` ile WPP izi açıldı, UAC tetiklendi, `get` ile .etl alınıp hostta çözüldü.
  - `put` ile yamalı consent/credu7/authu7 çalışan sisteme kondu.
  - IFEO GlobalFlag=2 ile consent'in loader snap'leri kd günlüğüne alındı. Boşluklu reg yolları için komutu stdin'den borulayın; PowerShell 5.1 argv tırnaklarını siliyor.

## N18 Faz C.9 — siyah görev çubuğu (2026-12-02, TAMAM)
Belirti: Win7 DWM altında görev çubuğu cam yerine opak siyahtı. Explorer'ın görev çubuğu `DwmEnableBlurBehindWindow` ile bulanık arka plan istiyor. Bu istek Win7 DWM sunucusuna hiç ulaşmıyordu, ulaştığında da yanlış komut numarasıyla gidiyordu. Sırayla dört engel çıktı:

1. **API portunun adı.** Win7 dwm, istemci portunu rastgele `*-ApiPort-*` adıyla açıyor. 19041 dwmapi ise `\Sessions\<n>\Windows\DwmApiPort` adına `NtConnectPort` yapıyor.
   - Uyumluluk: `uxsm7.c`, `NtCreateWaitablePort`'u `U7NtCreateWaitablePort` olarak sarıyor. `*-ApiPort-*` adını 19041 adına çeviriyor. Bu davranış `HKLM\SOFTWARE\dwm7 KeepApiPortName=1` ile kapatılabiliyor.
2. **Sunucu her bağlantıyı reddediyordu.** `UXSM7: accept ... acc=0` görülüyordu.
   - Neden: Win7 dwm'in kabul rutini (dwm.exe 0x100001820), istemci iş parçacığı için USER32 `CheckDesktopByThreadId`'yi çağırıyor. 19041'de `GetThreadDesktop` başka süreçteki iş parçacığı için NULL döndürüyor. `OpenThread` da DWM jetonuyla winlogon'da başarısız oluyor.
   - Uyumluluk: `user7w.c W7CheckDesktopByThreadId` önce `GetThreadDesktop`'u deniyor. Olmazsa `NtQuerySystemInformation(5)` ile iş parçacığının sürecini buluyor; oturum bizimkiyle aynıysa TRUE dönüyor.
   - Sonuç: `accept from=<explorer> acc=1`.
3. **Port güvenliği.** Win7'nin port SD'si kullanıcı süreçlerine C0000022 veriyordu; bu dwmprobe'daki ham `NtConnectPort` testinde görüldü.
   - Uyumluluk: port yeni bir SD ile açılıyor: `D:(A;;GA;;;SY)(A;;0x1;;;WD)(A;;0x1;;;AC)`, yani SYSTEM tam yetkili, herkes ve AppContainer yalnız bağlanabiliyor.
4. **Komut numaraları kaymış.** 19041 0x40000021 (EnableBlurBehind), Win7'de 0x40000020. 19041 0x4000001a (ExtendFrameIntoClientArea), Win7'de 0x40000019.
   - Uyumluluk: `dwmtrans.c xlate()`, istemci mesajlarında (dl==0x24) hem d+0'ı hem d+8'deki kopyayı yeniden numaralıyor.
   - Ek olarak, başarılı blur/extend isteğinden sonra pencereye `RedrawWindow(INVALIDATE|FRAME|ERASE|ALLCHILDREN)` gönderiliyor. Bu önlem zararsız; çözüme katkısı ayrıca ölçülmedi.

Doğrulama:
- **dwmprobe** (`compat\w7fwd\dwmprobe.c`, kullanım `dwmprobe [dll] [sn] [b]`): 19041 dwmapi ile BlurBehind ve ExtendFrame hr=0 döndü; pencerede gerçek bulanık cam göründü.
- **Explorer:** bağlanıyor; görev çubuğunun (hwnd …0062) BlurBehind istekleri 0x20'ye çevrilip hr=0 dönüyor.
- **Temiz açılış:** son derlemeyle iki ayrı açılışta (`kdlogs\c9i.txt`, `c9j.txt`) görev çubuğu ilk karede camdı (`kdlogs\c9i_boot.png`, `c9j_a.png`, `c9j_b.png`).
  - Daha önceki bir koşuda (`c9h`) açılışta siyah kalıp Başlat aç/kapa ile cama döndüğü görülmüştü. Bu iki temiz açılışta tekrar etmedi.
  - O koşuda ilk BlurBehind istekleri, görev çubuğunun DWM yüzeyi (TR create Shell_TrayWnd) oluşmadan önce geliyordu. Yüzey oluştuktan sonra da bir istek daha geliyor. Bir zamanlama yarışı ihtimali var; tekrar görülürse ilk bakılacak yer burası.

Tanımlanan diğer 19041 istemci komutları:
- **0x40000038 (len 56):** dwmapi 19041 ordinal 113 (FUN_1800121b0). Bu, Win8+ ile gelen, Başlat menüsü açılırken gönderilen bir bildirim; argümanları (BOOL, iki 64-bit değer, 1..6 arası mod, isteğe bağlı RECT). Win7 sunucusunda karşılığı yok; E_NOTIMPL dönmesi zararsız, çevrilmedi.
- **0x4000001f (len 65):** DwmUpdateThumbnailProperties. Çevrilmedi; küçük resimler ayrı iş.

Açık kalanlar:
- **Başlat menüsü (DV2ControlHost):** camı/çerçevesi çizilmiyor. İçerik saydam gibi birleştiriliyor ve arkadaki pencere görünüyor (`kdlogs\c9j_start2.png`). Bu, görev çubuğundan ayrı bir katmanlı pencere sorunu.
- **Küçük resimler:** 0x1f ve RegisterThumbnail kimlik eşlemesi yapılmadı.
- **Deney aracı:** `compat\w7fwd\traytool.c` (z/c/r/h/s kipleri) yarış tekrar görülürse kullanılmak üzere hazır. Bu araç da dwmprobe da henüz `build.ps1`'de değil.

## N18 Faz C.10 — Başlat menüsü ve bildirimler

### Bildirim balonları (düzeltildi)
- **Belirti:** Balon ipuçları (tray bildirimleri) yarım görünüyordu.
- **Neden:** 19041 user32/dwmapi pencere bölgesini 0x40000081 komutuyla gönderiyor (uzunluk ≥ 0x1c). Win7 DWM bu komutu tanımıyor, bu yüzden bölge hiç uygulanmıyordu.
- **Çözüm:** `compat\w7fwd\dwmtrans.c` içinde 0x40000081, Win7'nin 0x40000016 komutuna (uzunluk 0xc) çevriliyor.
- **Sonuç:** Balon tam görünüyor (`kdlogs\c10f_w.png`).

### Başlat menüsü: bölge ve mesaj neden suçlu değil
- **rea ile dwmredir incelemesi:**
  - Pencere nesnesinde +0xfc bir MIL visual tanıtıcısı. FUN_7ff7198ca80 bunu kuruyor, FUN_7ff719835d4 temizliyor.
  - Visual varken 0x16 bölge yolu (84450→…→85058 GetWindowRgnEx) her durumda çalışıyor.
  - 0x4000000c yalnızca "aktif" bitini (window+0x18 |= 0x10) kuruyor ve zararsız.
- **Deney:** dwmprobe 'w' kipi (WS_POPUP + yuvarlak bölge + BlurBehind) gerçek cam veriyor. Yani bölge ile cam birlikte çalışıyor.

### Gerçek kök neden: tema
- Win7 explorer/shell32/comctl32, uxthem7 üzerinden 19041 uxtheme'i kullanıyor.
- Win7 aero.msstyles'ın (`Resources\Themes\aero7`) 19041 #92 LoaderLoadTheme ile özel yüklenmesi **0x80070715** ile düşüyor: stil dosyasında 19041'in beklediği AMAP kaynağı yok. N17j'deki karma yaklaşım aslında hiç çalışmamıştı.
- Bu yüzden StartPanelPriv, StartPanelComposited::StartPanelPriv, StartPanelCompositedBottom ve alt uygulama sınıfları NULL ya da 19041 yer tutucusu dönüyor.
- Explorer da f0f0f0 renk ve alfa 0 ile klasik dolgu yapıyor. Blur-behind üzerinde toplamsal birleşim bu dolguyu beyaz ve saydam gösteriyor.

### Çözüm: Başlat sınıflarını Win7 uxtheme kopyasına yönlendirme
- **Yeni katman:** `dwm7\uxtdwm7.dll`, \ThemeApiPort emülasyonu ile Win7 uxtheme kopyasını (`dwm7\w7uxthm.dll`) yüklüyor. Bu kopya aero7'yi sorunsuz açıyor (hr=0). Kopyadaki imza denetimi değişmeden çalışıyor.
- **`uxtdwm7.c`:** Kopyanın export'larını veren `W7Proc(name)` export'u eklendi.
- **`uxthem7.c` (uyumluluk katmanı):**
  - OpenThemeData, OpenThemeDataEx ve OpenThemeDataForDpi, sınıf adı ya da pencerenin SetWindowTheme alt uygulaması "StartP…" / "StartM…" ise temayı Win7 kopyasında açıyor (`sub::cls`). Dönen tanıtıcı etiketleniyor (0x7E700000 + slot).
  - Etiketli tanıtıcılarla gelen çizim ve ölçü çağrıları (`X7ROUTE` thunk'ları) kopyaya, diğerleri 19041'e gidiyor. Kapsananlar:
    - DrawThemeBackground/Ex/Edge/Icon/Text/TextEx
    - GetTheme* ailesi
    - HitTest, IsThemePartDefined, IsThemeBackgroundPartiallyTransparent
    - GetWindowTheme, CloseThemeData
  - `build.ps1` içindeki uxthem7 atlama listesine bu adlar eklendi.
- 19041 imzalı sistem DLL'lerine dokunulmadı; yalnızca kullanıcı modu yönlendirmesi yapıldı.

### Sonuç (c10g, `kdlogs\c10g.txt`, `c10g_start.png`)
- **Log:**
  - "UXT7: Win7 uxtheme copy (dwm7\uxtdwm7) ready" görülüyor ve explorer'da Win7 OpenThemeFile hr=0 dönüyor.
  - StartPanelComposited::StartPanelPriv ve StartPanelCompositedBottom kopyada açılıyor.
- **Ekran:** Başlat menüsü artık Win7 görünümünde açılıyor:
  - sağ panelde mavi cam, kullanıcı resmi ve ayırıcılar var;
  - sol panel beyaz zeminli;
  - arama kutusu ve "Tüm Programlar" yerinde.
  - Saydam ve beyaz menü sorunu çözüldü.
- **Kalanlar:**
  - StartMenuCompositedMFU::{ListView, Link, EmptyMarkup} ve StartMenuPlaceListComposited::{ListView, Link, EmptyMarkup} kopyada 0 dönüyor ve 19041'e düşüyor. Sol paneldeki program adları bu yüzden soluk ya da kesik görünüyor.
  - Kapatma düğmesi yazısız.
  - **Sonraki adım:** `sub::cls` başarısız olursa kopyada önce `sub` ile sınıf listesi (ör. "StartMenuCompositedMFU::ListView;ListView") denenmeli. Kopyanın OpenThemeData'sı hwnd ile de çağrılabilir.
- StartPanelPriv açılışta 7–8 kez yeniden açılıyor (hwnd nesilleri 100b6, 200b6…). Explorer ayakta kalıyor; zararsız görünüyor.
- KERNEL32+15ad1'deki DWMTR7 EXC satırları D3DLOG7 örneklemesinden geliyor ve bu işten önce de vardı.

### C.10b — Sol panel (program listesi) düzeltmesi
- **Neden:** Win7 aero7'de `StartMenuCompositedMFU::ListView` ve `StartMenuPlaceListComposited::ListView` sınıfları var. Ama kopyanın #16 OpenThemeDataFromFile'ı, comctl32 ListView hwnd'i ile çağrıldığında NULL dönüyordu. Başarılı açılışlarda hwnd hep 0'dı.
  - Link ve EmptyMarkup Win7 aero'da yalnızca `StartMenuComposited::*` olarak tanımlı.
- **Çözüm (`uxthem7.c` x7_open):** Açma sırası şöyle:
  1. hwnd ile `sub::cls`;
  2. başarısızsa hwnd'siz `sub::cls`;
  3. o da olmazsa hwnd'siz `StartMenuComposited::cls`.
- **Sonuç (`kdlogs\c10h.txt`, `c10h_start.png`):**
  - Tüm Başlat sınıfları (MFU, PlaceList, Link, EmptyMarkup, StartMiddle::Button, StartPanel*) Win7 kopyasında açılıyor; 19041'e düşen yok.
  - Sol paneldeki program adları (Başlarken, Windows Media Center, Hesap Makinesi…) artık net okunuyor.
- **Kalanlar:**
  - Kapatma düğmesi ("Bilgisayarı Kapat") yazısız.
  - Tepsi bölgesinin üstünde içeriksiz bir balon çerçevesi görünüyor.

## N18 Faz C.11 — Oturum ekranları (hoş geldiniz, Ctrl+Alt+Del, kilit)

- **Durum:** Sistem SYSTEM olarak değil, gerçek "test" kullanıcısıyla otomatik oturum açıyor (AutoAdminLogon). Oturum ekranları görünmüyordu, çünkü C.3'te `HideAutoLogonUI=1` / `HideFirstLogonAnimation=1` yazılmıştı.
- **Tespit:** C.3'teki LogonUI takılmasını aslında `dwmlnch` DelayUntilShell çözmüştü; gizleme ayarı tek başına işe yaramamıştı. Win7 DWM, kabuk gelene kadar başlamadığı için LogonUI DWM'siz çalışıyor ve 19041 LogonController XAML yerine ConsoleLogon arayüzüne düşüyor.
- **Deney (lg1, `-SoftReg ...HideAutoLogonUI=dword:0, HideFirstLogonAnimation=dword:0`):**
  - Açılışta ConsoleLogon "test / Welcome" durum ekranı göründü (`kdlogs\lg1_24.png`). Takılma yok; masaüstü normal geldi (`lg1_end.png`).
  - Masaüstünde Ctrl+Alt+Del: güvenlik seçenekleri (Change a password / Lock / Sign out / Switch User / Task Manager / Cancel) Win7 cam çerçeveli bir konsol penceresinde açıldı (`lg1_cad.png`).
  - Lock → "Press Ctrl-Alt-Del to unlock" (`lg1_lock.png`) → Enter → "Enter credentials for test… Password :" (`lg1_lock2.png`). Parola testte girilmedi.
- **Kalıcı değişiklik:** `stage_w10k.ps1` (-Dwm7) artık `HideAutoLogonUI=0` ve `HideFirstLogonAnimation=0` yazıyor.
- **Kalanlar:**
  - Ekranlar Win10'un İngilizce metin (konsol) arayüzü; Win7'nin resimli "Hoş geldiniz" ekranı değil.
  - Açılıştaki Welcome konsol penceresi sola kaymış; yazının başı kesik.
  - Win7 görünümü için Win7 LogonUI'nin, 19041 winlogon'un `/flags /state0 /state1` + LogonController sözleşmesine bir ara katmanla bağlanması gerekiyor (büyük iş).

## N18 Faz C.12 — Win7 LogonUI, 19041 winlogon altında (lui7 köprüsü)

- **Amaç:** Hoş geldiniz, Ctrl+Alt+Del, kullanıcı değiştir ve kilit ekranlarının Win10 konsol arayüzü yerine gerçek Win7 LogonUI ile gelmesi.
- **Köprü (`compat\w7fwd\lui7.c` → staging'de `LogonUI.exe`; 19041'inki `LogonUI10.exe` adıyla duruyor):**
  - 19041 winlogon, LogonUI'yi `/flags /state0 /state1` ile başlatıp LogonController RPC arayüzüne (f3f09ffd, 29 yordam) bağlanıyor. Win7 LogonUI ise 24019106 arayüzünü (16 yordam) sunuyor.
  - lui7, 19041 sunucu arayüzünü kendisi sunuyor. Her yordamı Win7 LogonUI'nin karşılık gelen yordamına `NdrClientCall2` ile iletiyor ("şu fonksiyon artık burada, bu adda" uyumluluk katmanı). Win7'de karşılığı olmayan yordamlar yerel olarak başarı döndürüyor.
  - NDR imzaları REA ve scratchpad'deki `ndr.py` ile iki DLL'den çıkarıldı. Örnek: WluirDisplaySecurityOptions iki tarafta da `h, in struct[12], out long`.
  - Win7 LogonUI alt süreç olarak başlatılıyor. DoModal std-handle kuralına uyuluyor. Hazır ve çıkış olaylarıyla el sıkışılıyor; ayrıca bir tanı iş parçacığı var.
  - Win7 ikililerine yama yok. İmzalı 19041 DLL'lerine dokunulmadı.
- **DWM oturumdan önce gerekli:** Win7 LogonUI cam efektleri için DWM istiyor. `-Lui7` ile `DelayUntilShell=0` yazılıyor; Win7 DWM, oturum açılmadan Winlogon masaüstünde başlıyor.
- **dwmtrans düzeltmesi (`dwmtrans.c`):** DWM artık oturumdan önce başladığı için, ilk gösterilen masaüstü DWM'nin kendi masaüstü değil, girdi masaüstü (Winlogon) olmalı.
  - `input_is_other()`: OpenInputDesktop ile girdi masaüstünün adı, DWM iş parçacığının masaüstüyle karşılaştırılıyor.
  - İlk gösterilen masaüstü bu sonuca göre seçiliyor. Gerekirse `g_resync` ile o ana kadar oluşan kendi masaüstü sprite'ları gizleniyor.
  - Masaüstü indeksleri: Winlogon 2, Disconnect 3, Default 4, yeni oturum/masaüstleri 5+.
- **Kimlik sağlayıcı ve otomatik oturum (`stage_w10k.ps1`, -Lui7):**
  - **Sorun:** İlk denemede anahtar resimli boş bir kutucuk çıkıyordu ve otomatik oturum açılmıyordu.
  - **Neden:** Win7'de otomatik oturum, Win7 authui içindeki CPasswordProvider'da yapılıyor (`_QueryAutoLogonState`: AutoLogonChecked uçucu anahtarı ve LSA gizli kimliği → durum 0x11). 19041'de ise bu iş LogonController'daki CAutoLogonManager'da, 19041 PasswordProvider {60b78e88} üzerinden yürüyor ve 19041 barındırıcısını istiyor.
  - **Çözüm:** Win7 PasswordProvider {6f45dc1e} etkinleştirildi ve InProcServer32'si `authu7.dll` (Win7 authui) yapıldı. 19041 {60b78e88} devre dışı bırakıldı. -Lui7 kullanılmazsa eski davranış (Disabled=1) korunuyor.
- **Doğrulanan ekranlar (`kdlogs\`):**
  - `lui12.png`: açılışta Win7 "Welcome" ekranı; otomatik oturum masaüstüne ulaşıyor (`lui12b.png`).
  - `lui12c.png`, `lui14d.png`: Ctrl+Alt+Del → Win7 güvenlik seçenekleri (Bilgisayarı Kilitle / Kullanıcı Değiştir / Oturumu Kapat / Parola Değiştir / Görev Yöneticisi / İptal). Esc ile masaüstüne dönülüyor (action 0).
  - `lui12e.png`: Kullanıcı Değiştir → oturum 2'de Win7 kullanıcı kutucuğu ekranı.
  - `lui14f.png`: Kilitle → Win7 kilit ekranı ("test / Kilitli" kutucuğu, İptal, TR dil düğmesi, erişim düğmesi, "Windows 7 Ultimate" logosu).
    - Log sırası: DisplayLocked = 0, masaüstü 2→4 geçişi, WaitForLockScreenDismiss = 0, 4→2 geçişi, RequestCredentials(1, 0x10, 0).
- **Notlar ve kalanlar:**
  - **Fare:** QMP ile fare konumu misafire ulaşmıyor; imleç ortada (512,384) kalıyor ve yalnızca tıklama iletiliyor. "İptal'e tıklayınca kullanıcı değiştirmeye geçiyor" görüntüsü bu yüzden: tıklama ortadaki "Kullanıcı Değiştir" düğmesine düşüyor. Köprü hatası değil; testlerde klavye kullanılıyor.
  - **"Welcome" yazısı İngilizce:** Metin 19041 winlogon'dan geliyor (durum iletisi). Türkçe "Hoş geldiniz" için durum metninin çevrilmesi gerekiyor.
  - DisplaySecurityOptions seçenek yapısı: 0x3FF ve 8 baytlık FILETIME benzeri bir alan.
  - **Kilit açma test edilmedi:** Parola sanal makineye yazılmıyor (güvenlik kuralı).

## N18 Faz C.13 — Oturum durum metinleri Türkçe ("Hoş Geldiniz")

- **Sorun:** C.12'de Win7 LogonUI "Welcome" yazıyordu. Durum metinleri ("Welcome", "Locking", "Preparing security options"…) LogonUI'den değil, 19041 winlogon'dan geliyor. winlogon bunları kendi MUI'sinden yükleyip `DisplayStatus` ile gönderiyor. Stage'de yalnızca 19041 `en-US\winlogon.exe.mui` var; 19041'in tr-TR MUI'si elimizde yok. `System32\tr-TR\winlogon.exe.mui` hâlâ Win7'nin dosyası ve sağlama toplamı 19041 winlogon'la eşleşmediği için en-US'e düşülüyor.
- **Tespit:** İki winlogon sürümünün dize tablosu döküldü (Win7 tr-TR MUI, temel VHD'den salt okunur olarak `_scratch\w7wl\`'e alındı). Durum ID'leri aynı:
  - 1002/1005 Welcome ↔ "Hoş Geldiniz"
  - 1003 Signing out ↔ "Oturum kapatılıyor..."
  - 1006 Locking ↔ "Bilgisayarınız kilitleniyor..."
  - 1007 Preparing security options ↔ "Güvenlik seçenekleri hazırlanıyor..."
  - 1008–1011 ve 1100–1103 de birebir eşleşiyor.
  - Yalnızca 19041'de olanlar en yakın Win7 karşılığına bağlandı: 1012/1013 → 1008 "Lütfen bekleyin...", 1204 Shutting down / 1205 Restarting → 1100 "Windows kapatılıyor...".
- **Çözüm (uyumluluk katmanı, `lui7.c` s8_DisplayStatus → `tr_text`):**
  - UI dili (GetUserDefaultUILanguage → yerel adı) en-US değilse, köprü 19041 `en-US\winlogon.exe.mui` ve Win7 `<dil>\winlogon.exe.mui` dosyalarını veri dosyası olarak yüklüyor.
  - Gelen metin, eşleme tablosundaki bir 19041 dizesiyle tam olarak aynıysa, Win7 MUI'sinden karşılık gelen ID yüklenip Win7 LogonUI'ye o metin iletiliyor.
  - Eşleşmeyen metinler (ör. %s içeren biçimlenmiş metinler) aynen geçiyor ve "passed through" diye loglanıyor.
  - Hiçbir ikiliye yama yok; MUI dosyaları değişmedi.
- **Sonuç (`kdlogs\lui15.txt`, `lui15a.png`, `lui15b.png`):**
  - Açılışta "Hoş Geldiniz" görünüyor (1002 → 1002).
  - Ctrl+Alt+Del'de "Güvenlik seçenekleri hazırlanıyor" (1007), kilitlemede "Bilgisayarınız kilitleniyor" (1006) çevrildi. Kilit ekranı yine "test / Kilitli".
- **Kalanlar:**
  - Oturum kapatma ve kapatma metinleri (1003, 1100, 1204/1205) tabloda var ama bu testte tetiklenmedi.
  - DisplayStatusOnCredentialPage hâlâ yerel olarak yanıtlanıyor; metin iletilmiyor.

## N18 Faz C.14 — Win7 LogonUI orijinal arka plan resmi

- **Sorun:** Win7 LogonUI (lui7 köprüsü, C.12) düz turkuaz bir zemin üzerinde açılıyordu; Win7'nin mavi/yeşil logon resmi yoktu.
- **Arka plan zinciri (Win7 authui, REA/Ghidra):**
  - `FUN_81e022` LogonFrame'i kuruyor. Yüksek karşıtlık kapalıysa (`FUN_814890`, SPI_GETHIGHCONTRAST) ve `FUN_81fe30` "arka plan göster" diyorsa, CoCreateInstance(CLSID {4a714c8e-e664-4024-9c74-1a82a3da842a}, CLSCTX_INPROC, IID {41b45cdc-2df1-4cd0-b6a0-728b661aad47}) yapıyor.
  - Ardından method 3'ü (`FUN_81e160`) çağırıyor. Bu fonksiyon önce OEMBackground'a ve `oobe\info\backgrounds\*.jpg` dosyalarına bakıyor. Bulamazsa `FUN_81e262` çalışıyor: `LoadLibraryExW(imageres.dll, DATAFILE)` → SHLWAPI #628 (`SHCreateStreamOnModuleResourceW`, "Image" 5031–5056, çözünürlüğe göre) → GDI+ bitmap.
  - Çıkan HBITMAP, `InsideFrame` öğesinin ContentProp'una konuyor.
  - `FUN_81fe30`: CoCreateInstance(CLSID {548968f5-17f7-4751-a581-ff0f1c732995}, IID {92e92c57-dee6-44d4-a1b7-b0f9ef8491bd}) ve method 7 ile bir bayrak okuyor.
  - Not: themeui.dll'deki aynı CLSID/IID yalnızca kişiselleştirmenin "SetLogonBackground" ayarı için. Win7 LogonUI.exe'deki GUID kopyalarına koddan referans yok.
- **Kök neden:** HKCR bu yardımcı CLSID'leri `%SystemRoot%\system32\authui.dll` yoluna bağlıyor, o da 19041 authui. Win7 UI'nin süreç içi CoCreateInstance çağrıları 19041 nesnelerine (ya da hiçbir nesneye) gidiyordu.
  - {548968f5} sorgusu 0 döndü, bu yüzden {4a714c8e} seçicisi hiç çağrılmadı.
  - Teşhis: authu7'nin IAT'ine log kancaları kondu (LoadLibraryExW, GetSystemMetrics, SHLWAPI #628, GdipCreateBitmapFromStream). imageres yüklemesi başka bir çağıranda (rva 2b04 önbelleği) görünüyordu, ama #628 / e160 çağrısı yoktu.
- **Çözüm (uyumluluk katmanı, `lui7.c` → `register_w7_classes`):**
  - lui7, authu7'nin `DllGetClassObject` fabrikalarını bu Win7 CLSID'leri için süreç içinde kaydediyor: `CoRegisterClassObject`, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE.
  - Kaydedilen 10 CLSID: b1325ef5, f9bcb2f0, 14ce31dc, 7f8e7858, 4a714c8e, fbe5c2f7, a0d018ee, 8c4fce56, 35117bca, 548968f5.
  - Böylece Win7 UI, kendi süreci içinde kendi nesnelerini alıyor.
  - Kayıt defteri değişmedi, 19041 bileşenleri etkilenmedi, hiçbir ikiliye yama yapılmadı.
  - İlk denemede (lui19) {548968f5} listede yoktu: 9 sınıf kaydedildi ama resim gelmedi. Eklenince (lui20) zincir çalıştı.
- **Sonuç (`kdlogs\lui20.txt`, `lui20a.png`):**
  - Log: `GetSystemMetrics(0/1) from background picker rva e1a0/e1b5` → `SHCreateStreamOnModuleResourceW(imageres, 0x13a9 = 5033, Image) -> 0` → `GdipCreateBitmapFromStream -> 0`.
  - Ekranda orijinal Win7 logon arka planı (1024×768 için imageres 5033) ve üzerinde "Hoş Geldiniz" görünüyor.
- **Kalanlar:**
  - Sol üstte "TR" dil düğmesinin yanında küçük bir turkuaz şerit kalıyor; büyük olasılıkla dil çubuğu penceresinin arka planı.
  - Teşhis kancaları (bg_hooks) hâlâ etkin. Yalnızca log yazıyorlar, ileride kaldırılabilirler.

## N18 Faz C.15 — Dil çubuğunun turkuaz şeridi

- **Sorun:** Win7 LogonUI'de sol üstteki "TR" dil düğmesinin sağında turkuaz bir şerit kalıyordu (C.14'te not edilmişti).
- **Pencere:** Şerit, Win7 authui'nin `LogonLanguageBarClass` penceresi (`FUN_81bc8c` kaydediyor, `FUN_81c09c` oluşturuyor, `FUN_81baa0` msctf dil çubuğu genişliğine göre MoveWindow yapıyor; sınıf fırçası 0).
- **Kök neden (REA/Ghidra):** WM_PAINT'i `FUN_8562b0` işliyor:
  - Yüksek karşıtlık açıksa `GetSysColorBrush(5)` kullanılıyor.
  - Değilse CoCreateInstance({548968f5}, IID {92e92c57}) yapıp method 7'yi çağırıyor. Sonuç 0 ise `FillRect(CreateSolidBrush(0x7a5f1d))` çiziliyor; bu sabit turkuaz renk. Değilse ebeveyne WM_ERASEBKGND gönderilip arka plan resmi kullanılıyor.
  - Method 7, nesnenin ikinci vtable'ında `FUN_81fd08`: `GetSystemMetrics(SM_REMOTESESSION)==0` ise 1 döndürüyor ("arka plan resmi göster").
  - C.14'teki `CoRegisterClassObject` kaydı çerçevenin yolunu (rva fe60) düzeltti, ama dil çubuğunun boyama yolu yine 0 aldı ve turkuaz çizildi. Kesin nedeni (apartman görünürlüğü ya da kayıt sırası) ayrıca doğrulanmadı.
- **Çözüm (uyumluluk katmanı, `lui7.c` → `h_cci`):**
  - authu7'nin IAT'indeki `CoCreateInstance` kancalandı. Win7 sınıf haritasındaki 10 CLSID için çağrı, COM kayıt tablosuna hiç gitmeden doğrudan authu7'nin `DllGetClassObject` → `IClassFactory::CreateInstance` yoluna yönlendiriliyor.
  - Diğer CLSID'ler gerçek `CoCreateInstance`'a gidiyor.
  - Bu yöntem her apartmanda ve her çağıranda çalışıyor. Kayıt defteri ve 19041 ikilileri değişmedi.
- **Sonuç (`kdlogs\lui22.txt`, `lui22a.png`):**
  - Log: `cci: Win7 class 548968f5 -> authu7 direct 00000000`. Çerçeve yolu rva fe60, dil çubuğu boyama yolu rva 463f8.
  - Ekranda "TR" düğmesi doğrudan Win7 arka planının üzerinde duruyor; turkuaz şerit yok.
- **Kalanlar:** bg_hooks teşhis kancaları hâlâ etkin (yalnızca log). Başlat menüsündeki kapatma düğmesi metni ve boş tepsi balonu duruyor.

## N18 Faz C.16 — Başlat menüsü kapatma düğmesi metni

- **Sorun:** Win7 Başlat menüsünün sağ alt köşesindeki kapatma düğmesi yazısızdı (C.10/C.10b'den beri kalan iş).
- **Teşhis (`uxthem7.c` → `x7_textlog`):**
  - Win7 kopyasına giden `DrawThemeText(Ex)` çağrıları loglandı (`kdlogs\c16a.txt`).
  - Düğme metni `StartPanelPriv` part 37 ile, başarıyla (hr=0) ama **boş dizeyle** çiziliyordu: `part=37 state=1 '' ... dtt=00002000`.
  - Yani sorun çizimde değil, metnin kaynağındaydı.
- **Kök neden (REA/Ghidra, Win7 `explorer.exe`):**
  - `FUN_10001997c`, kapatma bölmesini kurarken `CoCreateInstance({14ce31dc-abc2-484c-b061-cf3416aed8ff}, CLSCTX_INPROC)` çağırıyor. Bu CLSID "Authentication UI Shutdown Choices".
  - Düğme metnini ve seçenekleri bu nesneden alıyor: vtbl +0x28 seçenek maskesi, +0x58 seçenek adı.
  - HKCR'de bu CLSID `%SystemRoot%\system32\authui.dll` yoluna bağlı, o da 19041 authui. Win7 explorer, Win7 arayüzüyle uyumlu olmayan 19041 nesnesini aldığı için metin boş geldi.
  - Explorer ayrıca {a0d018ee} "Logon Sound" sınıfını da aynı yoldan oluşturuyor.
- **Çözüm (uyumluluk katmanı, `uxthem7.c` → `exp_hook` / `exp_cci`):**
  - uxthem7 zaten Win7 explorer'a yükleniyor. İlk `OpenThemeData` çağrısında, yalnızca süreç `explorer.exe` ise explorer'ın kendi IAT'indeki `CoCreateInstance` yönlendiriliyor.
  - {14ce31dc} ve {a0d018ee} için `authu7.dll!DllGetClassObject` → `CreateInstance` kullanılıyor; bu, lui7'nin kullandığı aynı Win7 authui kopyası. Diğer tüm CLSID'ler özgün `CoCreateInstance`'a gidiyor.
  - Kayıt defteri, diğer süreçler ve 19041 ikilileri değişmedi. Win7 explorer'a yama yapılmadı.
- **Sonuç (`kdlogs\c16b.txt`, `c16b_start.png`):**
  - Log: `explorer CoCreateInstance 14ce31dc -> Win7 authu7 00000000`, `a0d018ee -> ... 00000000`, `part=37 state=1 'Kapat'`.
  - Ekranda Başlat menüsünün kapatma düğmesi "Kapat" yazıyor; bu, Win7 Türkçe varsayılanı.
- **Kalanlar:**
  - Düğmenin yanındaki ok menüsü (Kullanıcı Değiştir / Oturumu Kapat / Kilitle / Yeniden Başlat…) doğrulanmadı. Tek deneme tıklamasında Başlat menüsü kapandı, açılır menü görüntüde yoktu.
  - Kapat'a basıp gerçek kapatma da denenmedi.
  - `x7_textlog` teşhis logu etkin (ilk 80 çağrı).
  - Tepsinin üstündeki boş balon duruyor.

### C.16b — Kapatma ok menüsü doğrulaması

- **Test yöntemi:**
  - QMP fare olayları (`qmp_ui.py move/click`) misafirde imleci hareket ettirmiyor. İmleç hep (513,385)'te kalıyor ve "tıklama" Not Defteri'ne gidip Başlat menüsünü kapatıyordu (c16b/c16c'deki ilk denemeler).
  - Bunun yerine klavye kullanıldı: Win → Sağ ok (Kapat düğmesine odak) → Sağ ok (ok menüsü). Enter'a basılmadı, gerçek kapatma yapılmadı.
- **Sonuç (temiz açılış, kompozisyon açık; `kdlogs\c16d.txt`, `c16d_c.png`):**
  - Ok menüsü Win7 `BaseBar` + `ToolbarWindow32` (tema `StartMenu::Toolbar`, Win7 kopyası) olarak açılıyor.
  - Öğeler: Kullanıcı değiştir, Oturumu Kapat, Kilitle | Yeniden Başlat | Uyku (soluk; VM'de S3 yok), Hazırda Beklet.
  - Öğeler Win7 Shutdown Choices nesnesinden (authu7) geliyor; C.16 yönlendirmesi olmadan bu menü de boş olurdu.
- **Yan gözlemler:**
  - c16c'de, araya `winprobe` (SYSTEM → oturum 1 CreateProcessAsUser) ve fare denemeleri girdikten sonra DWM bir kez yeniden başladı (`DwmStopRedirection` → `DwmInitializeTransport`) ve görev çubuğu temel moda düştü. Temiz açılışta (c16d) yalnızca menü açmak bunu tetiklemedi.
  - Kompozisyon açıkken "Hazırda Beklet" ipucu balonu çerçevesiz ve boş görünüyor; temel modda (c16c_h) metniyle düzgün çiziliyor. Bu, tepsideki boş balonla aynı kökten (camda tooltips_class32 çizimi) olabilir. Sıradaki iş olarak not edildi.

## N18 Faz C.17 — Compositing modunda boş tooltip/balon

- **Sorun:** Compositing (Aero) açıkken tooltip'ler ve tepsi balonları boş görünüyordu. Ekranda yalnızca SysShadow gölgesi vardı; gövde, çerçeve ve metin yoktu. Örnekler: tepsinin üstündeki boş balon çerçevesi ve kapatma menüsündeki "Hazırda Beklet" tooltip'i. Temel (basic) modda aynı tooltip'ler doğru çiziliyordu.
- **Teşhis (`kdlogs\c16d.txt`):**
  - Tooltip sprite'ı (örn. `060f0800`, tooltips_class32) yönlendirme yüzeyini ilk UpdateSprite'ta **0×0** boyutla alıyor (`new surf 01120801 ... cx=0`). dwmtrans `surf_flag` yalnızca bu ilk seferde "yeni yüzey" bayrağını (+0xc |= 0x10) koyuyordu.
  - Pencere büyüdüğünde (cx=433) yüzey tutamacı aynı kalıyor, bu yüzden bayrak bir daha konmuyordu.
  - Win7 DWM 0×0 bitmap'e bağlı kaldı ve yüzeyi hiç okumadı. Tooltip yüzeyleri (01120801, 0512075f) için hiç `HLSurfGetDirtyRgn` çağrısı yok.
  - Gölge (SysShadow) yüzeyini ilk anda tam boyutla aldığı için görünüyordu.
  - Alfa sönme (fade) değerleri (BLENDFUNCTION SourceConstantAlpha 0→ff) ve bölge (0x40000081→0x40000016) çeviriyle doğru iletiliyordu; sorun bunlarda değildi.
- **Çözüm (uyumluluk katmanı, `compat\w7fwd\dwmtrans.c` → `surf_flag`):**
  - Her sprite için Win7 DWM'e son bildirilen yüzey boyutu (+0xb4 cx, +0xb8 cy) tutuluyor (`g_ssz`).
  - Yüzey tutamacı aynı kalsa bile boyut değişirse 0x10 yeniden konuyor ve Win7 DWM yüzeyi yeniden açıyor.
  - Log satırı: `DWMTR7: sprite X surf Y resized WxH -> +0x10 (C.17)`.
  - İkili yama yok; 19041 bileşenleri değişmedi.
- **Sonuç (`kdlogs\c17a.txt`):**
  - Log: `sprite 050f075b surf 0212075c resized 104x74`, `4a0f0662 ... 285x35`, `120f064d ... 290x40`.
  - `c17a_desk.png`: tepsi balonu artık yuvarlak köşeli gövdesi, anahtar ve kapatma simgeleriyle çiziliyor.
  - `c17a_tip.png`: kapatma menüsünde "Kullanıcı değiştir" tooltip'i metniyle görünüyor.
  - `c17a_tip2.png`: "Hazırda Beklet" tooltip'i ("Oturumunuzu kaydeder ve bilgisayarı kapatır…") compositing modunda metni ve çerçevesiyle görünüyor.
- **Kalanlar:** Tepsi balonunun başlık ve metni "Empty" olarak görünüyor. Bu ayrı bir sorun; büyük olasılıkla balonu oluşturan bileşenin metin kaynağıyla ilgili.

## N18 Faz C.18 — DirectX testi (64 bit çalışıyor, 32 bit/WOW64 katmanı eksik)

- **Görüntü yolu:**
  - Uygulamalar pencerelerine GDI ile çiziyor.
  - Win7 DWM pencereleri Direct3D ile birleştiriyor.
  - Adaptör "Microsoft Basic Render Driver" (WARP, `d3d10warp.dll`, ven 1414 dev 008c), yani CPU üzerinde yazılımsal DirectX.
  - Ekrana çıkış: 19041 `dxgkrnl` + `BasicDisplay.sys`, QEMU std-VGA.
- **Araçlar (`tools\guest\`):**
  - `runu.c`: SYSTEM ajanından komutu, oturum açmış kullanıcının jetonuyla (WTSQueryUserToken) winsta0\default üzerinde çalıştırır. Parola girilmez.
  - `d3dtest.c`: D3D9 HAL ve D3D11 (FL 11_0 → 9_1) cihazı açar, bir pencereye çizip Present eder, pikselleri geri okuyup dosyaya yazar. x64 ve x86 olarak derlenebilir.
- **64 bit sonuç (`kdlogs\dx1.txt`, `dx1_t.png`): çalışıyor.**
  - D3D9: `Direct3DCreate9` → adaptör 'Microsoft Basic Render Driver', HAL caps VS/PS 3.0, CreateDevice ve Present 0.
  - D3D9 geri okuma: px(5,5) = 00dc1e1e, px(80,80) = 001ec81e; ikisi de beklenen değer.
  - D3D11: CreateDeviceAndSwapChain(HARDWARE) 0, feature level 11_0, Present 0, geri okuma 001a33e6 (beklenen 1a33e5, yuvarlama farkı).
  - İki pencere de DWM kompozisyonunda doğru görünüyor: kırmızı zemin üzerinde yeşil dikdörtgen, mavi zemin.
- **Engel: 32 bit (WOW64) uyumluluk katmanı yok.**
  - SysWOW64'te çekirdek DLL'ler 19041 (N16y/N16z), geri kalan modüller Win7. x64 için yapılan ntdl7, krnl32w7, dwmap7 ve patchlist yönlendirmelerinin x86 karşılığı yok.
  - **dxdiag:** x64 dxdiag 32 bit bilgi için `SysWOW64\dxdiag.exe`'yi başlatıyor; o kopya düşüyor, x64 kopya (`/64bit` ile bile) onu beklerken takılıyor ve rapor yazılmıyor. Loader snaps (IFEO GlobalFlag 2) hataları:
    - Win7 x86 shlwapi ve shell32: ntdll NONAME ordinal #1 (x64'teki ntdl7 sorunu) → C0000138.
    - Win7 x86 comctl32 v6: `KERNEL32!WerpNotifyUseStringResource` (x64'teki krnl32w7 sorunu) → C0000139.
  - **d3dtest32.exe:** süreç başlatılırken C0000139 ile düşüyor. Win7 `SysWOW64\dwmapi.dll`, 19041 x86 gdi32'de olmayan `SfmDxBindSwapChain`'i içe aktarıyor (x64'te bunu dwmap7 karşılıyor).
  - Sonuç: 32 bit DirectX uygulamaları (oyunların çoğu) ve dwmapi, shlwapi, shell32 ya da comctl32 v6 kullanan 32 bit Win7 programları açılamaz.
- **Yan gözlem:** Tepsi balonu bu açılışta gerçek metniyle göründü ("İletileri İşlem Merkezi'nde görüntüle"). C.17'deki "Empty" metni geçiciydi.
- **Sıradaki iş (önerilen):** WOW64 uyumluluk katmanı.
  - x86 `ntdl7` / `krnl32w7` / `dwmap7` derlemesi (19041 SysWOW64 ntdll, kernel32 ve dwmapi'den üretilecek).
  - SysWOW64 modüllerinde `impgap` taraması ve x86 patchlist'i.
  - `patch_import.py` için PE32 desteğinin kontrolü.
  - Ardından d3dtest32 ve dxdiag ile doğrulama.

## N18 Faz C.19 — WOW64 (32 bit) uyumluluk katmanı

- **Sonuç: 32 bit DirectX çalışıyor.** `d3dtest32.exe` (Win7 imajında, oturum kullanıcısı olarak `runu` ile):
  - D3D9 HAL aygıtı ("Microsoft Basic Render Driver", d3d10warp) çalışıyor; Present ve geri okuma doğru (`00dc1e1e` / `001ec81e`).
  - D3D11 HARDWARE aygıtı FL 11_0 ile açılıyor; Present ve geri okuma doğru (`1a33e6`).
  - Pencereler ekranda doğru çiziliyor (kdlogs\c19_9.png).
  - 32 bit dxdiag (`SysWOW64\dxdiag.exe /t`) ve 64 bit dxdiag (32 bit kopyayı başlatıyor) raporu yazıyor: DirectX 11, "DDraw Status: Enabled".
  - "D3D Status: Not Available" görünüyor. Win7 dxdiag bunu ekran sürücüsünün (Standart VGA, Win7 D3D UMD yok) yeteneklerinden okuyor; D3D API'si WARP üzerinden çalışıyor (d3dtest32).
- **Katman (x64'ün ikizi, yalnızca kullanıcı modu içe aktarma yönlendirmesi):**
  - `compat\w7fwd\out32`: x86 `ntdl7`, `krnl32w7`, `dwmap7` ve `w7shellfolders-compat-forwarder-l1-1.dll` (shfold7).
    - `build.ps1` artık ikinci bir vcvars32 geçişi yapıyor.
    - Dışa aktarma listeleri 19041 SysWOW64'ten üretiliyor (`gen.py --x86`, `fwd.py`).
  - x86 stdcall saplamaları: Win7 x86 ikililerinden okunan `ret N` değerleriyle, argüman baytları birebir.
    - ntdll #1=4, #2=0x10, #3=0x20, #4=0x1c, #5=0, #6=8, #7=0.
    - WerpNotifyUseStringResource=4, NlsEventDataDescCreate=0x10, NlsWriteEtwEvent=0x14, IsTimeZoneRedirectionEnabled=0, RegKrnGetGlobalState=0, PrivIsDllSynchronizationHeld=4 (PEB fs:0x30, LoaderLock +0xA0, OwningThread +0x8, TID fs:0x24).
    - dwmapi #115=4, #120=8, #125=0xc, #126=8, #129=4, #130=0.
    - Forward edilen #100/#101/#128'in boyutları Win7 ile 19041 arasında aynı (0x20/0x18/4).
  - `compat\w7fwd\patchlist32.txt`: 58 Win7 SysWOW64 modülü (kdlogs\impgap_wow.txt'ten üretildi).
    - ntdll ordinal 1..7 kullanan 46 modül → `ntdl7`.
    - kernel32 adları → `krnl32w7`: crypt32, intl.cpl, timedate.cpl, tzutil, shell32 ve x86 WinSxS comctl32 v6.
    - dwmapi özel ordinalleri → `dwmap7`: d3d8, ddraw, Magnification, themecpl, explorer, AltTab.
    - 19041 x86 d3d9'un shellfolders api-set'i → shfold7 (x64'teki gibi).
  - `stage_w10k.ps1`: SysWOW64'e 19041 x86 DirectX seti konuyor: dwmapi, d3d9, d3d11, d3d10, d3d10core, d3d10_1, d3d10_1core, dxgi, d3d10warp, dxcore, d3dcompiler_47.
    - Bunlara ek olarak `userenv` + `RpcRtRemote` (Win7 olanlar kernelbase!Bem* istiyor) ve `ntmarta` geliyor.
    - Ardından patchlist32 uygulanıyor. Stage çıktısı: "WOW64: ... (14), 58 Win7 SysWOW64 modules re-pointed".
- **Engel 1 — x86 linker alt çizgi atıyor (çözüldü):**
  - `/EXPORT:_wcsicmp=ntdll._wcsicmp` x86'da `wcsicmp` olarak çıkıyor; 95 ntdll ve 8 kernel32 adı (_lclose, ...) bozuluyordu.
  - Belirti: Win7 x86 shlwapi → `_wcsicmp` bulunamadı → d3dtest32 C0000139 (loader snaps).
  - Çözüm: `gen.py --x86` `_` ile başlayan adlara bir `_` daha ekliyor. Artık dışa aktarma adları 19041 hedefleriyle birebir aynı (fark 0).
- **Engel 2 — ntmarta (çözüldü):**
  - 19041 x86 advapi32 `SetEntriesInAclW`/`GetSecurityInfo` gibi adlar için api-ms-win-security-provider (ntmarta) dosyasını gecikmeli yüklüyor; Win7 ntmarta'da bu adlar yok (`LdrpRedirectDelayloadFailure`).
  - x64'te ntmarta zaten `$Core10`'da. x86 listesine de eklendi.
  - Not: agent (SYSTEM) TrustedInstaller sahipli SysWOW64 dosyalarını canlı değiştiremiyor; değişiklik stage üzerinden yapıldı.
- **32 bit dxdiag'de aralıklı çökme — çözüldü, bkz. N18 Faz C.19b:**
  - Hata: `c0000005`, EIP=0x2003 (yürütme). Yığındaki çağıran adres (`6b229265`) artık eşlenmemiş bir bölgede, yani sonradan boşaltılmış bir modülde.
  - Görülme: iki ayrı açılışın ilk dxdiag çalıştırmalarında ve bir kez 64 bit dxdiag'in çocuğu olarak.
  - Aynı açılışta sonraki 4 çalıştırma (tek başına, d3dtest32 ile eşzamanlı, 64 bit üstten) temiz bitti ve rapor yazdı.
  - İnceleme aracı: `tools\guest\wow64ctx.c` (WOW64 bağlamı, yığın ve modül listesi; adres → eşlenmiş dosya).
  - Sıradaki adım: açılış sonrası ilk çalıştırmayı loader snaps + wow64ctx ile yakalayıp boşaltılan modülü bulmak.
- Kanıtlar: kdlogs\c19.txt, c19b.txt (kd), c19_*.png, dx32.txt, dx64b.txt, build_c19c.txt, stage_c19b.txt (not: bu dosya C.19b stage'i ile üzerine yazıldı).

## N18 Faz C.19b — 32 bit dxdiag EIP=0x2003 çökmesi: Win7 ddraw + 19041 WARP UMD

**Sonuç:** Kök neden bulundu ve düzeltildi. Win7 ddraw.dll, 19041 kullanıcı modu sürücüsüne (d3d10warp, Basic Render) Win7 boyutunda bir aygıt geri çağrı tablosu veriyor. 19041 warp ise tablonun WDDM2 boyutunda olduğunu varsayıp sondaki bir girişi çağırıyor ve bu giriş yığındaki rastgele veri. ddraw artık 19041 sürümü; düzeltmeden sonra 5 dxdiag çalıştırmasında çökme yok.

- **Yakalama:**
  - Taze açılışta ilk dxdiag + d3dtest32 eşzamanlı çalıştırıldı ve hata penceresi açık kalırken süreç incelendi.
  - Pencere: "The instruction at 0x...2003 referenced memory at 0x...2003".
  - Araç: `tools\guest\wow64ctx.c`. Yeni x86 derlemesi `C:\wow64ctx32.exe`, hedefin 32 bit ntdll boşaltma izini (`RtlGetUnloadEventTraceEx`) basıyor. `@adres` argümanı o adresten 64 dword döküyor.
- **Kanıt zinciri** (dosyalar: `kdlogs\c19b_c32.txt`, `c19b_c64.txt`, `c19b_s1.png`):
  - Yığındaki istisna CONTEXT'i: Eip=0x2003, Esp=0107dd54.
  - [Esp]=`74c5d44a`. Bu adres d3d10warp içinde (taban 74be0000, RVA 0x7d44a; dosyadaki taban 0x10000000).
  - `dumpbin /disasm` ile 0x1007d42e–0x1007d448:
    `esi=[[this+0x6D8]+0x8C]` → `__guard_check_icall` → `call esi`.
    Yani warp, geri çağrı tablosunun 35. girişini (+0x8C) çağırıyor.
  - this=01268e38. [this+0x6D8]=0126d424, warp'ın kendi yığın (heap) kopyası.
  - Kopyanın ilk 23 girişi Win7 ddraw fonksiyonları (742c…–7430…). Sonrası ddraw'ın yığınından taşan çöp; +0x8C = `00002003`.
  - 0x2003, `D3D_UMD_INTERFACE_VERSION_WIN7` değeri ve ddraw'ın yığınında kalmış.
  - Yığındaki daha üst çerçeveler Win7 ddraw'a ait (742ca087, 743058c0, …). dxdiagn bilgi toplarken DirectDraw nesnesi açıyor.
  - Aralıklı olmasının nedeni: tablonun dışındaki değer o anki yığın içeriğine bağlı. Değer 0 olduğunda warp o yolu atlıyor.
  - Önceki çöküşlerdeki `6b229265` adresi aynı warp yolunun başka bir yükleme tabanındaki kopyası olmalı. Warp sürecinde 3 kez yüklenip boşaltılıyor (boşaltma izi: d3d10warp ×3, d3d9 ×2).
  - dwmapi, ntdl7 ve krnl32w7 katmanları çöküşle ilgisiz.
- **Düzeltme** (yalnızca kullanıcı modu, 19041 dosya kopyası; d3d9/dxgi emsali):
  - `tools\stage_w10k.ps1`, x64 listesi: `ddraw.dll` 19041 oldu. x64'te de aynı Win7 ddraw → 19041 warp yolu var.
  - `$Dx32` listesine `ddraw d3d8 d3dim d3dim700` eklendi. Bunlar UMD'yi doğrudan süren Win7 x86 DDI istemcileri; 19041 x86'da dördü de var, x64'te yalnız ddraw var.
  - `patchlist.txt` / `patchlist32.txt`: `ddraw.dll` ve `d3d8.dll` satırları (dwmapi=dwmap7) kaldırıldı. 19041 dosyalar yamalanmamalı. Bu satırlar scratchpad'deki mkpl32.py'den de çıkarıldı.
  - İçe aktarma denetimi: `impgap.py` (statik + DELAY=1) 19041 x86 ddraw/d3d8/d3dim/d3dim700 için `_scratch\wow7mix` üzerinde eksik ad bulmadı.
  - Stage çıktısı: "Ntdll10: ... 99 Win7 modules re-pointed", "WOW64: ... (18), 56 Win7 SysWOW64 modules re-pointed".
- **Doğrulama** (açılış `kdlogs\c19b_2.txt`):

  | Çalıştırma | Sonuç |
  |---|---|
  | A: açılıştan hemen sonra 64 bit dxdiag (32 bit çocuk) + d3dtest32 | temiz; 32 bit rapor "DDraw Status: Enabled, **D3D Status: Enabled**" (önceden "Not Available") |
  | B: SysWOW64 dxdiag, d3dtest32 ve C ile eşzamanlı | temiz, tam rapor |
  | C: B ile eşzamanlı ikinci SysWOW64 dxdiag | çökme yok. Kısa rapor "Previously: Crashed in system information": B'nin çalışırken bıraktığı aşama işaretini görüp bilgi toplamayı atladı; iki dxdiag'i aynı anda çalıştırmanın yan etkisi |
  | D: 64 bit dxdiag; E: SysWOW64 dxdiag (eşzamanlı) | ikisi de temiz, D3D Enabled |

  Ekran görüntüleri (`c19b_s2.png`, `c19b_s3.png`): hata penceresi yok. Raporlar: `kdlogs\c19b_dxA..E.txt`.
- **Not:** Görev çubuğunda "Empty / Empty" başlıklı bir bildirim balonu görülüyor. Kaynağı incelenmedi; bu çöküşle ilgisi gösterilmedi.
- **Sınır:** Çöküş önceden 7 çalıştırmada 3 kez görülmüştü; düzeltme sonrası 5 çalıştırma temiz. Kök neden yapısal olarak giderildi (19041 ddraw tam tabloyu veriyor), ancak çalıştırma sayısı istatistiksel kanıt için sınırlı.

## N18 Faz D — Sürücü uyumluluğu: envanter (2026-12-03)

**Amaç:** 19041 çekirdeği altında hangi çekirdek sürücülerinin hâlâ Win7 olduğunu ve hangilerinin çalışmadığını canlı sistemden çıkarmak.

- **Araç:** `tools\guest\drvinv.c` (x64; agent ile SYSTEM olarak çalışıyor). Üç bölüm basıyor:
  - `mod`: yüklü çekirdek modülleri ve dosya sürümleri.
  - `svc`: sürücü servisleri; başlangıç türü, durum, çıkış kodu ve yol.
  - `dev`: PnP aygıtları; problem kodu, servis ve donanım kimliği.
- Misafirdeki PowerShell (Win7 PS 2) hiç çıktı vermeden 4 koduyla çıkıyor; `tools\guest\drvinv.ps1` bu yüzden kullanılamadı. Bu ayrı bir kullanıcı modu bulgusu.
- Çıktı: `kdlogs\d1_drvinv.txt`. Açılış günlüğü: `kdlogs\d1.txt`.
- **Son çökmeler:** kd günlüklerindeki son bugcheck'ler 28–29 Kasım tarihli:
  - 0x3B ×4: bn125, bn156, bn157, bn173.
  - 0x50 ×2: bn76, bn99.
  - 0x4E ×1: bn75.
  - Ek olarak bt23/bt25'te TDI.SYS+0x24ad (0x3B) görüldü.
  - C.x açılışlarında bugcheck yok.

### Yüklü modüller: 123 toplam, 57'si 19041, 58'i Win7, 8'i üçüncü taraf/WDF
- **19041:** çekirdek, hal, CLFS/tm, CI, cng, ksecdd/ksecpkg, ACPI, pci, depolama (storahci/storport/disk/classpnp/partmgr/volmgr/volsnap/mountmgr/fvevol), Ntfs, fltmgr, fileinfo, npfs/msfs, dxgkrnl/dxgmms2/BasicDisplay/BasicRender/monitor/watchdog, win32k üçlüsü, cdd, condrv, hidparse, msrpc.
- **Win7, hepsi yüklü ve çalışıyor görünüyor:**
  - Ağ yığını: ndis, NETIO, tcpip, fwpkclnt, afd, TDI, tdx, netbt, netbios, pacer, wfplwf, nsiproxy, tcpipreg, lltdio, rspndr, wanarp, tunnel, ndiswan/ndistapi/raspptp/rasl2tp/raspppoe/rassstp/AgileVpn, NDProxy, mpsdrv.
  - SMB/redirector: mup, rdbss, csc, dfsc, bowser, mrxsmb, srv, srv2, srvnet.
  - Diğerleri: HTTP, ks, luafv, peauth, spldr, termdd, rdpbus, umbus, CompositeBus, swenum, mssmbios, blbdrive, Beep, Null, Fs_Rec, vmstorfl, msahci.
  - Giriş ve seri: kbdclass, mouclass, i8042prt, parport, serial, serenum.
- **Üçüncü taraf:** e1q60x64 (Intel 82574L, Win7 kutu sürücüsü 11.0.5.21), amdxata, secdrv, WDF 1.31 (19041).

### Çalışmayanlar
| Bileşen | Belirti | Not |
|---|---|---|
| SMB istemcisi | LanmanWorkstation 1068 (bağımlılık). kd: `MRxSmb10 failed to load with c00000fb`. mrxsmb servisi STOPPED/1077 ama modül bellekte; `sc start` → 1056 | Win7 rdbss/mrxsmb'nin 19041 çekirdeği/mup ile kaydı |
| SMB sunucusu | LanmanServer çıkış 2/2. srvnet STOPPED/1077 (modül yüklü) | aynı aile |
| `ipconfig` / `route print` | ipconfig hiç bağdaştırıcı listelemiyor. route print: "The procedure number is out of range" (RPC_S_PROCNUM_OUT_OF_RANGE) | Çekirdek yığını çalışıyor: `netsh interface ipv4 show interfaces` Loopback ve "Yerel Ağ Bağlantısı"nı *connected* gösteriyor. Sorun kullanıcı modu RPC sürüm farkı (nsi/iphlpapi tarafı, araştırılacak) |
| RDPCDD / RDPENCDD / RDPREFMP | başlangıçta 31 | Win7 RDP görüntü sürücüleri 19041 win32k ile çalışmaz. Beklenen durum, RDP kapsam dışı |
| discache | 31 | Win7 sürücüsü, düşük önem |
| İşlemci aygıtları (ACPI\AuthenticAMD ×4) | prob 28, sürücü kurulmamış (amdppm/processr Win7, demand) | Güç yönetimi yok. TCG'de etkisiz |
| ROOT\LEGACY_* düğümleri | prob 28/37/39 | Win7 Enum'undan kalma eski düğümler. 19041 bunları kullanmıyor, kozmetik |

### Değerlendirme
- Depolama, ekran, dosya sistemi ve güvenlik zinciri zaten 19041 ve sorunsuz.
- Asıl risk ağ ve SMB yığını: Win7 sürücüleri yükleniyor, ama SMB çalışmıyor, kullanıcı modunda IP yönetimi bozuk ve geçmişteki 0x3B TDI çökmeleri bu yığından geliyor.
- Karar bekleyen seçenekler:
  - (A) ağ ve SMB yığınını kullanıcı modu NSI/iphlpapi tarafıyla birlikte 19041'e taşımak;
  - (B) Win7 sürücülerini tutup tek tek uyumluluk eklemek.

## N18 Faz D.1 — Ağ/SMB yığınını 19041'e taşıma (seçenek A) (2026-12-03)
Kullanıcı kararı: "A: move it to 19041". Win7 ağ/SMB çekirdek yığını ve onunla konuşan kullanıcı modu parçaları 19041 kopyalarıyla değiştirildi.

### Yapılanlar
- **Kapanış hesabı:** `tools\netstack10.py`. Tohum: ndis, netio, tcpip, afd, mup, rdbss, mrxsmb*, srv*, wfplwf vb. 19041 içindeki statik import kapanışından, misafirde hâlâ Win7 olan ya da eksik bağımlılıklar çıkarıldı. Sonuç: **37 sürücü + 12 DLL** `stage_w10k.ps1 -Net10` ile hazırlanıyor.
  - Gömülü imzası olmayanlar için 19041 katalogları (Microsoft imzalı) CatRoot'a kopyalanıyor. CI/imza denetimi atlanmadı.
- **Eşleme ve atlamalar:**
  - Win7 `WfpLwf` servisi 19041'de yok → `WfpLwfs`'e eşlendi.
  - SMB1 (mrxsmb10/srv) kapalı tutuldu.
  - msquic bağımlılıkları eklendi.
- **Kullanıcı modu (NetUsr10):** `nsisvc winnsi dhcpcore dhcpcore6 wkssvc srvsvc bfe fwpuclnt mpssvc httpapi fwbase fwpolicyiomgr`. mpssvc, fwbase ve FWPolicyIOMgr'ı gecikmeli yüklüyor; bu ikisi sonradan eklendi ve 127 hatası 2'ye döndü.
- **MUI:** BFE 15100 hatası, 19041 `.mui` dosyaları eklenince kalktı.
- **NetworkSetup2 sentezi:** 19041 NDIS, Win7 hive'ında olmayan `Control\NetworkSetup2` ağacını okuyor. Kernel anahtarı (FilterList biçimi dahil) ve arabirim özellik torbası offline olarak üretiliyor.
- **`tools\hive_copy.py` yeni `raw` türü:** `set:Key\=raw:ffff0007:hex` biçiminde. İstenen tipte değer yazar; yol `\` ile biterse varsayılan (adsız) değeri hedefler. DEVPROP tipleri için gerekti.

### kd izi: NIC neden açılmıyordu (d1d → d1l)
Win7 e1q sürücüsü 19041 ndis altında AddDevice/Initialize aşamasında düşüyordu. Tek seferlik dönüş breakpoint'leriyle (`bu ndis!F "...bp /1 @$t1..."`) zincir izlendi. Statik incelemede 19041 `ndis.sys` dökümleri kullanıldı (`kdlogs\ndis_*.txt`).

- **Özellik torbasının yeri:** `...\Control\NetworkSetup2\Interfaces\{guid}\Properties\{fmtid}\%04x`.
  - Her özelliğin adsız değerinin kayıt tipi `0xFFFF0000 | DEVPROP_TYPE`:

    | Tip | Kod | Boyut |
    |---|---|---|
    | UINT32 | 0xFFFF0007 | 4 |
    | UINT64 | 0xFFFF0009 | 8 |
    | BOOLEAN | 0xFFFF0011 | 1 |
    | STRING | 0xFFFF0012 | UTF-16, null ile |

  - Eksik özellik ölümcül; tek istisna ndis'in "örtük" tablosundaki özellikler.
- **d1e/d1g:** AddDevice parametreleri eksikti. fmtid `{a111f1f4-…}`'ün şu özellikleri eklendi:
  - 0x10 ad "Ethernet";
  - 0x12 açıklama;
  - 0x0a ifType 6;
  - 0x0c;
  - 0x04 NetLuid (ifType 6, index 6);
  - 0x20/0x1e/0x22 BOOLEAN'lar.
- **d1h:** NDIS6 AddDevice denetimi için 0x0e (pid) = **0xE** gerekiyordu.
- **d1k/d1l:** `ReadNetworkInterfaceV2` için `{a111f200}\0006` ve `{a111f1f0}\0014` eklendi. Bunlarla `ndisIfInitializePhase2` arabirim bloğunu açılışta oluşturuyor.

### Sonuç (açılış d1l, `kdlogs\d1l.txt`, `kdlogs\stage_d1l.txt`)
| Bileşen | Durum |
|---|---|
| Açılış / masaüstü | ✅ bugcheck yok |
| e1qexpress (Intel 82574L) | ✅ RUNNING, arabirim 2 |
| IP | ✅ DHCP: 10.0.2.15/24, ağ geçidi 10.0.2.2, IPv6 link-local |
| ping 10.0.2.2 / nslookup | ✅ 2/2 yanıt. DNS 10.0.2.3 example.com'u çözüyor |
| netstat | ✅ çalışıyor (135, 139, 4966x dinliyor) |
| BFE, LanmanWorkstation | ✅ RUNNING |
| SMB çekirdek sürücüleri (mup, rdbss, mrxsmb, mrxsmb20, srvnet, srv2) | ✅ hepsi RUNNING (19041) |
| `route print` | ❌ → ✅ D.3'te çözüldü (19041 route.exe) |
| LanmanServer (srvsvc) | ~~❌ 127~~ → ✅ D.2'de çözüldü (19041 sscore/sscoreext/resutils/clusapi) |
| SMB istemcisi | ~~❌~~ → ✅ **yanlış teşhis, bkz. N18 Faz D.2.** Testteki UNC başı (`\\`) agent'ta tek `\` oluyordu, cmd yerel `C:\10.0.2.2` yolunu açtı |
| MpsSvc | ❌ çıkış 1066/2 (önceden 127) |
| WAN miniport'ları | prob 31. NetworkSetup2 girdileri yok, kabul edilebilir |

Not: QEMU'da `smb=` paylaşımı yok. Konak SMB'sine 10.0.2.2:445 üzerinden ulaşılıyor (D.2'de doğrulandı).

### Sonraki adımlar
1. ~~SMB istemcisi~~: D.2'de çözüldü, istemci çalışıyor.
2. LanmanServer 127: svchost (netsvcs) içinde `ntdll!LdrGetProcedureAddress*` → STATUS_PROCEDURE_NOT_FOUND'u yakalamak.
3. `route print`: hangi NSI çağrısının kısa tampon döndürdüğünü bulmak. Ardından route.exe/iphlpapi'yi 19041 yapmak ya da bir uyumluluk katmanı eklemek.

## N18 Faz D.2 — SMB izleme: istemci yanlış alarm, sunucu için 4 DLL (2026-12-03)

### 1. SMB istemcisi aslında çalışıyordu (test hatası)
- kd izi (d2a): mrxsmb ve csc rdbss'e kaydoluyor (`RxRegisterMinirdr` → 0). MUP'a UNC sağlayıcısı olarak da kaydoluyorlar (`FsRtlRegisterUncProviderEx2` → 0). Redirector başlıyor (`RxStartMinirdr` → 0).
- d2c–d2e: sunucu adlı hiçbir açma isteği `mup!MupCreate`'e ulaşmıyordu. `\GLOBAL??\UNC → \Device\Mup` bağlantısı ve aygıt yığını (FltMgr → Mup, yalnızca 19041 FileInfo filtresi) normaldi.
- d2f: cmd.exe'ye koşullu `NtQueryAttributesFile` kesme noktası (`$proc+5a8` görüntü adı, `$spat`) konunca gerçek ad göründü: `\??\C:\10.0.2.2\c$`. **`tools\agent.py` komut satırında `\\` tek `\`'ye iniyor.** cmd `\10.0.2.2\c$` aldı, yani bir UNC yolu değil, geçerli sürücüde göreli bir yol.
  - Agent ile UNC yazarken ters eğik çizgiler iki kat yazılmalı (`\\\\sunucu\\paylaşım`).
- Doğru kaçışla:
  - `\\10.0.2.99`: 53 (yol bulunamadı). Doğru davranış.
  - `dir \\10.0.2.2\c$`: "Access is denied". Konaktaki SMB sunucusu yanıt verdi.
  - `net use … /user:x x`: 1312 (SYSTEM'de açık kimlik bilgisi; ayrıca incelenmedi).
- **Sonuç: 19041 SMB istemci yığını (mup/rdbss/mrxsmb/mrxsmb20 + 19041 wkssvc) çalışıyor.** D.1'deki teşhis yanlıştı ve düzeltildi.

### 2. LanmanServer 127 → 4 eksik 19041 DLL
Hata, svchost (netsvcs) içinde kullanıcı modu kd izleriyle bulundu (`.process /i`, `bp /p <eproc> ntdll!LdrGetProcedureAddressForCaller`, `KERNELBASE!DelayLoadFailureHook`, `ntdll!LdrpReportError`):

| Sıra | Bulgu | Çözüm |
|---|---|---|
| 1 | srvsvc `SSCORE.DLL`'den `GetProcAddress` ile `SsCoreInitializeEx`, `SsCoreOpenInstance`, `*ForInstance` istiyor. Win7 sscore'da bunlar yok | 19041 `sscore.dll` |
| 2 | 19041 sscore → delay `ext-ms-win-smbshare-sscore` → `sscoreext.dll` misafirde yok (impgap DELAY=1) | 19041 `sscoreext.dll` (bunun `mi.dll` delay'i Win7'de yok; hook stub'ı döndürüyor, ölümcül değil) |
| 3 | srvsvc `GetProcAddress(RESUTILS, "ClusterFileShareCreate")` başarısız (`LdrpReportError`, çağıran srvsvc+0x28d60). Win7 resutils bu fonksiyonları dışa aktarmıyor | 19041 `resutils.dll` |
| 4 | 19041 resutils 10 statik import için 19041 `clusapi.dll` istiyor (ClusterRegCreateReadBatch, CreateClusterGroupEx …). clusapi 19041'in import açığı yok | 19041 `clusapi.dll` |

- `stage_w10k.ps1` NetUsr10'a `sscore sscoreext resutils clusapi` eklendi.
- Canlı doğrulama (çalışan VM'de dosya değişimi ile):
  - LanmanServer **RUNNING**, 0.0.0.0:445 LISTENING.
  - `net share smbt=C:\smbt` başarılı.
  - `type \\localhost\smbt\a.txt` ve `type \\127.0.0.1\c$…` dosyayı okudu; `dir \\localhost\smbt` listeledi.
  - C$, ADMIN$ ve IPC$ paylaşımları mevcut.

### 3. Yeni kd araçları
- **`tools\kdhost.ps1` canlı komut:** `kdlogs\kdin<N>.txt` içine yazılan satırlar kd stdin'ine aktarılıyor ve dosya siliniyor. kd bunları bir sonraki kesmede çalıştırıyor. Böylece her kesme noktası değişikliği için yeniden açılış gerekmiyor.
- **`tools\kdbreak.py <kd pid>`:** kd'nin gizli konsoluna bağlanıp CTRL_C gönderiyor (= breakin). Bazen ikinci deneme gerekiyor.
  - Misafirdeki `rundll32 kernel32.dll,DebugBreak` kd'ye düşmedi.
- **Ders:** sık çağrılan fonksiyonlarda tek seferlik dönüş kesme noktaları (`bp /1 @$t1`, `/t` ile bile) çok işlemcide bayat int3'e yol açıp hedefi durduruyor. Sıcak yollarda yalnızca giriş kaydı kullanılmalı.

### 4. Temiz açılış doğrulaması (d2h, `kdlogs\stage_d2b.txt`)
Yeniden hazırlanan imaj, canlı müdahale olmadan açıldı:

| Kontrol | Sonuç |
|---|---|
| Bugcheck | ✅ yok |
| LanmanServer, LanmanWorkstation | ✅ açılışta RUNNING |
| 0.0.0.0:445 | ✅ LISTENING |
| ping 10.0.2.2 | ✅ |
| `net share` + `type \\localhost\smbt\a.txt` | ✅ |
| `dir \\10.0.2.2\c$` | ✅ konaktaki sunucu yanıt veriyor ("Access is denied") |

Not: sscore/resutils/clusapi için en-US `.mui` dosyaları wim bağlamasından okunamadı ve atlandı. Yalnızca mesaj metinlerini etkiler.

**Kalan açıklar (D.1'den):** ~~`route print` (NSI yapı boyutu)~~ (D.3'te çözüldü), MpsSvc çıkış 2, WAN miniport prob 31.

## N18 Faz D.3 — `route print` / NSI yapı boyutu (2026-12-03)

### Teşhis
- Hata: `route print` → "Yazdırılamayan yol tablosu: The data area passed to a system call is too small." (ERROR_INSUFFICIENT_BUFFER, 122).
- İmajdaki sürümler: `nsi.dll` 10.0.19041.610, `iphlpapi.dll` 10.0.19041.1, `winnsi` 19041 (Net10). `route.exe` ise Win7 6.1.7600.
- Win7 `route.exe` NSI'yi **doğrudan** çağırıyor (`NSI.dll!NsiAllocateAndGetTable / NsiGetParameter / NsiSetAllParameters / NsiFreeTable`). Bu çağrılarda yol tablosu kayıtlarının boyutunu Win7 yapılarına göre veriyor. 19041 NSI sağlayıcısı (çekirdek `netio`/`tcpip`) farklı boyut beklediği için 122 dönüyor. Bu bir RPC/apiset sorunu değil, ikili ABI farkı. Win7 tarafında bunun için bir uyumluluk katmanı yazmak, her NSI nesnesinin yapısını çevirmek demek olurdu.
- Aynı hatanın diğer görünümleri:
  - `netstat -r` kendi içinde `route print` çalıştırıyor, bu yüzden aynı hatayı veriyor.
  - `ipconfig /all` "Tanınmayan veya eksik komut satırı" diyor (düz `ipconfig` çalışıyor).
  - `netsh interface ipv4 show route` "too small" veriyor (yardımcı: Win7 `netiohlp.dll`).
- Win7 `arp -a` tabloyu yazdırıyor ama sonunda yine "too small" basıyor.
- Etkilenmeyenler: `netstat -an`, `nbtstat -n`, `ping`.

### Çözüm: 19041 kullanıcı modu araçları (uyumluluk katmanı gerekmedi)
- `impgap`: 19041 `ROUTE.EXE`, `ARP.EXE`, `ipconfig.exe` ve `netiohlp.dll`, bu imaja karşı **0 eksik import** veriyor.
- Canlı deneme:
  - Önce `C:\r10` altında yan yana denendi (+ `en-US` MUI).
  - netiohlp için `HKLM\SOFTWARE\Microsoft\NetSh\netiohlp` geçici olarak `C:\r10\netiohlp.dll`'e yönlendirildi (snapshot, kalıcı değil).
  - 19041 araçlar Win7 netsh ana programıyla sorunsuz çalıştı.
- `tools\stage_w10k.ps1` → `-Net10` bloğuna eklendi:
  - `route.exe arp.exe ipconfig.exe netiohlp.dll` dosyaları wim'den kopyalanıyor. Kaynak dosya adı büyük/küçük harf duyarsız aranıyor (wim'de `ROUTE.EXE`); hedefte imajdaki ad korunuyor.
  - `en-US` MUI'leri önce `_scratch\w10x` (7-Zip ile `install.wim`'den çıkarılan) klasöründen alınıyor.
- Dil davranışı: Win7 `tr-TR\*.mui` dosyaları yerinde kalıyor. Bu dosyaların sağlama toplamı 19041 exe ile uyuşmuyor, yükleyici de en-US'e düşüyor. Sonuç: bu dört araç **İngilizce** çıktı veriyor, hata yok.
- Ders: ajan `put` hedefinde ters bölü kaçış olarak işleniyor (`C:\r10` → `\r` satır başı, dosya kayboldu). `put` hedeflerinde `C:/r10/...` biçimi kullanılmalı.

### Temiz açılış doğrulaması (d3b, `kdlogs\stage_d3.txt`, çıktı `kdlogs\d3b_net.txt`)
| Test | Sonuç |
|---|---|
| `route print -4` / `-6` | ✅ Arabirim listesi, IPv4/IPv6 tabloları, varsayılan yol 10.0.2.2 |
| `route add 192.168.77.0 … 10.0.2.2` / `route delete` | ✅ "OK!" / "OK!" (NsiSetAllParameters yolu) |
| `arp -a` | ✅ Hata satırı yok |
| `netstat -rn` | ✅ (sistemdeki route.exe artık 19041) |
| `ipconfig /all` | ✅ DHCP kirası, DUID, DNS 10.0.2.3, NetBIOS |
| `netsh interface ipv4 show route / show interfaces`, `ipv6 show address` | ✅ |
| `ping 10.0.2.2`, LanmanServer RUNNING | ✅ (D.2 gerilemesi yok) |
| "too small" sayısı | 0 |
| Bugcheck | yok |

### Kalan risk: NSI'yi doğrudan kullanan diğer Win7 modülleri
İmaj taramasında, `nsi.dll` import eden Win7 modülleri şunlar:
- IKEEXT
- WSDApi
- dbgeng
- dot3hc
- gpsvc
- hnetcfg
- inetmib1
- iphlpsvc
- ipnathlp
- iprtrmgr
- lltdsvc
- mprddm
- ncsi
- ndishc
- netcfgx
- netcorehc
- netiougc
- netman
- netprofm
- nlahc
- nlasvc
- nshwfp
- perfctrs
- pla
- rasmans
- rasppp
- ssdpsrv
- sstpsvc
- ucmhc
- vpnike
- wlanmsm

Bu modüllerden şu servisler sorunsuz RUNNING durumda: NlaSvc, netprofm, iphlpsvc, Netman, gpsvc. Bu modüller muhtemelen yapısı değişmemiş NSI nesnelerini kullanıyor ya da hatayı yutuyor. IKEEXT, RasMan, lltdsvc ve PolicyAgent hiç başlatılmamış (1077). Bu modüller ancak somut bir arıza görülürse ele alınacak; 19041 sürümleri daha derin bağımlılıklar getiriyor.

**Kalan açıklar:** ~~MpsSvc çıkış 2~~ (D.4: 1066/2 çözüldü, kalan 1067 izole edildi), WAN miniport prob 31, SSDPSRV 1068 (bağımlılık).

## N18 Faz D.4 — MpsSvc (Windows Güvenlik Duvarı) çıkış 2 / 1067 (2026-12-04)

**Belirti:** MpsSvc `WIN32_EXIT 1066 / SERVICE_EXIT 2` ile duruyordu. Ara düzeltmelerden sonra servis RUNNING'e çıkıp
hemen çöktü (1067). Paylaştığı svchost (`-k LocalServiceNoNetwork`: DPS, PLA, BFE, WwanSvc,
CoreMessagingRegistrar) da onunla birlikte düştü.

**Yöntem (kd):** Çalışan svchost'a `.process /i` ile girip `bp /p <EPROCESS> sechost!SetServiceStatus` kuruldu ve
START_PENDING anında durdu. `FwComponentsInitialize` içindeki her bileşen çağrısının `eax` dönüşü loglandı
(`callrets.py`). Çökme için genel `bp ntdll!KiUserExceptionDispatcher` kuruldu, yalnız `c0000005` durduruldu, ardından
`.cxr @rsp`, `dq <rsp>` ve `ln`/`ub` ile dönüş adresi çözüldü.

| # | Hata | Kök neden | Düzeltme (stage_w10k.ps1) |
|---|------|-----------|---------------------------|
| 1 | 1066/2, `FwMoneisInitialize` | `MpsSvc\Parameters\AppCs`, `ACService`, `FirewallPolicy\RestrictedServices\AppIso`, `Mdm`, `RestrictedInterfaces` yok. Elle oluşturulunca erişim 5: 19041 SD'si yalnız `NT SERVICE\MpsSvc`'ye yazma veriyor | `hive_copy.py` yeni `sd:<key>` öneki (sahip, grup ve DACL'yi de kopyalar). Net10 SYSTEM düzenlemelerine eklendi |
| 2 | 1066/2, `FwHttpProxyInitialize → FwHttpProxyLoadGroupPolicyConfig` | `PolicyManager_GetPolicyString` 0x80070002 döndürüyor: `SOFTWARE\Microsoft\PolicyManager\default` (politika tanımları, ör. NetworkIsolation) yok | SOFTWARE hive_copy'ye `Microsoft\PolicyManager\default` eklendi (17433 değer) |
| 3 | RUNNING'den sonra AV, `ntdll!LdrpDispatchUserCallTarget` (CFG, hedef 0) | `FWPolicyIOMgr!FWGPLock` NULL olan `g_pFwGPLockFn`'yi çağırıyor. Bu işaretçiyi 19041'de `FWPolicyIOMgr`'ın yüklediği **`wfapigp.dll`** dolduruyor (`FWSetGPHelperFnPtrs(EnterCriticalPolicySectionExStub, LeaveCriticalPolicySectionInternalWorker)`). Misafirdeki Win7 wfapigp bunu yapmıyor | `$NetUsr10`'a `wfapigp` eklendi (19041 kopyası). `w7fwd: wfapigp.dll not patched (2)` uyarısı beklenen bir durum, dosya artık 19041 sürümü |
| 4 | Yine AV (CFG, hedef 0), `mpssvc!GetCurrentProfiles+0xd4` | mpssvc, netprofm servisinden `INetworkListManagerPrivate` `{D0074FFD-570F-4A9B-8D69-199FDBA5723B}` arayüzünü alıyor (`CoUnmarshalInterface`) ve vtable `+0xE8`'i (29. metod) çağırıyor. Win7 netprofm/npmproxy bu arayüzü **18 metotla** sunuyor (`NumMethods=18`), dolayısıyla yuva NULL | **Henüz çözülmedi.** Etkiyi sınırlamak için MpsSvc 19041'deki gibi kendi svchost'una alındı: `ImagePath = svchost.exe -k LocalServiceNoNetworkFirewall -p` ve `Svchost\LocalServiceNoNetworkFirewall = mpssvc` (+ 19041 grup parametreleri) |

**Doğrulama (d4h, temiz açılış, stage_d4d):**

| Kontrol | Sonuç |
|---------|-------|
| BFE / DPS / CoreMessagingRegistrar / LanmanServer | RUNNING |
| MpsSvc | STOPPED, 1067 (yalnız kendi süreci çöküyor) |
| `route print` varsayılan rota | 0.0.0.0 → 10.0.2.2 |
| 445/TCP | LISTENING (v4 + v6) |
| `ping 10.0.2.2` | yanıt var |

**Kalan iş (MpsSvc'nin tam çalışması) — D.5'te çözüldü:** 30 metotlu `INetworkListManagerPrivate` için Ağ Listesi servisinin 19041
sürümü gerekiyor (`netprofmsvc.dll` + `netprofm.dll` + `npmproxy.dll` ve servis yapılandırması). Bu, Win7 kabuğunun
ağ simgesini ve Ağ Merkezi'ni de etkileyeceği için ayrı bir adım olarak ele alınmalı. Diğer seçenek bir uyumluluk
katmanı: yuva 29'u E_NOTIMPL döndüren bir sarmalayıcı. Bu durumda `GetCurrentProfiles` profil bilgisini alamaz.

**Dersler:**
- kd'de en fazla 32 kesme noktası kurulabiliyor. Fazlası sessizce yok sayılıyor, süreçte bayat kalan bp'ler de servisi öldürüyor (1067).
- Sık çağrılan ntdll fonksiyonlarına (`NtOpenKey`, `LdrpDispatchUserCallTarget`) genel bp kurmak sistemi kilitliyor. İstisna yolu (`KiUserExceptionDispatcher` + kod filtresi) yeterince seyrek.
- Komutun ortasına kurulan bp (`+0x9d`) svchost'u AV ile düşürdü. Ofsetler `uf` çıktısındaki komut sınırlarından alınmalı.
- Ajanın `put` hedefi `C:\r10\...` olunca `\r` satır başına dönüşüyor. Hedeflerde `/` kullanılmalı.
- `mpstrace.sh` BFE PID'i boş geldiğinde `bp /p` genel bp'ye dönüşüyor ve VM donuyor. Betik önce PID'i doğrulamalı.
- İki svchost grubunun paylaşımı (Win7 düzeni) bir servisin çökmesini beşine yayıyordu. 19041 servis düzenine uyulmalı.

## N18 Faz D.5 — 19041 Ağ Listesi / NLA servisleri (2026-12-04)

**Sorun (D.4'ten):** 19041 mpssvc, `GetCurrentProfiles` içinde netprofm servisinden aldığı
`INetworkListManagerPrivate` `{D0074FFD-…}` arayüzünün 29. yuvasını çağırıyor. Win7 netprofm bu arayüzü 18 metotla
sunuyor, yuva NULL kalıyor, CFG AV oluşuyor ve MpsSvc 1067 ile çöküyor.

**Düzeltme (stage_w10k.ps1, -Net10):**
- `$NetUsr10`'a eklendi: `netprofm netprofmsvc npmproxy nlasvc ncsi nlaapi` (19041). 19041'de Ağ Listesi ikiye
  ayrılmış: istemci `netprofm.dll` (COM inproc) ve servis `netprofmsvc.dll`. Servis `nlasvc`'ye bağımlı, `nlasvc` de
  `ncsi`'ye. Bu yüzden ikisi birlikte 19041 yapıldı.
- SYSTEM: `CCS\Services\netprofm` ve `CCS\Services\NlaSvc` 19041'den kopyalandı (ServiceDll `netprofmsvc.dll`,
  `-k LocalService -p` / `-k NetworkService -p`).
- SOFTWARE: `hive_comscan.py ... netprofm.dll npmproxy.dll` ile CLSID `{DCB00C01-…}` ve npmproxy'nin 18 arayüz kaydı
  eklendi (`{D0074FFD-…}` artık 19041 vekiliyle, 30 metot).
- en-US MUI'ler: `nlasvc`, `netprofmsvc` ve `ncsi` MUI'leri `wimmnt`'te okunamıyordu (BFE'deki 15100 riskinin aynısı).
  ISO'daki `install.wim` index 1'den 7-Zip ile `_scratch\w10x\1\...\en-US`'e çıkarıldı. Geçici wim silindi.
- Denetim: misafirde `nlaapi`/`ncsi`/`netprofm`'u import eden 14 Win7 modülünde `impgap.py` açık bulmadı.

**Doğrulama (d5a, temiz açılış, stage_d5b):**

| Kontrol | Sonuç |
|---------|-------|
| NlaSvc / netprofm (19041) | RUNNING |
| BFE / **MpsSvc** / DPS / LanmanServer | RUNNING (MpsSvc ilk kez kalıcı RUNNING) |
| `netsh advfirewall show currentprofile` | Ortak profil, Durum AÇIK |
| `NetworkList\Profiles` | profil oluştu (Category 0 = Ortak) |
| explorer / dwm | çalışıyor |
| 445/TCP, `ping 10.0.2.2` | LISTENING, yanıt var |

**Not:** Ajan bu açılışta yaklaşık 108 sn'de yanıt verdi, önceki açılışlarda 52-72 sn sürüyordu. Tek bir ölçüm olduğu
için NLA kaynaklı bir gecikme olup olmadığı izlenmeli. Win7 ağ simgesi ve Ağ Merkezi arayüzü henüz elle denenmedi.

**Kalan açıklar:** ~~WAN miniport prob 31, SSDPSRV 1068~~ (D.6'da kapatıldı).

## N18 Faz D.6 — WAN miniport ve SSDP/UPnP kapatıldı (2026-12-04)

**Karar (kullanıcı):** Evde gerekmiyorsa düzeltmeye uğraşmadan kaldırılacak.
- **WAN miniport'lar** (PPTP, L2TP, SSTP, IKEv2/AgileVPN, PPPoE, NdisWan IP/IPv6/BH): Windows'un **yerleşik** VPN ve
  PPPoE çevirmeli bağlantısı için kullanılıyor. Modem/router arkasındaki ev kullanımında gerekmiyor. OpenVPN,
  WireGuard gibi üçüncü taraf VPN'ler kendi bağdaştırıcılarını kurduğu için bunlara ihtiyaç duymuyor.
- **SSDPSRV/upnphost:** UPnP cihaz keşfi (akıllı TV, DLNA medya sunucusu, Ağ klasöründe bazı yazıcılar). İnternet,
  SMB dosya paylaşımı ve güvenlik duvarı bunlara bağlı değil. 1068'in nedeni, bağımlı olduğu `HTTP` sürücüsünün
  (http.sys) DriverEntry'de `c0000184` ile düşmesi.

**Değişiklik (stage_w10k.ps1, -Net10 SYSTEM düzenlemeleri):**
- `Enum\ROOT\MS_*MINIPORT\0000` ve `MS_NDISWAN{IP,IPV6,BH}\0000` için `ConfigFlags = 1` (CONFIGFLAG_DISABLED).
- `SSDPSRV` ve `upnphost` için `Start = 4` (devre dışı).

**Doğrulama (d6a, temiz açılış, stage_d6):** WAN miniport devnode'ları artık `CM_PROB_DISABLED` (prob 22), hata
yerine devre dışı görünüyor. SSDPSRV STOPPED (devre dışı) ve başlatma hatası yok. MpsSvc, netprofm ve LanmanServer
RUNNING. 445 portu ve ping çalışıyor. Ajan yaklaşık 52 sn'de yanıt verdi, yani D.5'teki 108 sn tek seferlik bir
gecikmeydi.

**Not:** `!devnode 0 1` çıktısında `HTTP` sürücüsü (`c0000184`) ve birkaç LEGACY_* kaydı da hatalı görünüyor. http.sys;
WinRM, IIS ve bazı uygulamaların yerel HTTP sunucuları için gerekli, ev kullanımında nadiren lazım. Şimdilik dokunulmadı.

## N18 Faz E.1 — Arayüz yavaşlığı ve ev kullanıcısı profili (2026-12-04)

**İstek:** Arayüzün neden yavaş olduğunu bulmak ve ev kullanıcısının ihtiyaç duymadığı servisleri kapatmak.

### Ölçüm: yavaşlığın asıl kaynağı
- **TCG (yazılımsal CPU emülasyonu, `-Tcg`):** En çok CPU yiyen `dwm.exe`. Basic Render sürücüsüyle kompozisyon CPU'da
  yapılıyor ve TCG her komutu yazılımda çeviriyor. Ölçümler (açılıştan ~birkaç dk sonra, tasklist CPU süresi):
  - Ev profili öncesi (e1a): dwm 2:17, Sistem Boşta 2:09, ajan ~143 sn.
  - Ev profiliyle (e1b): dwm 1:41, Boşta 2:53, 35 süreç, ~380 MB, ajan ~145 sn.
  - Servis kapatmanın etkisi sınırlı. Kapatılanların çoğu gecikmeli başlatma (delayed-start) olduğu için kazanç ilk
    dakikalardan sonra görülüyor (Boşta süresi arttı, dwm azaldı).
- **WHPX (donanım sanallaştırma, `-IrqOn`):** Aynı imajda dwm ~1 sn, en yoğun süreç ~1 sn, 34 süreç, ajan ~100 sn
  (e1w5). **Arayüz yavaşlığının asıl nedeni TCG.** Gerçek donanımda veya WHPX'te bu darboğaz yok.

### WHPX'in çökmesi ve düzeltmesi
WHPX açılışı her denemede bugcheck veriyordu:
- e1w: 0xA. e1w3: 0x139/1d (RB ağacı bozuk), `RtlRbInsertNodeEx` ← `serenum!SerenumDoEnumProtocol`.
- serenum kaldırıldıktan sonra e1w4: yine 0x139/1d. `!analyze`:
  `0x139_1d_INVALID_BALANCED_TREE_amdppm!RegisterKernelCStates` (`amdppm!EvtDevicePrepareHardware` →
  `ProcLibDeviceStart` → `RegisterKernelCStates`).
- **Kök neden:** İmajda **Win7 `amdppm.sys` (6.1.7600)** **19041 çekirdeğiyle** çalışıyor. Win7 güç yönetimi sürücüsü
  C-state kaydında 19041 çekirdeğinin beklediği yapıyla uyuşmuyor ve çekirdek havuzunu bozuyor. TCG'de sanal CPU
  AMD/Intel PPM'yi yüklemediği için görünmüyordu. **Gerçek bir AMD ev bilgisayarında da aynı çöküş olurdu.**
  (serenum'daki ilk 0x139 da büyük olasılıkla aynı bozulmanın başka yerde patlamasıydı.)
- **Düzeltme (stage_w10k.ps1, `$Drv10`):** `amdppm.sys`, `intelppm.sys`, `processr.sys` artık 19041 sürümleriyle
  (10.0.19041.546, Microsoft imzalı, install.wim) değiştiriliyor. Doğrulama (e1w5): WHPX açılışı bugcheck'siz, ajan yanıt veriyor.

### Ev profili (`-HomeProfile`, yeni anahtar)
Devre dışı (`Start = 4`):
| Servis | Ne işe yarar | Neden kapatıldı |
|---|---|---|
| WSearch | Windows Search dizinleyici | Sürekli disk/CPU, başlat menüsü araması dizinsiz de çalışır |
| SysMain | Superfetch | Açılışta yoğun disk okuma, sanal diskte faydası yok |
| WinDefend | Win7 Defender | İmza güncellemesi yok; koruma sağlamıyor, CPU harcıyor |
| wuauserv | Windows Update | Win7 güncellemeleri bu karışımdaki 19041 dosyalarının üzerine yazabilir |
| clr_optimization_v2.0.50727_32/_64 | .NET 2.0 ngen | Arka planda derleme, CPU |
| CscService | Çevrimdışı Dosyalar | Kurumsal ağ paylaşımları için |
| TrkWks | Dağıtılmış Bağlantı İzleme | NTFS bağlantılarını ağ üzerinden izler, evde gereksiz |
| PcaSvc | Program Uyumluluk Yardımcısı | Uyarı pencereleri, CPU |
| iphlpsvc | IPv6 geçiş tünelleri (Teredo/6to4/ISATAP) | Ev ağında gerekmiyor |

El ile (`Start = 3`): BITS (ihtiyaç olunca başlar), wscsvc (Güvenlik Merkezi; Defender/Update kapalı uyarısı vermesin diye).

**Ayrıca (Agent COM2 bloğu):** COM1/COM2'den `serenum` üst filtresi kaldırıldı (`del:...PNP0501\{1,2}\UpperFilters`). Yalnızca seri
porta takılan PnP fare/modemi tanıyor, evde kullanılmıyor.

### Kalan açıklar / sonraki adımlar
- Testler için mümkünse WHPX (`-IrqOn`) kullanılmalı. TCG ölçümleri arayüz hızını yansıtmıyor.
- WHPX'te dwm hâlâ CPU rasterleyici (Basic Render) üzerinde. Bir sonraki adım Aero saydamlık ve görsel efektlerin maliyetini
  WHPX'te ölçmek ve gerekirse ev profili için hafifletmek.
- Zamanlanmış görevler (defrag, CEIP, bakım) henüz incelenmedi.
- `HTTP` (http.sys) `c0000184` ve LEGACY_* devnode hataları duruyor (D.6 notu).

## N18 Faz E.2 — Gerçek donanım: Ventoy ile USB'den VHD boot (devam ediyor, 2026-12-04)

**Hedef:** İmajı bu laptopta (ASUS TUF A15 FA507NV: Ryzen 7 7735HS, Radeon 680M + RTX 4060 Laptop) Ventoy'un VHD boot
eklentisiyle USB'den açmak ve laptopun sürücülerini imaja eklemek. Ventoy diski: Realtek RTL9210 USB NVMe kutusu,
238 GB, exFAT (Ventoy, 1809+ çekirdekte VHD'nin exFAT üzerinde durmasına izin veriyor). Secure Boot kapalı.

**Stage (`-UsbBoot`, `-AddDrivers <dir>`):**
- 19041 boot yolu: `vhdmp`, `exfat`, `uaspstor` (RTL9210 UASP), `USBSTOR`. USBXHCI/Ucx01000/USBHUB3 ile birlikte `Start=0`.
  İmajdaki vhdmp/usbstor Win7 sürümüydü, uaspstor hiç yoktu. Servis anahtarları SYSTEM.19041'den alındı.
- 19041 giriş yığını: hidclass, hidi2c (I2C touchpad), hidusb, kbdhid, mouhid, kbdclass, mouclass, i8042prt, SpbCx,
  msgpioclx, msgpiowin32, acpiex.
- `stornvme Start=4`: laptopun kendi NVMe diskleri bu imaja görünmüyor. Host Windows'ta Hızlı Başlatma açık
  (HiberbootEnabled=1), bu yüzden hazırda bekleyen bir NTFS birimine başka bir sistemin yazması engelleniyor.
- Host sürücüleri: `pnputil /export-driver` ile mevcut donanıma bağlı 21 paket (`_scratch\hostdrv`, 3,7 GB) dışa aktarıldı.
- Doğrulama: WHPX'te açılış sorunsuz (e2w1, e2w3).

**Engel — sürücü paketi kurulamıyor:**
- Çevrimdışı `dism /Add-Driver`: "Failed to mount the remote registry" 0x80070057. Bu host'ta `reg load` her hive'da
  (19041 referans hive'ı dahil) hata 206 veriyor. Yani sorun imajda değil host'ta; DISM'in çevrimdışı modu burada kullanılamıyor.
- Paketler `C:\Drivers` klasörüne kopyalanıp misafirde `pnputil` ile kurulması denendi (`install.cmd`). Hem Win7 hem
  19041 pnputil (19041 drvstore/drvsetup/newdev/drvinst ile) "The Plug and Play service is not available" hatası veriyor.
  `pnputil /enum-devices` ise "cannot find the file" diyor. PlugPlay (19041 umpnpmgr, DcomLaunch) çalışıyor;
  DeviceInstall servisi eklendi ama hiç başlamıyor (1077). İstemci (cfgmgr32, ncalrpc) ile umpnpmgr arasındaki RPC
  bağlantısı kurulamıyor. Bu, Aygıt Yöneticisi'nden sürücü güncellemeyi de etkiler. Bir sonraki iş bu bağlantı.
- Ventoy için `ventoy_vhdboot.img` (github.com/ventoy/vhdiso) gerekiyor; indirmek için kullanıcı onayı bekleniyor.

**E.3 (ilk gerçek donanım denemesi):** Ventoy bölümü exFAT olduğunda Ventoy VHD'yi açmadı; bölüm NTFS olarak yeniden
biçimlendirildi (kullanıcı onayıyla, yedeksiz). NTFS'te açılış animasyonu kısa bir süre göründü, ardından makine
yeniden başladı. Bu, erken bir bugcheck ve otomatik yeniden başlatma olduğunu gösteriyor. VHD boot'ta çökme dökümü
alınamadığı için `-UsbBoot` artık `CrashControl\AutoReboot=0` ve `DisplayParameters=1` yazıyor; stop kodu ekranda kalacak.
Açılış sürücülerinde kalan Win7 parçaları: CLFS, amdxata, msahci, spldr, vmstorfl, mssmbios, Beep, Null, RDP*, termdd.
ACPI, PCI, volmgr, partmgr ve NTFS zaten 19041. `mssmbios` ve `amdxata` 19041 ile değiştirildi. WHPX'te açılış
sorunsuz (e3w1).

**E.3 (devam) — ikinci gerçek donanım denemesi + QEMU UEFI tekrarı:**
- Laptop yine dönen halkada reset attı (AutoReboot=0 olmasına rağmen mavi ekran yok → büyük olasılıkla normal bugcheck değil: triple fault / firmware reset / ekran çizilemeden çöküş).
- QEMU (OVMF/edk2, `qrun.ps1 -Uefi`, `-Disk \\.\PhysicalDrive2 -Snapshot`) ile aynı USB'den Ventoy → vhdboot → w10k.vhd zinciri çalışıyor: kernel koşuyor (RIP fffff802…), KiBugCheckData = 0. Yani imaj + Ventoy zinciri sanal UEFI'de sağlam; sorun gerçek donanıma özgü.
- Teşhis için Ventoy `ventoy_vhdboot.img` içindeki BCD {default} yamalandı (ISO içinde byte-exact 2 kopya, 0x194800/0x199800; `isopatch.py`): `sos on`, `bootlog yes`, `bootuxdisabled on`, `locale en-US`, `bootmenupolicy Legacy`. Gerçek makinede yüklenen sürücü adları ekranda görünecek; ntbtlog.txt VHD içine yazılırsa sonradan okunabilir. Orijinal img: `_scratch\ventoy_dl\ventoy_vhdboot\Win10Based`.
- Ders: QEMU `\\.\PhysicalDrive2`'yi açıkken E:'ye yazmak dosyayı boşalttı → USB'ye yazmadan önce QEMU mutlaka kapatılmalı.
- QEMU OVMF'de Ventoy menüsü bazen tuş almıyor (firmware'de takılı RIP); VM'i yeniden başlatınca düzeldi.
- Sonraki adım: kullanıcıdan reset öncesi son sürücü satırının fotoğrafı.
- Üçüncü deneme (tam teşhis BCD'si: sos+bootlog+bootuxdisabled+locale en-US+bootmenupolicy Legacy): laptop **anında** reset attı, hiçbir yazı çıkmadı → bu yamadaki seçeneklerden biri (en olası: UEFI'de `bootmenupolicy Legacy` metin konsolu; img'de dil MUI dosyası da yok) gerçek firmware'de bootmgr'yi düşürüyor. QEMU OVMF'de sorun çıkarmamıştı.
- Geri alındı: orijinal Ventoy BCD + yalnız `sos on` ve `bootlog yes` (`patch\BCD.min`, img MD5 5E8B85F6E8351A057567DE1B79FC2EA5) USB'ye yazıldı.
- Not: QEMU kapandıktan hemen sonra E:'ye ilk kopya yine "Var olmayan bir aygıt" verdi; ikinci denemede oldu (hash doğrulandı).
- Alternatif yol: Ventoy'u aradan çıkarıp laptopun kendi Win11 bootmgr'sine `vhd=[E:]\ISO\w10k.vhd` girdisi eklemek (kullanıcı onayı gerekli, bcdedit /delete ile geri alınır).
- Dördüncü deneme (yalnız sos+bootlog): yine **anında** reset. Bu iki seçenek zararsız olduğuna göre asıl neden içerik değil: `bcdedit /store` iki küçük değişiklik için hive'da 1020 baytı yeniden düzenledi. Ventoy vhdboot, açılışta img içindeki BCD'de VHD yolunu sabit ofsetlere yazıyor (ofsetler orijinal düzene göre) → düzen kayınca BCD bozuluyor → bootmgr düşüyor. **Sonuç: Ventoy img'deki BCD'ye bcdedit ile dokunulmamalı.**
- Orijinal img geri yazıldı (MD5 32B6EB2C892C0FB31BCE121A2F26D7FF) → yine dönen halkaya kadar gelmesi beklenir.
- Teşhis için tam BCD kontrolü (sos, bootlog, F8) gerekiyor → laptopun kendi Win11 bootmgr'sine native VHD girdisi önerildi (kullanıcı onayı bekleniyor).
- **Native VHD boot girdisi (kullanıcı onayıyla, 2026-12-04):** host BCD yedeği `backups\host_bcd_20261204.bak`; yeni girdi {07c60b2f-f019-11f1-9366-005056c00008} "W10K VHD (USB)": device/osdevice `vhd=[E:]\ISO\w10k.vhd`, path `winload.efi` (VHD'de 19041), sos, bootlog, bootuxdisabled, locale en-US, bootmenupolicy Legacy (F8), nx OptIn. displayorder'a sona eklendi, varsayılan {current} kaldı, timeout 30. testsigning eklenmedi.
- Geri alma: `bcdedit /delete {07c60b2f-f019-11f1-9366-005056c00008}` (ya da `bcdedit /import backups\host_bcd_20261204.bak`).
- Beşinci deneme (native girdi, sos+bootlog+bootuxdisabled+Legacy+en-US): kullanıcı "anında reset" bildirdi. Sonrasında host BCD'de girdi {07c60b2f…} **yoktu** (yeniden başlatmada kaybolmuş; neden bilinmiyor — kullanıcı menüde girdiyi görüp görmediği soruldu). VHD'de ntbtlog.txt yok → kernel aşamasına gelinmedi.
- Hata (benim): GUID boş dönünce `bcdedit /set sos on` {current}'e uygulandı; hemen `deletevalue {current} sos` ile geri alındı, doğrulandı.
- Yeni girdiler: A {07c60b30…} "W10K-A sade (USB)" (yalnız bootlog), B {07c60b31…} "W10K-B sos (USB)" (bootlog+sos). GUID'ler `backups\host_bcd_w10k_guid.txt`.
- USB kararsızlığı: System log'da disk olay 51 (Harddisk2 sayfalama hatası) ve E: birim numarası 6→9→11 değişiyor → RTL9210 kutusu bağlantıyı düşürüp geri geliyor. Gerçek açılıştaki resetlerle ilişkili olabilir (kablo/port/güç).
- Secure Boot kapalı; host VBS/Hyper-V açık ama yeni girdiler hypervisor ayarı devralmıyor.
- Kullanıcı teyidi: 5. denemede mavi menüde W10K girdisi göründü ve seçildi → anında reset. Yani reset Win11 bootmgr + VHD'deki 19041 winload.efi zincirinde, kernel'den önce. Girdinin sonrasında BCD'den silinmiş olması ayrıca garip (bootmgr/otomatik onarım?). Sıradaki test: A (sos yok) halkaya gelirse suçlu sos/metin modu.

**E.4 — VMware UEFI ile yeniden üretildi ve neden bulundu:**
- VMware Workstation 17.6.3, UEFI, Secure Boot kapalı (`vm\vmware\w10k-usb-uefi.vmx`). (1) USB ham disk olarak SATA'ya bağlanınca: Ventoy → VHD → **0x7B INACCESSIBLE_BOOT_DEVICE (C000000E)**. (2) RTL9210 USB kutusu sanal xHCI'ye doğrudan verilince (`usb_xhci.autoConnect.device0 = "0x0bda:0x9210"`, laptoptaki yolun birebir aynısı): yine **0x7B C000000E**. Yani gerçek laptoptaki "halkada reset" büyük olasılıkla bu.
- Neden: VHD'nin SYSTEM hive'ında `USBXHCI`, `Ucx01000`, `USBHUB3` anahtarlarında yalnız `Start=0` vardı (Type/ImagePath/BootFlags yok — Win7 hive'ında bu servisler yok, stage'deki `set:...Start` boş anahtar yarattı) → açılışta USB 3 yığını hiç yüklenmiyordu. Ayrıca `Control\BootDriverFlags=0` (19041: 0x1c) ve `Control\PnP\PollBootPartitionTimeout=0` (19041: 30000) idi; usbccgp Win7 anahtarıydı; EhStorClass anahtarı yoktu.
- Düzeltme (stage_w10k.ps1, UsbBoot): bu beş servisin anahtarları 19041 hive'ından kopyalanıyor, BootDriverFlags=0x1c, PollBootPartitionTimeout=30000, 19041 usbccgp.sys. stage_e4 ile doğrulandı (`scratchpad\usbboot.py`).
- Yan bulgular: VMware raw disk VMDK'sında yol `"\\.\PhysicalDriveN"` olmalı (Bash heredoc tek ters eğik çizgiye indirdi). Ventoy img BCD'sine bcdedit ile dokunmak açılışı anında bozuyor (bkz. E.3). USB kutusu host'ta ara ara kopuyor (disk olay 51).

### E.4b–E.4c (2026-12-04): 7B C000000E kökü bulundu — volume servisi + 19041 FsDepends
- E.4b: `SYSTEM\DriverDatabase` (19041'den, 30564 değer) eklendi → VMware USB passthrough'ta 7B C000000E sürdü.
- Ayırma testi: aynı imaj VMware'de ham disk olarak **sanal SATA**'ya bağlandı (w10k-sata-uefi.vmx; USB denetleyicileri kapalı,
  yoksa VMware RTL9210 kutusunu USB aygıtı olarak yakalayıp `\\.\PhysicalDrive2` erişimini bozuyor). SATA'da da **aynı 7B** → sorun USB'ye özgü değil, VHD/birim yolunda.
- Karşılaştırma (usbboot.py, w10k vs 19041 SYSTEM): `Services\volume` ve `Services\spaceport` Win7 hive'ında **yok**.
  19041'de yeni STORAGE\Volume aygıtları `volume` servisine (volume.sys) bağlanır; anahtar yoksa Ventoy'un NTFS birimi hiç başlamaz.
- Ayrıca 19041 vhdmp.sys **FSDEPENDS.SYS'ten import ediyor**; imajda Win7 fsdepends.sys (2009) duruyordu. 19041 fsdepends.sys
  `Put` sırasında geçici "Access denied" (tarayıcı kilidi) ile kopyalanamadı → elle kopyalandı; `Put` artık 5 kez yeniden deniyor.
- Stage: dosya listesine `fsdepends.sys`, servis kopyasına `volume spaceport FsDepends` eklendi (stage_e4c).
- Sonuç (VMware SATA, Ventoy): **7B gitti**, Windows logosu + dönen çember geldi. ~3 dk sonra çember duruyor, VM CPU'su boşta
  (askıda; sanal disk nonpersistent olduğu için ntbtlog yok). Sonraki adım: laptopta deneme / gerekirse VMware'de çekirdek hata ayıklayıcı.

### E.5 (2026-12-05): VMware UEFI'de masaüstüne ulaşıldı — ROOT\BasicDisplay DeviceDesc eksikti

**Hata ayıklama kurulumu:** `vm\vmware\esp.vhd` (100 MB GPT/FAT32 ESP, host bcdboot dosyaları + elle kurulan BCD:
`vhd=[E:]\ISO\w10k.vhd`, `debug yes`, serial port 1 / 115200, testsigning YOK) → `esp.vmdk`.
`w10k-dbg-uefi.vmx`: sata0:0 = esp.vmdk, sata0:1 = USB raw disk (independent-nonpersistent), serial0 = `\\.\pipe\w10kdbg`.
kd: `tools\kd.ps1 -Inst 2 -Pipe '\\.\pipe\w10kdbg' -KdExtra '-b'` (kd.ps1'e `-Pipe` eklendi).

**Belirti:** 7B düzeldikten sonra logo/spinner'da takılma. csrss: `win32k!NtUserInitialize → InitializeGreCSRSS →
watchdog!SMgrNotifySessionChange → dxgkrnl!DpiSessionCreateCallback` içinde DpGlobals olayını bekliyor (hiç ekran adaptörü yok).
VMware SVGA (PCI\VEN_15AD&DEV_0405) sürücüsüz; dxgkrnl'in oluşturduğu yedek `ROOT\BasicDisplay\0000` = CM_PROB_FAILED_ADD C0000034.

**Daraltma (kd, çağrı-dönüşü bp'leri):** `dxgkrnl!DpiAddDevice` → `DpiFdoInitializeFdo` C0000034 →
`DpiGetDevicePropertyString(PDO, DevicePropertyDeviceDescription)` → `IoGetDeviceProperty` C0000034.
19041 çekirdeği yedek cihazı kendi kurarken Enum anahtarına DeviceDesc yazmıyor (Mfg dolaylı `@basicdisplay.inf,...`;
DRIVERS hive'ı yüklü değil). QEMU'da sorun yoktu çünkü std-VGA PCI cihazı doğrudan BasicDisplay'e bağlanıyordu.

**Düzeltme (stage_w10k.ps1, hive bölümü):** `Enum\Root\BasicDisplay\0000` önceden kurulu cihaz olarak yazılıyor
(HardwareID ROOT\BasicDisplay, Service BasicDisplay, Class System, DeviceDesc, ConfigFlags 0, DeviceReported 1,
Driver → `Class\{4d36e97d}\0998`: MSBDD_Fallback, DriverVersion 10.0.19041.868) — BASICRENDER\0999 ile aynı yöntem.
İmza/CI'ye dokunulmadı. USB'deki ve `vm\w10k.vhd`'deki SYSTEM hive'ına aynı değerler doğrudan yazıldı (restage gerekmeden).

**Sonuç:** VMware UEFI + VHD boot (USB raw disk) → "Hoş Geldiniz" → Win7 masaüstü. Bu yol laptopta da gerekli
(iGPU/dGPU sürücüsü yüklenene kadar BasicDisplay yedeği).

**Açık:** `FxStubBindClasses ... class Ucx C0000034` → USBXHCI başlamıyor (VMware'de USB kapalı olduğundan etkisiz;
laptopta USB3 için önemli). hwpolicy C000025E.

**E.5b — Ucx düzeltmesi:** WDF sınıf uzantıları `Control\Wdf\Kmdf\<Sınıf>\Versions\<n>\<m>\Service` üzerinden bulunuyor;
Win7 hive'ında yalnızca KmdfLibrary var → `FxStubBindClasses class Ucx C0000034` → USBXHCI açılmıyordu (laptopta USB3 boot diski!).
stage_w10k.ps1: `CCS\Control\Wdf\Kmdf` 19041'den kopyalanıyor (Ucx, SpbCx, GPIOClx, UcmCx …). İki VHD'ye de doğrudan yazıldı.
Doğrulama (kdlogs\vmw_dbg6.txt): Ucx/USBXHCI hatası yok, masaüstü + RunAtLogon notepad açıldı. Kalan tek IOINIT hatası hwpolicy C000025E (önemsiz).
Sıradaki adım: laptop testi (Fast Boot kapalı, `powercfg /h off`, Ventoy → w10k.vhd veya host BCD "W10K-A sade (USB)").

### E.6 (2026-12-05): İlk laptop açılışı (ASUS FA507NV, Ventoy USB3)
Masaüstüne ulaşıldı (7B / BasicDisplay / USBXHCI düzeltmeleri laptopta da geçerli). Sorun: kullanıcı masaüstü "fazla büyük",
fare tıklama yeri kayık, pencereler donuyor; Ctrl+Alt+Del ve kapanış ekranı normal (kapanışta DWM durunca doğru çözünürlük).
Hipotez: Win7 DWM (BasicDisplay/WARP) laptop panelinde yanlış boyutta compose ediyor. Test: USB VHD'de `UxSms` Start=4
(yedek: config\SYSTEM.pre-uxsms). Stage'e henüz yansıtılmadı.

**E.6b — w10klog tanı servisi (2026-12-05):** Laptop sorunlarını (büyük masaüstü, kayık tıklama, donan pencereler) anlamak için
`compat\w7fwd\w10klog.c` (CRT'siz, LocalSystem, auto-start) eklendi; build.ps1'de derleniyor, stage_w10k.ps1 System32'ye koyup
servis anahtarlarını yazıyor. USB'deki `E:\ISO\w10k.vhd` ve `vm\w10k.vhd`'ye de doğrudan yerleştirildi (exe + hive set:).
- Kayıt yeri: `C:\W10KLogs\boot-<tarih-saat>\` (VHD içi) + aynası `<\ISO\w10k.vhd'yi tutan birim>:\W10KLogs\boot-...` (Ventoy USB).
- main.log: süreç başla/bitir (çökme NTSTATUS kodları), servis/sürücü durum değişimleri, problemli cihazlar (problem kodu +
  ProblemStatus), toplanan dosyalar. snap.log: sistem/BIOS/sürücüler, ekran+DPI registry (GraphicsDrivers\Configuration,
  Connectivity, Video, UxSms, LogPixels/AppliedDPI), periyodik tam süreç/servis/cihaz listesi. dbwin0.log: OutputDebugString.
  files\: ntbtlog, Minidump, LiveKernelReports, setupapi*.log, Panther, WER; System/Application/DiagPerf .evtx (5 dk'da bir).
- user-sN.log (konsol oturumunda yardımcı süreç): DPI-unaware ve DPI-aware metrikler, ekran modları, adaptör/monitör listesi,
  DWM kompozisyon durumu, ön plan penceresi, HUNG pencereler, WM_DISPLAYCHANGE/SETTINGCHANGE/DWMCOMPOSITIONCHANGED, fare
  tıklamaları (nokta + altındaki pencere). **Klavye kaydedilmez.**
- Host testi: EnumServicesStatusEx 512 KB tamponla 1783 (RPC_X_BAD_STUB_DATA) verdi -> 64 KB + resume ile düzeldi.
  Import kontrolü: exe'nin 122 importu VHD System32 DLL'lerinde mevcut (eksik 0).

### E.7 (2026-12-05): İlk w10klog laptop kaydı — sorun %150 DPI
Kayıt: `E:\W10KLogs\boot-20261205-020720` (ayna VHD içinden D: olarak görülen Ventoy bölümüne düştü; servis + helper çalıştı).
- **DPI:** oturum DPI'ı 144 (%150; 15.6" 1080p panel için 19041'in önerdiği değer). HKLM FontDPI ve Hardware Profiles
  LogPixels=144, kullanıcı AppliedDPI=144, Win8DpiScaling=0. Giriş/Ctrl+Alt+Del masaüstünde (.DEFAULT) AppliedDPI=96 —
  bu yüzden orası normal görünüyordu. DPI-unaware görünüm 1280x720, gerçek 1920x1080.
- **Takılma:** Gezgin (CabinetWClass, explorer pid 2056) +25 s'de HUNG oldu ve kapanışa kadar öyle kaldı (Progman/Not Defteri
  yanıt veriyordu). Aynı anda Win7 dwmcore 30x `hr=80070032` (ERROR_NOT_SUPPORTED, line 1556).
- **UxSms=4 işe yaramadı:** dwm.exe'yi (Win7, -Dwm7) winlogon başlatıyor (pid 1260/1292), UxSms değil.
- Yan bulgu: oturum boyunca ~60/s WM_POWERBROADCAST PBT_APMPOWERSTATUSCHANGE (135 s'de 8240) — pil/güç durumu sürekli
  yayınlanıyor; ayrıca bakılacak. Grafik: yalnız BasicDisplay (Radeon/RTX sürücüsüz, problem 18).
- **Düzeltme:** 96 DPI sabitlendi — SOFTWARE FontDPI\LogPixels=96, SYSTEM Hardware Profiles\0001\...\Fonts\LogPixels=96,
  test NTUSER Control Panel\Desktop LogPixels=96 + Win8DpiScaling=1 + WindowMetrics\AppliedDPI=96. stage_w10k.ps1'e eklendi
  ve USB `E:\ISO\w10k.vhd` + `vm\w10k.vhd`'ye doğrudan yazıldı. Laptop testi bekleniyor.

**E.7b — donma teşhisi için w10klog genişletildi (2026-12-05):** E.7 kaydında CPU yükü ~2/16 çekirdekti (System ~0.85,
dwm ~0.6, explorer ~0.4 çekirdek) — donma işlemci yetersizliği değil, Gezgin'in UI iş parçacığının bir şeyi beklemesi/dönmesi.
Neyi beklediğini görmek için helper'a eklendi:
- `HUNGDUMP`: IsHungAppWindow olan pencerenin sürecindeki tüm iş parçacıkları (durum, bekleme nedeni, kernel/user ms, son
  bakıştan beri CPU, Win32 başlangıç adresi modül+rva) + takılan iş parçacığı ve en meşgul 2 tanesi için yazmaçlar
  (rip/rsp/rax/rcx/rdx/r8/r9/r10) ve sezgisel yığın (CALL'dan sonra gelen dönüş adresleri, modül+rva). İlk tespitte ve
  sonra 20 s'de bir (pencere başına en çok 6, toplam 40). Win10 "Ghost" kopya pencereleri atlanır.
- `CPUTOP`: 30 s'de bir sistem genelinde en çok CPU yiyen 8 iş parçacığı (System iş parçacıkları sürücü+rva olarak).
- `POWER`: WM_POWERBROADCAST artık tek tek değil 10 s'lik özet + GetSystemPowerStatus (AC/pil) olarak yazılır.
- Host testi (`w10klog -hangtest`): uyuyan pencere yakalandı, iş parçacığı `Wait DelayExec`, yığın
  KERNELBASE(SleepEx) <- w10klog — doğru. Yeni exe (40960 bayt) iki VHD'ye kopyalandı, import eksiği 0.

### E.8 Laptop boot-20261205-022747: 800x600, donan Gezgin pencereleri, açılmayan Denetim Masası (2026-12-05)

**Gözlemler (w10klog):**
- `HUNGDUMP`: explorer.exe (pid 740, sonra 2820) CabinetWClass pencerelerinin UI iş parçacığı `Running`, 123k bağlam
  değişimi. Yığın: `ntdll+9dee4` (NtAlpcSendWaitReceivePort) <- `dwmapi+3136` (19041 `DwmExtendFrameIntoClientArea`,
  rea: 0x180002ca0) <- `EXPLORERFRAME+df40` (Win7, gecikmeli dwmapi içe aktarımı).
- dbwin-s1: `DWMTR7: type=0001 cmd=4000001a` (ExtendFrame, Win7 0x19'a çevriliyor) **4475 kez**, ~30-45 ms arayla
  (~25/s), hepsi hr=0. Aralarda DWM özeti ~2000 mesaj/140 ms: her ExtendFrame Win7 DWM'de çerçeveyi yeniden kurduruyor,
  ExplorerFrame aynı yerleşim/boyama yoluna dönüp aynı marjlarla yeniden çağırıyor -> UI iş parçacığı mesaj
  döngüsüne dönemiyor -> pencere içi çizilmiyor ("Ghost"), Denetim Masası da CabinetWClass olduğu için açılmıyor.
- 19041 dwmapi'deki döngü (`do..while`, en fazla 2 tur, yalnız 0xD0000037'de) sonsuz değil; döngü uygulama tarafında.
- Ekran: `current 800x600`, `registry 1920x1080`. BasicDisplay yalnız UEFI GOP'un açılışta bıraktığı modu verir; bu
  açılışta firmware/Ventoy 800x600 bıraktı (önceki açılışta 1920x1080). Windows içinden değiştirilemez.
- Ayrıca: WM_POWERBROADCAST fırtınası (~64/s, AC 0, pil bayrağı 0x6, %0) ve System süreci ~1 çekirdek CPU - ayrı konu.

**Düzeltme (uyumluluk katmanı, yalnız kullanıcı modu içe aktarma yönlendirmesi):**
- `compat\w7fwd\dwmap7.c`: x64'te `DwmExtendFrameIntoClientArea` artık dwmap7'nin kendisinde (`DwmExtendFrame7`):
  aynı hwnd'ye son 2 s içinde aynı marjlar uygulanmışsa DWM'e gitmeden S_OK; farklı marj/başka pencere/2 s'lik
  tazeleme gerçek 19041 dwmapi'ye gider. Log: `DWMAP7:` (ilk 30 gerçek çağrı + ilk 5 ve her 1000. atlama).
- `build.ps1`: x64 dwmap7 atlama listesine `DwmExtendFrameIntoClientArea` + kernel32/user32; x86 değişmedi.
- `patchlist.txt`: `ExplorerFrame.dll dwmapi.dll=dwmap7.dll` (gecikmeli içe aktarma tanımlayıcısı).
- Her iki VHD'ye (vm\w10k.vhd, E:\ISO\w10k.vhd) dwmap7.dll (7680 B) + yamalı Win7 ExplorerFrame.dll yazıldı
  (sahip/ACL korundu: TrustedInstaller). Ana makine testi: 200 aynı çağrı 1,5 ms, farklı marj iletiliyor.

**Açık:** 800x600 için VHD BCD'sine `highestmode on` önerisi (güvenlik ayarı değil); güç yayını fırtınası.

### E.8b Güç bildirimi fırtınası, System CPU ve açılış hata kutuları (2026-12-05)

**Gözlemler:**
- `POWER`: ~64 WM_POWERBROADCAST/s (wParam 0xA, PBT_APMPOWERSTATUSCHANGE); AC 0, pil bayrağı 0x6 (düşük+kritik),
  %0, kalan süre -1. `CPUTOP`: System pid 4 tid 196 her 30 s'de ~24 s Running (~bir çekirdeğin %80'i); svchost 1492
  (BFE/DPS, `sechost+df30` servis kontrol iş parçacığı) bildirimleri tüketiyor.
- VHD'de `acpi.sys` 19041.964 ama `CmBatt.sys`, `battc.sys` (ve kullanılmayan `compbatt.sys`) **Win7 6.1.7600**.
  Win7 CmBatt ACPI 4.0 `_BIX` bilmiyor (ASUS FA507NV yalnız `_BIX` verir) -> tasarım kapasitesi 0 -> %0/kritik;
  Win7 battc, Win8+ çekirdekteki bileşik pil mantığından önce yazılmış -> çekirdek pil durumunu sürekli yeniden
  okuyor/yayınlıyor. Aynı sınıf: E.1 (amdppm). 19041'de compbatt.sys yok (bileşik pil çekirdekte).
- System.evtx olay 26 (açılış hata kutuları, 19 adet): `RDPCDD/RDPENCDD/RDPREFMP.sys cannot find VIDEOPRT.SYS`,
  `VIDEOPRT.SYS cannot find watchdog.sys DMgrReleaseDisplayOwnership`, `discache.sys cannot find ntoskrnl.exe
  ExRegisterAttributeInformationCallback` - Win7'ye özgü, 19041 çekirdekte yüklenemez.

**Düzeltme:**
- `stage_w10k.ps1` `$Drv10`: + `CmBatt.sys`, `battc.sys` (19041, katalog imzalı; 19041 katalogları imajda).
- `stage_w10k.ps1` `$kdArgs`: `RDPCDD`, `RDPENCDD`, `RDPREFMP`, `discache` Start=4.
- Her iki VHD'ye uygulandı (CmBatt/battc 6.1.7600 -> 10.0.19041.1, ACL korundu; SYSTEM hive Start=4).

**Açık (sürücü/indirme gerektirir, bu turda yok):** AMDI0010 I2C (dokunmatik yüzey), Realtek 8168 ve MediaTek
7961 ağ, HD Audio (problem 18), Radeon/NVIDIA (problem 18), USB LAN. Software Protection (sppsvc) imza hatası.
800x600 (GOP modu; BCD `highestmode` önerisi) kullanıcı isteğiyle ertelendi.

### E.8c — boot-20261205-032104 (laptop) sonuçları (2026-12-05)
- **Düzeldi:** DWMAP7 tekrarları atlıyor, Explorer ExtendFrame döngüsü yok. CPUTOP tek çekirdeğin %0–20'si (önce ~%125–170). Güç olay fırtınası yok. Çözünürlük bu açılışta 1920x1080.
- **CmBatt/battc (19041) problem 52 / c0000428:** imzası Required-Package0110 kataloğunda ama yalnızca 0[45]* kopyalanıyordu.
  - stage_w10k.ps1 artık 29 Required-Package0*.cat dosyasının hepsini kopyalıyor.
  - Eksik 11 katalog her iki VHD'ye eklendi (scratchpad inject_e8c.ps1).
- **setup_wm.exe c000041d (WMP ilk-kullanım sihirbazı, WOW64):** kullanıcı görev çubuğundaki WMP'ye tıkladı, sihirbazda İleri'ye basınca çöktü. Aynı anda WerSvc de c0000005 ile düştü.
  - Çözüm: HKLM\SOFTWARE\(Wow6432Node\)Policies\Microsoft\WindowsMediaPlayer\GroupPrivacyAcceptance=1, yani ilk-kullanım sihirbazı hiç açılmıyor.
  - stage_w10k.ps1 SOFTWARE adımına ve her iki VHD'ye eklendi.
- **Explorer 1484 exit 1 (+214s):** Win7 taskmgr "İşlemi sonlandır" TerminateProcess(…,1) çağırıyor; çıkıştan hemen önce taskmgr'de tıklamalar var. Explorer'ı kullanıcı kapatıp yeniden başlattı, bu bir hata değil.
- **Başlat düğmesi 6 sn takıldı:** uxtdwm7 → USER32 bekleme. Tek seferlik, açık madde.
- **Açık maddeler:**
  - Task Scheduler "Initialize call failed".
  - LanmanWorkstation/mrxsmb/mrxsmb20 1068 (mrxsmb c000019d).
  - WerSvc çökmesi.
- **Kullanıcı önerisi (beklemede):** Win7 donanım sürücüleri yerine 19041 inbox sürücüleri.

- Ders (E.9): kd.exe -z ile �evrimd��� sembol ��zme stdin borusu olmadan �al��t�r�l�nca ana makine ��kt� (kd stdin EOF d�ng�s� / IRP s�z�nt�s�). kd yaln�zca kdhost.ps1 �zerinden �al��t�r�lmal�.

### E.9b–E.9c (2026-12-05): Ağ (RTL8139/e1000e kod 31) kök neden zinciri
- **Sürücü kurulumu:** DeviceInstall (19041, `svchost -k DcomLaunch`) elle başlatılınca NIC kuruluyor. Sürücü deposu/DRIVERS hive (E.9) çalışıyor.
- **NetSetupSvc START_PENDING'de asılı kalıyordu.**
  - NetSetupServiceMain → FUN_180006c24 → `DevCreateObjectQuery` 0x80070002 → C++ istisnası.
  - cfgmgr32 (19041) `SYSTEM\CCS\Control\DevQuery` (1..11 alt anahtar) istiyor; Win7 hive'ında yok.
  - 19041 hive'dan kopyalanınca dqtest 123/144 sonuç verdi; NetSetupSvc normal durdu (exit 0).
- **Kod 31'in gerçek nedeni (kd + ndis sembolleri):**
  1. `ndis!ndisPnPAddDevice` → `ndisCheckIfDeviceNeedsInstallation` yalnızca sürücü anahtarında `NetCfgInstanceId` var mı diye bakıyor. Bu değeri Win7/19041 nci.dll yazıyor, yani kart "kurulmuş" sayılıyor.
  2. Ardından `ndisIfReadInterfaceAddDeviceParameters`, `NetworkSetup2\Interfaces\{guid}\Properties` altındaki NetSetupPropertyBag'i okuyor (NetLuid, IfType, Alias, Descr…). Kayıt yoksa c0000034 → AddDevice c0000001 → kod 31.
  3. Çanta elle yazılınca bu sefer `ndisAddDevice` → `ndisIfFindInterfaceByInterfaceGuid` NULL dönüyor, sonuç c00002F0. ndis arayüz listesini **açılışta** bu çantalardan kuruyor; çalışma anında NetSetupSvc ndis'e bildirmeli.
  4. `NetCfgInstanceId` yoksa ndis `WNF_NDIS_ADAPTER_ARRIVAL` (128F0A23A3BC0875) yayınlıyor. NetSetupSvc bunu bir **SCM tetikleyicisi** ile dinliyor.
- **Asıl kök neden:** 19041 services.exe tetikleyicileri `dabapi.dll!DabRegisterTriggerConsumer` ile **UBPM**'e (19041 schedsvc.dll/ubpm.dll, Görev Zamanlayıcı) kaydediyor.
  - Misafirde Win7 Schedule çalıştığından her ChangeServiceConfig2(TRIGGER_INFO) çağrısı 1722 (RPC sunucusu yok) ile düşüyor. Açılışta da hiçbir tetikleyici kaydolmuyor.
  - Bu yalnızca NetSetupSvc'yi değil, **tetikleyiciyle başlayan tüm 19041 servislerini** etkiliyor. Açık madde "Task Scheduler Initialize call failed" de aynı soruna bağlı.
- **Geçici çözüm (E.9c):** tools
etif_offline.py + tools
etif_reg.py zaten kurulmuş fiziksel kartlar için çantayı çevrimdışı yazıyor. Düzen, gerçek bir 19041 kurulumundaki e1000e çantasından alındı. vm\w10k.vhd'ye DevQuery eklendi.
- **Kalıcı çözüm adayı:** 19041 Görev Zamanlayıcı (schedsvc + ubpm). Böylece SCM tetikleyicileri çalışır ve NetSetupSvc yeni kartları kendisi yapılandırır.
- **Dersler:**
  - Bu kurulumda kullanıcı kipi adreslerinde yazılımsal `bp` tetiklenmiyor; `ba e1 /p <eproc>` kullanılmalı.
  - `-Snapshot` çalışmasında misafir yeniden başlatılmamalı: qrun `-no-reboot` QEMU'yu kapatıyor ve canlı değişiklikler kayboluyor.
  - Bash heredoc ters eğik çizgileri bozuyor; .cmd/.py dosyaları Write aracıyla yazılmalı.
- **Yeni araçlar:**
  - tools\guest\{tstk,ldtest,capt,dqtest,trigrt}.c
  - tools\netif_reg.py, tools\netif_offline.py
  - scratchpad dump2reg.py, inject_e9c.ps1

### E.9d (2026-12-05): 19041 Görev Zamanlayıcı — Schedule ← SystemEventsBroker ← BrokerInfrastructure zinciri (devam ediyor)
**Amaç:** 19041 services.exe hizmet tetikleyicilerini dabapi → UBPM (schedsvc içinde) yoluyla kaydeder. Win7 Schedule ile her
`ChangeServiceConfig2(TRIGGER_INFO)` çağrısı 1722 ile düşer, bu yüzden tetikleyiciyle başlayan hizmetler (NetSetupSvc → yeni NIC'lerin NetworkSetup2
torbaları) hiç çalışmaz. Kullanıcının seçimi: 19041 schedsvc + ubpm.
**Bulunan bağımlılık zinciri ve durum (vm\w10k.vhd, -Snapshot testleri):**
1. 19041 Schedule: DependOnService = RPCSS;SystemEventsBroker. SEB olmadan başlatılırsa ayağa kalkıp çıkış kodu 0 ile kapanıyor.
2. SystemEventsBroker → brokerlib `BrCreateBrokerInstance2/BrInitializeBrokerInstance2`. Herhangi bir C++ istisnası, broker nesnesi null
   kalınca 0x54f (ERROR_INTERNAL_ERROR) olarak raporlanıyor; asıl kod kayboluyor.
3. BrokerInfrastructure (psmsrv+bisrv) Win7'de yok; hizmet hatası 2 veriyordu.
   - psmsrv ServiceMain hata kodunu `RtlNtStatusToDosError(status)` ile döndürüyor.
   - Başlatma adımları tek tek elendi:
     - CentralProcessor\0\~MHz mevcut;
     - Global\SC_AutoStartPhase1Done olayı mevcut ve sinyalli (evq.exe);
     - güç ayarı GUID'leri: hata toleranslı.
   - **Kök neden:** FUN_18001338c, `HKLM\SYSTEM\CCS\Control\Windows\FullProcessInformationSID` (REG_BINARY SID) değerini okuyor. Bu değer
     Win7'de yok → c0000034 → hata 2.
   - 19041 değeri eklenince **BrokerInfrastructure RUNNING** ✅.
4. SEB hâlâ 0x54f veriyor.
   - Elenenler:
     - BackgroundModel\Brokers anahtarı (bgm.reg ile yüklendi);
     - WNF `41C6072FA3BC6835` aboneliği: SYSTEM olarak başarılı (wnfq.exe), Control\Notifications'ta kayıtlı;
     - FUN_1800210c8 / FUN_180020ebc: hata toleranslı.
   - Kalan aday: brokerlib RPC sunucu kurulumu (FUN_18000ee14):
     - `RpcServerUseProtseqW(ncalrpc, SD)`;
     - `RpcObjectSetType`;
     - `RpcEpRegisterW`.
     Bunlardan biri, ya da BrCreate içindeki 0xb7 (zaten kayıtlı) olabilir.
   - Ayırt etmek için konukta kullanıcı modu hata ayıklayıcı (cdb, `sxe eh`) gerekiyor.
**Yan bulgular / dersler:**
- BI çalışırken konuk ajanı belirgin yavaşlıyor (put ≈ 4 KB/s, `reg query ...\Control\Notifications` takılı kaldı). kd `!running -t` CPU'ları
  boşta gösterdi; neden belirsiz (PSM kısıtlaması?). BI `sc stop` kabul etmiyor.
- kd triage'ında `!analyze -v` ağdan sembol indirdiği için dakikalarca sürüyor. Yerel `.sympath` + `-Cmds` kullan. `!stacks` seri hatta çok yavaş.
- Erken açılışta rastgele "KDTARGET: Refreshing KD connection" takılması (kdcom) yaşandı; VM yeniden başlatılınca geçiyor, enjeksiyonla ilgisi yok.
- Bash heredoc bu hostta C kaynaklarındaki ters bölüleri siliyor (evq.c ilk sürümü yanlış "olay yok" sonucu verdi). Write aracı ya da Python chr(92) kullan.
- _scratch\wimmnt WIM bağlaması "Invalid": DLL'ler okunuyor ama en-US\*.mui reparse dosyaları okunamıyor, MUI'ler atlandı.
**Betik:** scratchpad\inject_e9d.ps1 içerikleri:
- 19041 schedsvc/ubpm/dab/BrokerLib/SEB/psmsrv/bisrv dosyaları;
- Services\{Schedule,SystemEventsBroker,BrokerInfrastructure};
- FullProcessInformationSID;
- ayrı `svchost -k BrokerInfra` grubu;
- Start=3 (tanı aşaması).
(Sonradan E.9e ile betiğe ve USB'ye işlendi.)

#### E.9d-2 (2026-12-05): SystemEventsBroker çözüldü ✅ (konukta kendi mini hata ayıklayıcımızla)
- **Araç:** WinDbg-store `cdb.exe` konukta 0x80070002 ile açılmadı. Onun yerine Win32 debug API ile yazılmış `dbgmini.exe` kullanıldı:
  attach → ilk şans istisnaları + StackWalk64 → detach (hedefi öldürmeden). Dosyalar hostta `127.0.0.1:8765` http.server'dan,
  konukta `hget.exe` ile `10.0.2.2` üzerinden çekildi.
- **Engel 1 — bi.dll eksik:**
  - SEB başlarken BrokerLib'in WNF geri çağrısında (FUN_18000f3c8 → FUN_180011008) C++ istisnası oluşuyor (nesnede 0xc0000001).
  - FUN_180011008 = `BiEnumerateUserContexts`, apiset `api-ms-win-core-bicltapi-l1-1-5` üzerinden **gecikmeli yüklenen** (delay-load) bi.dll'den geliyor.
  - Hibritte bi.dll yok. Gecikmeli yükleme hata stub'ı hata döndürüyor → throw → broker nesnesi oluşmuyor → 0x54f.
  - Düzeltme: 19041 `bi.dll` (MS imzalı, 10.0.19041.1) System32'ye kondu.
  - Doğrulama: `bitest.exe` ile `BiEnumerateUserContexts` → 0. bi.dll, bisrv'nin RPC arayüzünün istemcisi:
    `2d98a740-581d-41b9-aa0d-a88b9d5ce938`, proc 12 = bisrv FUN_18002f8a0.
- **Ders:** BI'nin svchost'u (BrokerInfra grubu) **kritik süreç**. `taskkill` → CRITICAL_PROCESS_DIED mavi ekranı (-Snapshot kipinde, kalıcı zarar yok).
  Gecikmeli yükleme hatası o süreçte kalıcı (IAT stub'a bağlanıyor); düzeltmeyi denemek için **yeniden açılış gerekir**, süreç asla öldürülmemeli.
- **Engel 2 — NetworkServiceTriggers\Triggers eksik:**
  - bi.dll'den sonra istisna kalmadı ama SEB yine 0x54f verdi. ServiceMain → `DabInitialize` (dab.dll) → `PTR_FUN_18001b070` = FUN_180008b80 →
    `RegOpenKeyExW(HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\NetworkServiceTriggers\Triggers)` + `RegDeleteTreeW`.
  - Win7'de bu anahtar yok → 2 → 0x54f.
  - Düzeltme: boş anahtar (19041 SOFTWARE'de de boş) eklendi → **SystemEventsBroker RUNNING** ✅.
- **Betik (inject_e9d.ps1) güncellendi:**
  - dosya listesine `bi.dll` eklendi;
  - SOFTWARE'e `NetworkServiceTriggers\Triggers` 19041'den kopyalanıyor.
  - vm\w10k.vhd'ye bi.dll uygulandı. Triggers anahtarı şimdilik yalnızca canlı test edildi; VM kapanınca VHD'ye uygulanacak.
- **Sıradaki engel — Schedule:** 19041 schedsvc `sc start` → START_PENDING (netsvcs svchost) → birkaç saniye sonra STOPPED, çıkış kodu 0.
  SCM olay günlüğünde neden yok. NetSetupSvc henüz tetiklenmedi. Aynı yöntemle (dbgmini + statik analiz) incelenecek.

#### E.9d-3 (2026-12-05): 19041 Görev Zamanlayıcı (Schedule) çözüldü ✅ — açılışta kendiliğinden RUNNING
**Yöntem:** konukta `dbgmini` breakpoint kipi (`dbgmini w <sn> svchost.exe ubpm.dll <rva>...`; modül yüklenince 0xCC, vuruşta rva/ret/rcx..r9,
sonra TF ile tek adım) + REA/Ghidra statik analiz. Schedule'ın "Initialize call failed, bailing out" yolu bayraklarla izlenmediği için sessizce çıkış kodu 0 ile kapanıyordu.
Zincir: schedsvc Initialize (FUN_180026e90) → `UbpmInitialize` (ubpm RVA 0x25310). Sonuç < 0 olursa Schedule kapanıyor.

| # | Belirti | Kök neden | Düzeltme (uyumluluk katmanı, MS imzalı 19041 öğeleri) |
|---|---|---|---|
| 1 | UbpmInitialize hr 0x800706D9 (1753) | `CrmRegister(…, L"UBPM / Task Scheduler")` (rmclient) bir RPC istemcisi. Sunucusu `PsmServiceExtHost.dll` (apiset ext-ms-win-core-psm-service, BrokerInfra'da psmsrv yüklüyor). Hibritte bu DLL yok | 19041 `PsmServiceExtHost.dll` |
| 2 | FUN_180026684 → 2 | `RegOpenKeyExW(HKLM\SYSTEM\CCS\Control\Ubpm)`. Win7'de yok | 19041 `Control\Ubpm` (değerli hali de çalışıyor) |
| 3 | FUN_1800309f8 → TimeBrokerClient C++ throw, nesnede 0x6D9 | `TbCreateCEvent` → `BriCreateBrokeredEvent`. Time Broker sunucusu (TimeBrokerSvc / TimeBrokerServer.dll) yok | 19041 `TimeBrokerServer.dll` + `Services\TimeBrokerSvc`. Ayrı `svchost -k TimeBrokerGrp -p` grubu (Win7 LocalServiceNetworkRestricted host'unda eventlog/DHCP var) |
| 4 | Açılışta TimeBrokerSvc 1077 (hiç başlamadı) | TimeBrokerSvc RPC tetikleyicisiyle başlıyor, ama o tetikleyiciyi işleyen UBPM'in kendisi Schedule'ın içinde (tavuk-yumurta) | Schedule `DependOnService = RPCSS;SystemEventsBroker;TimeBrokerSvc` |
| 5 | Aynı yerde throw, bu kez 0x6AE (1710 RPC_S_OBJECT_NOT_FOUND) | BI aracılı olay kaydı `SOFTWARE\Microsoft\Windows NT\CurrentVersion\BackgroundModel\Brokers\{b5ccd5ef-4238-440b-bba0-999f828f1cfe}` (TimeBroker) yok. Canlı testte bgm.reg içe aktarıldığı için gizlenmişti | 19041 `BackgroundModel` anahtarının tamamı (430 değer, 117 alt anahtar) |

- Schedule/SystemEventsBroker/BrokerInfrastructure **Start=2** (19041 varsayılanı), böylece services.exe açılışta tetikleyicileri UBPM'e kaydedebiliyor.
- **Doğrulama (vm\w10k.vhd, -Snapshot açılışı, elle müdahale yok):**
  - BrokerInfrastructure, SystemEventsBroker, TimeBrokerSvc ve **Schedule RUNNING**.
  - Tetikleyiciyle başlayan **DeviceInstall** RTL8139 sürücüsünü kendiliğinden kurdu (netrtl64.inf). Daha önce elle `sc start DeviceInstall` gerekiyordu.
- **RTL8139 problem 31 (CM_PROB_FAILED_ADD, 0xC0000001) Schedule/NetSetupSvc sorunu DEĞİL:**
  - NetSetupSvc kurulum boyunca RUNNING tutuldu (`NetworkSetup2\Parameters\NetSetupSvcIdleTimeout=3600`). Aygıt kaldırılıp yeniden kuruldu, yine 31.
  - dbgmini ile NetSetupSvc ayrı svchost'ta: SvchostPushServiceGlobals → ServiceMain → init (0x5b3c) → 0x6624 sorunsuz, istisna yok. İş bulamayıp boşta kapanıyor.
  - Class anahtarında `NewDeviceInstall=1` var, `Linkage` yok. setupapi'de `NdisCoinst: NcipSetInterfaceDescription failed 0x2`.
  - Asıl hata 19041 ndis.sys'in miniport AddDevice yolunda. **Açık madde, ayrı inceleme gerektiriyor.**
  - Not: paylaşılan netsvcs host'unda NetSetupSvc ETL'i olay 11 (globals NULL) gösterdi. Ayrı grupta görülmedi. Kesin bağlantı kurulamadı, betiğe alınmadı.
- **Dersler:**
  - QEMU COM2 chardev: agent.py istemcisi öldürülürse chardev ölü eşe "bağlı" kalıyor. `qrebind.py` (QMP chardev-change) ile yeni porta taşı; istemciyi asla timeout ile öldürme.
  - Agent `x` komutunda `&` ile zincirlenen reg/hget komutları güvenilmez. .cmd betiği yazıp `put` et. Bash sed/printf ters bölüleri bozuyor (bir kez `Controlpm` anahtarı oluştu), Write aracını kullan.
  - SCM açılıştan sonra registry'ye eklenen servisleri görmüyor. Canlı testte `sc create` gerekiyor.
  - Canlı içe aktarılan "elenmiş" anahtarlar (bgm.reg) sonraki testleri maskeleyebilir. Her düzeltme temiz açılışta yeniden doğrulanmalı.
- **Betik:** scratchpad\inject_e9d.ps1, vm\w10k.vhd'ye uygulandı. (Sonradan E.9e ile betiğe ve USB'ye işlendi.)

#### E.9e (2026-12-05): E.9–E.9d betiğe ve USB'ye işlendi ✅
- **Yeni betik:** tools\stage_svc19041.ps1. Dört scratchpad betiğini (inject_e9, e9b, e9c, e9d) tek ve idempotent bir adımda birleştiriyor:
  - E.9: 19041 DriverStore\FileRepository, eksik inbox INF'ler ve katalogları (vm\e9_needcats.txt), DRIVERS hive'ı, DeviceInstall Start=2.
  - E.9b: 19041 netcfgx/NetSetup* (ACL korunarak), Services\NetSetupSvc, CNetCfg → NetSetupShim, netsvcs += NetSetupSvc.
  - E.9c: Control\DevQuery; kurulu NIC'ler için NetworkSetup2 torbaları (tools\netif_offline.py).
  - E.9d: 19041 schedsvc/ubpm/dab/BrokerLib/SEB/BI/TimeBroker/PsmServiceExtHost dosyaları; Services\{Schedule,SystemEventsBroker,
    BrokerInfrastructure,TimeBrokerSvc}; Control\Ubpm; FullProcessInformationSID; Start=2; `BrokerInfra` ve `TimeBrokerGrp` svchost
    grupları; Schedule DependOnService=RPCSS;SystemEventsBroker;TimeBrokerSvc; SOFTWARE NetworkServiceTriggers\Triggers ve BackgroundModel.
- **Kullanım:**
  - stage_w10k.ps1 içinden: `-UsbBoot` ya da yeni `-Svc19041` anahtarıyla, hive adımlarından sonra (`finally` öncesi) `-W <kök>` ile çağrılıyor.
  - Var olan VHD'lere: `tools\stage_svc19041.ps1 -Vhds vm\w10k.vhd,E:\ISO\w10k.vhd`. Her VHD'yi bağlayıp ayırıyor; E: için
    Write-VolumeCache çalıştırıyor. VM diski açıkken çalıştırılmamalı.
- **USB:** E:\ISO\w10k.vhd'ye uygulandı. Öncesinde qemu/vmware süreci olmadığı doğrulandı. 12 katalog eklendi; NetSetup* ve 19041 servis
  DLL'leri yazıldı (MUI'ler WIM bağlaması yüzünden yine atlandı). Salt-okunur bağlamayla doğrulandı:
  - Schedule: Start=2, DependOnService=RPCSS;SystemEventsBroker;TimeBrokerSvc
  - TimeBrokerSvc: ImagePath `-k TimeBrokerGrp -p`
  - DeviceInstall: Start=2
  - netsvcs NetSetupSvc ile bitiyor; BrokerInfra ve TimeBrokerGrp grupları mevcut
  - BackgroundModel mevcut
- **Not:** USB VHD'de zaten bir Intel 82574L NetworkSetup2 torbası vardı; netif_offline yeni argüman üretmedi.
- **Doğrulanmayan:** E: ile gerçek donanımda açılış henüz denenmedi. RTL8139 problem 31 (QEMU) açık.
- **USB imajı QEMU testi (2026-12-05):** `qrun -Disk E:\ISO\w10k.vhd -Snapshot` (USB'ye yazılmadan; 3 GB, 4 çekirdek, e1000e + rtl8139) ile açıldı. Ajan yaklaşık 2 dakika içinde yanıt verdi.
  - Schedule, SystemEventsBroker, BrokerInfrastructure, TimeBrokerSvc, DeviceInstall ve Dhcp: RUNNING ✅.
  - NetSetupSvc: STOPPED (tetikleyiciyle başlıyor, boşta kapanıyor; beklenen).
  - Intel 82574L (e1000e): Started, IPv4 10.0.2.15 ✅.
  - RTL8139: problem 31 / 0xC0000001 (bilinen açık madde).
  - `schtasks /query` "dosya bulunamadı" hatası verdi. Görev deposu (Tasks klasörü / TaskCache) 19041 schedsvc için ayrıca incelenmeli.
  - Gerçek donanımda (FA507NV, Ventoy) açılış kullanıcı tarafından denenmeli.

#### E.9f (2026-12-05): E.9e sonrası ilk laptop kaydı (`E:\W10KLogs\boot-20261205-211813`)
Açılış, oturum açma, masaüstü, wmplayer, oturum kapatma ve düzgün kapanma: yaklaşık 6 dakika, mavi ekran yok.
- **Başarılı ✅:**
  - Schedule, BrokerInfrastructure, DeviceInstall ve NetSetupSvc gerçek donanımda açılışta çalıştı.
  - Yaklaşık 40 drvinst süreci donanım sürücülerini otomatik kurdu. Örnekler: stornvme, GPIOClx, hidi2c, MTConfig (dokunmatik yüzey), BTHUSB/BTHPORT, USBSTOR, cdrom.
  - drvinst çıkış kodları: 2 kez 0xe0000206, 1 kez 0xe000022d.
- **Ağ ❌:**
  - Realtek PCIe GbE (rt640x64, 10EC:8168): **problem 31 / c0000001**. QEMU'daki RTL8139 ile aynı hata, yani problem 31 artık laptop ethernetinin doğrudan engeli.
  - MediaTek Wi-Fi (14C3:7961, MT7921): problem 28, sürücü yok.
- **svchost çökmesi (c0000005):**
  - Aynı grup üç kez çöktü (+18s, +82s, +138s). Grupta wudfsvc, WPDBusEnum, Netman, hidserv ve AudioEndpointBuilder var (7031/7034 olayları).
  - Çökme, Netman veya AudioEndpointBuilder başladıktan yaklaşık 2 saniye sonra oluyor. Hatalı modül kaydı yok (Application.evtx'te 1000 olayı yok).
- **Diğer:**
  - sppsvc 7000.
  - Ses aygıtları ve GPU'lar: problem 18/28 (sürücü yok ya da yeniden kurulum gerekiyor).
- **Sonuç:** Öncelik problem 31, çünkü hem laptop ethernetini hem QEMU RTL8139'u etkiliyor. İkinci sırada LocalSystemNetworkRestricted grubundaki svchost çökmesi var.

## N18 Faz F — İçten dışa: önce sade ve kullanılabilir çevrimdışı masaüstü (2026-12-05)
**Kullanıcı kararı:** Ağ ve sürücü sorunları şimdilik ertelendi. Önce internetsiz/Bluetooth'suz, gereksiz servisleri kapalı,
en sade haliyle **kullanılabilir** bir masaüstü hedefleniyor. Kapatılanlar sonra katman katman (uyumluluk DLL'leri, servisler)
geri açılacak. Odak: fareyle etkileşime geçilince başlayan arayüz bozulmaları:
- tooltip'ler,
- bildirim balonları,
- sağ tık menüleri,
- pencere animasyonları,
- pencere içlerinin siyaha bürünmesi.

**Ertelenen sorunlar (bekleme listesi):**
- Problem 31 (c0000001): laptopta Realtek 8168, QEMU'da RTL8139. Ndis AddDevice / NetworkSetup2 arayüz torbası.
- MediaTek MT7921 Wi-Fi sürücüsü yok (problem 28).
- LocalSystemNetworkRestricted svchost c0000005 çökmesi (wudfsvc/WPDBusEnum/Netman/hidserv/AudioEndpointBuilder).
- Ses (HDAudio, problem 18) ve GPU'lar (Radeon/NVIDIA, problem 18/28): sürücüsüz, BasicDisplay ile çalışıyor.
- sppsvc 7000, `schtasks /query` "dosya bulunamadı", drvinst 0xe0000206/0xe000022d.
- LanmanWorkstation/mrxsmb 1068, 800x600 GOP modu (BCD highestmode).

#### F.1 (2026-12-05): Görsel efektler kapatıldı; Gezgin'in boş kalması DWM'den bağımsız
**Yöntem:** QEMU'da USB imajı. Önce -Snapshot ile canlı denendi, sonra `vm\ovl_f.qcow2` katmanıyla (E:\ISO\w10k.vhd salt-okunur
arka dosya) yeniden başlatmalı denendi.
- **Araçlar:**
  - `tools\guest\fxoff.c`: SPI ile UI efektlerini sorguluyor ve aç/kapa yapıyor.
  - `tools\guest\wmsg.c`: SendMessageTimeout ile pencere iş parçacığını yokluyor.
  - `winlist`, `tstk`, `dbgmini`.
- **Efektler kapalıyken (best performance + standart yazı yumuşatma):**
  - Menü yazılarındaki ClearType bozulması geçti (g02 → g04).
  - Tooltip temiz çiziliyor.
  - "Empty" balonu kayboldu.
  - Altı çizili kısayol harfleri görünüyor; zararsız.
  - **stage_w10k.ps1**'de test NTUSER adımına eklendi: UserPreferencesMask 90 12 03 80 10 00 00 00, DragFullWindows=0,
    FontSmoothing=2/Type=1, MinAnimate=0, VisualFXSetting=2, ListviewAlphaSelect/Shadow=0, TaskbarAnimations=0,
    EnableBalloonTips=0, EnableAeroPeek=0.
  - **Henüz mevcut VHD'lere yazılmadı.**
- **DWM'i canlı öldürmek oturumu bitiriyor:** Win7 winlogon DWM'i yeniden başlatmıyor (UxSms=4); ekran son karede donuyor.
  DWM seçimi yalnızca yeniden başlatmayla değiştirilebiliyor.
- **19041 DWM (dwm7 Enable=0, katmanda):** Gezgin yine boş. Kapat düğmesi ve masaüstü sağ tık çalışmıyor (meşgul imleç); Başlat
  menüsü açılıyor. Win7 DWM bu açıdan daha iyi, dolayısıyla Win7 DWM'de kalınıyor.
- **Gezgin'in boş kalmasının kök bulgusu:**
  - CabinetWClass altında ShellTabWindowClass var ama gizli ve 0×0. İçinde yalnız WorkerW/ReBar/statusbar var;
    **DUIViewWndClassName → SHELLDLL_DefView hiç oluşturulmuyor**. Klasör görünümü yaratılmıyor, adres çubuğu boş.
  - Pencere iş parçacığı canlı: WM_NULL 0 ms; WM_SYSCOMMAND SC_MAXIMIZE pencereyi büyüttü. Ancak istemci alanı yeniden
    çizilmiyor, eski kare parçaları kalıyor (g08).
  - Yığın: DispatchMessage → DUser `MphWaitMessageEx` → `CoreSC::WaitMessage` → `CoreSC::Wait`
    (MsgWaitForMultipleObjectsEx). Bu normal boşta bekleme.
  - `explorer /separate` ayrı süreç açmıyor: işi ana explorer'a devredip kod 1 ile çıkıyor.
  - dbgmini: gezinti sırasında istisna yok.
- **Dış referans (kullanıcı):** github.com/world-windows-federation/explorer7 (GPL-3). Win10/11'de yalnız Win7 **explorer.exe**'yi
  (görev çubuğu/Başlat) bir sarmalayıcı DLL ile çalıştırıyor (MinHook; SHLWAPI/OLE32/EXPLORERFRAME içe aktarmaları wrp64.dll'e
  yönlendiriliyor). **Klasör pencereleri Win10'un kendi ExplorerFrame/shell32'siyle açılıyor.** Bizde ise klasör penceresini
  Win7 ExplorerFrame+shell32 (19041 combase/ole32 üstünde) çiziyor; kırılan tam bu katman.
- **Sonraki adım (açık):**
  - ExplorerFrame'de görünüm yaratma yolunun (CShellBrowser/`_CreateNewShellView`) nerede kesildiğini bulmak.
    Win7 ExplorerFrame PDB'si yerelde yok; sembol indirmesi kullanıcı onayı ister.
  - Alternatif: explorer7 modeli, yani klasör pencereleri için 19041 ExplorerFrame/shell32 (+windows.storage zinciri).

#### F.2 (2026-12-05): Gezgin klasör görünümünün kök nedeni bulundu: Win7 DUI stili 19041 temasında olmayan özellik istiyor
**Yöntem:** ExplorerFrame PDB'si sembol sunucusundan indirildi (kullanıcı onayı, `bin\symcache\ExplorerFrame.pdb\DDD7BEBF…2`).
Ardından dbgmini ile w-kipi (DBGMINI_PARENT=804, DCOM ile açılan yeni explorer) kullanıldı: kesme noktası artı dönüş değeri
(DBGMINI_RET=1). Statik inceleme dumpbin /disasm ile yapıldı; Ghidra 14 MB shell32'de zaman aşımına uğradı.
- **Çağrı zinciri:**
  1. CShellBrowser::_NavigateToPidl → CreateViewWindow (S_OK) → OnNavigationResult → _OnConnectionCreated →
     `CShellBrowser::_UpdateFrame` (ExplorerFrame rva 1b4f0) **0x80070490** döndürüyor; _ActivateNavigation hiç çağrılmıyor.
  2. Bu _UpdateFrame'in içinden CreateViewFrame → shell32 `CDUIViewFrame::CreateFrameWindow` (rva 15115c) çağrılıyor.
     Bu çağrı 0x80070490 döndürüyor.
  3. Onun içinde InitializeDirectUI = 0 ve UpdateStyle (ShellStyle.dll yüklendi) = 0. Ancak `DUI_ReloadTheme`
     (rva 151060) → dui70 `DUIXmlParser::SetPreprocessedXML` 0x80070490 döndürüyor.
- **19041 uxtheme'e konan kesme noktaları (bp9):**
  - dui70 shellstyle.dll stillerini ayrıştırırken OpenThemeData("ReadingPane") başarılı oluyor.
  - Ardından `GetThemeColor(part 1, state 0, TMT_GRADIENTCOLOR1)` **0x80070490 (E_PROP_ID_UNSUPPORTED)** döndürüyor.
  - Win7 shellstyle'daki `gtc(ReadingPane,1,0,gradientcolor1)` 19041 aero.msstyles'ta yok. DUI bunu ayrıştırma
    hatası sayıyor; stil sayfası kurulamadığı için klasör görünümü (DUIViewWndClassName/SHELLDLL_DefView) hiç oluşmuyor.
  - Ayrıca dui70, UxTheme.dll'yi doğrudan (gecikmeli) içe aktarıyordu. Bu yüzden uxthem7'nin Win7-tema yönlendirmesi
    devreye girmiyordu.
- **Düzeltme (yalnız kullanıcı kipi içe aktarma yönlendirmesi; imzalı 19041 dosyalarına dokunulmuyor):**
  - `compat\w7fwd\patchlist.txt`: `dui70.dll UxTheme.dll=uxthem7.dll`.
  - `compat\w7fwd\uxthem7.c`: OpenThemeData/Ex/ForDpi çağrısı dui70'den gelirse (`_ReturnAddress`), sınıf N18 C.10'daki
    Win7 uxtheme kopyasından (dwm7\uxtdwm7, aero7) etiketli tutamaçla açılıyor. Win7 temasında bulunmayan sınıf 19041'e
    düşüyor. Diğer bütün HTHEME API'leri zaten etiket üzerinden yönlendiriliyordu.
- **Canlı doğrulama (QEMU, `vm\ovl_g.qcow2` katmanı; E:\ISO\w10k.vhd salt-okunur arka dosya):**
  - Yamalı dui70 ve yeni uxthem7, explorer.exe'nin uygulama dizinine (C:\Windows) kondu; System32'deki dosyalara
    dokunulmadı.
  - `explorer C:\Users` ile açılan yeni pencerede Gezgin tam çiziliyor (j07): adres çubuğu (Bilgisayar > Win7 (C:) >
    Kullanıcılar), komut çubuğu, gezinti bölmesi, Ayrıntılar görünümünde dosya listesi, durum/ayrıntı bölmesi.
  - Klasöre çift tıklayıp gezinmek çalışıyor (Ortak, j10). Boş alanda sağ tık menüsü açılıyor (j08).
- **Yan gözlem:** Kopyalamadan hemen sonra misafir 1–5 dk tepkisiz kaldı. CPU'lar çekirdekte meşguldü; ajan ve fare
  yanıt vermiyordu. İlk denemede (-Snapshot oturumu) bunun kalıcı donma olduğu sanılıp QEMU kapatıldı. İkinci denemede
  sistem kendiliğinden düzeldi. Neden belirsiz, izleniyor.
- **Kalan:**
  - Kalıcı uygulama: stage_w10k.ps1, patchlist'i zaten okuyor. Yeniden hazırlama yapılınca veya VHD'ye yazılınca
    System32\dui70.dll yamalı, uxthem7 yeni olacak. **Mevcut VHD'lere henüz yazılmadı.**
  - Aynı adımda F.1 efekt profili de uygulanmalı.
  - Ekranı kaplatma, sürükleme ve önizleme bölmesi sonraki turda denenecek.
- **VHD'lere yazıldı (kullanıcı onayı, 2026-12-05):**
  - `tools\apply_f2.ps1 -Vhds vm\w10k.vhd` ve ardından `-Vhds E:\ISO\w10k.vhd` çalıştırıldı. Öncesinde QEMU kapatıldı ve VM
    süreci olmadığı doğrulandı.
  - Her VHD'de şu değişiklikler yapıldı:
    - Kendi System32\dui70.dll'si yamalandı (UxTheme → uxthem7, gecikmeli).
    - Yeni uxthem7.dll (29184 B) kondu; sahip/ACL korundu.
    - test NTUSER.DAT'a F.1 görsel profili yazıldı.
- **USB imajı doğrulaması (`qrun -Disk E:\ISO\w10k.vhd -Snapshot`):**
  - `explorer C:\Users` tam çiziliyor (k01). Sağ tık menüsünün yazıları temiz (k02); "Empty" balonu yok.
  - Kullanıcılar\test klasörüne gezinme ve öğe tooltip'i çalışıyor (k03).
- **Açık:** Başlık çubuğundaki büyüt (□) düğmesine tıklama pencereyi büyütmedi; ipucu ("Maximize") çıkıyor. Ayrıca
  incelenecek.

### N18 F.3 — Başlık düğmeleri (küçült / büyüt / önceki boyut / kapat) (2026-12-05)
- **Belirti:** Bütün pencerelerde (düz bir test penceresi `tools\guest\msglog.c` dahil) min/max/close tıklaması bir şey
  yapmıyordu. Başlığa çift tıklama ve doğrudan `WM_SYSCOMMAND SC_MAXIMIZE` çalışıyordu.
  - msglog'da `WM_NCLBUTTONDOWN` (8/9/0x14) geliyor, basılı kalma süresince (~150 ms) çekirdekte takip ediliyor, sonra
    `CAPTURECHANGED` geliyor ama `WM_SYSCOMMAND` gelmiyor.
- **Zincir (19041 win32kfull, statik + KD breakpoint):**
  - `xxxDCETrackCaptionButton` önce DWM'e `DwmSyncHitTestQuery` soruyor: 19041 kimliği **0x40000018**, uzunluk 0x34.
    - İstek: +4 hwnd, +c msg, +18 wParam, +20 lParam, +28 hit.
    - Yanıt: +2c hit, +30 "DWM yanıtladı".
  - Bırakınca SC kodunu yalnızca yanıttaki hit, basılan düğmenin hit'iyle aynıysa döndürüyor.
  - Win7 DWM için 0x40000018 = `DwmSyncGetTitleBarInfo` (reports\dwmport\dwmproto.tsv). Mesaj bu yüzden yanlış
    işleyiciye gidiyor ve +2c başka bir değerle doluyordu → "düğmede değil" → 0.
  - Önce yanıtı "DWM yanıtlamadı" (+30 = 0) yaptım. Çekirdek klasik `xxxTrackCaptionButton`'a düştü, ama o da 0 döndü.
    KD çıktısı: `up=1 sc=f030 rect=742,32,765,55 pt=724,35`. `xxxCalcCaptionButton` 19041 metrikleriyle hesaplıyor;
    Win7 uDWM'in çizdiği düğmeler (büyüt ≈712–736) başka yerde.
  - Win7 win32k aynı sorguyu **0x40000017** olarak, aynı düzende gönderiyordu (Win7 `win32k!DwmSyncHitTestQuery`:
    len 0x34, yanıt +2c/+30). Bu sorguyu Win7 uDWM kendi çizdiği düğmelerle yanıtlıyor.
- **Düzeltme (yalnız user-mode, win32kfull'a dokunulmadı):**
  - `compat\w7fwd\dwmtrans.c` `xlate()`: 19041 0x40000018/len 0x34 yerinde 0x40000017'ye çevriliyor ve Win7 dwmredir'e
    gidiyor. Yanıtı dwm.exe gönderiyor (NtReplyPort dwm.exe'de, dwmredir'de değil).
  - Kayıt anahtarı `HKLM\SOFTWARE\dwm7 "CaptionTrack"`:
    - 2 (varsayılan): çevir;
    - 0: klasik çekirdek takibi (geometri uyumsuz);
    - 1: hit'i aynen yansıt.
  - Aynı sorgu `xxxDCEWindowHitTest2Internal` ve `xxxSendNCHitTest`'ten de geliyor; artık onları da Win7 uDWM yanıtlıyor.
  - Derleme: `compat\w7fwd\out\dwmtrans.dll` (18432 B). Önceki sürüm `out\dwmtrans.prev.dll` olarak saklandı.
- **Doğrulama (`vm\w10k.vhd` -Snapshot, KD ile):**
  - Notepad: büyüt (n14), önceki boyut (n15), küçült (n16), görev çubuğundan geri getirme (n17), kapat (n18) çalışıyor.
  - Explorer: büyüt (n19) ve kapat (n20) çalışıyor.
  - n19'da büyütme anında eski çerçevenin bir kısmı kısa süre görünüyor (yeniden çizim gecikmesi); izlenecek.
- **Yan notlar:**
  - Çalışan sistemde Win7 dwm.exe öldürülünce winlogon DWM'i yeniden başlatmadı (DWMLNCH çıkış kodu 1). Test için
    yeniden açılış gerekti.
  - `vm\w10k.vhd` yalnız `-KdPipe` + `tools\kd.ps1` ile açılıyor; KD yokken açılış KD bağlantısında bekliyor.
  - kd.ps1'in varsayılan triage'ındaki `!analyze -v` DebugBreak'te 10 dk+ sürdü; `-Cmds` ile kendi komutları vermek
    daha hızlı.
- **Durum:**
  - `vm\w10k.vhd`: yeni dwmtrans.dll yazıldı.
  - **USB (`E:\ISO\w10k.vhd`): henüz yazılmadı** (onay bekliyor).
  - stage_w10k.ps1 zaten `out\dwmtrans.dll`'yi kopyalıyor; yeniden hazırlamada otomatik gelir.
- **USB'ye yazıldı (kullanıcı onayı, 2026-12-05):**
  - QEMU kapalıyken `E:\ISO\w10k.vhd` bağlandı ve `Windows\dwm7\dwmtrans.dll` yenisiyle değiştirildi (ACL korundu,
    SHA256 eşleşti). Ardından `Write-VolumeCache E` çalıştırıldı.
  - Doğrulama (`qrun -Disk E:\ISO\w10k.vhd -Snapshot`): Explorer'da büyüt (p04) ve önceki boyut (p05) çalışıyor.
  - Açık: Geri getirmeden sonra Explorer içeriği yeni boyuta göre hemen yeniden dizilmedi (p05: "Resimler" kesik,
    durum çubuğu yok). Büyütmede de kısa bir çizim gecikmesi var (n19). Yeniden çizim/boyut bildirimi ayrıca incelenecek.

### N18 F.4 — Boyut değişiminden sonra bayat pencere içeriği (2026-12-06)

- **Belirti:**
  - Yeni açılan Explorer penceresi henüz yüklenirken ("0 öğe") büyütülüp geri getirilince, içerik ~15 sn boyunca
    büyütülmüş hâlinin kırpılmış görüntüsü olarak kaldı ("Resimler" kesik, durum çubuğu yok; q10–q13).
  - Bu sürede girdi yoktu ve görüntü kendiliğinden düzeldi.
  - Kontrol ölçüsü: q10'daki öğe konumları büyütülmüş çizimle (q09) piksel düzeyinde aynı. Uygulama yeniden
    dizmiş, ama Win7 DWM eski pikselleri göstermeye devam etmiş.
  - Bir seferde yeni Explorer penceresinin istemci alanı tamamen siyah kaldı (s4/s5); çerçeve normaldi.
  - Ölçülen sıklık: Explorer içeriği yüklenmeden büyütülen 3 denemeden 1'i (r_grid). Yükleme bittikten sonraki
    döngüler sorunsuz.
- **Uygulama tarafı değil:**
  - `tools\guest\stk.c` (dbghelp StackWalk64 ile periyodik iş parçacığı yığını) ile bakıldı. Bayat dönem boyunca
    explorer'ın bütün iş parçacıkları mesaj beklemesinde (`NtUserMsgWaitForMultipleObjectsEx`), hiçbiri bloke değil.
- **Neden:**
  - Win7 dwmcore pencere pikselini yalnızca DirtySprite (Win7 cmd 0x40000004) gelince kopyalıyor. Bu mesajı Win7
    win32k kendi zamanlayıcısıyla gönderiyordu; 19041 win32k göndermiyor.
  - dwmtrans bunu C.4'ten beri sentetik üretiyor (`inject_dirty`). Ama yalnızca **bir port mesajı işlendikten
    sonra** ve 30 ms kısıtıyla.
  - Büyüt/geri getir bir çekirdek mesajı patlaması üretiyor; uygulama yeni boyutta bunlardan *sonra* boyuyor.
    Sonraki çekirdek mesajı gelene kadar (rastgele, ~15 sn) DirtySprite gitmiyor.
  - Win7 dwm.exe port iş parçacığı `NtReplyWaitReceivePort`'ta zaman aşımı olmadan bekliyor (dwm.exe 0x1000010D6).
    Bu yüzden onu dışarıdan uyandırmanın yolu yok.
- **Düzeltme (`compat\w7fwd\dwmtrans.c`, yalnız user-mode):**
  - Flush iş parçacığı: ilk çekirdek mesajında başlıyor ve 50 ms'de bir (son 3 sn'de çekirdek mesajı yoksa 200 ms)
    bilinen sprite'lara DirtySprite gönderiyor. Değişmeyen yüzeyde çekirdek boş bölge döndürüyor.
  - Win7 dwmredir'e yapılan bütün çağrılar `g_dlock` (SRW) ile serileştirildi: `TrDispatchMessage` →
    `disp_locked` ve flush iş parçacığı. dwmredir hiçbir zaman eşzamanlı dispatch görmüyor; `g_fake`/`spr[]` yalnız
    kilit altında kullanılıyor.
  - Görünüm (`view`) son çekirdek mesajınınki. `*Shutdown*` sarmalayıcıları `g_stop` ile flush'ı durduruyor.
  - Ek düzeltme: `sprite_gone` `g_ssz`'yi taşımıyordu; sprite silinince boyut tablosu kayıyordu.
  - Derleme: `out\dwmtrans.dll` 19968 B, SHA256 ECEE61BA…; önceki sürüm `out\dwmtrans.f3.dll`.
- **Doğrulama (`vm\w10k.vhd` -Snapshot, KD):**
  - `tools\guest\painttest.c`: boyutu değişmeyen pencere 2 sn'de bir beyaz↔kırmızı boyuyor; çekirdek sprite mesajı
    üretmeyen GDI boyaması. 1 sn aralıklı örnekler:
    - Eski DLL: `R R W R R W W W W W`. 5 sn+ takılıyor; düzensiz, Not Defteri imleci gibi başka mesajlar
      geldikçe ilerliyor.
    - Yeni DLL: `R R W W R W W R W W R W W R R W`, düzenli.
  - CPU (`tools\guest\cputime.c`, Win7 dwm.exe, 15 sn, aynı senaryo): eski %1,25, yeni %1,04 (tek çekirdek).
    Ölçülebilir ek yük yok.
  - Explorer 4 yeni-pencere döngüsü (u_grid) ve açıldıktan 0,6 sn sonra büyüt/geri getir/kapat ×3 (m_grid):
    hepsinde düzen anında doğru, siyah pencere yok. Başlık düğmeleri (F.3) çalışmaya devam ediyor.
  - Sınır: Bu VHD'de Explorer çok hızlı yüklendiği için USB imajındaki yarış birebir oluşmadı. Neden + painttest
    kontrolü bunu kapsıyor.
- **Durum:** `vm\w10k.vhd` yeni DLL ile. **USB (`E:\ISO\w10k.vhd`) henüz yazılmadı** (onay bekliyor).
- **USB'ye yazıldı ve geri alınması gerekti (2026-12-06):**
  - QEMU kapalıyken `E:\ISO\w10k.vhd`'ye yeni `dwmtrans.dll` yazıldı (SHA256 ECEE61BA… eşleşti,
    `Write-VolumeCache E`).
  - Doğrulama açılışında (`qrun -Disk E:\ISO\w10k.vhd -Snapshot`, KD yok) sistem "Hoş Geldiniz" ekranında **dondu**.
    Ekran 5 dk boyunca piksel piksel aynı kaldı (e01–e04), dönen simge durdu, agent başlamadı. Önceki DLL ile aynı
    imaj ~80 sn'de masaüstüne geliyordu.
  - Olası neden (tasarım hatası): Flush iş parçacığı `g_dlock`'u tutarken Win7 dwmredir üzerinden çekirdeğe giriyor
    (DirtySprite → `HLSurfGetDirtyRgn`). Win32k kendi kilidini tutup DWM'ye senkron bir mesaj gönderirse (örneğin
    masaüstü geçişi 0x4000000f) port iş parçacığı `g_dlock`'ta bekliyor, flush iş parçacığı da win32k kilidinde
    → kilitlenme. `vm\w10k.vhd`'de iki açılışta bu zamanlama oluşmadı.
  - Sonuç: dwmredir'i port iş parçacığı dışından çağırmak güvenli değil. Doğru yol, port iş parçacığını uyandırıp
    DirtySprite'ı onun üzerinde üretmek.
  - QEMU 28232 kapatıldı. USB'deki DLL'in önceki sürüme (`out\dwmtrans.f3.dll`) döndürülmesi kullanıcı onayı bekliyor.
  - **Geri alındı (kullanıcı onayıyla):** QEMU kapalıyken `E:\ISO\w10k.vhd` içindeki `Windows\dwm7\dwmtrans.dll`
    yerine `out\dwmtrans.f3.dll` yazıldı (18432 B, SHA256 9214ABA6…, ACL korundu, `Write-VolumeCache E`).
    Doğrulama açılışı (`-Snapshot`, KD yok, QEMU 28964): ~60 sn'de Explorer ve masaüstü geldi (e10), donma yok.
    QEMU 28964 kapatıldı. `vm\w10k.vhd`'de hâlâ F.4 (kilitlenmeye açık) DLL var; F.4 port iş parçacığı tasarımıyla
    yeniden yazılana kadar USB'ye yazılmayacak.

### F.4 v2 — boşta DirtySprite, port iş parçacığında (2026-12-06)

- **Kural:** Win7 dwmredir yalnızca port iş parçacığında çağrılır. Ek iş parçacığı ve kilit yok (v1'deki `g_dlock`, flush iş parçacığı ve IAT kancası kaldırıldı).
- **Bulgu: boşta bekleme NtReplyWaitReceivePort'ta değil.**
  - Win7 `dwm.exe` port döngüsü (`CPortBase::PortThread`, 0x10000106C) önce vfunc +0x28 (0x100001020) üzerinden `DwmRedirectionManagerWaitForMultipleObjects(1, &port, &idx)` çağırıyor. Mesajı yalnızca idx==0 olunca alıyor.
  - dwmredir bu çağrıyı dwmcore `MilComposition_WaitForNextMessage`'a iletiyor. O da çağıranın tutamaçlarının arkasına kanal olayını ekleyip `WaitForMultipleObjects(n+1)` bekliyor. Kanal mesajlarını kendisi işliyor, 0x102'de döngüye dönüyor.
  - Bu yüzden çağıranın listesine eklenen fazladan bir tutamaç (indeks n) güvenli.
  - Ek bulgular: Hazırlanan `dwm.exe` ntdll'i `uxsm7.dll` adıyla içe aktarıyor (IAT kancası bu yüzden 0 buluyordu). NtReplyWaitReceivePortEx zaman aşımı da işe yaramaz, çünkü asıl bekleme dwmredir'de.
- **Tasarım (`dwmtrans.c`, `TrWaitForMultipleObjects`):**
  - `DwmRedirectionManagerWaitForMultipleObjects` dışa aktarımı artık sarmalayıcıya gidiyor.
  - Sarmalayıcı listeye bir SynchronizationTimer ekliyor. Zamanlayıcı her beklemede yeniden kuruluyor: son çekirdek mesajından bu yana 3 sn geçmediyse 50 ms, geçtiyse 200 ms.
  - Bekleme zamanlayıcıyla dönerse (idx==n), `inject_dirty` port iş parçacığında, iki mesaj arasında çalışıyor ve bekleme yeniden başlıyor.
  - Koşullar sağlanmazsa (port tid'i farklı, kview/şablon yok, Shutdown görüldü) çağrı eskisi gibi doğrudan dwmredir'e geçiyor.
- **Test (yalnız `vm\w10k.vhd`, `-Snapshot`, KD, 3 GB / 4 çekirdek; USB'ye yazılmadı):**
  - **Açılışlar:** 9 v2 açılışından 8'i Hoş Geldiniz → masaüstüne geldi (f4v2g/h/i/j/k/l/m/n).
    - f4v2f, LogonUI "test / İptal" ekranında kaldı. kd'de port iş parçacığı dwmtrans içinde çalışır durumdaydı, Win7 dwm kullanıcı CPU'su %29'du. Bu tek seferlik; tekrar etmedi, nedeni açıklanmadı.
    - f4v2b'de DWM taşıma katmanı erken kapandı; benim kodum hiç çağrılmamıştı. Bu da açıklanmadı.
  - **Port iş parçacığı (kd, f4v2m):** `dwm!CPortBase::PortThread` → dwmtrans sarmalayıcı → dwmredir → dwmcore `WaitForMultipleObjects` yolunda bekliyor. Bekleme listesi Semaphore (port), **SynchronizationTimer** (v2) ve SynchronizationEvent (kanal).
  - **Sayaçlar (~10 dk sonra, dwm belleğinden kd `dd` ile):** `g_idleN` = 3298 boşta temizleme, 5991 bekleme.
    - Döngü çalışıyor; dwm CPU'su %1,9 (f4v2i).
    - Bu döngüden basılan periyodik OutputDebugString satırları (istatistik, "flushes=") kd loguna hiç ulaşmadı; nedeni bilinmiyor. Kod kaldırıldı, sayaç kd ile okunuyor.
  - **painttest (her 1 sn kırmızı/beyaz):** v2'de düzenli değişiyor (`W R W R …`).
    - Ancak **F.3 taban açılışında da (f3base) değişiyor.**
    - F.3'te Explorer aç/büyüt/geri al da VM'de temiz.
    - Yani kullanıcının gerçek donanımda gördüğü "bazı pencere içerikleri siyah" belirtisi **VM'de yeniden üretilemiyor**. v2'nin bunu düzelttiği henüz gösterilmedi; yalnızca VM'de zararsız olduğu ve boşta yolun çalıştığı gösterildi.
  - **Explorer büyüt/geri al (v2, f4mx1–3):** içerik tam, siyah yok.
- **Durum:**
  - Son derleme `out\dwmtrans.dll` = `out\dwmtrans.f4v2.dll` (SHA256 84898F19…) `vm\w10k.vhd`'de duruyor.
  - USB (`E:`) hâlâ F.3 (9214ABA6…).
  - Asıl doğrulama gerçek donanımda yapılabilir. Bunun için USB'ye yazmak gerekiyor ve bu ayrıca kullanıcı onayı istiyor.
- **Araç notu:** `kd.ps1 -Cmds g` stdin'e iki "g" koyuyor. İlk iki kırılma bunları tüketiyor. Canlı komutlar (`kdin1.txt`) ancak üçüncü kırılmada çalışıyor. Kırma için `tools\kdbreak.py <kd pid>` kullanılıyor.
- **USB'ye yazıldı (kullanıcı onayıyla, 2026-12-06):**
  - QEMU kapalıyken `E:\ISO\w10k.vhd` içindeki `Windows\dwm7\dwmtrans.dll` değiştirildi: F.3 (9214ABA6…) → v2 `out\dwmtrans.f4v2.dll` (19968 B, SHA256 84898F19…). ACL korundu, `Write-VolumeCache` yapıldı.
  - Doğrulama açılışı (`-Snapshot`, KD yok, QEMU 16324): ~90 sn'de masaüstü geldi (`vm\ui\u2.png`), donma yok. Explorer açıldı, içerik tam (`u3.png`). QEMU 16324 kapatıldı.
  - Geri dönüş: aynı yöntemle `out\dwmtrans.f3.dll` yazılabilir.
  - Sıradaki adım gerçek donanımda (ASUS TUF A15, Ventoy) siyah pencere içeriğinin kalkıp kalkmadığına bakmak.

### F.5 — gdi7w DX present-history tablosu doluyordu (laptop, 2026-12-06)
- **Belirti (laptop, boot-20261206-022950, oturum 2):** ~+144 s'den sonra tooltip, sağ tık menüleri ve yeni pencere içerikleri siyah kaldı ve oturum boyunca düzelmedi. Kullanıcı bunu Aygıt Yöneticisi hatasına bağladı ama bu bir rastlantı: aynı dakikalarda Aygıtlar ve Yazıcılar hata diyaloğu (+95 s), USB LAN CD'sinin çıkarılıp takılması (+108/+121 s) ve Netman/AudioEndpointBuilder svchost c0000005 (+125 s) da var. Siyahlığın nedeni bunlar değil.
- **Kök neden:** gdi7w.c'deki `g_dxs[32]`. Slot yalnızca yüzey section yüzeyine dönünce boşalıyordu, pencere/yüzey yok olunca boşalmıyordu (#1009/#1010 hiç gelmiyor). dbwin-s2.log'da "present history slot 31" 02:32:09'da (+144 s) atanıyor. Sonraki yeni yüzeyler (Aygıtlar ve Yazıcılar, PSetup, Kişiselleştirme, tooltip/menüler) token almadığı için içerikleri hiç geçerli sayılmadı, yani siyah kaldı.
- **Düzeltme (gdi7w.c):**
  - `NDX` 256 slot.
  - `use` = son etkinlik zamanı (GetSurfaceData veya başarılı #1007).
  - #1007 başarısız olursa yüzey tablodan düşüyor.
  - Tablo doluysa en uzun süre boşta kalan slot yeniden kullanılıyor ("DX table full - slot N ... reused" log satırı).
  - dx_dirty artık kilit altında. Token döngüsü NDX'e kadar.
  - Test için `cl /DNDX=6` ile küçük tablolu derleme yapılabiliyor.
- **Build:** out\gdi7w.dll (19CFC057…, 60416 B); önceki sürüm out\gdi7w.f4.dll. VHD'de konumu Windows\System32\gdi7w.dll (dwm7 klasöründe kopyası yok).
- **VM testleri (vm\w10k.vhd, snapshot + KD):**
  - f5b (NDX=256): masaüstü normal. Explorer 12× aç/kapa, menü/tooltip turu ve karışık tur (calc, notepad, mspaint, control, devmgmt.msc, write + Win+Up/Down + sağ tık) yapıldı. QEMU'da pencerelerin çoğu GDI yolunda kalıyor, DX yüzey sayısı 7–8'i geçmiyor; 32 sınırı VM'de doğal yoldan aşılamıyor.
  - f5d (NDX=6 test sürümü): açılışta slot 0, #1007 başarısızlığıyla boşalıp yeniden kullanıldı. Karışık turda "DX table full - slot 2 (idle 906 ms) reused" görüldü. Yeni yüzey slot aldı ve ekran düzgün çizildi, siyah pencere yok.
  - f5a ve f5c: LogonUI sırasında DwmShutdownTransport ile Basic temaya düştü. Bu önceden bilinen rastlantısal bir sorun (f4v2b ile eski gdi7w'de de görüldü, dwm7l–p ve lui12/13'te de var); gdi7w koduna hiç ulaşılmadan oluyor.
- vm\w10k.vhd'de normal sürüm (NDX=256) var. **E:'ye henüz yazılmadı**; yazmak için kullanıcı onayı gerekiyor.
- **USB'ye yazıldı (2026-12-06, kullanıcı onayıyla):** E:\ISO\w10k.vhd içindeki Windows\System32\gdi7w.dll değişti: D892C322… (F.4) → 19CFC057… (F.5, NDX=256). Ayrıca salt okunur bağlayıp hash'i doğruladım. USB'den doğrulama açılışı (QEMU 28532, snapshot) kullanıcının isteğiyle yarıda kesildi, sonuç alınmadı. Geri dönmek gerekirse yedek: out\gdi7w.f4.dll.

### F.6 — Aygıt Yöneticisi "Windows cannot verify the digital signature" (577) (2026-12-06)
- **Belirti (laptop, kullanıcının ekran görüntüsü):** Denetim Masası → Donanım ve Ses → Aygıt Yöneticisi (kalkanlı bağlantı) tıklanınca `::{26EE0668…}\0\::{74246BFC…}` başlıklı "Windows cannot verify the digital signature for this file" hatası çıkıyor. Log'da (+95 s) hiçbir süreç başlamıyor; Win7 AppInfo otomatik yükseltmeyi imza denetiminde ERROR_INVALID_IMAGE_HASH ile reddediyor. VM'de Çalıştır → devmgmt.msc ise "Yayımcı: Bilinmiyor" ile sarı UAC uyarısı veriyor (C.8b'deki cmd.exe "Bilinmiyor" ile aynı neden).
- **Teşhis:** Yeni araç `compat\w7fwd\sigchk.c` (CryptCATAdmin hash → katalog arama → WinVerifyTrust adımlarını yazdırıyor) guest'te çalıştırıldı (agent put + x). Her dosyada `CryptCATAdminEnumCatalogFromHash` → gle **1717 (RPC_S_UNKNOWN_IF)**.
  - System32\wintrust.dll 19041 (Core10 listesinde), ama CryptSvc hâlâ Win7 cryptsvc.dll ile çalışıyordu; 19041 katalog veritabanı servisi cryptcatsvc.dll hiç yoktu. 19041 wintrust'un katalog DB RPC arayüzünü Win7 CryptSvc sunmuyor.
  - 19041 cryptsvc ek servis DLL'lerini `SOFTWARE\Microsoft\Cryptography\OID\EncodingType 0\CryptsvcDllCtrl\DEFAULT\Dll` (REG_MULTI_SZ) üzerinden yüklüyor (cryptcatsvc!CryptsvcDllCtrl). Win7 hive'ında bu anahtar yok. Yalnız dosyaları koymak yetmedi (yine 1717).
- **Düzeltme (yalnız orijinal 19041 dosya + kayıt):**
  - stage_w10k.ps1 Core10: `cryptsvc.dll`, `cryptcatsvc.dll`.
  - SOFTWARE: `set:...CryptsvcDllCtrl\DEFAULT\Dll=msz:C:\Windows\System32\cryptcatsvc.dll`. 19041'deki crypttpmeksvc/webauthn girdileri eklenmedi.
  - vm\w10k.vhd'ye offline uygulandı. Yedekler: compat\w7fwd\out\cryptsvc.w7.dll, vm\SOFTWARE.pre_cs.
- **Test (kdlogs\cs2, snapshot):**
  - sigchk: mmc.exe Win7 kataloğunda bulundu (BusinessScanning-Feature-Package…6.1.7600.16385.cat), `WinVerifyTrust → 0`.
  - Çalıştır → devmgmt.msc: UAC penceresi çıkmadan doğrudan açıldı (Win7 otomatik yükseltme).
  - Denetim Masası → Donanım ve Ses → Aygıt Yöneticisi: hatasız açıldı.
- **Açık kalanlar:**
  - 19041 gömülü imzalı dosyalar user-mode WinVerifyTrust'ta 800b010a (CERT_E_CHAINING) veriyor: Win7 kök deposunda "Microsoft Root Certificate Authority 2010" yok. 19041 SOFTWARE\Microsoft\SystemCertificates\AuthRoot kökleri kopyalanabilir. Kullanıcıya görünen bir etkisi henüz görülmedi.
  - Aygıt Yöneticisi'nde "Diğer aygıtlar" altında Win7 legacy kök düğümleri (FltMgr, Ntfs, Npfs …) sarı ünlemli görünüyor; kozmetik.
  - E:'ye henüz yazılmadı; kullanıcı onayı gerekiyor.

### F.7 — Kök sertifikalar, LEGACY devnode temizliği, USB yazımı, COMPOSITE_BATTERY (2026-12-06)
- **Kök sertifikalar:** Win7 RTM deposunda Microsoft Root CA 2010/2011 yok; 19041 gömülü imzaları bu yüzden 800b010a (CERT_E_CHAINING) veriyordu. stage SOFTWARE adımı artık 19041'den `Microsoft\SystemCertificates\ROOT\Certificates` (12) ve `AuthRoot\Certificates` (3) kopyalıyor. Sonuç: sigchk ile 19041 dosyalarında gömülü WinVerifyTrust → 0.
- **LEGACY devnode'lar:** "Diğer aygıtlar" altındaki Root\LEGACY_* düğümleri eski Win7 kayıtları. hive_copy.py'ye `delkeys:Parent\PREFIX*` eklendi (alt anahtarları da siliyor). stage SYSTEM adımına `delkeys:CCS\Enum\Root\LEGACY_*` eklendi.
- **USB'ye yazıldı (kullanıcı onayı: "kalan küçük noktaları da hallet öyle usb ye yaz"):** QEMU kapalıyken E:\ISO\w10k.vhd'ye yazılanlar:
  - 19041 cryptsvc.dll (10.0.19041.1) ve cryptcatsvc.dll (10.0.19041.508);
  - SOFTWARE: CryptsvcDllCtrl + ROOT/AuthRoot sertifikaları;
  - SYSTEM: 0 LEGACY anahtarı.
  - Yedekler: vm\USB_SYSTEM.pre_f6, vm\USB_SOFTWARE.pre_f6, vm\USB_cryptsvc.pre_f6.dll.
- **USB doğrulama açılışı (snapshot, QEMU 23320, kapatıldı):** masaüstü normal geldi, DwmShutdown yok. devmgmt.msc UAC'siz otomatik yükseldi, Aygıt Yöneticisi açıldı, "Diğer aygıtlar"da LEGACY düğümü kalmadı.
- **Kalan tek "Bilinmeyen Aygıt": Root\COMPOSITE_BATTERY\0000** (yalnız laptop hive'ında var; ConfigFlags 0x40 FAILEDINSTALL, Service/Driver yok).
  - setupapi.dev.log: ACPI\PNP0C0A (19041 cmbatt.inf) kurulurken Win7 sınıf yükleyicisi `batt.dll,BatteryClassInstall` bu düğümü oluşturuyor. Ardından Build Driver List "Searched 0 potential matches in published INF directory" deyip 0x103 ile düşüyor. 19041 setupapi sürücüyü DriverDatabase'de arıyor; orada COMPOSITE_BATTERY eşleşmesi yok.
  - Neden doğru olan sürücü kurmak değil: 19041'de compbatt.sys yok. Bileşik pil Win8'den beri battc.sys'in içinde ve 19041 battery.inf'te (battery.inf_amd64_a239bc…) COMPOSITE_BATTERY satırı yok. Bu sistem E.8'den beri 19041 CmBatt/battc kullanıyor. Win7 compbatt.sys'i bağlamak çift bileşik pil demek olurdu.
  - **Düzeltme (stage SYSTEM):** `delkeys:CCS\Enum\Root\COMPOSITE_BATTERY*` ve `del:CCS\Control\Class\{72631e54-…}\Installer32`. 19041 Battery sınıf anahtarında Installer32 yok; böylece yeni bir laptop kurulumunda düğüm yeniden yaratılmıyor. ClassDesc/IconPath batt.dll'de kaldı; Win7 powrprof'ta 19041 kaynak kimlikleri olmayabilir.
  - vm\USB_SYSTEM.pre_f6 kopyasında offline denendi: 1 anahtar silindi, Installer32 gitti, Class\0000/0001 (AC adaptörü, pil) duruyor. VM'de pil olmadığı için açılışta yeniden üretilemiyor.
  - **USB'ye yazıldı (2026-12-06, kullanıcı onayı: "Evet, USB'ye yaz"):** QEMU/VMware kapalıyken E:\ISO\w10k.vhd SYSTEM hive'ına iki işlem uygulandı. 1 anahtar silindi, Installer32 kaldırıldı. Yeni SYSTEM SHA256 1C341CA5…; salt okunur bağlanıp yeniden doğrulandı. Yedek: vm\USB_SYSTEM.pre_bat. Laptop'ta sonucun görülmesi gerekiyor: pil ve AC görünmeli, Bilinmeyen Aygıt olmamalı.
- Kozmetik, düzeltilmedi: Aygıt Yöneticisi'nde "Network adapters" sınıf adı İngilizce görünüyor.

### F.8 — Laptop DPI taşması, Alt+F5 zorla yeniden başlatma, aygıt durumu (2026-12-06)

**Laptop logları (E:\W10KLogs):** COMPOSITE_BATTERY bilinmeyen aygıtı F.7 düzeltmesinden sonra kayboldu. DPI değerleri:
HKLM `FontDPI\LogPixels`=144 ve `CCS\Hardware Profiles\Current\Software\Fonts\LogPixels`=144 (stage 96 yazıyor; bir şey
geri yazmış — büyük olasılıkla kullanıcının Ekran ayarlarında ölçek değiştirmesi), `.DEFAULT` ve `S-1-5-18`
`WindowMetrics\AppliedDPI`=120 (19041'in 15.6" AUO panel için önerdiği %125), kullanıcı hive'ı 96.

**Kök neden:** Win7 DWM, oturumun *ilk* DPI'ında compose eder; bu değer oturum oluşturulurken .DEFAULT'tan gelir.
Kullanıcı oturum açınca oturum DPI'ı kullanıcının LogPixels'ine (96) döner → uyumsuzluk ⇒ masaüstü ~1.25 kat ölçeklenir:
görev çubuğu aşağıda kaybolur, sağ kenar kesilir, imleç/tıklama kayar. Kullanıcı=120 ve .DEFAULT=120 olduğunda ise
ekran sığar ama düşük çözünürlüklü görünür (kullanıcının gördüğü "iki farklı açılış" bu iki durum).
- QEMU yeniden üretim (f8b): .DEFAULT 120 / kullanıcı 96 → taşma (vm\ui\f8b2.png).
- Düzeltme (f8c): .DEFAULT `Control Panel\Desktop` LogPixels=96, Win8DpiScaling=1, `WindowMetrics\AppliedDPI`=96 →
  normal masaüstü (vm\ui\f8c2.png). vm\w10k.vhd DEFAULT bu durumda bırakıldı (orijinal vm\DEFAULT.pre_f8).
- stage_w10k.ps1: aynı üç değer `config\DEFAULT` ve `config\systemprofile\NTUSER.DAT` için de yazılıyor (yeni blok).
- Not: Ekran ayarlarında ölçeği %100 dışına almak uyumsuzluğu geri getirir.

**Alt+F5 = zorla yeniden başlatma:** w10klog yardımcı penceresi `RegisterHotKey(MOD_ALT|MOD_NOREPEAT, VK_F5)` kaydeder;
`WM_HOTKEY` → main.log'a satır, flush, `InitiateSystemShutdownExW(force, reboot)`. Klavye kaydı yok — yalnızca bu tek
kısayol sisteme bildirilir. out\w10klog.exe 40960 B (SHA256 ED64DE3E…).
Test (f8d, kalıcı qcow2 overlay, snapshot değil): user-s1.log "Alt+F5 hotkey registered"; QMP `key alt f5` → ~15 sn
içinde kapanış (kd "Shutdown occurred", QEMU -no-reboot ile çıktı). Engel: ilk denemede `alt_l` geçersiz QEMU qcode'u
(doğrusu `alt`/`alt_r`, `ctrl`, `shift`) → değiştirici sessizce düşüyordu; Shift+A testinde fark edildi.

**Aygıt Yöneticisi (açık):** laptopta AppInfo tıklamadan sonra başladı ama mmc/consent.exe oluşmadı; VM ve USB VHD'nin
QEMU açılışında devmgmt.msc otomatik yükseltme çalışıyor. Tıklama DPI kayması yüzünden ıskalanmış olabilir; DPI
düzeltmesinden sonra yeniden denenecek.

**Sürücüsüz aygıtlar (beklenen):** ACPI USBC000, NVDA0820, ASUS2018, PS88xx, AMDI0052; GPU, ses, Wi-Fi MT7961, SMBus,
PSP, webcam, bir USB denetleyici — Win7/19041 kutu içi sürücüsü yok. Realtek GbE kod 31 (c0000001).

**USB'ye henüz yazılmadı:** yeni w10klog.exe, DEFAULT/systemprofile DPI sabitleme, HKLM FontDPI ve Hardware Profiles
LogPixels=96 geri yazımı (kullanıcı onayı bekleniyor).

**F.8 USB yazımı (kullanıcı onayı "Evet, USB'ye yaz", 2026-12-06):** E:\ISO\w10k.vhd (VM kapalı, VHD bağlı değildi).
Yedek: vm\USB_pre_f8\ (DEFAULT, SYSPROF, SOFTWARE, SYSTEM, TESTNU, W10KLOG). Önce: DEFAULT AppliedDPI 0x78,
SOFTWARE FontDPI 0x90, SYSTEM Hardware Profiles\0001 Fonts 0x90, systemprofile'da `Control Panel\Desktop` yoktu, test
kullanıcısı zaten 96. Yazılan: DEFAULT + systemprofile LogPixels=96/Win8DpiScaling=1/AppliedDPI=96 (hash 96631191 /
7EEFD408), SOFTWARE FontDPI=96 (3ACDD356), SYSTEM CCS Fonts=96 (BFDE2FF9), w10klog.exe ED64DE3E (ACL korundu).
Hepsi geri okunarak doğrulandı. Laptopta deneme bekleniyor (DPI, Alt+F5, Aygıt Yöneticisi).

**F.8 laptop denemesi (boot-20261206-161529, yeni w10klog + DPI yazımı sonrası ilk açılış):**
- Oturum 1 (otomatik oturum açma) artık **96 DPI**, görev çubuğu/çalışma alanı doğru (work 0,0-1920,1040). DEFAULT düzeltmesi tuttu.
- Kullanıcı oturum 1'de Ekran Çözünürlüğü → Görüntü → ölçek seçimi → Uygula → "Oturumu şimdi kapat" yaptı (tıklama
  logu +27..+30 s). Oturum 2 bu yüzden 120 DPI açıldı. Açılış sonrası USB hive'ları (salt okunur): test NTUSER LogPixels /
  AppliedDPI 0x78, `GraphicsDrivers\ScaleFactors\MSNILAUOD2A20…\DpiValue` 0xfffffffe → 0xffffffff (önerilen %150'nin bir
  altı = %125), HKLM FontDPI ve Hardware Profiles Fonts tekrar 0x90; DEFAULT 96 kaldı. Önceki açılışlarda (152653/152824)
  da aynı "Görüntü → oturumu kapat" akışı var; "iki farklı açılış" büyük olasılıkla bu: oturum 1 ve ölçek değişikliği
  sonrası oturum 2. Bu durumda DEFAULT 96 / kullanıcı 120 uyumsuzluğu tekrar oluşur.
- Alt+F5: oturum 1 ve 2'de "Alt+F5 hotkey registered"; laptopta basılmamış (HOTKEY satırı yok).
- Aygıt Yöneticisi (açık): Donanım ve Ses → "Aygıt Yöneticisi" tıklaması (koordinat VM'deki bağlantıyla birebir eşleşir)
  → explorer başlığı `::{26EE0668…}\0\::{74246BFC-4C96-11D0-ABEF-0020AF6B0B7A}` olan hata kutusu; yalnızca bir SysWOW64
  dllhost başlıyor, mmc/consent yok. 152824'te 96 DPI'da da aynı → DPI ile ilgisiz. QEMU'da (oturum 1 ve logoff sonrası
  oturum 2) aynı yol mmc'yi AppInfo üzerinden otomatik yükseltiyor (f8e7/f8e12.png). CLSID kaydı doğru. Laptop olay
  günlüklerinde UAC/AppInfo kaydı yok. Sonraki adım: w10klog'a ön plana gelen #32770 iletişim kutularının statik metnini
  yazdırmak (klavye kaydı değil) → hata metnini görmek.

### F.9 — Sürücü deposu 0xE0000247 kök nedeni + Windows 11'den sürücü yükleyici (2026-12-07)

**Belirti:** Laptopun Windows 11'inden dışa aktarılan paketler (`pnputil /add-driver`) VM'de 0xE0000247 / 0xE000024B ile
reddediliyordu. Laptop setupapi günlüğünde de drvinst 0xe0000247 / 0xe0000206 / 0xe000022d hataları var.

**Kök neden:** Win7'den türeyen SOFTWARE hive'ında 19041 wintrust'ın Windows 10 kataloglarındaki öznitelikler için
kullandığı ASN.1 OID çözücü kayıtları yok:
`Cryptography\OID\EncodingType 1\CryptDll{Decode,Encode}Object\{#2010,#2011,#2012,#2223,1.3.6.1.4.1.311.12.2.3,
1.3.6.1.4.1.311.2.4.2/.3/.4}` (WINTRUST.DLL, WVTAsn1CatMemberInfo2 / IntentToSeal / SealingSignature /
SealingTimestamp). Kanıt: compat\guest\cattest.c; CryptCATOpen sonrası CryptCATEnumerateMember 0 üye listeliyor.
Bu nedenle "INF katalogda mı" denetimi her pakette başarısız oluyor. Kayıtlar 19041 referans hive'ından alınıp
`reg import` ile eklenince aynı paket hemen eklendi (amdgpio2 → oem0.inf). Aygıt Yöneticisi hatasıyla (F.8)
bağlantısı olabilir; doğrulanmadı.

**Kalıcı düzeltme:** stage_w10k.ps1 SOFTWARE adımı bu 16 anahtarı 19041 referans hive'ından düz kopya olarak alıyor
(`$catOids`). Kuru çalıştırmada 16'sı da bulundu (2 değer, 0 alt anahtar). Kayıtların kendisi compat\guest\catoid.reg.

**Sürücü yükleyici:**
- tools\export_drivers.ps1 (Windows 11'de, yönetici olarak):
  - Yalnızca takılı aygıtlara bağlı (Get-PnpDevice -PresentOnly) üçüncü taraf oemNN.inf paketlerini
    `pnputil /export-driver` ile çıkarır.
  - [Manufacturer] süslemelerine göre x64 / 10.0 / build ≤ 19041 uyumunu denetler.
  - Kurulacakları `Drivers\pkg` klasörüne ayırır. Dışarıda bırakılanlar `excluded\` klasörüne gider; bunlar VHD'ye kopyalanmaz.
  - Dışarıda bırakılan sınıflar:
    - Firmware / BIOS kapsülleri: her zaman. Örnekler: fa507nv_318, prcfudrv, prhiddrv, prspbdrv. Kurulsaydı
      sonraki açılışta firmware güncellemesi tetiklenebilirdi.
    - Display: `-IncludeDisplay` ile eklenebilir.
    - SoftwareComponent ve AudioProcessingObject: varsayılan olarak.
    - Yalnızca ROOT\ yazılım aygıtına bağlı paketler: vmci, VMware netadapter, nvvad, amdfendr.
  - Klasöre `manifest.csv`, `catoid.reg` ve `install.cmd` dosyalarını yazar.
  - `-Vhd <yol>` verilirse VHD'yi bağlar, klasörü `C:\Drivers` altına kopyalar ve VHD'deki w10klog'da başlatıcı olup
    olmadığını denetler.
  - Bu laptopta sonuç: 42 paket bulundu, 20'si kurulacak (165 MB), 22'si dışarıda bırakıldı.
- C:\Drivers\install.cmd:
  1. `reg import catoid.reg` çalıştırır; böylece hive'ı eski bir USB'de bile çalışır.
  2. Her paket için `pnputil /add-driver /install` çalıştırır. 0, 259 ve 3010 başarı sayılır.
  3. `pnputil /scan-devices` çalıştırır.
  4. `install.log` ve `install.done` dosyalarını yazar.
- w10klog (`drv_thread`): `install.cmd` var ve `install.done` yoksa 20 sn sonra komutu SYSTEM olarak, pencere açmadan
  çalıştırır. Laptopta UAC yükseltmesi güvenilir olmadığı için bu yol seçildi. Çıkış kodunu main.log'a yazar ve
  `install.log` dosyasını `W10KLogs\<boot>\files\drivers_install.log` olarak (USB aynası dahil) toplar. Yeniden kurmak
  için `install.done` silinir.
- stage_w10k.ps1 `-AddDrivers`: export_drivers çıktısındaki `Drivers` klasörünü bekler, eski Win7 tarzı
  `pnputil -i -a` üretimi kaldırıldı.

**VM testi (vm\w10k.vhd, -Snapshot, Inst 1):**
- `export_drivers.ps1 -Vhd vm\w10k.vhd` VHD'deki w10klog'da başlatıcıyı buldu. Değiştirilen w10klog'un yedeği:
  vm\w10klog_pre_f9.exe.
- Açılışta:
  - +33 s: `DRIVERS install.cmd started` (kullanıcı WIN-…$, yani SYSTEM).
  - catoid import exit 0.
  - 20/20 paket "added successfully" (oem0…oem19), `done: ok 20 failed 0`.
  - +56 s: exit 0, günlük toplandı.
- VM'de bu donanımlar yok; paketler yalnızca depoya eklendi. Laptopta aygıtlara gerçekten bağlanıp
  bağlanmadıkları ve çalışıp çalışmadıkları (özellikle Wi-Fi/BT, Win7 kullanıcı modu servisleriyle) henüz doğrulanmadı.

**USB'ye henüz yazılmadı.** Yazılacaklar:
- SOFTWARE'e 16 OID anahtarı;
- yeni w10klog.exe;
- `C:\Drivers` (export_drivers -Vhd E:\ISO\w10k.vhd ile).

Yazım için yeni kullanıcı onayı gerekiyor.

**F.9 USB yazımı (kullanıcı onayı "Evet, USB'ye yaz", 2026-12-07):** E:\ISO\w10k.vhd. Yazım sırasında açık VM yoktu
(yalnızca vmware-authd / tray / usbarbitrator servisleri çalışıyordu) ve VHD bağlı değildi.
Yedek: vm\USB_pre_f9\ (SOFTWARE, SOFTWARE.LOG1/LOG2, w10klog.exe).

SOFTWARE temiz durumdaydı: taban blok seq 503/503; LOG1'deki 3 kayıt seq ≤502 olduğundan zaten işlenmişti.
hive_copy günlük işlemediği için bu kontrol gerekliydi.

Yazılanlar:
- SOFTWARE'e 16 katalog OID anahtarı (sha256 2BFC3C95…);
- w10klog.exe 505C00D1… (ACL korundu);
- C:\Drivers: 20 paket, 165 MB; install.cmd ve catoid.reg; install.done yok.

Salt okunur bağlanıp geri okunarak doğrulandı: OID anahtarı Dll=WINTRUST.DLL, FuncName=WVTAsn1CatMemberInfo2Decode.

DPI geri alma bu yazıma dahil edilmedi (onay yok). Laptopta ilk açılışta kurulum bekleniyor: main.log'da `DRIVERS`
satırları ve files\drivers_install.log.
