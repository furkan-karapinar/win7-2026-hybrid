# Win10 Çekirdeğini Win7 x64 SP1 Tabanında Çalıştırma — Plan & Kaynak Listesi

**Hedef (kesinleşti — "Win7 2026 Edition"):** Windows 10 22H2 (NT 10.0, build 19045) çekirdeğini ve cihaz yığınlarını Windows 7 x64 SP1 kullanıcı modu üzerine taşımak; **UEFI Class 3'e (CSM'siz saf UEFI + GPT) tam uyumlu**, güncel (Win10 kuşağı) sürücüleri kabul eden, en yeni donanımda bile çalışabilen bir sistem üretmek. Kapsam: neredeyse tam çekirdek; VBS/Secure Kernel (VTL1) hariç, VTL0 normal çekirdek yolu hedeflenir. Kırpılanlar: VBS, HyperGuard, PatchGuard'ın genişletilmiş koruması, HVCI, CFG zoru, API-set/Boot Graph gereksinimleri.

**Hedefin kritik bileşenleri (sadece ntoskrnl yetmez):**
- **Boot zinciri, Class 3 şartı:** Win10 bootmgr + winload.efi + GOP yolu taşınacak (Faz 2'nin birincil kriteri: CSM'siz UEFI'dan boot). Win7'nin UEFI desteği yetersiz: MS UEFI CA 2011 imza sorunu, eski boot logo/GOP uyumsuzlukları. Secure Boot ilk aşamada test-signing/SB kapalı; idealde MS UEFI CA 2023 imzalı bootmgr.
- **Depolama:** storport.sys + nvme.sys 10.0 kuşağı (NVMe tam destek).
- **USB:** XHCI/USB3 yığını 10.0'dan (ucx01000 vb.).
- **ACPI/Power:** 10.0 acpi.sys + yeni CPU'lara (12–15. nesil Intel, Ryzen 7000+) uygun power yönetimi.
- **Grafik:** WDDM 2.x için dxgkrnl.sys/dxgmms.sys taşınması (Faz 4 mini-port).
- **Sürücü kuşağı kararı:** çekirdek katmanı 19045 → sürücüler Win10 x64 tercih edilir; Win7-era WDM/KMDF sürücüler uyumluluk şimiyle (Faz 4) desteklenir.

---

## 0) Hazır bilinen en yakın emsaller (öncelik: kimse bunu tam yapmamış → proje bir "gap")

| Proje | URL | Neden önemli |
|---|---|---|
| **Vista Extended Kernel** (win32) | https://win32subsystem.live/extended-kernel/faq/ | Vista'ya Win7/8 çekirdek bileşenleri backport eden, sahada kanıtlanmış tek "kısmi çekirdek portu". Sürüm-gate hack'leri ve ABI köprü metodolojisi birebir örnek. Topluluk: forum.legacydev.org, MSFN |
| **NTOSKRNL_Emu** (MovAX0xDEAD) | https://github.com/MovAX0xDEAD/NTOSKRNL_Emu | Eski NT5 çekirdeğe yeni sürücüler için eksik ntoskrnl export shim'i → eksik/uyumsuz export tablosu problemine shim yaklaşımının kanıtı |
| **WinPOPBit** | https://www.techspot.com/news/114578-new-tool-bypasses-windows-11-cpu-restrictions-support.html | ntoskrnl + winload + DLL'leri birlikte yamalar → boot zincirinin çekirdekle nasıl eşdeğişim yaptığının haritası |

## 1) Kaynak kod & referans kod havuzları

- **ReactOS** — https://github.com/reactos/reactos — çekirdek `/ntoskrnl`, HAL `/hal`, win32k `/win32ss`. NT davranış referansı.
- **NT5 sızıntısı (XP/2003 tam kaynak)** — https://github.com/tongzx/nt5src ; alternatif: https://github.com/CupertinoDude/windows-nt5
- **WRK (Windows Research Kernel, NT 5.2)** — https://github.com/ayyucedemirbas/Windows-Research-Kernel-WRK- ; alternatif: https://github.com/zhuhuibeishadiao/ntoskrnl — tasarım okuması için (NT5-era, dikkat).
- **phnt (Native API başlıkları)** — https://github.com/winsiderss/phnt — KPCR/KTHREAD/EPROCESS dahil en güncel NT header seti. (processhacker/phnt da çalışır.)
- **ntoskrnl ikili arşivi (tüm buildler)** — https://github.com/gmh5225/ntoskrnl_file_collection
- **Simge kaynağı:** MS public symbol server — https://msdl.microsoft.com/download/symbols/ (ntkrnlmp.pdb, hal.pdb, win32kbase.pdb… GUID'i binary'nin debug dizininden çıkar; `symchk`/WDK ile toplu indir).

## 2) Tersine mühendislik (Ghidra) seti

- **Ghidra** — https://ghidra-sre.org/ — x64 PE + PDB (MS DIA SDK) yükler.
  - Bilinen tuzaklar: x64 SEH/.pdata otomatik analiz edilir (sorun az); fastcall "sret" fonksiyonlarında çağrı kuralı yanlış çıkar → imzayı elle düzelt; **KPCR erişimleri GS-tabanlı** → GS segmenti ayarla + KPCR struct uygula; KiSystemService tabloları elle eşle.
- **Vergilius Project** — https://www.vergiliusproject.com/ — build bazında undocumented struct dökümleri (Win7 x64 ↔ Win11 x64 KPCR/KTHREAD/EPROCESS farkı için ana kaynak).
- **ntdiff** — https://github.com/ntdiff/ntdiff , https://ntdiff.github.io/ — **Win7 6.1.7600 KPCR vs Win10 KPCR dökümlü hazır diff'ler var**; 6.1↔10.0 struct delta için birinci başvuru.
- **windiff (ergrelet)** — https://github.com/ergrelet/windiff — ntoskrnl/ntdll export + syscall + type delta karşılaştırması (6.1 ↔ 10.0 ABI farkını çıkarmak için ideal). Web: windiff.vercel.app
- **resym** — https://github.com/ergrelet/resym — kernel PDB'lerinden tip çıkarma (cross-platform).
- **ghidriff + rehber** — https://github.com/clearbluejar/ghidriff ; "Diffing the Windows Kernel": https://clearbluejar.github.io/ghidriff/docs/guides/Diffing%20the%20Windows%20Kernel/
- **BinDiff** — https://www.zynamics.com/bindiff.html (Ghidra 11 backend destekli) / **Diaphora** — https://github.com/joxeankoret/diaphora (ücretsiz alternatif) / **BinExport** — https://github.com/google/bindiff
- **NtRays** — https://github.com/can1357/NtRays — kernel decompile basitleştirici (IDA; konsept olarak Ghidra'da da eşdeğeri işe yarar).
- **Geoff Chappell çalışmaları** — https://www.geoffchappell.com/studies/windows/km/index.htm — undocumented kernel referansı.
- **Windows Internals** — 7. edisyon (Win10/11) + 6. edisyon (Win7 davranışı): https://learn.microsoft.com/en-us/sysinternals/resources/windows-internals
- **Topluluk:** https://www.kernelmode.info/ , https://www.osronline.com/ , MSFN legacy-modding thread'leri.

## 3) Teknik kırılma noktaları (port'un asıl riskleri)

1. **winload/boot zinciri eşleşmesi:** 6.1 winload'ın Loader Block'u (KI_LOADER_BLOCK, bellek tanımlayıcıları, boot-device) 10.0 çekirdeğinin beklediğinden farklı. İki yol: (a) 10.0 bootmgr+winload'ı getirmek (Boot Manager'ı birlikte taşımak), (b) loader block adaptör shimi yazmak. WinPOPBit, hangi dosyaların birlikte yamanması gerektiğini gösterir.
2. **KPCR/PRCB offset değişimleri:** 6.1 sürücüleri ve hata ayıklama uzantıları sabit offset varsayar; ntdiff.github.io'daki 6.1↔10.0 KPCR diff'i tablo halinde işlenecek.
3. **HAL/ACPI/bağımlılıklar:** 10.0 çekirdeği kendi kuşağının hal.dll, acpi.sys, CI.dll (kod bütünlüğü), Wdf01000 vb. bekler. 6.1 HAL'ı büyük kırılma noktası → strateji: 10.0 hal/acpi'yi de taşımak, ya da uyum shimi.
4. **VBS/Secure Kernel yolları:** çekirdek VSM durumuna çok dallanıyor; VBS'siz boot yolları nötrlenecek (11-on-old-CPU yamaları referans).
5. **PatchGuard (genişletilmiş):** 10.0'da kapsamı çok büyüdü; port'ta devre dışı bırakma veya uyarlama gerekir.
6. **CFG / reloc metadata:** 10.0/11 çekirdek ikilileri Control Flow Guard taşır; loader'ın bunu doğru parse etmesi/strip etmesi gerek. Ref: https://learn.microsoft.com/en-us/windows/win32/secbp/control-flow-guard
7. **Kullanıcı modu sözleşmesi:** hedef Win7 userland → syscall (SSDT) arayüzü 6.1 numaralarına kilitlenmeli veya ntdll katmanı taşınmalı; win32k ailesi (win32kfull/win32kbase) ayrı bir alt-port.

## 4) Faz planı

- **Faz 0 — Saha keşfi (1–2 hafta):** Win7 SP1 x64 ve Win10 22H2 (19045) ntoskrnl/hal/winload/win32k ikililerini topla (gmh5225 arşivi + kendi ISO'lar; Win11 26100 sürümleri ikincil/ileri hedef için de al). PDB'leri msdl'den indir. ntdiff/windiff ile 6.1↔19045 export, syscall ve struct delta raporları üret. Vergilius ile KPCR/EPROCESS/KTHREAD offset tabloları.
- **Faz 1 — Ghidra RE tabanı:** Her iki ntoskrnl'ı simgelerle Ghidra'ya yükle, versiyon tracking ile fonksiyon eşleşmesi. KiSystemStartup/KiInitializeBootStructures, KeLoaderBlock tüketimi, VSM dallanmalarını ve HAL import yüzeyini haritala (çıktı: "6.1'in sağladığı ↔ 10.0'ın istediği" matrisi).
- **Faz 2 — Boot zinciri kararı:** 10.0 bootmgr+winload'ı taşima mı / loader-block shim mi — Faz 1 bulgularına göre prototype. Hedef: 10.0 çekirdeği QEMU/VMware'de 6.1 loader verisiyle bugcheck'e kadar (KiSystemStartup tamamlanana kadar) boot.
- **Faz 3 — Çekirdek başlatma:** KPCR/PRCB init, Mm (10.0 bellek yöneticisi farklılaştı), Ob, Cm (registry) çalışır; 6.1 ACPI/HAL shim'i. Bugcheck'ler tek tek giderilir.
- **Faz 4 — Sürücü/user-mode entegrasyonu:** 6.1 sürücü modeli ile 10.0 çekirdek ABI'si (IoCallDriver vs. iç iç yapılar değişti) → shim katmanı. Sonra win32k portu, sonra winlogon/CSRSS/SMSS testi.
- **Faz 5 — Temizlik:** "Win7'de gereksiz" listesi kesilir: VBS/securekernel, HVCI, CFG zorlaması, PatchGuard genişletilmiş koruması, HyperGuard, API-set schema gereksinimleri, boot graph. Her faz sonunda sanal makine snapshot'lı regresyon.

## 5) İlk yapılacak somut adımlar

1. `ntdiff.github.io` → Win7 SP1 vs Win10 19045 ntoskrnl struct/export delta raporu indir/üret.
2. `windiff` ile 6.1↔19045 syscall (SSDT/win32k) numara ve imza farkı listesi.
3. İki ntoskrnl + PDB'yi Ghidra'ya yükle; `KiSystemStartup` çağrı ağacını ve KeLoaderBlock alan kullanımını belgele.
4. Vista Extended Kernel topluluğu (win32subsystem.live + legacydev forum) ile iletişim: metodoloji soruları.

*(Dosya adı tarihsel olarak win11'e ait kalıyor; hedef Win10 22H2'dir.)*
