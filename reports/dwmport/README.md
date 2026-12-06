# N18 — Win7 DWM → 19041 çekirdeği: tam harita ve ara katman tasarımı

Claude, 2026-11-30. Kaynaklar:
- Win7 dosyaları: `_scratch\w7dwm`, `vm\win7_q35.vhd` içinden çıkarıldı.
- 19041 dosyaları: `_scratch\w10x\1`, `_scratch\wimmnt`; win32kfull sürümü 10.0.19041.1288.
- Semboller: Microsoft genel PDB'leri.

Araçlar:
- `tools\dwmmap.py`: modül içe aktarmaları.
- `tools\dwmsys.py`: user32/gdi32 → win32k servisleri.
- `tools\dwmproto.py`: win32k → DWM LPC protokolü.

Ham tablolar bu klasörde: `imports.tsv`, `gaps.tsv`, `syscalls.tsv`, `kgaps.tsv`, `dwmproto.tsv`, `summary.md`.

## Sonuç

Port mümkün görünüyor, ama asıl iş DLL eksiklerinde değil, **çekirdek↔DWM mesaj protokolünde**:

1. **Kullanıcı modu API yüzeyi küçük.** Eksik olan:
   - 11 user32 servisi,
   - 12 gdi32 özel ordinali,
   - birkaç sıralı (ordinal) içe aktarma.

   Hepsi bir forwarder DLL ile eşlenebilir ya da taklit edilebilir.
2. **D3D katmanı sorunsuz.** dwmcore yalnızca `D3D10CreateDevice1`, `CreateDXGIFactory` ve 6 `D3DKMT*` kullanıyor; hepsi 19041'de var. Bu yüzden Win7 dxgi/d3d10 taşınmayacak, 19041 çalışma zamanı kullanılacak.
3. **Çekirdek protokolü aynı aileden.** Her iki çekirdek de pencere olaylarını DWM'e aynı yolla iletiyor:
   - aynı LPC portuyla (`\Sessions\N\Windows\DwmApiPort`, `g_pDwmApiPort`),
   - aynı mekanizmayla (`DwmAsync*` / `DwmSync*` mesajları, SFMLOGICALSURFACE/HLSurf yönlendirme yüzeyleri).

   Ama mesaj kimlikleri yeniden numaralanmış ve yükler genişlemiş. Bu farkı **bir çevirmen katmanı** kapatmalı.
4. **DWM kimliği.** 19041'de yalnızca belirli bir süreç DWM sayılıyor:
   - `IsProcessDwm` ve `CheckDwmProcessSecurityIdentifier` kapıları var.
   - Süreç `dwminit.dll` (winlogon) tarafından `DWM-n` / "Window Manager Group" hesabıyla başlatılmalı.
   - Biz zaten 19041 winlogon kullanıyoruz; Win7 dwm, bu başlatıcının **altında** çalışmalı.

## Katman 1 — Modüller ve içe aktarmalar (`summary.md`)

| modül | içe aktarma | ok | eksik | ordinal |
|---|---|---|---|---|
| dwm.exe | 304 | 276 | 22 | 6 |
| uDWM.dll | 228 | 210 | 16 | 2 |
| dwmcore.dll | 197 | 180 | 6 | 11 |
| dwmredir.dll | 138 | 110 | 25 | 3 |
| dwmapi.dll | 118 | 114 | 2 | 2 |

- "Eksik"lerin çoğu `Mil*` / `DwmRedirection*` modüller arası çağrılar. Bunlar 19041 dwmcore/dwmredir'de yok, ama Win7 yığını **birlikte** taşınınca kendi içinde çözülüyor.
- Win7 modülleri, 19041'dekilerle aynı adı taşıyor. Bu yüzden yeniden adlandırılacak (aşağıda).

Gerçek dış eksikler:
- USER32:
  - `DwmStartRedirection`, `DwmStopRedirection`,
  - 7× `SfmDx*`,
  - `UpdateWindowTransform`,
  - `CheckDesktopByThreadId`,
  - #1553 / #1554.
- GDI32: #1000–#1011.
- COMCTL32: #345, #381 (delay).
- SHLWAPI: #559.
- dwmapi: #118, #119, #124. 19041'de aynı ordinal başka bir fonksiyon.

## Katman 2 — user32/gdi32 → win32k servisleri (`syscalls.tsv`, `kgaps.tsv`)

- 171 giriş noktası, 143 farklı servis.
- 23 giriş saf kullanıcı modunda çalışıyor.
- Win7 servis adları, disk üstündeki `W32pServiceTable`'dan alındı (64-bit mutlak işaretçiler, 827 giriş).
- Stub adlarıyla 0 uyumsuzluk var.

**19041 win32u'da olmayan 12 servis:**

| Win7 servis | Win7 çekirdekte ne yapıyor | 19041 karşılığı | ara katman |
|---|---|---|---|
| `NtUserDwmStartRedirection` (0x129f) | `zzzDwmStartRedirection`: GreDwmStartup, zzzComposeDesktop, ReferenceDwmApiPort | `NtUserDwmKernelStartup` → **aynı** `zzzDwmStartRedirection`; önce `IsProcessDwm` kapısı | user32 `DwmKernelStartup`'a yönlendir |
| `NtUserDwmStopRedirection` (0x12a0) | `xxxDwmStopRedirection` | `NtUserDwmKernelShutdown` | `DwmKernelShutdown`'a yönlendir |
| `NtUserSfmDx{Open,Bind,Release}SwapChain`, `…BindingStatus`, `…Stats`, `…ReportPendingBindingsToDwm` | Pencereli D3D uygulamalarının swapchain'lerinin yönlendirilmesi (`GreSfmDxOpenSwapChain`) | Yok. 19041 bunun için composition surface kullanıyor (`NtCreateCompositionSurfaceHandle`, `NtBindCompositionSurface`, `NtQueryCompositionSurfaceBinding`, …) | Faz A: `ERROR_NOT_SUPPORTED` döndür (D3D pencereleri ilk aşamada boş görünür). Faz C: composition surface köprüsü |
| `NtUserUpdateWindowTransform` | Flip3D pencere dönüşümü | Yok | TRUE döndüren no-op (Flip3D devre dışı) |
| `NtUserCheckDesktopByThreadId` | İş parçacığının masaüstü kontrolü | Yok | `GetThreadDesktop` ile taklit |
| `NtUserValidateHandleSecure` | Win7 user32'nin iç yolu | Gereksiz: 19041 user32 kullanılıyor | — |

**gdi32 özel ordinalleri.** Hepsi ince sarmalayıcı (`jmp` / `call`) ve 19041 win32u'da duran servislere gidiyor:

| ordinal | ad | Win7 gövdesi | ara katman |
|---|---|---|---|
| #1000 | DwmHLSurfSetSignalOnDirty | `NtGdiHLSurfSetInformation` (sınıf ?) | sınıf kodu doğrulanıp aynen çağrılacak |
| #1001 | DwmHLsurfSetPresentFlags | SetInformation, sınıf 1, 4 bayt | aynı |
| #1002 | DwmHLsurfSetUpdatedId | SetInformation, sınıf 2, 8 bayt | aynı |
| #1003 | DwmGetSurfaceData | GetInformation, sınıf 3, 0x30 bayt | aynı; yapı boyutu 19041'de doğrulanacak |
| #1004 | DrvQueryAdapterPopulationUniqueness | `GdiSharedMemory+0x1800A0` okuması | 19041 ofsetini bul, yoksa D3DKMT |
| #1005 | DwmQueryCompositionId | `GdiSharedMemory+0x18009C` okuması | aynı |
| #1006 | DwmGetRedirectionStyle | GetInformation, sınıf 6, 0x20 bayt | aynı |
| #1007 | DwmHLSurfGetDirtyRgn | GetInformation + bölge yardımcıları | aynı |
| #1008 | DwmGetDirtyRgn | Win7'de de stub (`ERROR_CALL_NOT_IMPLEMENTED`) | aynı stub |
| #1009 / #1010 | DwmHLSurfOpen/CloseCompositorRef | SetInformation, sınıf 7 / 8 | aynı |
| #1011 | NtGdiSfmGetNotificationTokens | doğrudan stub | 19041 win32u'da yok (çekirdekte `GreSfmGetNotificationTokens` var). D3D sunum belirteçleri: Faz C |

user32 #1553 `DwmGetDxRgn` ve #1554 `DwmHintDxUpdate` iki taraftaki aynı servislere gidiyor: `NtUserHwndQueryRedirectionInfo` / `NtUserHwndSetRedirectionInfo`. Sadece ordinal → ad eşlemesi gerekiyor.

## Katman 3 — win32k → DWM LPC protokolü (`dwmproto.tsv`)

Kanıt olarak her iki çekirdekte aynı rutin, `DwmAsyncChildCreate`:
- PORT_MESSAGE başlığı + yük gönderiyor, `0xFFFF8000` bayrağı da aynı.
- Tip ve boyut farklı:
  - Win7: tip `0x40000010`, toplam 0x5C bayt.
  - 19041: tip `0x40000011`, toplam 0x98 bayt.
- 19041'de araya `DwmAsyncDesktopFree = 0x40000010` girmiş. Bu yüzden Child* ailesinin hepsi +1 kaymış.

83 rutinin durumu (sezgisel çıkarım; tip/boyut bazı satırlarda eksik ya da gürültülü, Faz B'de tek tek doğrulanacak):

| durum | sayı | örnekler |
|---|---|---|
| iki tarafta da var, tip aynı, yük farklı | 12 | Create/Destroy/Dirty/Show/Update/ZorderSprite (0x40000002–7), TextChange (0x40000009), ActivationChange, ShellWindowChange |
| yeniden numaralanmış (+ yük farklı) | 21 | ChildCreate/Link/Unlink/Destroy/StyleChange, OwnerChange (0x37→0x35), SetCompositionAttribute (0x40000029→0x80000058), HitTestQuery, GetTitleBarInfo, FlushAndWaitForBatch, Magn* |
| yalnız Win7 | 10 | ChildClipRgnChange, Create/DestroyLogicalSurfaceResources, LogicalSurfaceUpdateClip, NotifyProtocolChange, SetHighSchedulerPriority, CaptureScreenBits, FlushLPCQueue, RequestTerminateOrphan |
| yalnız 19041 | 40 | DesktopCreate/Free, UpdateVisRgn/LargeVisRgn, Create/DestroyDCompositionHwndTarget, Ghost*, Touch/Digitizer, Wallpaper, VirtualDesktop, ProcessSurfaceComplete, NotifyMinimizing (sync), DesktopSwitch (sync), FlushWindowChanges (sync) |

- Win7 tarafında tüm mesajlar tek bir yerden giriyor: `dwmredir!DwmRedirectionManagerDispatchMessage(IPortMessage*, REMOTE_PORT_VIEW*)`.
- Bu fonksiyon dwm.exe'nin **içe aktarması**. Çevirmen bu yüzden çalışma anında kanca kurmadan, bir **vekil DLL** olarak araya girebilir.

## Katman 4 — D3D

- dwmcore → `d3d10_1!D3D10CreateDevice1`, `dxgi!CreateDXGIFactory`.
- gdi32 → `D3DKMTOpenAdapterFromHdc`, `OpenAdapterFromGdiDisplayName`, `QueryAdapterInfo`, `GetPresentQueueEvent`, `GetPresentHistory`, `CloseAdapter`.
- dwm.exe → `D3DKMTSetProcessSchedulingPriorityClass`.
- Hepsi 19041'de var → **19041 d3d10_1/dxgi kullanılacak.**
- Risk: `GetPresentHistory` / present-queue anlamı yalnızca D3D pencere yönlendirmesini (Sfm) etkiliyor. GDI pencereleri bundan etkilenmiyor.

## Katman 5 — Başlatma ve kimlik

- 19041 `winlogon` → `dwminit.dll`. Bu DLL:
  - `dwm.exe`'yi `DWM-%d` hesabıyla ("Window Manager Group") başlatıyor,
  - `\Sessions\%d\Windows\DwmApiPort` ve `DwmCatastrophicShutdown` nesnelerini kullanıyor,
  - `ForceBasicDisplayAdapterOnDWMRestart` ayarına bakıyor.
- Çekirdek DWM'i şu adımlarla tanıyor:
  - `xxxDwmProcessStartup` → `CheckDwmProcessSecurityIdentifier` → `g_pepDwm` atanıyor.
  - Sonra `NtUserDwmKernelStartup` yalnızca bu süreçten kabul ediliyor.
- Port kaydı iki sürümde de aynı: `RegisterSessionPort` / `UnregisterSessionPort`.
- Sonuç: Win7 dwm'nin **dwminit'in başlattığı süreç** (ya da onun çocuğu, token aynı kalır) içinde koşması gerekiyor.

## Ara katman tasarımı

Mevcut yöntemle tutarlı: Win7 ikilileri yeniden adlandırılıyor, `tools\patch_import.py` ile içe aktarmaları ara DLL'lere yönlendiriliyor. Çekirdek ve imza denetimine dokunulmuyor.

```
dwminit (19041) ──başlatır──> System32\dwm.exe  = [dwmlnch: bizim küçük başlatıcı]
                                   │  (DWM-1 token'ı miras kalır)
                                   ├─> %windir%\dwm7\dwm7.exe   (Win7 dwm.exe)
                                   │     ├─ dwmred7.dll  (Win7 dwmredir)  ─┐
                                   │     ├─ dwmcor7.dll  (Win7 dwmcore)    │ user32 → user7dwm.dll
                                   │     ├─ udwm7.dll    (Win7 uDWM)       │ gdi32  → gdi7dwm.dll
                                   │     └─ dwmtr7.dll   (protokol çevirmeni, dwmredir vekili)
                                   └─ (Win7 yığını erken çökerse) → dwm10.exe (19041 dwm, yedek)
```

| DLL | görev |
|---|---|
| **user7dwm.dll** | 19041 user32'ye forwarder. Ek olarak: `DwmStartRedirection`→`DwmKernelStartup`, `DwmStopRedirection`→`DwmKernelShutdown`, `UpdateWindowTransform` no-op, `CheckDesktopByThreadId` taklidi, `SfmDx*` → `ERROR_NOT_SUPPORTED` (Faz C'ye kadar), #1553/#1554 ad eşlemesi |
| **gdi7dwm.dll** | 19041 gdi32'ye forwarder. #1000–#1011, win32u `NtGdiHLSurf{Get,Set}Information` üzerinden yeniden yazılır (sınıf kodu tablosu), shared-memory okumaları 19041 ofsetleriyle |
| **dwmtr7.dll** | dwmredir vekili. `DwmRedirectionManagerDispatchMessage`'ı sarar; geri kalan 13 dışa aktarmayı dwmred7'ye iletir. Gelen 19041 mesajını Win7 kimliğine ve yük düzenine çevirir. Yalnız-19041 async mesajları düşürür. Yalnız-19041 **sync** mesajlara varsayılan yanıt verir; yoksa çekirdek `DwmSyncFlush*` içinde bekler. Her mesajı `DWMTR7:` ön ekiyle loglar |
| **dwmlnch.exe** | `System32\dwm.exe` yerine. dwm7'yi aynı token ile başlatır; erken çıkışta 19041 dwm'ye düşer (siyah ekran riskine karşı) |
| uxthem7 | `dwm.exe` artık atlanmayacak (skip_process): udwm7'ye Win7 aero.msstyles verilir (`DWMWINDOW` sınıfı, cam çerçeveler) |

## Aşamalar

- **Faz A — bağlantı:**
  - Yapılacaklar: user7dwm, gdi7dwm ve dwmlnch; dwmtr7 bu aşamada yalnızca **log tutup** iletecek.
  - Hedef: Win7 dwm'nin DWM-1 olarak başlaması, `DwmKernelStartup`'ın kabul edilmesi ve mesajların akmaya başlaması.
  - Başarı ölçütü: 19041 mesaj tiplerinin canlı logu.
  - Başarısız olursa yedek 19041 dwm devreye girer; ayrıca VM `-Snapshot` ile çalışıyor.
- **Faz B — çeviri:**
  - Önce üst düzey pencere olayları: Child*, Sprite*, Owner, Activation, Text.
  - Sonra sync sorgular: HitTest, TitleBarInfo, Flush.
  - Win7 `DwmRedirectionManagerDispatchMessage` switch'inden kesin yük düzenleri çıkarılacak; genel PDB'lerde enum türleri yok.
  - Hedef: Win7 cam çerçeveler, Aero Peek, görev çubuğu küçük resimleri.
- **Faz C:**
  - D3D pencere yönlendirmesi: `SfmDx*` → composition surface köprüsü, `GetPresentHistory` belirteçleri.
  - Büyüteç (`Magn*`).
  - Flip3D.

## Riskler

- 19041'de "kompozisyonsuz mod" yok. DWM ayakta değilse ekran donar ya da siyah kalır. Önlem: yedekli başlatıcı ve `-Snapshot`.
- Sync mesajlara yanıt verilmezse çekirdek bekler. Önlem: dwmtr7'nin varsayılan yanıt politikası ve zaman aşımı.
- Win7 dwmredir'ın oluşturduğu port ile 19041 dwminit'in beklediği port/olay nesneleri farklıysa başlatıcının uyumlu olması gerekir. Bu konu Faz A'da canlı loglarla netleşecek.
- Güvenlik kuralları korunuyor: test imzası yok, imza/CI atlatması yok. Yalnızca kullanıcı modu ikililerinin içe aktarma tabloları yeniden yönlendiriliyor (mevcut uxthem7/dwmap7 yöntemi).
