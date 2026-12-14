# Donanım notu: Guition JC4827W543 (ESP32-4827A043)

Üretici model kodu ESP32-4827A043. 4.3 inç 480x272 IPS (NV3041A, QSPI), GT911 kapasitif dokunmatik, NS4168 I2S ses amfisi, ESP32-S3-WROOM-1 N4R8 (4 MB flash, 8 MB OPI PSRAM), pil girişi ve şarj devresi.

Aşağıdakiler kartın pin tablosundan, şemasından ve bu projede yapılan ölçümlerden derlendi. Şemayla çeliştiği yerlerde ölçüm esas alındı.

## Pin haritası

| Pin | İşlev | Not |
|---|---|---|
| IO0 | BOOT / LCD_TE | strapping |
| IO1 | Arka aydınlatma | |
| IO2 | NS4168 LRCLK (WS) | |
| IO3 | GT911 INT | I2C adresini belirler, aşağıya bakın |
| IO4 | GT911 SCL | |
| IO5 | Pil gerilimi | ADC1_CH4 |
| IO8 | GT911 SDA | |
| IO10-13 | SD kart (CS, MISO, CLK, MOSI) | rezistif dokunmatikle ortak |
| IO17 / IO18 | UART1 TX / RX | |
| IO19 / IO20 | USB D+ / D- | dahili USB Serial/JTAG |
| IO21, 48, 40, 39 | LCD QSPI d0, d1, d2, d3 | |
| IO35-37 | kullanılamaz | OPI PSRAM'e ayrılmış |
| IO38 | GT911 RESET | |
| IO41 | NS4168 DIN | |
| IO42 | NS4168 BCLK | |
| IO43 / IO44 | UART0 TX / RX | konnektöre bağlı değil |
| IO45 | LCD CS | |
| IO47 | LCD CLK | |

Arduino_GFX kurulumu:

```cpp
Arduino_ESP32QSPI(45 /*cs*/, 47 /*sck*/, 21, 48, 40, 39);
Arduino_NV3041A(bus, GFX_NOT_DEFINED, 0, true /* IPS */);
```

## Bilinmesi gerekenler

- **COM portu CH340 değil**, ESP32-S3'ün dahili USB Serial/JTAG'i. PlatformIO'da `-D ARDUINO_USB_CDC_ON_BOOT=1` şart; yoksa `Serial` bağlı olmayan UART0'a gider ve hiçbir çıktı görünmez. Windows'ta port VID `303A` ile tanınır.
- **GT911 adresi** reset bırakılırken INT pininin seviyesiyle seçilir: düşük `0x5D`, yüksek `0x14`. INT sürülmezse adres rastgele oturur. `firmware/src/touch.h` INT'i sürer ve iki adresi de yoklar.
- **NS4168 amfinin enable pini yok**, beslemeyle birlikte açılır ve sol kanalı çalar. I2S'i kurmayan bir derleme IO2/41/42'yi boşta bırakırsa amfi ekran hatlarından kaptığı gürültüyü hoparlöre basar ve pil ölçümünü bozar. Sesi kullanmayan derlemeler bu üç pini `OUTPUT` + `LOW` sürmeli.

## Pil devresi (şemadan farklı olanlar)

| Şemada | Ölçülen | Yöntem |
|---|---|---|
| Bölücü 33K/100K, katsayı 1.33 | yaklaşık 160K/220K, katsayı 1.721 | multimetreyle iki noktada |
| Kaynak direnci 25K | 93-94K | iç pull-down ile çekip ölçerek |
| Fabrika ADC kalibrasyonu | yok | `esp_adc_cal_characterize()` varsayılan VREF döndürüyor |

- Katsayı bu karta özel; başka bir kartta kendi iki noktasıyla yeniden ölçülmeli (`battery_lab` ortamı bunun için). ADC1 kullanılmalı, ADC2 WiFi açıkken çalışmaz.
- **Şarj durumu doğrudan okunamaz:** şarj yongasının durum çıkışları ESP32'ye bağlı değil. Şarj, gerilimden çıkarılır (`firmware/src/battery.cpp`): bataryadayken gerilim 4.05 V'u geçmez ve hep düşer; 4.13 V üstü ya da sürekli yükseliş şarj demektir.
- Pil takılı değilken kablodayken IO5 şarj çıkışını (4.20 V) okur.
- Kabloyu çekmek kartı resetler (geçişte brownout). Uzun ölçüm yapan kod durumunu kalıcı tutmalı.
- Pil tamamen bitince USB takmak kartı açmaz; modülün üstündeki SW1 düğmesine basmak gerekir. Kasada bu düğme erişilebilir kalmalı.
- 3000 mAh pille ekran sürekli açıkken yaklaşık 8,9 saat; koruma devresi 3,04 V'ta keser. Ham ölçümler `firmware/measurements/` altında.
