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

PDF'ler için poppler yok ama **`pypdf` kurulu** — metin çıkarılabiliyor
(`pypdf.PdfReader(yol).pages` üzerinde `extract_text()`). Windows konsolu bu
PDF'lerdeki Unicode'da `charmap` hatasıyla düşüyor, o yüzden çıktıyı
`encoding='utf8'` ile dosyaya yazıp öyle oku. Şema PNG'si Read ile
görüntülenebiliyor; küçük detay için PIL'le kırpıp büyütmek gerekir.

## Doğrulanmış pin haritası

Pin tablosundan ve şemadan çıkarıldı. Tahmin değil.

| Pin | İşlev | Not |
|---|---|---|
| IO0 | BOOT / LCD_TE | strapping |
| IO1 | BL_CTRL | arka aydınlatma |
| **IO2** | **SPECK_LRCLK** | NS4168 WS |
| IO3 | CTP_INT / RTP_IRQ | GT911 INT — **adres seçimi** |
| IO4 | CTP_SCL | GT911 I2C |
| **IO5** | **batarya gerilimi** | P2 başlığında da var; bölücü şemadakinden farklı |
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

**Batarya devresi hakkında şema dört yerde yanlış.** Hepsi `../sideband/` içinde
ölçüldü (`firmware/src/battery_lab.cpp`, ham kayıtlar
`firmware/measurements/`). Şemaya bakıp kod yazma, aşağıdakileri kullan:

| Şema ne diyor | Gerçekte ne | Nasıl bulundu |
|---|---|---|
| Bölücü 33K/100K, katsayı 1.33 | **~160K/220K, katsayı 1.721** | Multimetreyle iki nokta |
| Kaynak direnci 25K olmalı | **93–94K** | İç pull-down'la pini çekip ölçerek |
| — | Hücre gerilimi **IO5**'te, ADC1_CH4 | Pull testi |
| — | Çipte **fabrika ADC kalibrasyonu yok** | `esp_adc_cal_characterize()` "DEFAULT VREF" dönüyor |

Son satır önemli: katsayı bu karta özeldir, başka bir ünitede kendi iki
noktasıyla yeniden ölçülmeli. ADC1 kullan — ADC2 WiFi açıkken çalışmaz.

**Şarj durumu okunamaz.** Şarj yongası U2'nin LED bacakları boşta, I2C yok,
CHG/STDBY statü hattı ESP32'ye gitmiyor. "Şarjda mı" sorusu ancak gerilimden
çıkarılabilir (`sideband/firmware/src/battery.cpp` öyle yapıyor): pil kablodan
ayrılınca 4.05 V'un üstüne çıkmıyor, ve bataryada eğri tek yönlü iniyor — yani
4.13 V üstü ya da sürekli yükseliş şarj demektir.

**Pil çıkıkken kablodayken IO5 hücreyi değil şarj çıkışını okur** (4.20 V'ta
sabitlenir). Pil takılıyken düğüm hücreye kenetlenir ve okuma doğrudur.

**Kabloyu çekmek kartı resetler.** Boost devralırken gerilim düşüyor, 3.3 V
regülatörü brownout'a giriyor. Kusur değil, her seferinde oluyor — uzun ölçüm
yapan kod bunu beklemeli ve durumunu kalıcı tutmalı.

**Pil tamamen bitince USB takmak kartı açmaya yetmez.** Kartın tamamı boost
çıkışından besleniyor; yonga kapanınca **SW1**'e (ESP32 modülünün üstündeki tek
düğme, üst kenarda) basmak gerekiyor. Kutuya girerken o düğme erişilebilir
kalmalı.

**Amfi, boştaki I2S pinlerini duyulur biçimde yükseltir.** NS4168'in enable
pini yok; I2S'i kurmayan bir derleme IO2/41/42'yi boşta bırakırsa amfi onların
QSPI ekran hatlarından kaptığı gürültüyü hoparlöre basar — sürekli bir cızırtı
duyulur. Dahası bu, ölçümü de bozar: cızırdayan amfi besleme düğümünü yüzlerce
milivolt aşağı çekiyor. Ekranı kullanıp sesi kullanmayan her test derlemesi o
üç pini `OUTPUT` + `LOW` sürmeli.

**Panel bataryada ~8,9 saat gidiyor** (3000 mAh, ekran sürekli açık). Koruma
devresi 3,04 V'ta kesiyor.

**GT911'in I2C adresi reset anında INT pininden belirlenir.** INT düşük →
`0x5D`, yüksek → `0x14`. Vendor `touch.h`'ı INT'i sürmez, adres rastgele
oturur. Kütüphanenin `init()`'i de hiçbir doğrulama yapmaz, sabit `0` döner.
Doğru bring-up ve iki adresi yoklayan hali `../sideband/firmware/src/touch.h`
içinde.

Bu kartla ilgili gerçek bir proje: `../sideband/` (oradaki `CLAUDE.md`'ye bak).
