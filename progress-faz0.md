# Faz 0 İlerleme Notu (2026-11-25)

## Ortam bulguları
- Yerel makine: **Windows 11 IoT Enterprise LTSC 26100.9974** → Win11 (26100) ntoskrnl + tüm ikililer yerinde duruyor (`C:\Windows\System32`). İkincil hedef (22000/26100) için ikililer bedava.
- Yerel kabukta schannel kimlik sorunu var → ağ işleri `danger-full-access` pwsh + curl ile; GitHub/msdl erişimi sorunsuz. DSH `web_fetch` her zaman çalışıyor.
- DSH paketli Python: `C:\Users\Furkan\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe`

## İndirilen ikililer (bin/)
| Dosya | Sürüm | Amaç |
|---|---|---|
| ntoskrnl_x64_10.0.19041.2965.exe | Win10 22H2 kuşağı (Aralık 2022) | **Birincil RE hedefi** |
| ntoskrnl_x64_6.1.7601.17514.exe | Win7 SP1 RTM | Referans taban |
| ntoskrnl_x64_6.1.7601.24545.exe | Win7 SP1 son güncel | Referans (ESU kuşağı) |

## Semboller (bin/symbols/)
- ntkrnlmp.pdb_89284D0C_1.pdb → 19041.2965 ✅ (msdl 302 doğrulandı)
- ntkrnlmp.pdb_3844DBB9_2.pdb → 7601.17514 ✅
- ntkrnlmp.pdb_57489119_1.pdb → 7601.24545 ✅

## Öğrenilen tuzaklar
- ntoskrnl_file_collection arşivinde bazı ikililer (örn. 19041.3030) **repack** edilmiş; debug GUID'i msdl ile eşleşmiyor (404). Yöntem: her indirmede GUID'i msdl'de 302 ile doğrula; 404 ise başka revizyon seç.
- Doğrulama aracı hazır: `tools/pdb_guid.py` (PE → PDB GUID/Age/msdl URL; GUID formatı msdl için Data1/2/3 little-endian düzeltilmiş hâli).
- 19045 "build"i pazarlama etiketi; çekirdek 19041 dalından (19041.x) geliyor. Arşivde en yüksek geçerli: 19041.2965.

## Sıradaki adımlar (Faz 0 devamı)
1. Aynı GUID-dogrulama akışıyla **hal.dll, winload.efi, winload.exe, bootmgr (10.0 kuşağı)** topla → Class 3 UEFI boot zinciri araştırması. *(bir yardımcı ajana verildi)*
2. ~~Export delta~~ ✅ tamamlandı (aşağıda).
3. Vergilius/ntdiff.github.io'dan 6.1↔19041 KPCR/EPROCESS yapı dökümlerini al → `reports/struct-diff.md`.
4. Ghidra kurulumu (henüz yoksa) + iki ntoskrnl'ı PDB ile yükle; versiyon tracking hazırlığı.

## Export delta bulgusu (2026-11-25) — `reports/export-delta-6.1-vs-19041.txt`
- 6.1 (7601.24545): **2123** export | 19041 (2965): **3068** | ortak: 2106
- **Sadece 17 export kalktı** (ExQueryAttributeInformation, KeUpdateRunTime/KeUpdateSystemTime, KiCpuId, Tm*Transaction/TmInitializeResourceManager vb. — çoğu dahili/zamanlayıcı)
- **962 yeni export** (Cc*, AlpcCreateSecurityContext, Bgk* — BgK win32k konsol yardımcıları, ...)
- **Sonuç:** Win10 çekirdeği export yüzeyinde 6.1'e neredeyse tam geriye dönük → Win7-era sürücülerin shim yükü düşük; port'un en riskli kısmı export değil, iç yapılar (KPCR/EPROCESS/loader block).

## Struct delta bulgusu (2026-11-25) — `reports/struct-diff-summary.txt`, tam dökümler `reports/struct-6.1.txt` / `reports/struct-19041.txt`
- Yapı boyutları: `_KPRCB` 0x6f00→0xaf00, `_KTHREAD` 0x368→0x430, `_ETHREAD` 0x4a8→0x898, `_EPROCESS` 0x4f8→0xa40, `_LOADER_PARAMETER_BLOCK` 0xf0→0x160
- `_KPRCB`: 192 alan kaydı, 68 alan kalktı, 153 yeni alan. `_KTHREAD`: 97/26/100. `_EPROCESS`: 119/25/115. `_ETHREAD`: 65/23/54.
- **Loader block kırılması (Faz 2'nin tam konusu):** KernelStack/Prcb/Process/Thread 0x40→0x80'e kaydı; `EarlyLaunchListHead`, `CoreDriverListHead`, `CoreExtensionsDriverListHead`, `TpmCoreDriverListHead`, `KernelStackSize` yeni alanlar; `OemFontFile` kalktı. → 6.1 winload'ın ürettiği blok 19041 çekirdeğine yetmez, ya 10.0 winload taşınacak ya adaptör shim yazılacak.
- **Araç:** `tools/dbghelp_types.py` — dbghelp `SymEnumTypes` + TI_FINDCHILDREN(7)/TI_GET_OFFSET(10) ile PDB yapı dökümü. Sabitler SDK `DbgHelp.h`'den doğrulandı. PDB'ler `bin/symbols/<build>/ntkrnlmp.pdb` düzeninde olmalı (dbghelp dosya adını arar).
- Ek: `tools/pdb_tpi.py` (kendi MSF/TPI parser taslağı, kayıt düzeninde henüz eksik — dbghelp yolu tercih edildi).

## Boot zinciri ikilileri (Faz 0) — `bin/bootchain/`
| Dosya | Kaynak | Boyut | PDB / msdl |
|---|---|---|---|
| bootmgfw_x64_10.0.19044.1288.efi | arşiv/ISO | 1.558.864 | — |
| bootmgr_efi_x64_10.0.19044.1288.efi | " | 1.542.992 | — |
| bootmgr_x64_10.0.19044.1288.exe | " | 414.038 | PE değil (bootmgr özel format) |
| winload_x64_10.0.19044.1288.efi | " | 1.823.296 | — |
| winload_x64_10.0.19044.1288.exe | " | 1.556.176 | winload_prod.pdb 87179939... → 302 ✅ |
| hal_x64_10.0.19044.1288.dll | " | 17.200 | hal.pdb 0F693CEB... → 302 ✅ |
| hal_x64_6.1.7601.25792.dll (karşılaştırma) | " | 263.936 | hal.pdb 35151E9B... → 302 ✅ |

Not: 19044 = 21H2, aynı 19041 dalı — 19045 ile eşdeğer. hal.dll'in 17 KB olması normal: Win10'da HAL'ın büyük kısmı ntoskrnl içine alınmış, hal.dll ince bir yönlendirici. Semboller `bin/symbols/hal_19044/`, `bin/symbols/hal_7601/`, `bin/symbols/winload_19044/` altında.

## Durum güncellemesi (2026-11-25 akşam)
- **Faz 0 TAMAMLANDI:** ikililer (ntoskrnl x2 build + boot zinciri), semboller, export delta, struct delta — hepsi doğrulanmış.
- **Faz 1 tamam sayılır, Faz 2 spesifikasyonu yazıldı** (`reports/faz2-shim-spesifikasyonu.md` v0.1): 6.1 transfer stub'ı `OslArchTransferToKernel` iki build'de birebir aynı; EFER çalışma anında yazılıyor (shim LME|NX|SCE yazacak); VSM kesin kırpıldı (flags bit 0x100 set edilmez); Mm bağımlılıkları `MiInitSystem` dekompilasyonundan çıkarılacak. 6.1 winload sembol araştırmalarında dbghelp `SymEnumSymbols` düzeltmesi: fonksiyon adı `OslArchTransferToKernel` (BlXferToKernel yok).
- **Faz 2 v0 shim derlendi ve enjekte edildi** (`shim/shim.c`, `tools/patch_winload.py`, `out/winload_x64_6.1.7601.24545-shim.exe`) — detay: `reports/faz2-shim-durum.md`. PE geçerli, patch doğrulandı, shim reloc'suz. **Win7 test ISO'sunu kullanıcı kendisi indiriyor** (arşiv indirme yavaştı, iptal edildi).
- Loader block kontratı tamamlandı (§2e): liste başlıkları (0x10/0x20/0x30), API-set şeması (0xf0+0xa80/+0xa88), hotpatch (+0xd88) — API-set kırpılamaz, 10.0 apisetschema taşınacak.
- **Faz 2 testleri başladı** (`reports/faz2-test-gunlugu.md`): Win7 VM kuruldu (VHD'den imaj + BCD), aşılama otomasyonu (`tools/test_cycle.ps1`) hazır. Kritik bulgular: (1) VHD/VMDK tuzağı — VMDK her aşılamadan sonra yeniden üretilmeli; (2) yamalı winload başta 0xC000000D veriyordu; PE checksum + **yazılabilir bölüm bayrağı (0xE0000020)** düzeltmesiyle hata geçti, yama yükleniyor; (3) bootmgr 24499'a güncellenince mcupdate hatası geçti; (4) şu an siyah ekran aşamasındayız. WinDbg/kd kuruldu, seri debug hattı henüz çalışmıyor.
- Sırada: seri debug'ı çöz veya debug'ı kapatıp bugcheck OCR'ı; sonra kernel hang noktasını tespit.
- Ana kanıt: 19041 KeLoaderBlock tüketimi (Prcb=+0x88, Process=+0x90, Thread=+0x98) → 6.1 winload ile uyumsuz; HAL sözleşmesi (HalInitializeBios/HalInitializeProcessor/HalpInitSystemPhase1) 10.0 hal.dll şart koşuyor.
- **Faz 1 yeni bulgular:** (a) Win10'da HAL ntoskrnl'ın İÇİNDE (77 Hal* export) — hal.dll ince forwarder, "HAL portu" problemi ortadan kalktı; (b) imports-19041.txt: API-set/PSHED/BOOTVID/kdcom/CI bağımlılıkları listelendi (kırpma kararları buradan seçilecek); (c) 19044 winload OslInitializeLoaderBlock dekompile edildi — lb+0xf0 kontrat alanları (+0x84 flags, +0x9c0 freq, +0xd84 KiFeatureSettings, +0xde0 build strings) birebir doğrulandı; (d) 6.1 winload toplaması ikinci ajana verildi.
- Yeni araçlar: `tools/imports.py` (PE import listesi), `tools/gh_decompile.py` (Ghidra+pyghidra dekompilasyon, çalışıyor).
- **6.1 winload geldi ve doğrulandı** (KB4534310, msdl 302): `bin/bootchain/winload_x64_6.1.7601.24545.{exe,efi}` + semboller. Dekompile edildi (OslInitializeLoaderBlock-6.1.c): blok 0xf0 boyutunda, yalnız LoadOptions/ConfigurationRoot/Extension yazıyor; Prcb/Process/Thread/KernelStack doldurması BlXferToKernel zincirinde → Faz 2'de ayrıca dekompile edilecek. "6.1 sağlar ↔ 10.0 ister" matrisi raporlandı (reports/faz1-boot-yolu.md §2d).

## Kaynak linkleri (plan-dosyasıyla birlikte kullan)
- plan: `plan-win11-kernel-win7.md`
- msdl: https://msdl.microsoft.com/download/symbols/
- arşiv: https://github.com/gmh5225/ntoskrnl_file_collection

## Boot zinciri ikilileri (Faz 0) — ayrintili dokum (kaynak URL + GUID)

Tum dosyalar `bin/bootchain/` altinda. Kaynak: Microsoft **Windows 10 21H2 LTSC Evaluation ISO (19044.1288.211006-0501)** — dosya surumleri 10.0.19041.x, yani hedeflenen 19041 servis dalinin kendisi; ISO `sources/install.wim` (index 1) uzerinden `dism /Mount-Wim` (ReadOnly) ile alindi. 19045/22H2 ISO'su icin dogrudan sabit URL yok (prss token istiyor), bu yuzden en yakin deterministik kaynak secildi.
Win7 6.1.7601.24545 hal.dll, Microsoft Update Catalog'daki 2020-01 aylik rollup'tan (KB4534310) alindi; 2021-12 final rollup'in surumu (25792) karsilastirma icin ek olarak birakildi.

| Dosya | Kaynak | Boyut | PDB GUID sonucu | msdl HTTP |
|---|---|---|---|---|
| `bootmgfw_x64_10.0.19044.1288.efi` | https://software-download.microsoft.com/download/db/444969d5-f34g-4e03-ac9d-1f9786c69161/19044.1288.211006-0501.21h2_release_svc_refresh_CLIENT_LTSC_EVAL_x64FRE_en-us.iso (install.wim dizin 1) — Windows/Boot/EFI/bootmgfw.efi | 1558864 B | bootmgfw.pdb; C94B898929165E26611E4791B87F6B1B; age 2 | 302 |
| `bootmgr_efi_x64_10.0.19044.1288.efi` | https://software-download.microsoft.com/download/db/444969d5-f34g-4e03-ac9d-1f9786c69161/19044.1288.211006-0501.21h2_release_svc_refresh_CLIENT_LTSC_EVAL_x64FRE_en-us.iso (install.wim dizin 1) — Windows/Boot/EFI/bootmgr.efi | 1542992 B | bootmgr.pdb; 45689677D89890B02CD563CB06E81383; age 2 | 302 |
| `winload_x64_10.0.19044.1288.efi` | https://software-download.microsoft.com/download/db/444969d5-f34g-4e03-ac9d-1f9786c69161/19044.1288.211006-0501.21h2_release_svc_refresh_CLIENT_LTSC_EVAL_x64FRE_en-us.iso (install.wim dizin 1) — Windows/System32/winload.efi | 1823296 B | winload_prod.pdb; F31EEE120ED844EE708051B83488623C; age 2 | 302 |
| `winload_x64_10.0.19044.1288.exe` | https://software-download.microsoft.com/download/db/444969d5-f34g-4e03-ac9d-1f9786c69161/19044.1288.211006-0501.21h2_release_svc_refresh_CLIENT_LTSC_EVAL_x64FRE_en-us.iso (install.wim dizin 1) — Windows/System32/winload.exe | 1556176 B | winload_prod.pdb; 8717993925CE9E93D3C14A9757952E6E; age 2 | 302 |
| `hal_x64_10.0.19044.1288.dll` | https://software-download.microsoft.com/download/db/444969d5-f34g-4e03-ac9d-1f9786c69161/19044.1288.211006-0501.21h2_release_svc_refresh_CLIENT_LTSC_EVAL_x64FRE_en-us.iso (install.wim dizin 1) — Windows/System32/hal.dll | 17200 B | hal.pdb; 0F693CEBB815CF80A5D486D10B730BA7; age 1 | 302 |
| `bootmgr_x64_10.0.19044.1288.exe` | https://software-download.microsoft.com/download/db/444969d5-f34g-4e03-ac9d-1f9786c69161/19044.1288.211006-0501.21h2_release_svc_refresh_CLIENT_LTSC_EVAL_x64FRE_en-us.iso (install.wim dizin 1) — Windows/Boot/PCAT/bootmgr (BIOS, paketli) | 414038 B | PDB dizini yok (0xE9 JMP ile baslayan paketli goruntu) — GUID alinamadi | n/a |
| `hal_x64_6.1.7601.24545.dll` | https://catalog.s.download.windowsupdate.com/d/msdownload/update/software/secu/2020/01/windows6.1-kb4534310-x64_...msu (Windows6.1-KB4534310-x64.cab) | 263904 B | hal.pdb; E5746251CDB84E6E92D71C0139A98AD8; age 2 | 302 |
| `hal_x64_6.1.7601.25792.dll` | https://catalog.s.download.windowsupdate.com/d/msdownload/update/software/secu/2021/12/windows6.1-kb5008244-x64_...msu | 263936 B | hal.pdb; 35151E9BCB87440FB83B7F26A2E32080; age 2 | 302 |

Notlar:
- 6 geçerli PDB GUID'in tamami msdl'de **302** ile dogrulandi; repack/404 yok.
- `bootmgr` (PCAT/BIOS) disinda hepsi normal PE; bootmgr 0xE9 JMP + 16-bit stub ile paketli oldugu icin `tools/pdb_guid.py` parse edemez — beklenen davranis.
- bootmgfw/bootmgr PDB adlari `codemerge.pdb` degil: gercek adlar `bootmgfw.pdb` / `bootmgr.pdb` (Win10 19041 dosyalarinda).
- Catalog indirme yontemi (ileride lazim olur): `DownloadDialog.aspx?updateIDs=[{"size":0,"languages":"","uidInfo":"<GUID>","updateID":"<GUID>"}]` **GET** ile cagrilir (POST 0x8DDD0010 hatasi veriyor); arama sayfasindaki `_R<N>` satir id'si updateID'dir.
- PSFX notu: 19041 LCU/guncelleme cab'lerindeki dosyalar delta'dir (`<bilesen>/f|r/<dosya>`), dogrudan calistirilabilir tam dosya degildir; tam dosya icin ISO/WIM gerekir.
- ISO 4.9 GB: `_scratch/bc/win10.iso` (+ LCU cab'lari) — RE fazinda yeniden mount edilebilir.

## Win7 6.1 winload (Faz 1)

Kaynak: Microsoft Update Catalog — **KB4534310 (2020-01 Security Monthly Quality Rollup, Windows 7 x64)**, updateID/GUID `5512bdce-73de-49dd-bcdd-da0c2432d00e`.
Indirme URL: `https://catalog.s.download.windowsupdate.com/c/msdownload/update/software/secu/2020/01/windows6.1-kb4534310-x64_4dc78a6eeb14e2eac1ede7381f4a93658c8e2cdc.msu` (329224110 B).
Yontem: msu → tar ile acildi → icteki `Windows6.1-KB4534310-x64.cab` → `expand.exe -F:*` ile acildi (bsdtar ic cab'i bozuk/eksik cikardi, expand.exe sorunsuz). 2020-01 rollup tam dosya iceriyor (PSFX delta yok).
Dosyalar cab icinde: `amd64_microsoft-windows-b..vironment-os-loader_31bf3856ad364e35_6.1.7601.24545_none_b9b6a6b49c7bc739\winload.exe` ve `winload.efi` (diger kopyalari — environment-windows / e.. varyantlari — ayni GUID, ayni boyut).

| Dosya | Boyut | PDB GUID sonucu | msdl HTTP |
|---|---|---|---|
| `bin/bootchain/winload_x64_6.1.7601.24545.exe` | 629984 B | winload_prod.pdb; 054C332AD009437CBE8BB50AB5FC5B4B; age 1 | 302 ✅ |
| `bin/bootchain/winload_x64_6.1.7601.24545.efi` | 709856 B | winload_prod.pdb; 35167811EADB4174B5EC2FAD63E4AB53; age 1 | 302 ✅ |

Semboller: `bin/symbols/winload_6.1/winload_prod.pdb` (exe PDB, 412672 B) ve `winload_prod_efi.pdb` (efi PDB, 478208 B) — ikisi de gecerli "Microsoft C/C++ MSF" baslikli indirildi.
Ayni rollup'tan zaten Faz 0'da `hal_x64_6.1.7601.24545.dll` alinmisti; bu dosyalar 7601.24545 ESU kusagiyla uyumlu.
Not: cab2/ veya diger winload kopyalarindan baska surum cikmadi (hepsi 24545); 404/rep_verify denemesi yapilmadi, ilk deneme dogrudan 302 verdi.