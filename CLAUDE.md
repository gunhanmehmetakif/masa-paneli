# Çalışma alanı

ESP32 gömülü donanım işleri. İki klasör, ikisinin de kendi `CLAUDE.md`'si var —
o klasörde çalışırken oradakini oku.

| Klasör | Ne |
|---|---|
| `sideband/` | **Asıl proje.** Dokunmatik panelden PC müziğini kontrol eden cihaz (firmware + Python köprüsü) |
| `JC4827W543/` | Kartın vendor dokümanları: şema, pin tablosu, datasheet'ler, örnekler. Salt okunur referans |

Donanım her iki klasörde de aynı: **Guition JC4827W543** — ESP32-S3-WROOM-1
(N4R8), 4.3" 480×272 IPS, NV3041A QSPI ekran, GT911 kapasitif dokunmatik,
NS4168 I2S ses.

## Ortam

- Windows 11, PowerShell birincil kabuk (Bash da var, ayrı sözdizimi)
- PlatformIO CLI: `~/.platformio/penv/Scripts` PATH'e eklenmeli
- Arduino IDE 2.3.8 de kurulu (`arduino-cli` binary'si IDE'nin içinde)
- Python 3.14, panel `pyserial` ile COM11 üzerinden konuşuyor
- Kart Windows'ta **VID `303A`** ile görünür; COM3/COM4 Bluetooth portlarıdır,
  karıştırılmaya çok müsait

## Genel kurallar

- **Donanım davranışını tahmin etme, ölç.** Bu kartta "mantıken doğru" olan
  birkaç şey pratikte yanlış çıktı: pin haritası, tampon boyutu, I2C adresi,
  COM apartmanı. Şema ve seri kayıt kesin kaynak; kod yorumu değil.
- Bir düzeltmeyi bitti saymadan önce derle, yükle ve kaydından doğrula.
- Kullanıcı Türkçe yazıyor; yanıtlar Türkçe, kod ve kod yorumları İngilizce.
- Çalışma alanının tamamı tek git deposunda: `github.com/gunhanmehmetakif/JC4827W543`
  (private). Build çıktısı, vendor demo ağacı, kayıtlar ve WiFi parolaları
  `.gitignore`'da — sebepleriyle birlikte orada yazılı.
