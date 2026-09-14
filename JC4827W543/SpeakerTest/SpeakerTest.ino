/******************************************************************************
 *  JC4827W543  -  Hoparlor / I2S Amfi Test           (ESP32-S3-WROOM-1)
 *
 *  Kart uzerindeki ses devresi (semadan dogrulandi, ESP32-4827A043 v0.2):
 *      U4  = NS4168   I2S girisli, D sinifi mono amfi, BTL (diferansiyel) cikis
 *      IO41 --R20(0R)--> DIN    (I2S DATA OUT)
 *      IO2  --R21(0R)--> LRCLK  (WS / word select)
 *      IO42 --R22(0R)--> BCLK   (bit clock)
 *      CTRL --R23(1M)--> VOUT-BAT   => amfi surekli AKTIF, enable GPIO'su YOK
 *      VOP/VON --> L4/L5 LC filtre --> P7 (JST 1.25mm 2 pin) --> HOPARLOR
 *
 *  Hoparlor : LS-2415  (24 x 15 mm, tipik 8 ohm / 1 W)
 *  MCLK     : GEREKMEZ. NS4168 harici master clock istemez.
 *  Kanal    : NS4168 mono'dur ve SOL kanali kullanir. Asagidaki kod her iki
 *             kanala da ayni ornegi yazar; boylece MAX98357A gibi muadil
 *             amfilerin takili oldugu revizyonlarda da sorunsuz calisir.
 *
 *  Arduino IDE ayarlari:
 *      Board           : ESP32S3 Dev Module
 *      Flash Size      : 4MB (32Mb)
 *      PSRAM           : OPI PSRAM
 *      USB CDC On Boot : Enabled      <-- Serial cikti icin sart
 *      Upload Speed    : 921600
 *
 *  Serial Monitor : 115200 baud
 ******************************************************************************/

#include <Arduino.h>
#include <math.h>

/* ----------------------------- PIN TANIMLARI ----------------------------- */
#define PIN_I2S_BCLK    42      // SPECK_BCLK
#define PIN_I2S_LRCLK    2      // SPECK_LRCLK  (WS)
#define PIN_I2S_DOUT    41      // SPECK_DIN    (amfiye giden veri)

/* ----------------------------- SES AYARLARI ------------------------------ */
#define SAMPLE_RATE     44100u  // Hz
#define BLOCK_FRAMES      256   // her yazimda uretilecek stereo cerceve sayisi
#define FADE_MS             6   // "pop" sesini engelleyen giris/cikis rampasi

static float gGain = 0.40f;     // 0.0 - 1.0 arasi ana ses seviyesi.
                                // Kucuk hoparlor 0.6 ustunde bozulmaya baslar.

/* ---------------------- CEKIRDEK SURUMUNE GORE I2S ----------------------- */
/* Arduino-ESP32 3.x -> ESP_I2S kutuphanesi                                  */
/* Arduino-ESP32 2.x -> eski driver/i2s.h surucusu                           */
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  #define USE_ESP_I2S 1
  #include <ESP_I2S.h>
  static I2SClass i2s;
#else
  #define USE_ESP_I2S 0
  #include <driver/i2s.h>
  #define I2S_PORT I2S_NUM_0
#endif

static int16_t sBuf[BLOCK_FRAMES * 2];   // stereo interleaved: L,R,L,R...

/* -------------------------- I2S BASLATMA / YAZMA ------------------------- */
static bool audioBegin()
{
#if USE_ESP_I2S
  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_LRCLK, PIN_I2S_DOUT, -1, -1);
  return i2s.begin(I2S_MODE_STD, SAMPLE_RATE,
                   I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
#else
  i2s_config_t cfg = {
    .mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
    .sample_rate          = SAMPLE_RATE,
    .bits_per_sample      = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count        = 8,
    .dma_buf_len          = BLOCK_FRAMES,
    .use_apll             = false,
    .tx_desc_auto_clear   = true,
    .fixed_mclk           = 0
  };
  i2s_pin_config_t pins = {
    .mck_io_num   = I2S_PIN_NO_CHANGE,
    .bck_io_num   = PIN_I2S_BCLK,
    .ws_io_num    = PIN_I2S_LRCLK,
    .data_out_num = PIN_I2S_DOUT,
    .data_in_num  = I2S_PIN_NO_CHANGE
  };
  if (i2s_driver_install(I2S_PORT, &cfg, 0, NULL) != ESP_OK) return false;
  if (i2s_set_pin(I2S_PORT, &pins) != ESP_OK)                return false;
  i2s_zero_dma_buffer(I2S_PORT);
  return true;
#endif
}

/* Bir bloku amfiye gonderir. DMA dolu ise bloklar; zamanlama kendiliginden
   dogru olur, ayrica delay() koymaya gerek kalmaz. */
static void audioWriteBlock(size_t frames)
{
  const size_t bytes = frames * 2 * sizeof(int16_t);
#if USE_ESP_I2S
  i2s.write((uint8_t *)sBuf, bytes);
#else
  size_t written = 0;
  i2s_write(I2S_PORT, (const char *)sBuf, bytes, &written, portMAX_DELAY);
#endif
}

/* -------------------------------- SESSIZLIK ------------------------------ */
static void playSilence(uint32_t ms)
{
  memset(sBuf, 0, sizeof(sBuf));
  uint32_t total = (uint32_t)((uint64_t)SAMPLE_RATE * ms / 1000u);
  while (total) {
    size_t n = (total > BLOCK_FRAMES) ? BLOCK_FRAMES : total;
    audioWriteBlock(n);
    total -= n;
  }
}

/* Toplam N ornekten i. ornegin zarf kazanci: basi ve sonu yumusatir */
static inline float envelope(uint32_t i, uint32_t total, uint32_t fade)
{
  if (fade == 0 || total < 2 * fade) return 1.0f;
  if (i < fade)          return (float)i / (float)fade;
  if (i >= total - fade) return (float)(total - i) / (float)fade;
  return 1.0f;
}

/* ------------------------------- SABIT TON ------------------------------- */
/* left/right : ilgili kanala yaz. NS4168 sadece SOL kanali dinler.          */
static void playTone(float freq, uint32_t ms, float amp,
                     bool left = true, bool right = true)
{
  const uint32_t total = (uint32_t)((uint64_t)SAMPLE_RATE * ms / 1000u);
  const uint32_t fade  = (uint32_t)((uint64_t)SAMPLE_RATE * FADE_MS / 1000u);
  const float    step  = 2.0f * (float)M_PI * freq / (float)SAMPLE_RATE;

  float    phase = 0.0f;
  uint32_t i     = 0;

  while (i < total) {
    size_t n = ((total - i) > BLOCK_FRAMES) ? BLOCK_FRAMES : (size_t)(total - i);
    for (size_t k = 0; k < n; k++, i++) {
      float   g = amp * gGain * envelope(i, total, fade);
      int16_t s = (int16_t)(sinf(phase) * g * 32767.0f);
      phase += step;
      if (phase > 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
      sBuf[2 * k]     = left  ? s : 0;
      sBuf[2 * k + 1] = right ? s : 0;
    }
    audioWriteBlock(n);
  }
}

/* --------------------------- LOGARITMIK SUPURME -------------------------- */
/* Hoparlorun hangi frekanslarda cizirdadigini / rezonans yaptigini gosterir */
static void playSweep(float f0, float f1, uint32_t ms, float amp)
{
  const uint32_t total = (uint32_t)((uint64_t)SAMPLE_RATE * ms / 1000u);
  const uint32_t fade  = (uint32_t)((uint64_t)SAMPLE_RATE * 20 / 1000u);
  const float    ratio = logf(f1 / f0);

  float    phase = 0.0f;
  uint32_t i     = 0;

  while (i < total) {
    size_t n = ((total - i) > BLOCK_FRAMES) ? BLOCK_FRAMES : (size_t)(total - i);
    for (size_t k = 0; k < n; k++, i++) {
      float   f = f0 * expf(ratio * (float)i / (float)total);
      float   g = amp * gGain * envelope(i, total, fade);
      int16_t s = (int16_t)(sinf(phase) * g * 32767.0f);
      phase += 2.0f * (float)M_PI * f / (float)SAMPLE_RATE;
      if (phase > 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
      sBuf[2 * k] = sBuf[2 * k + 1] = s;
    }
    audioWriteBlock(n);
  }
}

/* --------------------------- SES SEVIYESI RAMPASI ------------------------ */
/* 1 kHz ton, %0 -> %100. Nerede bozulmaya basladigini kulakla tespit et.    */
static void playVolumeRamp(float freq, uint32_t ms)
{
  const uint32_t total = (uint32_t)((uint64_t)SAMPLE_RATE * ms / 1000u);
  const float    step  = 2.0f * (float)M_PI * freq / (float)SAMPLE_RATE;

  float    phase = 0.0f;
  uint32_t i     = 0;

  while (i < total) {
    size_t n = ((total - i) > BLOCK_FRAMES) ? BLOCK_FRAMES : (size_t)(total - i);
    for (size_t k = 0; k < n; k++, i++) {
      float   g = (float)i / (float)total;   // gGain'den bagimsiz, tam skala
      int16_t s = (int16_t)(sinf(phase) * g * 32767.0f);
      phase += step;
      if (phase > 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
      sBuf[2 * k] = sBuf[2 * k + 1] = s;
    }
    audioWriteBlock(n);
  }
}

/* ------------------------------ BEYAZ GURULTU ---------------------------- */
static void playNoise(uint32_t ms, float amp)
{
  const uint32_t total = (uint32_t)((uint64_t)SAMPLE_RATE * ms / 1000u);
  const uint32_t fade  = (uint32_t)((uint64_t)SAMPLE_RATE * FADE_MS / 1000u);
  uint32_t rnd = 0x12345678u;
  uint32_t i   = 0;

  while (i < total) {
    size_t n = ((total - i) > BLOCK_FRAMES) ? BLOCK_FRAMES : (size_t)(total - i);
    for (size_t k = 0; k < n; k++, i++) {
      rnd = rnd * 1664525u + 1013904223u;
      float   g = amp * gGain * envelope(i, total, fade);
      int16_t s = (int16_t)((float)(int16_t)(rnd >> 16) * g);
      sBuf[2 * k] = sBuf[2 * k + 1] = s;
    }
    audioWriteBlock(n);
  }
}

/* --------------------------------- MELODI -------------------------------- */
#define NOTE_C4  262
#define NOTE_E4  330
#define NOTE_G4  392
#define NOTE_C5  523
#define NOTE_D5  587
#define NOTE_E5  659
#define NOTE_G5  784

static void playMelody()
{
  struct Note { uint16_t freq; uint16_t ms; };
  static const Note tune[] = {
    { NOTE_C4, 150 }, { NOTE_E4, 150 }, { NOTE_G4, 150 }, { NOTE_C5, 300 },
    { NOTE_G4, 150 }, { NOTE_C5, 450 },
    { 0,       120 },
    { NOTE_E5, 150 }, { NOTE_D5, 150 }, { NOTE_C5, 150 }, { NOTE_G5, 400 },
  };
  for (size_t i = 0; i < sizeof(tune) / sizeof(tune[0]); i++) {
    if (tune[i].freq) playTone((float)tune[i].freq, tune[i].ms, 0.8f);
    else              playSilence(tune[i].ms);
    playSilence(25);
  }
}

/* --------------------------- ARAYUZ BIP SESLERI -------------------------- */
static void beepShort() { playTone(2000, 60, 0.8f); }
static void beepOk()    { playTone(1200, 90, 0.8f); playTone(1800, 140, 0.8f); }
static void beepError() { playTone(400, 180, 0.9f); playSilence(60);
                          playTone(400, 180, 0.9f); }

/* ------------------------------- TEST ADIMLARI --------------------------- */
static void test1_Click()
{
  Serial.println(F("[1] Baslangic klik testi -> tek kisa bip duymalisin"));
  beepShort();
  playSilence(400);
}

static void test2_VolumeRamp()
{
  Serial.println(F("[2] Ses rampasi: 1 kHz, %0 -> %100 (4 sn)"));
  Serial.println(F("    Sesin BOZULMAYA basladigi noktayi not al."));
  playVolumeRamp(1000.0f, 4000);
  playSilence(400);
}

static void test3_Sweep()
{
  Serial.println(F("[3] Frekans supurmesi: 100 Hz -> 10 kHz (6 sn)"));
  Serial.println(F("    Cizirti/titresim varsa hoparlor gevsek ya da kasaya degiyor."));
  playSweep(100.0f, 10000.0f, 6000, 0.9f);
  playSilence(400);
}

static void test4_FixedTones()
{
  static const uint16_t freqs[] = { 220, 440, 880, 1000, 2000, 4000, 8000 };
  Serial.println(F("[4] Sabit tonlar (her biri 500 ms)"));
  for (size_t i = 0; i < sizeof(freqs) / sizeof(freqs[0]); i++) {
    Serial.printf("    %5u Hz\n", freqs[i]);
    playTone((float)freqs[i], 500, 0.9f);
    playSilence(120);
  }
  playSilence(300);
}

static void test5_Channels()
{
  Serial.println(F("[5] Kanal testi"));
  Serial.println(F("    SOL kanal (NS4168 bunu calmali)..."));
  playTone(880, 800, 0.9f, true, false);
  playSilence(500);
  Serial.println(F("    SAG kanal (NS4168'de SESSIZ olmasi normaldir)..."));
  playTone(880, 800, 0.9f, false, true);
  playSilence(500);
  Serial.println(F("    Iki kanal birlikte..."));
  playTone(880, 800, 0.9f, true, true);
  playSilence(400);
}

static void test6_Noise()
{
  Serial.println(F("[6] Beyaz gurultu (1.5 sn) -> genis bantli 'sss' sesi"));
  playNoise(1500, 0.7f);
  playSilence(400);
}

static void test7_Melody()
{
  Serial.println(F("[7] Melodi testi"));
  playMelody();
  playSilence(400);
}

static void test8_Beeps()
{
  Serial.println(F("[8] Arayuz bip sesleri: kisa / onay / hata"));
  beepShort();  playSilence(350);
  beepOk();     playSilence(350);
  beepError();  playSilence(400);
}

static void runAllTests()
{
  Serial.println(F("\n===== TUM TESTLER BASLIYOR ====="));
  test1_Click();
  test2_VolumeRamp();
  test3_Sweep();
  test4_FixedTones();
  test5_Channels();
  test6_Noise();
  test7_Melody();
  test8_Beeps();
  Serial.println(F("===== TESTLER BITTI =====\n"));
}

static void printMenu()
{
  Serial.println(F("---------------------------------------------"));
  Serial.println(F(" JC4827W543 Hoparlor Testi (NS4168 / LS-2415)"));
  Serial.printf("  BCLK=IO%d  LRCLK=IO%d  DIN=IO%d  %u Hz 16-bit\n",
                PIN_I2S_BCLK, PIN_I2S_LRCLK, PIN_I2S_DOUT, SAMPLE_RATE);
  Serial.printf("  Ses seviyesi: %.2f\n", gGain);
  Serial.println(F("---------------------------------------------"));
  Serial.println(F("  1 : Klik / tek bip"));
  Serial.println(F("  2 : Ses seviyesi rampasi"));
  Serial.println(F("  3 : Frekans supurmesi"));
  Serial.println(F("  4 : Sabit tonlar"));
  Serial.println(F("  5 : Sol / sag kanal"));
  Serial.println(F("  6 : Beyaz gurultu"));
  Serial.println(F("  7 : Melodi"));
  Serial.println(F("  8 : Bip sesleri"));
  Serial.println(F("  a : Hepsini calistir"));
  Serial.println(F("  + / - : Ses seviyesi"));
  Serial.println(F("  ? : Bu menu"));
  Serial.println(F("---------------------------------------------"));
}

/* ---------------------------------- SETUP -------------------------------- */
void setup()
{
  Serial.begin(115200);
  delay(1500);                       // USB CDC portunun acilmasini bekle

  Serial.println(F("\n\nJC4827W543 hoparlor testi baslatiliyor..."));

  if (!audioBegin()) {
    Serial.println(F("HATA: I2S baslatilamadi!"));
    while (true) delay(1000);
  }
  Serial.println(F("I2S hazir."));

  /* NS4168'in CTRL pini 1M direncle beslemeye cekili oldugu icin amfi guc
     ile birlikte aciliyor. Oturmasi icin kisa bir sessizlik gonderiyoruz;
     bu ayni zamanda ilk notadaki 'pop' sesini de engelliyor. */
  playSilence(300);

  printMenu();
  runAllTests();
  Serial.println(F("Yeni test icin Serial Monitor'dan bir tus gonder (? = menu)."));
}

/* ---------------------------------- LOOP --------------------------------- */
void loop()
{
  if (!Serial.available()) { delay(20); return; }

  char c = (char)Serial.read();
  switch (c) {
    case '1': test1_Click();      break;
    case '2': test2_VolumeRamp(); break;
    case '3': test3_Sweep();      break;
    case '4': test4_FixedTones(); break;
    case '5': test5_Channels();   break;
    case '6': test6_Noise();      break;
    case '7': test7_Melody();     break;
    case '8': test8_Beeps();      break;
    case 'a':
    case 'A': runAllTests();      break;
    case '+':
      gGain = min(1.0f, gGain + 0.05f);
      Serial.printf("Ses seviyesi: %.2f\n", gGain);
      playTone(1000, 200, 0.9f);
      break;
    case '-':
      gGain = max(0.0f, gGain - 0.05f);
      Serial.printf("Ses seviyesi: %.2f\n", gGain);
      playTone(1000, 200, 0.9f);
      break;
    case '?': printMenu();        break;
    default:  break;              // \r \n vb. yoksay
  }
}
