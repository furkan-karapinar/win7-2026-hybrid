# Faz 2 — Shim v0 (derlendi, enjekte edildi) — Durum

Tarih: 2026-11-25

## Üretilenler
- `shim/shim.c` — 6.1 loader block (0xf0) → 10.0 düzeni (0x160) dönüştürücü; freestanding, kütüphanesiz (`/NODEFAULTLIB`), yalnızca RIP-göreli kod, **reloc tablosu boş** (0 giriş → yamalı winload'a güvenle gömülebilir).
  - `ShimTransform(old)`: başlık 10.0, liste başlıkları 0x10/0x20/0x30 kopya, 0x40–0x80 erken-yükleme listeleri boş init, KernelStack/Prcb/Process/Thread 0x80/0x88/0x90/0x98'e kopya, KernelStackSize=0xC000, registry/boot yolları kaydırmalı kopya, `InitializationOptions` blogu (0x1000) sıfırlanmış + build stringleri, hotpatch/apiset alanları 0.
  - MSVC 14.44 ile `/O2 /Oi- /GS-` derlendi → `shim/shim.dll` 4.608 bayt.
- `tools/patch_winload.py` — PE'ye `.shim` bölümü ekler, fonksiyon girişine `jmp stub` yazar; stub `call ShimTransform; mov rcx,rax; <orijinal baytlar>; jmp <orig+len>` çalıştırır. Komut sınırına duyarlı yama boyu parametreli (kullanılan: 6 bayt; `xor rsi,rsi` + `mov r12,rcx`).
- `out/winload_x64_6.1.7601.24545-shim.exe` — yamalı çıktı. Doğrulandı: PE geçerli, `.shim` 0x4CB000'de map'leniyor, patch `E9 … 90` → stub 0xCC200, fonksiyonun `mov r12,rcx` talimatı orijinal konumunda korunuyor (loader block r12'de taşınıyor → parametre tahminimiz doğru).

## Bilinen eksikler / sıradaki
1. **İmza:** yamalı winload imzasız → testte F8 "Disable driver signature enforcement"/test signing ve/veya `bcdedit /set testsigning on` gerekli. İleri aşamada yeniden imzalama.
2. `apisetschema` boyutu/işaretçisi hâlâ 0 → `MiInitializeApiSets` MmCreateSection(0) ile dönecek; 10.0 `apisetschema.dll` taşınıp blok doldurulacak.
3. `InitializationOptions`'ta performans frekansı sabit 10 MHz — boot TSC frekansıyla değiştirilmeli.
4. `KernelStackSize` 0xC000 varsayımı doğrulanmalı (6.1 stack 0x7000).
5. VM testi: Win7 SP1 x64 ISO indiriliyor (arka plan), sonra VMware VM + disk hazırlanıp yamalı winload ile ilk boot denemesi ve bugcheck günlüğü.
