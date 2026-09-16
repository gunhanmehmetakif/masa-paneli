# Sideband

JC4827W543 dokunmatik panel, bilgisayarda çalan müziği gösterir ve kontrol
eder. İki yarım: panelde çalışan firmware, PC'de çalışan köprü.

```
firmware/   ESP32-S3, PlatformIO + LVGL 8 + Arduino_GFX
bridge/     Python, Windows medya oturumu (SMTC) + pyserial
reference/  Vendor örnekleri (derlenmiyor, sadece bakmak için)
```

**Protokol ile taşıyıcı iki tarafta da ayrıdır.** Firmware'de
`link_proto.cpp` / `link_serial.cpp`, köprüde `link_proto.py` /
`link_serial.py` — aynı ayrım, aynı isimler. Protokol katmanı hiçbir portu
tanımaz; taşıyıcı da gönderdiği baytın anlamını bilmez. Yeni bir taşıyıcı
eklemek yalnızca dört şey sağlamak demek: `is_open`, `ensure_open`, `read`,
`write`. Protokolün ikinci bir kopyası çıkmadığı için taşıyıcılar arasında
sürüklenme de olamaz.

İki taşıyıcı (USB + WiFi) aynı firmware'de yaşar ve `link_mux.cpp` hangisinin
konuştuğuna karar verir. Köprüde aynısı: `link_mux.py`.

Kart dokümanları (şema, pin tablosu, kılavuz) `../JC4827W543/` altında —
oradaki `CLAUDE.md` doğrulanmış pin haritasını içerir.

## Firmware düzeni

`main.cpp` yalnızca açılış sırası. Geri kalan her şey kendi arayüzünün
arkasında; sıra önemli, çünkü link `Serial`'i açar ve tema widget'lardan önce
var olmalıdır (widget'lar kendi rengini değil temanın stilini taşır).

| Dosya | Ne |
|---|---|
| `link.h` | PC ile telin arayüzü — UI'ın gördüğü yüz |
| `link_proto.h/.cpp` | Protokolün kendisi: çerçeveleme, JSON, base64, parça birleştirme. Taşıyıcıyı bilmez |
| `link_carrier.h` | Bir taşıyıcının muxer'a sunduğu sözleşme |
| `link_serial.cpp` | USB CDC bayt pompası. Her zaman ayakta |
| `link_wifi.cpp` | WiFi bayt pompası: TCP sunucu + mDNS + UDP beacon |
| `link_mux.cpp` | Hangi taşıyıcının konuştuğuna karar verir. `link_begin/poll` burada |
| `wifi_store.h/.cpp` | Panelin girebileceği ağlar, NVS'te. En fazla 8 |
| `board.h/.cpp` | Ekran, dokunmatik, LVGL kurulumu |
| `audio.h/.cpp` | Butonların çıkardığı tık |
| `battery.h/.cpp` | Panelin kendi pili: IO5, ölçülmüş eğri, üst çubuktaki rozet |
| `battery_lab.cpp` | Ayrı env — pili ölçen tezgâh. Ürün derlemesine girmez |
| `theme.h/.cpp` | Bütün renkler; açık/koyu, NVS'e yazılır |
| `state.h/.cpp` | PC'nin durumu, view'ların okuduğu model |
| `ui*.cpp` | Ekran: üst çubuk + üç sayfa + uygulama menüsü |

Hızlı erişim menüsündeki uygulamaları **panel bilmez**: köprü `{"t":"apps",...}`
ile isimleri, `{"t":"icon",...}` ile logoları yollar; panel `{"c":"app","i":n}`
ile sadece indeks gönderir, neyin açılacağına köprüdeki `APPS` tablosu karar
verir. Menü kutularında isim değil logo görünür; logo gelmezse baş harfler. Yeni uygulama eklemek
firmware yüklemeyi gerektirmez. Kısayol yolları glob'lanır, çünkü Windows
Başlat menüsü klasörlerini yerelleştirir (`Chrome Uygulamaları` / `Chrome
Apps`); sabit isim yazmak bu yüzden kırılgan.

**Uygulamayı başlatmak pencereyi öne getirmez.** İki ayrı sebep üst üste
biner: zaten çalışan bir uygulamayı yeniden başlatmak hiçbir şey açmaz, sadece
çalışan kopyaya sinyal gider; üstüne köprü arka plan süreci olduğu için
Windows'un foreground kilidi pencere öne almasına izin vermez. Sonuç ekranda
hiçbir şey olmamasıdır — "düğme bozuk" gibi görünür, oysa `os.startfile`
hatasız döner ve süreç gerçekten çalışır.

`bridge/appfocus.py` bu yüzden başlatmadan sonra pencereyi kendisi arar ve öne
alır (`AttachThreadInput` ile foreground iş parçacığının kuyruğunu ödünç
alarak). İki ayrıntı ölçülerek bulundu:

- Tepsiye inen uygulamanın penceresi **simge durumunda değil, gizli** olur
  (`IsIconic` false, `IsWindowVisible` false). `SW_RESTORE` yetmez, `SW_SHOW`
  gerekir.
- Bir uygulamanın aynı başlıkta birkaç üst düzey penceresi olur (IME, bildirim
  yardımcıları, webview konağı). Bu yüzden ilk eşleşme değil, puanlama:
  başlık + exe eşleşmesi, sahibi olmayan pencere, görünür olan.

### AÇIK SORUN: KodBox Entegrasyon geç açılıyor ve beyaz kalıyor

Menüden başlatma YouTube Music ve WhatsApp'ta sorunsuz. KodBox'ta değil:
kullanıcı "geç açılıyor ve tam açılmıyor, beyaz ekranda kalıyor" diyor.
**Çözülmedi.** Boşa aynı yolları tekrar denememek için ölçülenler:

- Tepside dururken ana penceresi (`KodBox Entegrasyon` başlıklı) **gizli**
  kalır, süreç sayısı 4'tür (normal Electron dağılımı).
- `os.startfile` ile başlatınca — biz pencereye hiç dokunmadan — ~4.2 s sonra
  **%92 beyaz** bir pencere görünür ve öne gelir, ~6.9 s'de tekrar kaybolur.
  Süreç sayısı 4'e döner, yani tekil-kopya kilidi çalışıyor ve ikinci kopya
  çıkıyor. "Geç açılıyor + beyaz" tarifi bununla birebir örtüşüyor.
- `appfocus.raise_window()` ile mevcut gizli pencereyi öne almak **anında**
  çalışır (0.5 s'de görünür + önde) ama içerik yine boş beyaz kalır.
  `PrintWindow` yakalaması siyah başlık çubuğunu ve yazısını alıyor, sadece
  gövde boş — yani beyaz gerçek, yakalama hatası değil.
- Onarma denemeleri: `RedrawWindow`, 1 px boyut oynatma, `SW_MINIMIZE` +
  `SW_RESTORE` — hiçbiri gövdeyi boyatmadı.
- Uygulama, odağı kaybedince penceresini kendiliğinden tekrar gizliyor gibi
  görünüyor (ölçüm için odak alındığında birkaç kez gizlendi).

Sıradaki makul adım, zorlamayı bırakıp uygulamanın kendi gösterme yolunu
kullanmak: uygulama **zaten çalışıyorsa** ikinci kopya doğurmamak, penceresi
gizliyse `SW_SHOW` ile zorlamamak. Chromium gizli pencerede derleyiciyi
askıya alır; dışarıdan `ShowWindow` bunu geri getirmiyor olabilir.

Ölçüm araçları oturumda `scratchpad/win_capture.py` içindeydi (pencereyi
`PrintWindow` + `PW_RENDERFULLCONTENT` ile yakalayıp beyaz oranını sayar);
gerekirse yeniden yazılabilir.

Logo çıkarma `bridge/appicons.py` içinde, sırayla dener: önce `bridge/icons/`
altındaki elle seçilmiş PNG, sonra Store paketi varlığı, sonra `.exe` gömülü
ikonu. Logolar alfa kanalıyla taşınır (`LV_IMG_CF_TRUE_COLOR_ALPHA`, piksel
başına 3 bayt) ve kutuya doğrudan bindirilir; arkalarına plaka boyanmaz. İki tuzak ölçülerek bulundu:

- **`C:\Program Files\WindowsApps` listelenemez** (PermissionError), ama
  içindeki dosyalar okunabilir. Yani glob çalışmaz; paket klasörü kayıt
  defterindeki `...\AppModel\Repository\Packages\<paket>\PackageRootFolder`
  değerinden gelir. Bir paketin birden çok kaydı olur (mimari/kaynak bölmeleri),
  varlığı gerçekten içerene kadar bakmak gerekir.
- **64-bit'te her ctypes çağrısına `argtypes`/`restype` yazılmalı.** Handle'lar
  64-bit, ctypes varsayılanı C int; bildirmeden çağırınca sessizce kırpar. İlk
  denemede şansa çalıştı, ikinci handle'da `OverflowError` ile düştü.

Üst çubuğun solu iki kiplidir: oynatma sayfasında durum, diğerlerinde mini
kumanda. Kararı `transport_mode()` verir — sayfa 0 değilse **ve** köprü ayakta
**ve** bir oturum varsa kumanda. Üç butonun komutu `ui_cmd_*` içinde tek yerde;
iki çağıran da sonrasında modelden yeniden boyanır, gönderdiğinden değil.

**Renk hiçbir widget'ın içinde yazmaz.** Widget ya `theme.h`'daki paylaşılan
stillerden birini ekler, ya da renk canlı duruma bağlıysa (`sync_status`'taki
durum noktası gibi) `theme()`'den okur ve `theme_on_change()` ile kendini
kaydeder. Tema değişimi böylece bir özellik yazımı + tek `report` çağrısı;
widget ağacında gezinmek yok.

Seçim durumları da stille anlatılır: `LV_STATE_CHECKED` dolgu (ne çalıyor),
`LV_STATE_USER_1` çerçeve (kullanıcı neyi sabitledi). İkisi de temayı
kendiliğinden izler, elle boyanmaz.

## Batarya

Panelin kendi pili `battery.h` arkasında. `SysInfo.battery` ile karıştırma —
o, PC'nin bildirdiği **Bluetooth kulaklık** şarjı ve sistem sayfasında duruyor.

**Buradaki hiçbir sabit şemadan gelmiyor, hepsi ölçüldü.** Şema bölücüyü
33K/100K (katsayı 1.33) çiziyor; gerçekte dizili olan ~160K/220K, yani
**katsayı 1.721**. Ayrıntılı liste `../JC4827W543/CLAUDE.md`'de.

Yüzde bir formülden değil, **ölçülmüş deşarj eğrisinden** geliyor
(`measurements/run2-discharge.csv`): dolu pilden koruma kesimine 8 sa 53 dk,
ekran sürekli açık. Tablo gerilime değil **kalan süreye** göre kurulu — %50,
"yarı gerilim" değil "yarı süre" demek; kullanıcının umursadığı da bu.

Üç şey bilinmeden bu koda dokunma:

- **Katsayı bu karta özel.** Çipte fabrika ADC kalibrasyonu yok
  (`esp_adc_cal_characterize()` "DEFAULT VREF" dönüyor). Multimetre bütün
  zinciri uçtan uca kalibre ettiği için sapma kapanıyor, ama sadece bu ünitede.
- **Şarj durumu sensörden gelmiyor, çıkarsanıyor.** Yonganın statü bacağı
  ESP32'ye bağlı değil. Üç ipucu: 4,13 V üstü, USB host'un CDC'yi açık tutması,
  ve 10 dakikalık yükseliş eğilimi. Pencere neden 10 dakika: gerilim daha hızlı
  hareket etmiyor — 3,5 V'ta şarj 3 dakikada ~7 mV yükseliyor, deşarj düz
  bölgede ~4 mV düşüyor. İlk denemedeki 3 dakika / 14 mV ikisini de göremedi.
- **Şarjdayken yüzde iyimser okur.** Şarj akımı hücreyi iç direnci üzerinden
  yukarı itiyor, deşarj eğrisi ise o gerilimi daha dolu sayıyor. Rozet bu
  yüzden şimşek gösteriyor: sayıyı gizlemek yerine "bu sayı iyimser" demek.

Ölçüm tezgâhı ayrı bir env'de (`pio run -e battery_lab -t upload`): ekranda
adım adım sihirbaz, kayıt NVS'te, USB'ye takınca CSV seri porttan akıyor.
Kablo çekilince panel resetlendiği için kayıt kaldığı yerden devam eder.

## WiFi taşıyıcısı

`link_wifi.cpp` + `bridge/link_tcp.py`. **Panel TCP sunucu, köprü istemci** —
tersi değil, çünkü Windows bu ağı `Public` sayıyor ve dinleyen süreç güvenlik
duvarı sorusu çıkarıyor, dışarı bağlanan çıkarmıyor. Ayrıca her upload öncesi
durdurulan taraf köprü; yeniden bağlanma mantığı orada olmalı.

Adres keşfi üç katman: diskte hatırlanan son adres → mDNS (`_sideband._tcp`,
`python-zeroconf` kendi mDNS'ini konuşuyor, Bonjour gerekmiyor) → panelin 2
sn'de bir yolladığı UDP işaret paketi. Sonuncusu yedek değil sigorta:
multicast misafir ağlarında ve bazı mesh'lerde sessizce düşer.

**Tek firmware, iki taşıyıcı, seçim yok.** `link_mux.cpp` (ve aynası
`bridge/link_mux.py`) karar veriyor: WiFi üzerinde bağlı bir köprü varsa WiFi,
yoksa kablo. Ayrı bir WiFi sürümü yüklenmiyor, köprüye bayrak verilmiyor.

Panelin yaşadığı hikâye:

1. Açılış — en son bilinen ağlara bağlanmayı dene.
2. Girdiyse: köprü onu WiFi'de bulur, kablo sadece güç veriyor.
3. Giremediyse: ekranda **"Ag yok - USB kablosunu tak"**. Köprü USB'de gelir,
   PC'nin bildiği ağları yollar, panel birine girer.
4. Bundan sonra 1. adım tutar, kabloya bir daha gerek kalmaz.

Muxer her turda **tek** taşıyıcıdan okur. İki bayt akışını aynı satır
ayrıştırıcısına vermek, ikisinde de köprü olduğu an satırları iç içe geçirir
ve hata bozuk JSON gibi görünür — tasarım hatası gibi değil.

Bayraklar yalnızca hata ayıklama için:

```bash
sideband_bridge.py                      # WiFi ulaşılırsa WiFi, yoksa kablo
sideband_bridge.py --wifi               # WiFi'a sabitle
sideband_bridge.py --wifi 192.168.1.11  # keşfi atla, sabit adres
sideband_bridge.py --port COM11         # kabloya sabitle
```

**Router istemci yalıtımı TCP'yi öldürür, panel suçlu değildir.** Ölçüldü:
PC gateway'e ping ve TCP yapabiliyordu, LAN'daki hiçbir istemciye
yapamıyordu — panele de, başka bir cihaza da. Panelin UDP beacon'ı bu sırada
gelmeye devam ediyordu, çünkü yalıtım genelde broadcast'i geçirir. Teşhis
budur:

```powershell
Test-Connection 192.168.1.1   # gateway cevap veriyor
Test-Connection <baska-istemci>   # cevap yok  -> istemci yalıtımı
```

Router'da "AP Isolation" / "Client Isolation" / misafir ağı ayarına bak.
Köprü bu durumda kendiliğinden kabloya düşer; `AutoTransport` bunun için var.

## Provisioning

Kimlik bilgisi derlemede değil, **NVS'te** (`wifi_store.h`, `sideband-wifi`
ad alanı, en fazla 8 ağ). Köprü panel bağlanınca Windows'un kayıtlı ağlarını
`{"t":"wifi","d":[["SSID","parola"],...]}` ile yolluyor, panel yazıyor.

**Liste, emir değil.** Panel 2,4 GHz'de; hangi ağı gerçekten gördüğünü bilen
tek taraf o. Köprü aday sıralıyor (`bridge/wificreds.py`), panel `WiFiMulti`
ile seçiyor. Sıralamadaki kilit sezgi: PC `GUNHAN-6G`'deyse panelin istediği
`GUNHAN-2.4G` — aynı router'ın öbür bandı. Bant ekini atıp taban isimle
eşleştiriyor; bu olmadan doğru ağ ilk 8'e giremiyordu.

**Parola sadece kablodan geçer.** `push_wifi_candidates()` taşıyıcı `USB`
değilse hiçbir şey yollamaz: USB aynı odadaki iki makine arasında fiziksel
tel, LAN üzerindeki düz metin TCP değil. Sonucu açıkça söylemek gerekir —
WiFi'de çalışan bir panel, sonradan eklenen ağları ancak tekrar kabloya
takılınca öğrenir. Kablosuz provisioning'i şifreli BLE kanalı karşılayacak.

Parolalar `bridge.log`'a **yazılmaz**; kayda sadece ağ isimleri düşer.

## Komutlar

```bash
cd firmware && pio run -e JC4827W543              # derle
cd firmware && pio run -e JC4827W543 -t upload    # yükle
bridge/start_bridge.bat                            # köprüyü elle çalıştır
bridge/install_autostart.ps1                       # Windows açılışına ekle
```

**Yüklemeden önce köprüyü durdur** — COM11'i o tutar, yoksa upload
"port is busy / Erişim engellendi" ile düşer:

```powershell
Get-CimInstance Win32_Process -Filter "Name='python.exe' OR Name='pythonw.exe'" |
  Where-Object { $_.CommandLine -like '*sideband_bridge*' } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
```

Köprü normalde otomatik başlar (Başlangıç klasöründe `pythonw` kısayolu), yani
arka planda çalışıyor olabilir. Tek kopya koruması var; ikinci kopya kapanır.

Elle başlatırken **`--log bridge.log` vermeyi unutma.** Kayıt yalnızca bu
bayrakla açılır; `pythonw` ile bayraksız başlatırsan köprü sorunsuz çalışır ama
`bridge.log`'a tek satır düşmez ve panelin çıktısını göremezsin:

```powershell
Start-Process pythonw.exe -ArgumentList '"...\sideband_bridge.py"','--log','"...\bridge.log"'
```

## Hata ayıklama

Firmware'in `Serial.println()` çıktısı köprünün kaydına `[panel] ...` diye
düşer. **Bir şey çalışmıyorsa önce oraya bak:**

```bash
tail -30 bridge/bridge.log
grep "\[panel\]" bridge/bridge.log
```

Protokol satır bazlı JSON; JSON olmayan satırlar hata ayıklama metni sayılır ve
köprü onları yorumlamadan kaydeder. Yani panele istediğin kadar log ekleyebilir,
sonucunu PC'den okuyabilirsin. Bu projede birkaç arıza bu şekilde çözüldü.

Panel kendisi de durum bildiriyor: `art: tamam`, `art: kayip parca (...)`,
`touch: GT911 0x5D adresinde hazir`, `touch: takildi, yeniden baslatiliyor`,
`tema: koyu/acik`.

**Yerleşim kendini ölçüyor.** LVGL bir satırı sayfanın altından taşırır ve
ekranda bunu söyleyen hiçbir şey olmaz — içerik sessizce kırpılır. `ui.cpp`
içindeki `log_layout()` açılışta her sayfanın kullandığı yüksekliği basar:

```
[panel] ui: calan sayfasi 204/218 px
[panel] ui: sistem sayfasi 204/218 px
[panel] ui: cihazlar sayfasi 204/218 px
[panel] ui: ust cubuk kumanda 141 px, saat 392 px, sag kenar 461/468 px
```

Sonunda `TASIYOR` yazıyorsa sığmıyor. Yerleşimi her değiştirdiğinde buraya bak.

Rapor hem `ui_build()` içinde hem de köprü her bağlandığında basılır: panel
köprüden önce açıldığı için açılış kopyası genelde yere düşer, kayda ulaşan
ikincisidir.

## Bu donanımın tuzakları

Hepsi ölçülerek bulundu. Tekrar düşmeye değmez:

**GT911 adresi reset anında belirlenir.** INT pini düşükse `0x5D`, yüksekse
`0x14`. Vendor `touch.h`'ı INT'i sürmediği için adres rastgele oturuyor,
yanlış gelince dokunmatik sessizce ölüyordu — ekran çalışmaya devam ettiği için
"butonlar bozuldu" gibi görünür. `touch_bringup()` artık INT'i açıkça sürüyor
ve iki adresi de yokluyor. Dokunmatik I2C'de, ekran QSPI'de: biri ölürken
diğeri çalışır.

**USB CDC alım tamponu 256 bayt.** `HWCDC::begin()` öyle kurar. 1 KB'lık kapak
parçaları sessizce düşüyordu. `begin()` tamponu yalnızca daha önce
kurulmamışsa ayarladığı için `link_begin()` onu önceden 8 KB yapar. Toplu veri
göndereceksen köprü tarafında da parçaları aralıklı yolla.

**COM apartmanı (Python).** pycaw'ın `comtypes`'ı COM'u STA başlatır; STA
içinde WinRT'nin kapak akışını okuması **sonsuza kadar** bloke olur —
`asyncio.wait_for` timeout'u bile ateşlenmez, çünkü kilit event loop'un
dışındadır. `sys.coinit_flags = 0` her importtan önce ayarlı olmalı.

**Chrome çalma konumunu güncellemez.** YouTube Music dahil; `position` alanı
durum değişene kadar donuk kalır. Köprü `last_updated_time` damgasına bakıp
farkı kendisi ekler. Panel de kareler arasında yerel olarak ilerletir.

**Panel fontu sadece ASCII.** LVGL Montserrat. Şarkı adlarında Türkçe harf,
emoji, CJK bol; köprü `to_panel_text()` ile ASCII'ye katlar. Tam Unicode font
onlarca MB tutar, çözüm o değil.

**`ARDUINO_USB_CDC_ON_BOOT=1` şart.** Karttaki COM portu ESP32-S3'ün dahili USB
Serial/JTAG'i (IO19/20), CH340 değil. Bu flag olmadan `Serial` UART0'a
(IO43/44) gider; o pinler hiçbir yere bağlı değil, ne log görürsün ne köprü
çalışır. Semptom: ROM bootloader mesajları gelir, uygulama çıktısı hiç gelmez.

**Amfi, boştaki I2S pinlerini duyulur biçimde yükseltir.** NS4168'in enable
pini yok. Ekranı kullanıp `audio.cpp`'yi dışarıda bırakan bir test derlemesi
IO2/41/42'yi boşta bırakırsa, amfi o pinlerin QSPI ekran hatlarından kaptığı
gürültüyü hoparlöre basar — sürekli bir cızırtı duyulur. Dahası ölçümü de
bozar: cızırdayan amfi besleme düğümünü yüzlerce milivolt aşağı çekiyor ve
batarya kalibrasyonu ilk denemede bu yüzden yanlış çıktı. Sesi kullanmayan
her derleme o üç pini `OUTPUT` + `LOW` sürmeli.

**Ses arayüzü kilitler.** I2S'e blocking yazmak ton + sessizlik temizliğiyle
~175 ms sürer. LVGL callback'i içinde çalarsan her dokunuşta ekran donar. Ton
üretimi core 0'da ayrı task'ta, callback sadece kuyruğa atar.

## Çalışma notları

- Pin numarası veya donanım davranışı hakkında tahmin yürütme; `../JC4827W543/`
  altındaki şema ve pin tablosu kesin kaynak.
- Bir düzeltmenin işe yaradığını iddia etmeden önce derle/yükle ve kaydından
  doğrula. Bu projede "mantıken doğru" olan birkaç şey donanımda yanlış çıktı.
- LVGL widget'ları yalnızca `loop()`'un çalıştığı thread'den güncellenmeli.
  `link_poll()` callback'leri de o thread'de çalışır, oradan güvenli.
- Kaydırıcılarda `LV_EVENT_RELEASED` yanında `LV_EVENT_PRESS_LOST` de
  dinlenmeli; LVGL basışı iptal ettiğinde RELEASED göndermez ve sürükleme
  bayrağı kalıcı takılı kalır.
- Proje git'te: `github.com/gunhanmehmetakif/JC4827W543` (private). Bir
  düzeltmeyi yüklemeden önce commit'le; çöken firmware yüklemeyi kilitler ve
  geri dönecek bir yer olması gerekir.
