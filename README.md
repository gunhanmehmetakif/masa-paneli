# Masa Paneli

Masaya konan 4.3 inçlik dokunmatik ekran: bilgisayarda çalan şarkıyı gösterir ve yönetir, sistem durumunu izler, uygulamaları tek dokunuşla açar.

**Guition JC4827W543** (ESP32-4827A043, 4.3 inç ESP32-S3 dokunmatik ekran kartı) için açık kaynak firmware ve Windows köprüsü.

![ESP32-S3](https://img.shields.io/badge/ESP32--S3-000000?logo=espressif&logoColor=white)
![PlatformIO](https://img.shields.io/badge/PlatformIO-F5822A?logo=platformio&logoColor=white)
![LVGL](https://img.shields.io/badge/LVGL-8.4-343839)
![Python](https://img.shields.io/badge/Python-3-3776AB?logo=python&logoColor=white)
![Windows](https://img.shields.io/badge/Windows-0078D6?logo=windows&logoColor=white)
![Lisans](https://img.shields.io/badge/Lisans-MIT-green)

![Masa Paneli: JC4827W543 üzerinde çalan, sistem ve cihaz sayfaları](docs/vitrin/kapak.png)

## Ne işe yarar

Bilgisayarda müzik çalarken pencere değiştirmeden şarkıyı geçmek, sesi kısmak ya da kulaklığa geçmek için klavyenin yanına konan küçük bir ekran. Panel kapak resmini, şarkıyı ve kalan süreyi gösterir; dokunarak oynatma, ileri-geri sarma ve ses ayarı yapılır. Yana kaydırınca sistem sayfası (saat, ağ hızı, kulaklık pili, CPU ve RAM) ve cihaz sayfası (ses çıkışı ve kaynak seçimi) gelir. Sağ üstteki menüden sık kullanılan uygulamalar bilgisayarda açılır.

Panel bilgisayara USB kablosuyla ya da WiFi üzerinden bağlanır. Bilgisayardaki küçük bir Python köprüsü Windows'un medya oturumunu okur ve panelden gelen komutları uygular.

<p align="center">
  <img src="docs/vitrin/akis.gif" alt="Sayfalar arasında geçiş ve uygulama menüsü" width="800">
</p>

## Özellikler

- **Çalan şarkı:** Kapak resmi, şarkı adı, sanatçı, kaynak rozeti (YouTube Music, Spotify, tarayıcı). Konum çubuğu sürüklenerek ileri-geri sarılır.
- **Kumanda:** Geri, oynat/duraklat, ileri ve ses kaydırıcısı. Komut gönderilir gönderilmez ekran güncellenir, bilgisayardan gelen bir sonraki durumla düzeltilir.
- **Her sayfada kumanda:** Başka bir sayfadayken üst çubuk küçük bir kumandaya döner; çalma konumu çubuğun altındaki ince çizgide akar.
- **Sistem sayfası:** Saat ve tarih, ağ hızı, Bluetooth kulaklığın pili, CPU ve RAM kullanımı.
- **Cihaz sayfası:** Windows'un ses çıkışını (hoparlör/kulaklık) panelden değiştirme; birden fazla şey çalıyorsa hangi kaynağın izleneceğini seçme ya da "Oto" bırakma.
- **Uygulama menüsü:** Her uygulama kendi logosuyla bir kutu. Dokununca uygulama bilgisayarda açılır ve öne gelir. Liste ve logolar köprüde tanımlı; yeni uygulama eklemek firmware yüklemeyi gerektirmez.
- **Açık ve koyu tema:** Sağ üstteki düğmeyle değişir, seçim kalıcıdır.
- **Panel pili:** Üst çubukta panelin kendi pil yüzdesi ve şarj animasyonu. Yüzde, ölçülerek çıkarılmış deşarj eğrisinden hesaplanır.
- **İki bağlantı yolu:** USB kablosu ya da WiFi. Köprü paneli USB'de Espressif VID'iyle, WiFi'de mDNS ile kendisi bulur. WiFi şifresi kabloyla bir kez panele aktarılır, panelin hafızasında kalır.

## Arayüz

Ekranlar gerçek firmware arayüzünden alındı: arayüz kodu bilgisayarda derlenip sahte veriyle çizildi. Kapak resmi ve şarkı bilgisi örnektir.

<p align="center">
  <img src="docs/vitrin/tema.png" alt="Koyu ve açık tema" width="820">
</p>

| Çalan | Sistem | Cihazlar | Menü |
|---|---|---|---|
| ![Çalan](docs/screenshots/1-calan-koyu.png) | ![Sistem](docs/screenshots/2-sistem-koyu.png) | ![Cihazlar](docs/screenshots/3-cihazlar-koyu.png) | ![Menü](docs/screenshots/4-menu-koyu.png) |
| ![Çalan, açık](docs/screenshots/1-calan-acik.png) | ![Sistem, açık](docs/screenshots/2-sistem-acik.png) | ![Cihazlar, açık](docs/screenshots/3-cihazlar-acik.png) | ![Menü, açık](docs/screenshots/4-menu-acik.png) |

## İlk sürüm

Panelin ilk çalışan hali, mağazadaki tezgâhta: dizüstünde YouTube Music çalıyor, panel şarkıyı ve kapağı gösteriyor, dokununca duraklatıp geçiyor. Arayüz o zaman mavi temalıydı, köşede FPS sayacı duruyordu; sonra yukarıdaki haline geldi.

<p align="center">
  <a href="docs/vitrin/ilk-surum.mp4"><img src="docs/vitrin/ilk-surum.gif" alt="JC4827W543 ilk sürüm: panel bilgisayarda çalan şarkıyı gösteriyor ve duraklatıyor" width="360"></a>
  <br>
  <sub>Sesli tam video (25 sn): <a href="docs/vitrin/ilk-surum.mp4">ilk-surum.mp4</a></sub>
</p>

## Donanım

Kart Guition JC4827W543. Bu kartla uğraşan biri için en işe yarar kısım muhtemelen [`docs/donanim.md`](docs/donanim.md): ölçülerek doğrulanmış pin haritası, GT911 dokunmatik adres tuzağı, USB CDC ayarı ve şemada yanlış verilen pil bölücüsü.

- **Ekran kartı:** Guition JC4827W543 (ESP32-S3, 4 MB flash, 8 MB PSRAM, 480x272 IPS NV3041A, GT911 kapasitif dokunmatik, NS4168 ses amfisi, pil girişi).
- **Pil:** 3.7 V Li-ion (denemede 3000 mAh, ekran sürekli açıkken yaklaşık 9 saat).
- **Hoparlör:** 8 ohm 1 W, düğme sesleri için.

Kartın ölçülerek doğrulanmış pin haritası ve şemada yanlış olan yerler [`docs/donanim.md`](docs/donanim.md) dosyasında. Kartın üretici dokümanları (şema, veri sayfaları, örnekler) üreticinin dağıttığı pakette.

## Teknolojiler

- **Firmware:** C++, Arduino çatısı, PlatformIO, LVGL 8.4, Arduino_GFX
- **Köprü:** Python 3, Windows medya oturumu (WinRT), pycaw (ses ve cihazlar), psutil, pyserial, zeroconf, Pillow
- **Protokol:** Satır satır JSON; USB CDC seri ya da TCP üzerinden

## Kurulum

### Köprü (Windows)

```
pip install -r bridge/requirements.txt
python bridge/sideband_bridge.py --list      # portları listele, panel işaretlenir
python bridge/sideband_bridge.py             # paneli kendisi bulur (USB ya da WiFi)
python bridge/sideband_bridge.py --port COM11
python bridge/sideband_bridge.py --wifi      # yalnız WiFi
```

Windows açılışında görünmeden başlaması için:

```
bridge\install_autostart.ps1            # kur
bridge\install_autostart.ps1 -Remove    # kaldır
```

Kısayol `pythonw.exe` ile açılır, çıktı `bridge/bridge.log` dosyasına yazılır. Aynı anda yalnız bir köprü çalışır.

### Firmware

```
cd firmware
pio run -e JC4827W543 -t upload
```

Yükleme sırasında köprü kapalı olmalı, portu o tutar. WiFi şifresi derlemeye girmez: panel USB'ye takılıyken köprü Windows'ta kayıtlı ağları panele gönderir, panel kendi taramasında bulduğu ağa bağlanır.

`platformio.ini` içinde ürün dışında donanım denemeleri için ayrı ortamlar var: `audio_test`, `serial_audio_test`, `clip_test` (ses), `battery_test`, `battery_lab` (pil bölücüsünün ölçümü ve kalibrasyonu).

## Protokol

Panel ile köprü satır satır JSON konuşur. JSON olmayan satırlar hata ayıklama çıktısı sayılır ve yalnız kayda geçer.

```
köprü -> panel   {"t":"np","title":...,"artist":...,"src":"YouTube Music",
                  "playing":true,"pos":107000,"dur":293000,"has":true,"vol":42,"seek":true}
                 {"t":"art","i":0,"n":24,"d":"<base64>"}     kapak, 96x96 RGB565, parçalı
                 {"t":"sys","clk":"14:32","date":"14 Aralik Pazartesi","cpu":23,"ram":58,...}
                 {"t":"outs","a":1,"d":["Hoparlor","Kulaklik"]}
                 {"t":"srcs","a":0,"lock":-1,"d":["YouTube Music","Chrome"]}
                 {"t":"apps","d":[...]}  {"t":"icon","a":0,"i":0,"n":6,"d":"<base64>"}

panel -> köprü   {"c":"toggle"} {"c":"next"} {"c":"prev"}
                 {"c":"seek","ms":107000} {"c":"vol","v":42}
                 {"c":"out","i":1} {"c":"src","i":-1} {"c":"app","i":0}
```

Bağlantı `firmware/src/link.h` arkasında soyutlandı: protokol bir yerde, taşıyıcılar (USB seri, WiFi) ayrı dosyalarda. Arayüz bağlantıyı hiç görmez, `state.h` modelini okur.

## Yolda öğrenilenler

- **Dokunmatik adresi:** GT911'in I2C adresi reset anında INT pininin seviyesiyle belirleniyor. Üreticinin örnek kodu INT'i sürmediği için adres her açılışta rastgele oturuyor, dokunmatik sessizce ölüyordu. Reset dizisi artık INT'i sürüyor ve iki adresi de yokluyor.
- **Seri tampon:** USB CDC alım kuyruğu varsayılan 256 bayt; tek bir kapak parçası 1 KB'tan büyük. Kuyruk açılıştan önce 8 KB'a çıkarıldı.
- **Çalma konumu:** Chrome (dolayısıyla YouTube Music) konumu yalnız durum değişince güncelliyor. Köprü son güncelleme zamanından geçen süreyi kendisi ekliyor, panel de iki mesaj arasında konumu kendisi yürütüyor.
- **Pencereyi öne getirme:** Arka plan sürecinden başlatılan uygulama zaten açıksa Windows onu öne getirmiyor. Köprü başlattıktan sonra pencereyi bulup gösteriyor; tepsideki uygulamanın penceresi simge durumunda değil gizli olduğu için `SW_SHOW` gerekiyor.
- **Türkçe karakter:** LVGL'in Montserrat fontu yalnız ASCII içeriyor. Köprü şarkı adlarını ASCII'ye katlıyor; tam Unicode font 4 MB flaşa sığmıyor.
- **Pil ölçümü:** Şemadaki bölücü değerleri gerçek kartla tutmuyordu. Gerilim bölücüsü multimetreyle iki noktada ölçüldü, deşarj eğrisi iki tam boşaltmayla çıkarıldı (`firmware/measurements/`).

## Proje yapısı

```
firmware/            ESP32-S3 firmware (PlatformIO)
  src/main.cpp       açılış sırası
  src/link*.cpp      protokol ve taşıyıcılar (USB, WiFi)
  src/state.cpp      bilgisayarın durumu, arayüzün okuduğu model
  src/ui*.cpp        sayfalar, üst çubuk, menü
  src/theme.cpp      açık ve koyu renk paleti
  src/battery.cpp    panel pili
  measurements/      pil deşarj ölçümleri
bridge/              Windows köprüsü (Python)
  sideband_bridge.py medya oturumu, ses, sistem bilgisi, uygulama başlatma
  icons/             menü logoları
docs/                donanım notu, ekran görüntüleri
```

Kodda projenin ilk çalışma adı olan "Sideband" geçer.

## Lisans

[MIT](LICENSE). Menüdeki uygulama logoları sahiplerine aittir ve yalnız örnek olarak durur.
