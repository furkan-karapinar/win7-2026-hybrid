# WDDM2Win7 (nov19_final) analizi — Claude, 2026-11-27

Kaynak: https://w7revived.chefkiss.dev/WDDM2_Backport/Win7/wddm2_nov19_final.7z
SHA256 B20FE702B5DB93D8EA2DF293274CEAAAB3743AEF11D753A0E64F51C60D2AEE0F. Yalnızca açıldı ve statik incelendi; hiçbir şey çalıştırılmadı/kurulmadı.
Dosyalar: `_scratch\wddm2\x\wddm2_nov19_final\`

## Mimari
- Çekirdek **Win7 6.1.7601 olarak kalıyor**. Eksik Win10 çekirdek API'leri boot-start `ntoswrap.sys` ("ntoskrnl wrapper") ile sağlanıyor:
  2235 export, bunların 2102'si ntoskrnl.exe'ye forwarder, ~133'ü kendi implementasyonu (PushLock Ex, ExAllocateTimer ailesi, PoFx*, WNF, Mm*Ex, Io*Directory, Rtl AppContainer/Package, BCrypt köprüsü, PsEstablishWin32Callouts, NwLoadImageInSession ...).
- Win10 bileşenlerinin **import tabloları ntoskrnl.exe → ntoswrap.sys olarak yeniden yazılmış**: dxgkrnl (319 import), dxgmms2 (142), win32kbase (368), win32kfull (398).
- Grafik: dxgkrnl/dxgmms1/dxgmms2 = 10.0.10240 (1507) + 1703 düzeltmeleri; D3D12 runtime 21H2; Agility SDK D3D12Core'ları.
- win32k: Win10 bölünmüş yapısı (win32k.sys yeni yazılmış ince giriş + win32kbase/win32kfull 10240 + win32kr.sys köprü). Kullanıcı modunda gdi32/user32/winsrv/cdd/themeui ve wrapper DLL'ler (k32wrp, ntwrp, usrwr, vrwrp, wddmwall, wow64w10) de değiştiriliyor.
- KMDF 1.31 (19041) + SleepStudyHelper, BasicDisplay/BasicRender (Win8+).
- GPU sürücüleri (NVIDIA/AMD/Intel) kendi sitelerinden ayrı, **değiştirilmiş** paketler — genel Win10 sürücüsü kabul edilmiyor, her sürücü yamalanıp yeniden imzalanıyor.

## İmza / güvenlik
- Paketteki TÜM .sys dosyaları `CN=Atheros Communications Inc.` (VeriSign Class 3, 2010-2013, "Microsoft Software Validation v2" cross-sign) ile imzalı. Bu, Win7 x64 DSE'yi geçmek için sızdırılmış/çalınmış bir sürücü imzalama sertifikasının kullanımı demek. **Bu yöntemi kullanmıyoruz.**
- `Regs\Cert.reg` makinenin ROOT deposuna bir kök sertifika ekliyor (8F82F68F...).
- `Regs\wpa.reg` HKLM\SYSTEM\WPA (lisans/aktivasyon durumu) yazıyor.
- Sonuç: paketi gerçek bir makineye kurmak önerilmez; yalnızca mimari referans.

## UEFI Class 3
- Paket önyükleme ekranını çözmüyor: BasicDisplay.sys x86Bios (INT10) kullanıyor; CSM'siz makinede VBIOS yok. Win7 winload'ın Class 3'te "Windows başlatılıyor"da takılması ayrı bir sorun (GOP tabanlı INT10 shim / bootloader çözümü gerekir).

## Bizim hedefe (Win7 + UEFI Class 3 + tüm Win10 sürücüleri) çıkarımlar
1. "Win7 çekirdeği + extender sürücü" yolu çalışıyor; Win10 çekirdeğine geçmekten çok daha az riskli.
2. "Tüm Win10 sürücüleri" için sürücüleri tek tek yamalamak yerine **Win7 çekirdek yükleyicisinde eksik import'ları extender'a yönlendirmek** (MiResolveImageReferences / MmGetSystemRoutineAddress düzeyinde) gerekir; böylece sürücü dosyaları değişmez.
3. İmza: değişmemiş WHQL (SHA256) sürücüleri Win7 SHA2 desteği ile doğrulanabilir; Win10'a özgü attestation imzalı sürücüler Win7 CI'da geçmez → kendi makinende test-signing / kendi test sertifikası. Sızdırılmış sertifika kullanılmaz.
