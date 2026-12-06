# Faz 2 — Loader-Block Adaptör Şimi Spesifikasyonu (v0.1)

Kaynak kanıtlar: `reports/faz1-boot-yolu.md` (§1, §2, §2b, §2c, §2d) — 19041 kernel tüketimi ve 6.1 winload yazımı dekompilasyonla kanıtlı.
Karar: Faz 2 prototipi **(B) loader-block shim** yolu ile gidecek; (A) 10.0 winload/bootmgr taşıma yedekte.

## Amaç
6.1 winload'ın ürettiği **0xf0 baytlık `_LOADER_PARAMETER_BLOCK`**'u, 19041 kernel'in beklediği **0x160 baytlık 10.0 düzeni**ne çeviren, 6.1 loader ortamında çalışan küçük bir önyükleme modülü.

## Tasarım kararları (kanıta dayalı)

1. **Modül tipi:** Win7 winload'ın çekirdeğe devrettiği yerde (OslArchTransferToKernel öncesi) devreye giren bir "loader patch" — iki uygulama seçeneği:
   - (i) **v0: winload.exe'ye binary patch** — `OslArchTransferToKernel` girişinde çağrı ekle (en hızlı prototip).
   - (ii) **v1: ayrı bir `.efi`/modül** olarak yüklenip transfer öncesi çalıştırma (kalıcı çözüm, imza dostu).
2. **Blok yerleşimi:** Shim yeni **0x160**'lık blok ayırır, 6.1 alanlarını 10.0 offsetlerine kopyalar (matris §2d), 10.0'a özel alanları üretir.
3. **Zorunlu üretilen alanlar:**
   - `KernelStackSize (0xa0)` = 0xC000 (6.1 sabit stack 0x7000; 10.0 için güvenli üst değer VM'de test edilecek)
   - `InitializationOptions (0xf0)` bloğu: +0x84 flags (**bit 0x100 (VSM) set EDİLMEYECEK — HvlEnableVsmCalls dekompilasyonuyla kanıtlandı**; bit3=0 boot debugger kapalı, bit8=0 normal syscall, bit23=0 → KiFeatureSimulations 0), +0x9c0 freq (boot zamanlayıcısından), +0xd84 KiFeatureSettings (VBS/spectre kapalı seçim), +0xde0/+0xde8 build stringleri ("9600MP" / "7601.x (Win7 2026)")
   - Erken yükleme listeleri (0x40/0x50/0x60/0x70): InitListHead ile boş başlat
4. **EFER:** transfer öncesi `LME|NX|SCE` yaz (kernel SYSCALL MSR'larını kuruyor).
5. **Kopyalanan alanlar:** KernelStack 0x40→0x80, Prcb 0x48→0x88, Process 0x50→0x90, Thread 0x58→0x98, Registry/Arc/NlsData/Extension kaydırmalı (0x60→0xa4, 0x68→0xa8, 0x78→0xc0, 0x80→0xc8, 0x88→0xd0, 0x90→0xd0? **Extension 0xb8→0x140 dikkat: 19041 Extension alanı 0x140'ta; içerik 6.1 biçiminde kalacak — ilk sürümde 10.0 tüketicileri yok sayılacak**).
6. **Test ortamı:** QEMU/VMware, Win7 SP1 x64 disk imajı + 19041 ntoskrnl + 19044 hal/bootvid/PSHED/kdcom/CI + shim. Hedef: `KiSystemStartup` tamamlanıp ilk bugcheck'e gelmek; her bugcheck `reports/faz2-test-gunlugu.md`'ye yazılır.

## Taşınacak zorunlu bileşenler (dekompilasyonla kanıtlandı — Faz 3 listesi)
- `apisetschema.dll` 10.0 + şema işaretçisi/boyutu (MiInitializeApiSets; +0xf0+0xa80/+0xa88) — **kırpılamaz**
- `BOOTVID.dll` (InbvDriverInitialize), `PSHED.dll` (PshedDoPfa), `kdcom.dll` (KdSetHiberRange), `CI.dll`, `clipsp.sys` (ClipSpInitialize) — imports-19041.txt'deki zorunlu çekirdek importları
- `hal.dll` 10.0 forwarder'ı (HAL ntoskrnl içinde)
- Loader block liste başlıklarının geçerli kurulumu: 0x10 LoadOrderList, 0x20 MemoryDescriptorList, 0x30 BootDriverList — 6.1'de aynı offsetlerde olduğundan içerik kopyalanır, başlıklar yeniden bağlanır

## Bilinen açık uçlar (shim ile çözülecek)
- 19041 `MmInitSystem(0xFFFFFFFF, LoaderBlock)` Mm'nin 0xf0 bloğuna **hangi** alanlardan dokunuyor (dekompile edilecek).
- `InbvDriverInitialize` BOOTVID bekliyor → `BOOTVID.dll` 10.0 kopyası taşınacak.
- `HvlEnableVsmCalls` VBS'sizken davranışı (no-op doğrulaması).
- 10.0 `win32k`/`CI`/`PSHED`/`kdcom` bağımlılıkları ilk boot'ta hangileri zorunlu (import ağacı Faz 3'te kesilecek).
- 5-level paging / PCID / XSAVE: 19041 `KiInitializeXSave`, `KiFlushPcid` — kernel komut satırı/feature bitiyle kapatma yolları aranacak.

## Risk ve geri dönüş
- Her adım VM snapshot'ı; başarısızlıkta (A) yoluna geçilir: 10.0 bootmgr+winload doğrudan denenir (dosyalar `bin/bootchain`'de hazır).
