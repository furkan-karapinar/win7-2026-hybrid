# Faz 1 — Boot Yolu İlk Bulgular (Win10 19041.2965 ntoskrnl, dekompilasyon kanıtları)

Kaynak: `reports/decomp/KiSystemStartup.c`, `KiInitializeKernel.c`, `KiInitializeBootStructures.c` (Ghidra+PDB dekompilasyonu, simgeli).

## 1) KeLoaderBlock tüketimi — 19041 çekirdeği hangi offsetleri okuyor?

`KiSystemStartup`'dan doğrudan kanıtlar:

| Okuma | Offset (LoaderBlock) | Alan | 6.1 düzeni | Sonuç |
|---|---|---|---|---|
| `*(param_1 + 0x88)` | 0x88 | Prcb | 0x48 | ❌ uyuşmuyor |
| `*(param_1 + 0x90)` | 0x90 | Process | 0x50 | ❌ |
| `*(param_1 + 0x98)` | 0x98 | Thread | 0x58 | ❌ |

→ **Kesin kanıt:** Win7 winload'ın ürettiği 6.1 loader block'u 19041 çekirdeğinde yanlış alanlardan okunur. Faz 2'de (a) 10.0 winload/bootmgr taşınması veya (b) 6.1 bloğunu 10.0 düzenine çeviren adaptör şart.

## 2) Kritik akış (KiSystemStartup sırası)

1. `KeLoaderBlock = param_1`
2. `if (*(LoaderBlock->Prcb + 0x24) == 0) KdInitSystem(-1)` — Prcb+0x24 alanı (olası `DebuggerEnabled`-benzeri) sıfırsa dbg init erken
3. İlk KPCR kurulumu: GdtBase/IdtBase/TSS okunup WRMSR(GS base = KPCR), MXCSR=0x1F80
4. `if (VslVsmEnabled == 0) ...` — VSM dalı var; VBS'siz yol çalıştırılabilir (beklendiği gibi)
5. CFG: `__guard_dispatch_icall_fptr/_guard_check_icall` yalnız `puVar4[9]==0` iken set ediliyor → CFG başlatma loader durumuna bağlı
6. `KiInitializeBootStructures(KeLoaderBlock, ...)` → içinden **`HalInitializeBios(0xFFFFFFFF, LoaderBlock)`** ve **`HalInitializeProcessor(cpuNo, LoaderBlock)`** çağrılıyor → **HAL sözleşmesi 10.0 kuşağının hal.dll'ini şart koşuyor** (6.1 hal.dll bu exportlara sahip değil)
7. `KdInitSystem(0)`, `KiInitializeXSave`, `KiInitializeKernel(Process, Thread)` (argümanlar LoaderBlock+0x90/+0x98'den)
8. `KiInitializeKernel` içinde: `KiFlushPcid` (PCID davranışı), sonunda **`HalpInitSystemPhase1(0)`** → HAL'a ikinci temas
9. `KiIdleLoop()`'a giriş

## 2b) KiInitializeBootStructures'ın LoaderBlock erişimleri (tam harita, dekompilasyondan)

| Offset | Kullanım | Not |
|---|---|---|
| +0xf0 | `InitializationOptions` işaretçisi: `InitializeBuildStrings(lb+0xf0)`, `KiFeatureSettings = *(lb+0xf0+0xd84)`, `KiFeatureSimulations = *(lb+0xf0+0x84)>>0x15` | 6.1'de bu alan yok → adaptörde doldurulmalı |
| +0x90 / +0x98 | `KiInitialProcess/KiInitialThread` **kernel tarafından geri yazılır** | adaptör okunabilir alan bırakmalı |
| +0xa0 | `KeKernelStackSize = *(lb+0xa0)` | **yeni alan KernelStackSize — şart** |
| +0x80 | Boot stack tabanı (`lVar4+0x7000`, exception stack kurulumu) | 6.1 düzeninde 0x40 KernelStack — adaptör eşlemesi |
| +0xd8 | Load options string (`strstr("GROUPSIZE")`) → KiMaximumGroupSize | 6.1'de LoadOptions 0x60 civarı — kaydırmalı |
| +0x88 | Prcb işaretçisi; `Prcb+0x24` (boot processor flag?) KdInitSystem koşulu | |

Ayrıca ilk-sıra çağrılar (VBS'siz yolda kesilip kesilemeyecekleri işaretli):
- `HvlEnableVsmCalls(param_1)` — VSM; ancak çağrı guard'lı görünüyor, VBS kapalıyken no-op olabilir (doğrulanacak)
- `ExRngInitializeSystem`, `KiDetermineRetpolineEnablement` — retpoline CPUID'e bağlı, kırpılabilir
- `MmInitSystem(0xFFFFFFFF, param_1)` — kritik, Mm'nin loader block'a bağımlılığı ayrıca dekompile edilecek
- `KiInitializeIdt`, `HalInitializeBios`, `InbvDriverInitialize` (boot video!), `KiInitializeNXSupport`, `HalInitializeProcessor`
- `KiEnableKvaShadowing` (Spectre KVA) — özellik bitiyle kapatılabilir → kırpma adayı
- `KiDetectTsx`, `KiSetFeatureBits`, `KiInitPrcb`
- SYSRET MSR kurulumları doğrudan (`0xc0000081/82/83/84`)

## 2c) 10.0 winload kontratı (OslInitializeLoaderBlock dekompilasyonundan)

`bin/bootchain/winload_x64_10.0.19044.1288.exe` dekompile edildi (`reports/decomp/OslInitializeLoaderBlock.c`). Kernel'in `lb+0xf0` üzerinden okuduğu alanları winload şöyle dolduruyor:

| Alan (lb+0xf0 + ofset) | İçerik | Kernel kullanımı |
|---|---|---|
| +0x78 / +0x80 | bellek/memcpy alanı | Mm boot |
| +0x84 | özellik bayrakları (bit23 = KiFeatureSimulations kaynağı; bit3 = boot debugger; bit8 = system call selector) | KiInitializeBootStructures |
| +0x88 | `0xa000008` sabiti | — |
| +0x9c0 | `BlpTimePerformanceFrequency` | zamanlayıcı kalibrasyonu |
| +0xa90..0xa98 | linked list kurulumu | — |
| +0xb88 | `0xa000008` | — |
| +0xd84 | `KiFeatureSettings` | feature kırpma kontrolü |
| +0xde0/+0xde8 | build stringleri (OslGetBuildStrings) | `InitializeBuildStrings` |
| +0x128/+0x130 | liste bağlantıları | — |

Ayrıca winload `lb+0x88`'e Prcb işaretçisini kendisi yazar (`*(lb+0x88) = X + 0x30`) — kernel'in beklediğiyle birebir uyumlu (kesin kontrat).

**Faz 2 shim spesifikasyonu artık iki yönlü kanıtlanmış:** adaptör, 6.1 winload'ın ürettiği bloktan → 10.0 düzenine (0x88/0x90/0x98/0xa0/0xf0 dolguları) çeviren bir "10.0-sözlü loader block" üretecek. Tüm alanların listesi bu iki dekompilasyon çiftinden türetilebilir.

## 2d) 6.1 winload tarafı (OslInitializeLoaderBlock-6.1.c) — "6.1 sağlar" sütunu

6.1 winload (7601.24545) dekompile edildi. Bulgular:

- Blok boyutu **0xf0** (`BlMmAllocateHeap(0xf0, ...)`, `memset(...,0,0xf0)`), OsMajor=6, OsMinor=1.
- Alan yazımları çok sınırlı: `+0x13*8=0x98` LoadOptions (OslLoadOptions, '/',' ' dönüşümü ile), `+0xe*8=0x70` ConfigurationRoot, `+0x17*8=0xb8` **Extension** bloğu (0x148 baytlık alt yapı: SmBios 0x40, EMS 0x40, ağ 0x58, liste init 0x80/0x88/0x90, +0xb0 resume bağlamı).
- **KernelStack (0x40), Prcb (0x48), Process (0x50), Thread (0x58) bu fonksiyonda YAZILMIYOR** → bunları `BlXferToKernel` çağrı zinciri (bootmgr hazırlık kodu) dolduruyor. Adaptör tasarımı için bu zincirin de dekompile edilmesi gerekli (Faz 2 görevi).
- 6.1'de `+0xf0` işaretçisi YOK; onun yerine `0xb8 Extension` var ve kernel bu uzantıyı 6.1 düzeninde okur. 10.0 ise 0xf0'ı "InitializationOptions" olarak okuyor → **shim'de 0xf0 dolgusu tamamen bizim üretimimiz olacak.**

### "6.1 sağlar ↔ 10.0 ister" özet matrisi

| Alan | 6.1 (sağlar) | 10.0 (ister) | Shim eylemi |
|---|---|---|---|
| KernelStack | 0x40 | 0x80 | kopyala |
| Prcb | 0x48 | 0x88 | kopyala |
| Process | 0x50 | 0x90 | kopyala (kernel geri yazar) |
| Thread | 0x58 | 0x98 | kopyala (kernel geri yazar) |
| KernelStackSize | — | 0xa0 | 0x7000/0xC000 gibi sabit yaz |
| LoadOptions | 0x98 | 0xd8 | kaydır |
| InitializationOptions (flags 0x84, freq 0x9c0, feature 0xd84, build strings 0xde0) | yok | 0xf0 | **shim'de üret** |
| Registry/Arc/NlsData/Extension | 0x60-0xb8 | 0xa4-... | kaydır; Extension içeriği 10.0 beklentisiyle uyum denetimi |
| EarlyLaunch/CoreDriver/CoreExtensions/TpmCore listeleri | yok | 0x40/0x50/0x60/0x70 | boş liste başlat |
| Blok boyutu | 0xf0 | 0x160 | 0x160 ayır |

### EFER / transfer stub kıyası
- `OslArchTransferToKernel` **iki build'de birebir aynı kod** (691 bayt): GDT/IDT yükle, MSR 0xC0000080 (EFER) okuyup `_OslArchEferFlags` OR'la, TSS=0x40, sahte çerçeve kur, 0x40 döndür.
- `_OslArchEferFlags` statik değeri iki binary'de de 0 okunuyor → bayrak çalışma anında yazılıyor. **Karar:** shim EFER'i açıkça `LME|NX|SCE` ile kuracak (SYSCALL için SCE şart; 19041 kernel STAR/LSTAR/FMASK MSR'larını yazıyor).
- **10.0'da yeni:** `BlArchLaunchMle` / `BlpArchLaunchMle` fonksiyonları (VBS "minimal launch environment") — 6.1'de yok; VBS'siz yolda incelenecek.

### Mm / VSM dekompilasyon notları (tur 3)
- `HvlEnableVsmCalls` (tam gövde): `if ((*(lb+0xf0+0x84) & 0x100) != 0) { HvlpTryConfigureInterface(); ... VslBindNtIum(); }` → **shim flag'lerde bit 0x100'ü set etmezse VSM yolu tamamen atlanır. Kırpma kesinleşti.**
- `MmInitSystem(param_1=0xFFFFFFFF, param_2=LoaderBlock)` ince bir sarmalayıcı; gerçek iş `MiInitSystem`'de → LoaderBlock'a Mm tarafındaki bağımlılıklar Faz 2'de `MiInitSystem` dekompilasyonundan çıkarılacak.

## 2e) Kernel'in loader block'tan okuduğu alanların TOPLU ENVANTERİ (Mm tarafı dahil)

Kaynak: `reports/decomp/MiInitSystem-ntoskrnl.c` ve çağırdığı 7 fonksiyonun dekompilasyonu.

| Alan | Nerede okunuyor | Shim gereksinimi |
|---|---|---|
| +0x10 `LoadOrderListHead` | `MiInitializeLoadedModuleList` listeyi dolaşıyor | **geçerli liste başlığı zorunlu** (6.1'de de 0x10'da — düz kopya) |
| +0x20 `MemoryDescriptorListHead` | `MiCreateSlabAllocationsFromLoaderBlock`, `MiMapBBTMemory`, `MiCreateEnclaveRegions` | **memory descriptor listesi şart** (6.1 ile aynı offset — kopya) |
| +0x30 `BootDriverListHead` | sürücü yükleme | 6.1'de de 0x30 — kopya |
| +0xf0+0xa80 / +0xa88 | `MiInitializeApiSets`: **şema işaretçisi** ve **boyutu** → `MmCreateSection` + `MmMapViewInSystemSpace` + `RtlCopyMemory` | **10.0 `apisetschema` blob'u şart (ikisi birlikte)** |
| +0xf0+0xb08 | `MiMapBBTMemory` BBT listesi | BBT yapısı kopyalanmalı |
| +0xf0+0xd88 | `MiInitializeHotPatches`: hotpatch rezerv boyutu (`& 0xFFFFF000`) | 0 verilebilir (hotpatch kapalı) |

**Sonuç:** Shim "sadece offset kaydırma" değil; **liste başlıkları, memory descriptor listesi ve API-set şeması** gibi semantik taşıyan yapıları da doğru kurmak zorunda. API-set şeması, plan'daki "API-set gereksinimi kırpılacak" varsayımını değiştiriyor: **kırpılamıyor, 10.0 `apisetschema.dll` taşınacak** (Faz 3 listesine eklendi).

## 3) Faz 2 karar matrisi (ilk verilerle)

| Yol | Gereken iş | Risk |
|---|---|---|
| A: 10.0 winload+bootmgr taşımak | Yeni bootmgr/bootmgfw.efi + winload.efi'yi Win7 disk düzenine uydurmak; BCD uyumu | Orta (dosyalar zaten toplandı, test VM'de doğrudan denenir) |
| B: Loader-block adaptör shimi | 6.1 winload çıkışını 10.0 düzenine map eden minik önyükleme modülü; ama winload 6.1'ın üretmediği yeni alanlar (EarlyLaunch/CoreDriver listeleri, KernelStackSize) sıfırlanmalı | Düşük-orta (kontrolü tamamen bizde) |

Öneri: önce B (kontrollü, VM'de hızlı iterasyon), A'yı yedek tut.

## 4) HAL sözleşmesi — BÜYÜK BASİTLEŞME (kesinleşti)

- **19041 ntoskrnl hal.dll'den hiçbir şey import ETMİYOR** (`tools/imports.py` çıktısı) — çünkü Win10'da HAL çekirdeğin içine gömülmüş: ntoskrnl **77 adet Hal*/Hali* export'u** içeriyor (HalDispatchTable dahil).
- Win10 `hal.dll` (17 KB) bu exportları ntoskrnl'a yönlendiren ince bir forwarder.
- **Sonuç:** Faz 3'te "HAL uyumu" sorunu büyük ölçüde kayboluyor — ntoskrnl (HAL dahil) + ince hal.dll forwarder'ı taşımak yeterli. 6.1 kernel'in hal.dll'den sadece 1 import'u var (HalIsHyperThreadingEnabled) — 6.1 tarafında da coupling zayıftı.
- Etkisi: acpi.sys, bootvid, kdcom, PSHED, CI.dll gibi bileşenler hâlâ 10.0 kuşağından taşınmalı (imports-19041.txt'de listeli), ama HAL katmanı artık ayrı bir port değil.
- İlk temasta istenen HAL fonksiyonları (KiInitializeBootStructures/KiInitializeKernel'dan): `HalInitializeBios(0xFFFFFFFF, LoaderBlock)`, `HalInitializeProcessor(cpuNo, LoaderBlock)`, `HalpInitSystemPhase1(0)` — hepsi ntoskrnl içinde çözülüyor.

## 4b) Diğer import bağımlılıkları (19041 ntoskrnl → dışarı)

`reports/imports-19041.txt` tam liste. Dikkat çekici: `ext-ms-win-ntos-*` API-set DLL'leri (PsDestroyProcessParameterOverrides, NtReadOnlyEnlistment...), `PSHED.dll` (PshedDoPfa), `BOOTVID.dll` (VidInitialize), `kdcom.dll` (KdSetHiberRange), `CI.dll`, `clipsp` (ClipSpInitialize), `pdc`, `WerKernel`, `win32k` ailesi... → API-set gereksinimi kırpma kararında yeniden değerlendirilecek (agresif kırpma planında API-set yoktu; şimdi bazıları minimal şart görünüyor).

## 5) Sonraki adımlar (Faz 1 devamı)

1. 19041 ntoskrnl'ın **hal.dll import listesini** çıkart (KiInitializeBootStructures/KiInitializeKernel çağrı ağacı) → "10.0 ister" sütununu tamamla
2. 6.1 winload'ın KeLoaderBlock doldurma alanlarını dekompile et (`bin/bootchain/winload_x64_10.0.19044.1288.exe` zaten var; 6.1 winload ikilisi eklenecek) → "6.1 sağlar" sütunu
3. VSM/KiKvaShadow dallanmalarının envanteri (VBS'siz yolda kesilecek dallar listesi)
4. `KiInitializeXSave`, `KiInitializeKernel`'in Mm/CPU bağımlılıkları (XSAVE, PCID, 5-level paging?)
