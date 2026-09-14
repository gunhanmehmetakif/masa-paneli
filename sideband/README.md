# Sideband

Masaüstü müzik kumandası: JC4827W543 dokunmatik panel bilgisayarda çalan
şarkıyı gösterir ve kontrol eder.

Panelde sabit bir üst çubuk (saat, açık/koyu tema düğmesi) ve yana kaydırılan
üç sayfa var. Üst çubuğun solu sayfaya göre değişir: oynatma sayfasında durum
(`CALIYOR` / `DURAKLADI` / `BOSTA` / `BAGLI DEGIL`), diğer sayfalarda ise bir
şey çalıyorsa mini kumanda — geri / oynat-duraklat / ileri ve `1:47 / 4:12`.
Çalma konumu çubuğun altındaki ince çizgiye de düşer, yer kaplamadan.

| Sayfa | İçinde |
|---|---|
| **Çalan** | Kapak resmi, şarkı adı ve sanatçı, kaynak rozeti, sürüklenebilir ilerleme çubuğu, geri / oynat-duraklat / ileri, ses kaydırıcısı |
| **Sistem** | Saat ve tarih, ağ hızı, kulaklık pili, CPU ve RAM ölçerleri |
| **Cihazlar** | Ses çıkışı ve kaynak seçicileri, tam genişlikte |

Tema düğmesi sağ üstte: koyuda hilal, açıkta dolu daire. Seçim NVS'e yazılır,
yeniden başlatmayı ve firmware yüklemeyi aşar. Onun sağındaki menü düğmesi
hızlı erişim ızgarasını açar: her uygulama kendi logosuyla bir kutu, isim yok.
Kutuya basmak o uygulamayı PC'de başlatır.

Listeyi de logoları da panel değil köprü belirler — `bridge/sideband_bridge.py`
içindeki `APPS` tablosu. Yeni bir uygulama eklemek firmware yüklemeyi
gerektirmez.

| Parça | Yer | Ne yapar |
|---|---|---|
| Firmware | `firmware/` | Paneli sürer (ekran, dokunmatik, ses), köprüyle konuşur |
| Köprü | `bridge/` | Windows medya oturumunu okur, komutları uygular |

## Kurulum

Köprü Windows açılışında kendiliğinden başlar:

```
bridge\install_autostart.ps1            # kur
bridge\install_autostart.ps1 -Remove    # kaldır
```

Bu, Başlangıç klasörüne `pythonw.exe` ile açılan bir kısayol koyar — ekranda
hiçbir pencere görünmez, çıktı `bridge/bridge.log` dosyasına yazılır. Panel
sabit bir COM numarasına göre değil **USB VID'ine (Espressif `303A`)** göre
bulunur, yani Windows portu yeniden numaralandırsa da çalışır.

Elle çalıştırmak için `bridge\start_bridge.bat`, ya da:

```
python sideband_bridge.py --port COM11   # portu elle ver
python sideband_bridge.py --list         # portları listele
```

Aynı anda yalnızca bir köprü çalışır; ikinci kopya kendini kapatır.

Bağımlılıklar: `pip install -r bridge/requirements.txt`

Firmware yüklemek:

```
cd firmware
pio run -e JC4827W543 -t upload
```

Yükleme sırasında köprünün kapalı olması gerekir — portu o tutar.

## Protokol

Panel ile PC, USB CDC üzerinden satır bazlı JSON konuşur:

```
köprü -> panel   {"t":"np","title":...,"artist":...,"src":"YouTube Music",
                  "playing":true,"pos":107000,"dur":293000,"has":true,
                  "vol":42,"seek":true}
                 {"t":"art","i":0,"n":14,"d":"<base64>"}   kapak, parçalı
                 {"t":"art","n":0}                          kapak yok
                 {"t":"apps","d":["YouTube Music","KodBox Entegrasyon"]}
                 {"t":"icon","a":0,"i":0,"n":6,"d":"<base64>"}   menü logosu

panel -> köprü   {"c":"toggle"}  {"c":"next"}  {"c":"prev"}
                 {"c":"seek","ms":107000}      {"c":"vol","v":42}
                 {"c":"app","i":0}             menüden uygulama başlat
```

JSON olmayan satırlar firmware'in hata ayıklama çıktısıdır; köprü onları
`[panel] ...` diye kaydeder, protokol olarak yorumlamaz. Yani `Serial.println()`
kullanmaya devam edebilirsin — sorun ararken en işe yarayan şey bu.

Haberleşme `firmware/src/link.h` arkasında soyutlandı. Bugünkü taşıyıcı
`link_serial.cpp` (USB). WiFi'ye geçmek için aynı fonksiyonları uygulayan
ikinci bir dosya yazmak yeterli — `main.cpp` değişmez.

## Bu donanımda öğrenilenler

Hepsi ölçülerek bulundu, tahminle değil. Aynı tuzağa tekrar düşmemek için:

**Dokunmatik adresi.** GT911'in I2C adresi, reset bırakılırken INT pininin
seviyesiyle belirlenir: düşük → `0x5D`, yüksek → `0x14`. Vendor kodu INT'i
sürmediği için adres her açılışta rastgele oturuyor, yanlış gelince dokunmatik
sessizce ölüyordu (ekran çalışmaya devam ettiği için kafa karıştırıcı). Artık
reset dizisi INT'i açıkça sürüyor ve sonrasında iki adres de yoklanıyor.

**Seri alım tamponu.** `HWCDC::begin()` alım kuyruğunu 256 bayta kurar. Tek bir
kapak parçası 1 KB'ın üzerinde, yani veri sessizce düşüyordu. `begin()`
kuyruğu yalnızca daha önce kurulmamışsa ayarladığı için `link_begin()` onu
önceden 8 KB yapıyor. Köprü de parçaları 12 ms arayla gönderiyor.

**COM apartmanı.** pycaw'ın kullandığı `comtypes` COM'u STA olarak başlatır;
STA içinde WinRT'nin kapak akışını okuması sonsuza kadar bloke olur —
`asyncio` timeout'u bile ateşlenmez. `sys.coinit_flags = 0` (MTA) her şeyden
önce ayarlanmalı.

**Çalma konumu.** Chrome (dolayısıyla YouTube Music) `position` alanını
yalnızca durum değiştiğinde günceller; sorgulayınca hep aynı eski değeri verir.
Köprü `last_updated_time` damgasına bakıp aradan geçen süreyi kendisi ekler.

**Uygulama başlatmak pencereyi öne getirmez.** Zaten çalışan bir uygulamayı
yeniden başlatmak hiçbir şey açmaz — sadece çalışan kopyaya sinyal gider — ve
köprü arka plan süreci olduğu için Windows pencere öne almasına izin vermez.
`os.startfile` hatasız döner, uygulama çalışır, ekranda hiçbir şey olmaz.
`bridge/appfocus.py` başlatmadan sonra pencereyi bulup öne alır; tepsiye inmiş
bir uygulamanın penceresi simge durumunda değil **gizli** olduğu için
`SW_RESTORE` değil `SW_SHOW` gerekir.

**Uygulama logoları üç ayrı yerde durur.** Menüdeki her logo farklı bir
kaynaktan gelir ve `bridge/appicons.py` üçünü de dener: düz bir PNG/ICO dosyası
(Chrome'un web uygulaması için kısayolun yanına koyduğu `.ico`), Store paketinin
varlığı (`C:\Program Files\WindowsApps` **listelenemez** — normal kullanıcıya
kapalı; klasörü kayıt defterindeki `PackageRootFolder` verir, glob değil), ya da
`.exe` içine gömülü ikon kaynağı (`PrivateExtractIconsW`, çünkü `ExtractIconEx`
hep 32 px verir). Hepsi başarısızsa panel baş harfleri çizer.

> **Bilinen sorun:** KodBox Entegrasyon menüden başlatılınca geç açılıyor ve
> beyaz ekranda kalıyor; diğer iki uygulamada sorun yok. Ölçülen bulgular
> `CLAUDE.md` içindeki "AÇIK SORUN" bölümünde.

Elle seçilmiş logolar `bridge/icons/` altında durur ve **her şeyin önüne
geçer**; Windows'tan kazınan ikon yalnızca oraya dosya konmamışsa kullanılır.
Logolar panele **alfa kanalıyla** gider (RGB565 + 1 bayt), böylece kutunun
üstüne doğrudan bindirilir — arkasına plaka boyanmaz, kutu temanın rengini
korur. Kaynaktaki saydam kenar kırpılır, yoksa içinde bol boşluk olan bir logo
tam kenar bir logonun yanında yarı boyda görünür.

**Yazı tipi.** Panel LVGL'in Montserrat fontlarını kullanıyor: sadece ASCII.
Gerçek şarkı adlarında Türkçe harf, emoji, CJK oluyor. Köprü bunları ASCII'ye
katlıyor (`to_panel_text`), çünkü tam Unicode font onlarca megabayt tutar.

**Ses pinleri.** NS4168 I2S amfi: `IO42` BCLK, `IO2` LRCLK, `IO41` DIN. Amfinin
CTRL pini 1M ile beslemeye çekili, yani enable GPIO'su yok. Ton üretimi ayrı
bir task'ta (core 0) çalışır; LVGL callback'i içinde ses çalmak arayüzü
~175 ms dondurur.

**USB CDC.** Karttaki COM portu ESP32-S3'ün dahili USB Serial/JTAG'i (IO19/20),
CH340 değil. `platformio.ini` içinde `ARDUINO_USB_CDC_ON_BOOT=1` şart — olmazsa
`Serial` UART0'a (IO43/44) gider ve hiçbir yere bağlı olmadığı için ne log
görürsün ne de köprü çalışır.
