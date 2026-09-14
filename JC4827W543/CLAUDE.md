# JC4827W543 — kart dokümanları

Guition JC4827W543 (üretici model kodu **ESP32-4827A043**, şema sürümü v0.2)
vendor doküman paketi. Salt okunur referans; burada kod geliştirilmiyor.

4.3" 480×272 IPS, NV3041A denetleyici QSPI üzerinden, GT911 kapasitif
dokunmatik, NS4168 I2S ses amfisi, ESP32-S3-WROOM-1 (N4R8: 4 MB flash,
8 MB OPI PSRAM).

## Nerede ne var

| Yol | İçerik |
|---|---|
| `5-IO pin distribution/JC4827W543-2.png` | **Tam şema** — en değerli dosya |
| `5-IO pin distribution/4.3 inches IO pin distribution.xlsx` | Pin tablosu |
| `2-Specification/` | Teknik özellikler (PDF) |
| `6-User_Manual/` | Başlangıç kılavuzu (PDF) |
| `4-Driver_IC_Data_Sheet/` | NV3041A vb. datasheet'ler |
| `1-Demo/Demo_Arduino/` | Vendor Arduino örnekleri + kütüphaneler |
| `SpeakerTest/` | Hoparlör test sketch'i (bu oturumda yazıldı, derlendi) |

PDF'ler doğrudan okunamıyor (poppler kurulu değil) ama şema PNG'si Read ile
görüntülenebiliyor — pin sorusu çıktığında oraya bak.

## Doğrulanmış pin haritası

Pin tablosundan ve şemadan çıkarıldı. Tahmin değil.

| Pin | İşlev | Not |
|---|---|---|
| IO0 | BOOT / LCD_TE | strapping |
| IO1 | BL_CTRL | arka aydınlatma |
| **IO2** | **SPECK_LRCLK** | NS4168 WS |
| IO3 | CTP_INT / RTP_IRQ | GT911 INT — **adres seçimi** |
| IO4 | CTP_SCL | GT911 I2C |
| IO8 | CTP_SDA | GT911 I2C |
| IO10 | TF_CS | SD kart |
| IO11 | RTP_DIN / TF_MISO | |
| IO12 | RTP_CLK / TF_CLK | |
| IO13 | RTP_DIO / TF_MOSI | |
| IO17 / IO18 | U1TXD / U1RXD | |
| IO19 / IO20 | USB+ / USB− | **dahili USB Serial/JTAG** |
| IO21 | LCD_A0 | QSPI d0 |
| IO35–37 | kullanılamaz | OPI PSRAM'e ayrılmış |
| IO38 | RTP_CS | `touch.h` bunu GT911 RESET olarak kullanır |
| IO39 | LCD_A3 | QSPI d3 |
| IO40 | LCD_A2 | QSPI d2 |
| **IO41** | **SPECK_DIN** | NS4168 veri |
| **IO42** | **SPECK_BCLK** | NS4168 bit clock |
| IO43 / IO44 | U0TXD / U0RXD | fiziksel pin, konnektöre bağlı değil |
| IO45 | LCD_CS | |
| IO47 | LCD_CLK | |
| IO48 | LCD_A1 | QSPI d1 |

Arduino_GFX kurulumu:
`Arduino_ESP32QSPI(45 cs, 47 sck, 21 d0, 48 d1, 40 d2, 39 d3)` →
`Arduino_NV3041A(bus, GFX_NOT_DEFINED, 0, true /* IPS */)`

## Bilinmesi gerekenler

**COM portu CH340 değil.** ESP32-S3'ün dahili USB Serial/JTAG'i (IO19/20).
Bu yüzden Arduino IDE'de "USB CDC On Boot: Enabled", PlatformIO'da
`-D ARDUINO_USB_CDC_ON_BOOT=1` şart — olmazsa `Serial` UART0'a gider ve o
pinler hiçbir yere bağlı olmadığı için uygulama çıktısı görünmez. Semptom:
ROM bootloader mesajları gelir, sonrası sessizdir. Windows'ta port
**VID `303A`** ile tanınır (Bluetooth seri portlarıyla karıştırma).

**NS4168 amfinin enable pini yok.** CTRL, 1 MΩ ile VOUT-BAT'a çekili; güçle
birlikte açılır. Amfi 3.3 V'tan değil VOUT-BAT hattından beslenir. MCLK
istemez. Mono'dur ve sol kanalı çalar — her iki kanala aynı örneği yazmak en
güvenlisi. Çıkış L4/L5 LC filtresinden `P7` (JST 1.25 mm 2 pin) konnektörüne,
oradan hoparlöre (LS-2415, ~8 Ω / 1 W).

**GT911'in I2C adresi reset anında INT pininden belirlenir.** INT düşük →
`0x5D`, yüksek → `0x14`. Vendor `touch.h`'ı INT'i sürmez, adres rastgele
oturur. Kütüphanenin `init()`'i de hiçbir doğrulama yapmaz, sabit `0` döner.
Doğru bring-up ve iki adresi yoklayan hali `../sideband/firmware/src/touch.h`
içinde.

Bu kartla ilgili gerçek bir proje: `../sideband/` (oradaki `CLAUDE.md`'ye bak).
