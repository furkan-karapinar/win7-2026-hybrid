# Faz 2 test günlüğü

Ortam: VMware Workstation, Win7 SP1 x64 Ultimate (TR), BIOS, SATA, 4GB RAM, 2 vCPU.
Aşılama: 19041.2965 ntoskrnl + 19044 hal.dll + 6.1 winload (shim'li) + 10.0 CI/BOOTVID/PSHED/kdcom/apisetschema + import hedefi sürücüler. BCD: nointegritychecks, testsigning.

## Deneme 1 — VHD/VMDK tuzağı (BAŞARISIZ, ders)
- Aşılama VHD'ye yapıldı ama VM eski VMDK kopyasını kullandı → hâlâ 6.1 çekirdek (5.563.776 bayt, 2010 tarihli). `wmic` 6.1.7601.17514 doğruladı.
- **Ders:** aşıla → VMDK'yı yeniden üret → öyle boot et (`tools/test_cycle.ps1`).

## Deneme 2 — yamalı winload, 0xC000000D
- Doğru akışla aşılandı → Windows Boot Manager: **0xC000000D "winload.exe missing or corrupt"**.
- İzole test: yamasız 24545 winload → yüklendi (sonra 0xC0000098 mcupdate). Yani hata yamamızdaydı.
- Checksum eklendi (doğru algoritma, orijinalde test edildi) → hata sürdü; sonra bölüm bayrağı 0x60000020 → **0xE0000020 (yazılabilir)** yapıldı → 0xC000000D **kayboldu**, yerine siyah ekran geldi. Yani yama artık yükleniyor.

## Deneme 3 — bootmgr sürüm uyumu
- 2010 bootmgr + 2020 winload karışımı: `0xC0000098 mcupdate.dll`. bootmgr 24499'a güncellendi → mcupdate hatası geçti, siyah ekran kaldı.

## Deneme 4 — görünürlük çalışmaları
- `web_fetch`/OCR (Windows.Media.Ocr) ekran metni okuyor; ama **model görsel desteklemiyor** — ekran analizi OCR'a bağımlı, grafik ekranlarda yetersiz.
- Seri debug (file/pipe, COM1 ve COM2) **çalışmadı**: log hep 0 bayt; pipe'ta kd hiç bağlanmadı. Şüphe: guest COM1'i hiç açmıyor (debug init'e ulaşmıyor olabilir) veya VMware seri hattı bu vmx'te işlemiyor.
- `sos on`, `quietboot off`, `bootdebug on` denendi. **Not:** `bootdebug on` iken debugger yoksa winload bekler → siyah ekran; `debug on` iken kernel KdInitSystem'de bekler. Bu ikisi şu an AÇIK.
- WinDbg (kd.exe) kuruldu: `C:\Program Files\WindowsApps\Microsoft.WinDbg_1.2611.4001.0_x64__8wekyb3d8bbwe\amd64\kd.exe`.

## Açık sorular (sonraki tur)
1. Guest neden hiç seri çıktı üretmiyor? (COM1 varlığı / winload debug init yolu)
2. Siyah ekran: shim çalışıp kernel mi takılıyor, yoksa winload mı bekliyor? Debug kapatılıp bugcheck ekranı OCR'ı ile ayrıştırılabilir.
3. kd bağlantısı için VMware endpoint yönü: kd=client, VMware=server olmalı; ama pipe yalnızca guest portu açınca oluşuyorsa 1. soru kök neden.

## Kontrol sonucu
- Tamamen 6.1 dosyaları + debug açık → siyah (debugger bekliyor). Debug kapatılınca 6.1 masaüstüne dönüyor (daha önce doğrulandı).
