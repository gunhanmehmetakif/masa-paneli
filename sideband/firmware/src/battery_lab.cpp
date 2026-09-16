/*******************************************************************************
 * battery_lab.cpp - a guided battery bench that runs on the panel itself.
 *
 * battery_test.cpp answered "is there a divider on IO5" (yes) and "is it the
 * one the schematic draws" (no - the source resistance measures ~94K where
 * 33K||100K would be 25K). What it cannot answer from the desk is the scale
 * and the discharge curve, because both need the cable out and the panel
 * running on the cell for hours.
 *
 * So the wizard lives on the screen and the log lives in NVS:
 *
 *   1  idle      live reading, and a dump button if an old log is stored
 *   2  charge    wait for the CV plateau, so a run starts from a real full
 *   3  baseline  60 s with USB and battery both in
 *   4  unplug    user pulls the cable; the panel reboots as the boost takes
 *                over, and comes back into the drain by itself
 *   5  drain     30 s apart, tightening to 5 s below the knee, until the
 *                panel dies with the pack
 *   6  dump      CSV out over serial once the cable is back
 *
 * There is no "pull the battery out" step. It was tried and it cannot prove
 * anything: with the cable in, the charger holds the BAT node at 4.2 V whether
 * a cell is there or not, so the panel reads the same either way.
 *
 * Nothing here is allowed to lose data: samples are flushed to NVS every few
 * minutes and on every phase change, and a stored log is dumped automatically
 * at boot. Pulling the cable resets the panel every time - measured, not a
 * fault - so the run survives reboots and picks its own timeline back up.
 *
 * Raw pin millivolts are what gets logged - never a converted cell voltage,
 * so a better calibration later does not invalidate a run already recorded.
 *
 * Run 1 (measurements/run1-discharge.csv): 69 minutes, 3.48 V down to a 3.05 V
 * cutoff under load, rebounding to 3.16 V unloaded - a textbook protection
 * trip at 3.0 V. It started at 3.48 V, not full, because the charge gate was
 * set from a misread scale; that alone explains the short run, and run 2 waits
 * for a real 4.13 V before it begins.
 *
 *     pio run -e battery_lab -t upload -t monitor
 ******************************************************************************/
#include <Arduino.h>
#include <lvgl.h>
#include <Preferences.h>
#include <stdarg.h>
#include "board.h"
#include "driver/adc.h"
#include "esp_adc_cal.h"

#define BAT_GPIO    GPIO_NUM_5
#define BAT_CHANNEL ADC1_CHANNEL_4 // GPIO1..GPIO10 are ADC1_CH0..CH9 on the S3

// Two-point calibration, both points taken the same way - red on the P6 BAT+
// pad, black on the USB shell - and both with the amp silenced, which matters
// because a screaming amp drags the node around by hundreds of millivolts:
//
//     charger only, no pack : meter 4.20 V, pin 2440 mV -> 1.721
//     pack connected        : meter 3.74 V, pin 2174 mV -> 1.720
//
// Two independent points agreeing to the third digit, and the line through
// them hits the axis at -19 mV, i.e. through the origin. That is a resistive
// divider on the cell, which also settles an earlier wrong turn: a stale
// reading taken while the amp was still screaming made it look as though IO5
// was not watching the cell at all.
//
// 160K over 220K gives 1.727 and a 92.6K Thevenin source; the pull test
// measured 93.5-94.1K. So those are near enough the parts actually fitted,
// and the schematic's 33K/100K is simply wrong for this board.
//
// Caveat that no meter can remove: the chip reports "DEFAULT VREF
// (uncalibrated)" at boot, so absolute millivolts carry Espressif's Vref
// spread. It cancels out here - the meter calibrated the whole chain end to
// end - but only for this particular board.
//
// Display only. The log stays raw millivolts so a better calibration later
// does not invalidate a run already recorded.
#define BAT_SCALE 1.721f

// The NS4168 has no enable pin - it is powered from VOUT-BAT and is always on.
// This build leaves audio.cpp out, so its three I2S pins would sit floating
// next to the QSPI display lines and the amp would faithfully amplify what
// they pick up: a steady chirping from the speaker, in time with the screen.
// Driving them low costs nothing and gives the amp a static input to be silent
// about. (Pins per ../JC4827W543/CLAUDE.md, confirmed against audio.cpp.)
#define I2S_BCLK_PIN 42
#define I2S_WS_PIN    2
#define I2S_DOUT_PIN 41

static void silence_amp()
{
  const int pins[] = { I2S_BCLK_PIN, I2S_WS_PIN, I2S_DOUT_PIN };
  for (int p : pins) {
    pinMode(p, OUTPUT);
    digitalWrite(p, LOW);
  }
}

// Backlight is a plain on/off GPIO on this board - board.cpp drives it high at
// bring-up and never touches it again. No PWM, so there is no dimming, only
// dark or lit.
#define GFX_BL 1

// The panel is 480x272; ui_internal.h says the same thing for the product UI,
// but this build does not pull that header in.
#define UI_W_LAB 480
#define UI_H_LAB 272

static bool s_lit = true;

static void backlight(bool on)
{
  s_lit = on;
  digitalWrite(GFX_BL, on ? HIGH : LOW);
}

// board.cpp logs through the link, which this build does not carry. Serial is
// the whole world here, so the log line just goes there.
void link_log(const char *fmt, ...)
{
  char buf[192];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.println(buf);
}

// ---------------------------------------------------------------- sampling --

static esp_adc_cal_characteristics_t s_cal;

// Averaged: a divider this stiff into the ADC's sample cap is noisy.
static uint32_t read_pin_raw(int samples = 64)
{
  uint32_t sum = 0;
  for (int i = 0; i < samples; i++) {
    sum += adc1_get_raw(BAT_CHANNEL);
    delayMicroseconds(200);
  }
  return sum / samples;
}

static uint32_t read_pin_mv(int samples = 64)
{
  return esp_adc_cal_raw_to_voltage(read_pin_raw(samples), &s_cal);
}

// ------------------------------------------------------------------- store --

enum Phase : uint8_t
{
  PH_BASELINE = 0, // on the cable, charger in charge of the node
  PH_DRAIN    = 1, // on the cell, and the only phase that measures the cell
  PH_RESUME   = 2  // first sample after a reboot - there is a gap before it
};

// 8 bytes each.
struct __attribute__((packed)) Sample
{
  uint32_t t_s;   // seconds since the run started
  uint16_t mv;    // raw pin millivolts, never a converted cell voltage
  uint8_t  phase;
  uint8_t  lit;   // backlight at the time - it dominates the draw, so a run
                  // with the screen dark is not comparable with one without
};

// 600 samples is 4.8 KB. The NVS partition is 20 KB and a blob rewrite needs
// room for both copies before the old one is erased, so the blob stays small
// deliberately - decimation extends the run instead. 30 s x 600 = 5 hours,
// then 60 s x 600 = 10, and so on.
#define MAX_SAMPLES 600

static Sample  s_log[MAX_SAMPLES];
static uint16_t s_count = 0;
static uint16_t s_interval_s = 30; // doubles when the buffer fills
static bool    s_dirty = false;

// Seconds already on the clock before this boot. Removing the cable resets
// the panel - the boost dips as it takes over - so a long run is several
// boots, and the timeline has to survive them.
static uint32_t s_t_offset = 0;
static uint8_t  s_saved_step = 0;

static Preferences s_prefs;

// Bumped whenever the meaning of what is stored changes: the step numbers
// shifted when the charge-wait step was added, and the sample grew a backlight
// byte. A resumed run reading an old layout would resume into the wrong step
// and misparse its own log.
#define STORE_VERSION 3

static void store_save()
{
  if (!s_dirty) return;
  s_prefs.begin("batlab", false);
  s_prefs.putUShort("count", s_count);
  s_prefs.putUShort("interval", s_interval_s);
  s_prefs.putUChar("step", s_saved_step);
  s_prefs.putUChar("ver", STORE_VERSION);
  s_prefs.putBytes("log", s_log, s_count * sizeof(Sample));
  s_prefs.end();
  s_dirty = false;
}


static void store_load()
{
  s_prefs.begin("batlab", true);
  uint8_t ver = s_prefs.getUChar("ver", 0);
  s_count = s_prefs.getUShort("count", 0);
  s_interval_s = s_prefs.getUShort("interval", 30);
  s_saved_step = s_prefs.getUChar("step", 0);
  if (ver != STORE_VERSION) { s_count = 0; s_saved_step = 0; }
  if (s_count > MAX_SAMPLES) s_count = 0; // corrupt, start over
  if (s_count) s_prefs.getBytes("log", s_log, s_count * sizeof(Sample));
  s_prefs.end();
}

static void store_clear()
{
  s_count = 0;
  s_interval_s = 30;
  s_t_offset = 0;
  s_saved_step = 0;
  s_prefs.begin("batlab", false);
  s_prefs.clear();
  s_prefs.end();
  s_dirty = false;
}

// Keep every other sample and double the interval. The curve survives at half
// the resolution instead of the run stopping dead at a full buffer.
static void store_decimate()
{
  for (uint16_t i = 0; i * 2 < s_count; i++) s_log[i] = s_log[i * 2];
  s_count = (s_count + 1) / 2;
  s_interval_s *= 2;
  s_dirty = true;
  link_log("batlab: buffer full, interval now %u s", s_interval_s);
}

static void store_append(uint32_t t_s, uint16_t mv, uint8_t phase)
{
  if (s_count >= MAX_SAMPLES) store_decimate();
  s_log[s_count++] = { t_s, mv, phase, (uint8_t)(s_lit ? 1 : 0) };
  s_dirty = true;
}

static void store_dump()
{
  // Writing to a CDC with no host attached stalls the loop for as long as the
  // write blocks, and this dump is hundreds of lines. Nobody there, no dump.
  if (!Serial) return;

  Serial.println();
  Serial.println("---- BEGIN batlab CSV ----");
  Serial.printf("# %u samples, %u s nominal interval, raw pin mV\n",
                s_count, s_interval_s);
  Serial.println("t_s,pin_mv,phase,lit");
  for (uint16_t i = 0; i < s_count; i++)
    Serial.printf("%lu,%u,%u,%u\n", (unsigned long)s_log[i].t_s, s_log[i].mv,
                  s_log[i].phase, s_log[i].lit);
  Serial.println("---- END batlab CSV ----");
  Serial.println();
}

// ---------------------------------------------------------------- the view --

// Montserrat has no Turkish glyphs, so the panel's text is ASCII-folded -
// the same thing the product UI does.
static lv_obj_t *s_step_label;
static lv_obj_t *s_volt_label;
static lv_obj_t *s_sub_label;
static lv_obj_t *s_instr_label;
static lv_obj_t *s_btn;
static lv_obj_t *s_btn_label;
static lv_obj_t *s_foot_label;

// Shown whenever the backlight is off. It is transparent and covers everything,
// so the tap that wakes the panel cannot also land on a button the user cannot
// see - waking and pressing Bitir with one blind tap would end a run.
static lv_obj_t *s_wake_veil;

static uint32_t s_last_touch = 0;

static void wake()
{
  s_last_touch = millis();
  if (s_lit) return;
  backlight(true);
  lv_obj_add_flag(s_wake_veil, LV_OBJ_FLAG_HIDDEN);
}

static void sleep_screen()
{
  if (!s_lit) return;
  backlight(false);
  lv_obj_clear_flag(s_wake_veil, LV_OBJ_FLAG_HIDDEN);
}

static void veil_cb(lv_event_t *e)
{
  (void)e;
  wake();
}

// Double tap on bare background puts the screen out. Single taps are left
// alone: this screen is mostly bare background, and one stray touch while
// handling the panel should not blind a run that is being watched.
#define DOUBLE_TAP_MS 450

static void screen_cb(lv_event_t *e)
{
  (void)e;
  static uint32_t last_tap = 0;
  uint32_t now = millis();

  s_last_touch = now;
  if (now - last_tap < DOUBLE_TAP_MS) {
    last_tap = 0;
    sleep_screen();
  } else {
    last_tap = now;
  }
}

// There is no "pull the battery out" step. It cannot prove anything: with the
// cable in, the charger holds the BAT node at 4.2 V whether a cell is there or
// not, so the panel reads the same either way. Measured, not assumed.
enum Step
{
  ST_IDLE,
  ST_CHARGE,    // wait for the pack to actually reach full before draining it
  ST_BASELINE,
  ST_UNPLUG,
  ST_DRAIN,
  ST_DONE
};

static Step     s_step = ST_IDLE;
static uint32_t s_step_started = 0;
static uint32_t s_run_started = 0;
static uint8_t  s_streak = 0; // consecutive readings agreeing, for auto-advance

static void enter_step(Step step);

static void btn_cb(lv_event_t *e)
{
  (void)e;
  switch (s_step) {
    case ST_IDLE:   store_clear(); enter_step(ST_CHARGE); break;
    case ST_CHARGE: enter_step(ST_BASELINE); break;  // "dolmus say, gec"
    case ST_UNPLUG: enter_step(ST_DRAIN); break;
    case ST_DRAIN:  enter_step(ST_DONE); break;
    case ST_DONE:   store_dump(); break;
    default: break;
  }
}

static void build_ui()
{
  lv_obj_t *scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x101418), 0);

  s_step_label = lv_label_create(scr);
  lv_obj_set_style_text_color(s_step_label, lv_color_hex(0x7f8c9b), 0);
  lv_obj_align(s_step_label, LV_ALIGN_TOP_LEFT, 14, 10);

  s_volt_label = lv_label_create(scr);
  lv_obj_set_style_text_font(s_volt_label, &lv_font_montserrat_28, 0);
  lv_obj_set_style_text_color(s_volt_label, lv_color_hex(0xf0f4f8), 0);
  lv_obj_align(s_volt_label, LV_ALIGN_TOP_LEFT, 14, 36);

  s_sub_label = lv_label_create(scr);
  lv_obj_set_style_text_color(s_sub_label, lv_color_hex(0x7f8c9b), 0);
  lv_obj_align(s_sub_label, LV_ALIGN_TOP_LEFT, 14, 74);

  s_instr_label = lv_label_create(scr);
  lv_obj_set_style_text_font(s_instr_label, &lv_font_montserrat_16, 0);
  lv_obj_set_style_text_color(s_instr_label, lv_color_hex(0xf0f4f8), 0);
  lv_label_set_long_mode(s_instr_label, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(s_instr_label, 452);
  lv_obj_align(s_instr_label, LV_ALIGN_TOP_LEFT, 14, 110);

  s_btn = lv_btn_create(scr);
  lv_obj_set_size(s_btn, 200, 52);
  lv_obj_align(s_btn, LV_ALIGN_BOTTOM_MID, 0, -34);
  lv_obj_add_event_cb(s_btn, btn_cb, LV_EVENT_CLICKED, NULL);
  s_btn_label = lv_label_create(s_btn);
  lv_obj_center(s_btn_label);

  s_foot_label = lv_label_create(scr);
  lv_obj_set_style_text_color(s_foot_label, lv_color_hex(0x5a6672), 0);
  lv_obj_align(s_foot_label, LV_ALIGN_BOTTOM_MID, 0, -8);

  lv_obj_add_event_cb(scr, screen_cb, LV_EVENT_CLICKED, NULL);

  // Created last so it sits on top of everything when it is shown.
  s_wake_veil = lv_obj_create(scr);
  lv_obj_remove_style_all(s_wake_veil);
  lv_obj_set_size(s_wake_veil, UI_W_LAB, UI_H_LAB);
  lv_obj_set_pos(s_wake_veil, 0, 0);
  lv_obj_add_flag(s_wake_veil, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(s_wake_veil, veil_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_add_flag(s_wake_veil, LV_OBJ_FLAG_HIDDEN);
}

static void show_button(const char *text)
{
  lv_label_set_text(s_btn_label, text);
  lv_obj_clear_flag(s_btn, LV_OBJ_FLAG_HIDDEN);
}

static void hide_button()
{
  lv_obj_add_flag(s_btn, LV_OBJ_FLAG_HIDDEN);
}

static void enter_step(Step step)
{
  s_step = step;
  s_step_started = millis();
  s_streak = 0;
  s_saved_step = (uint8_t)step;
  s_dirty = true;  // the step itself is state worth keeping
  store_save();    // a phase boundary is a good place to be safe

  // Every step change has something to say, and the one that matters - "pull
  // the cable" - arrives hours into an unattended charge. Light the screen for
  // it; the charge step's idle timer will put it back out.
  wake();

  switch (step) {
    case ST_IDLE:
      lv_label_set_text(s_step_label, "BATARYA LABORATUVARI");
      lv_label_set_text(s_instr_label,
                        "Batarya ve USB takili olsun. Once pilin dolmasi beklenir,\n"
                        "sonra kabloyu cikarman istenir ve desarj kaydi baslar.\n"
                        "Saatlerce birakabilirsin, veri NVS'te durur.");
      show_button(s_count ? "Basla (eski kaydi sil)" : "Basla");
      break;

    case ST_CHARGE:
      lv_label_set_text(s_step_label, "ADIM 2/6 - SARJ BEKLENIYOR");
      lv_label_set_text(s_instr_label,
                        "USB takili kalsin, pil dolsun. Okuma 10 dakika boyunca\n"
                        "artmayi birakinca bu adim kendiliginden gecer - saatler\n"
                        "surebilir, beklemen gerekmez, panele birak.\n"
                        "Ekran 30 sn sonra soner (sarji hizlandirir), dokunursan acilir.\n"
                        "Sirasi gelince kendiliginden yanar ve ne yapacagini yazar.");
      show_button("Dolmus say, gec");
      break;

    case ST_BASELINE:
      // s_step_started, not millis(): loop() captured `now` before calling in
      // here, so a fresh millis() is a millisecond ahead of it and the first
      // sample's `now - s_run_started` wraps to 4294967 seconds. Run 2 carries
      // exactly one such row.
      s_run_started = s_step_started;
      lv_label_set_text(s_step_label, "ADIM 3/6 - REFERANS");
      lv_label_set_text(s_instr_label,
                        "USB ve batarya takili. 60 saniye olculuyor, dokunma.\n"
                        "Bu asamada okunan sey hucre degil, sarj cikisidir.");
      hide_button();
      break;

    case ST_UNPLUG:
      lv_label_set_text(s_step_label, "ADIM 4/6 - USB'YI CIKAR");
      lv_label_set_text(s_instr_label,
                        "USB kablosunu cikar. Panel BIR KERE RESETLENIR - boost devreye\n"
                        "girerken gerilim dusuyor, bu normal. Geri geldiginde desarj\n"
                        "kaydi kendiliginden basliyor, hicbir seye basman gerekmez.\n"
                        "(Reset olmazsa Devam'a bas.)");
      show_button("Devam");
      break;

    case ST_DRAIN:
      lv_label_set_text(s_step_label, "ADIM 5/6 - DESARJ KAYDI");
      lv_label_set_text(s_instr_label,
                        "Kayit suruyor. Istedigin kadar birak - saatlerce calisabilir.\n"
                        "Veri NVS'te durur; panel resetlense bile kaldigi yerden devam eder.\n"
                        "EKRANI ACIK BIRAK: tur 1 boyle olculdu, kiyas ancak oyle olur.\n"
                        "Bitirmek icin USB'yi tak (yine resetlenir) ve Bitir'e bas.");
      show_button("Bitir");
      break;

    case ST_DONE:
      lv_label_set_text(s_step_label, "ADIM 6/6 - VERI HAZIR");
      lv_label_set_text(s_instr_label,
                        "USB takiliyken Dok'e bas; CSV seri porttan akar.\n"
                        "Acilista kayit varsa zaten kendiliginden dokuluyor.");
      show_button("Dok");
      store_save();
      break;
  }
}

// ------------------------------------------------------------------- logic --

// Full enough to start from. With the scale settled at 1.721 this is 4.13 V,
// just under the 4.20 V the charger holds on its own (2440 mV on the pin).
//
// The old gate was 2085 mV, set from what run 1 called a plateau. That is
// 3.59 V - nowhere near full - so run 1 began its discharge from a pack that
// was still filling, which is the real reason it only lasted 69 minutes
// rather than any verdict about the cell's capacity.
#define FULL_MV        2400
#define FLAT_MINUTES     10   // no meaningful rise for this long = topped off
#define FLAT_RISE_MV      2   // within the ADC's own +-2 mV wobble

static void tick_logic(uint32_t pin_mv)
{
  uint32_t now = millis();

  if (s_step == ST_BASELINE) {
    if (now - s_step_started > 60000) enter_step(ST_UNPLUG);
    return;
  }

  if (s_step != ST_CHARGE) return;

  // The backlight is the biggest single load on the board, and while charging
  // it is drawn from the same supply that is meant to be filling the cell -
  // the panel competes with its own charger. Nobody needs to watch a wait that
  // runs for hours, so the screen goes out and a tap brings it back.
  if (s_lit && now - s_last_touch > 30000) sleep_screen();

  // Run 1 started from a pack that was full, and still only lasted 69 minutes.
  // Round two has to begin from a genuinely finished charge or the number
  // means nothing, so the panel watches the CV plateau arrive instead of
  // asking the user to guess. A rise of a couple of mV per ten minutes is the
  // ADC talking, not the cell.
  // Measured against a reference taken when the reading last moved, not
  // against the previous minute: a steady 1.3 mV/min creep - which is what
  // run 1 showed at 4.19 V, still charging - passes a minute-to-minute test
  // ten times in a row while actually climbing 13 mV.
  static uint32_t last_check = 0;
  static uint32_t ref_mv = 0;
  static uint16_t flat_min = 0;

  if (last_check == 0) { last_check = now; ref_mv = pin_mv; }
  if (now - last_check < 60000) return;
  last_check = now;

  if ((int32_t)pin_mv - (int32_t)ref_mv > FLAT_RISE_MV) {
    ref_mv = pin_mv;   // still climbing; the clock restarts from here
    flat_min = 0;
  } else {
    if (pin_mv < ref_mv) ref_mv = pin_mv; // drifting down is still flat
    flat_min++;
  }

  lv_label_set_text_fmt(s_foot_label, "%u/%u dk sabit  |  dolum esigi %d mV",
                        flat_min, FLAT_MINUTES, FULL_MV);

  if (pin_mv >= FULL_MV && flat_min >= FLAT_MINUTES) {
    Serial.printf("charge plateau reached at %u mV\n", pin_mv);
    flat_min = 0; last_check = 0;
    enter_step(ST_BASELINE);
  }
}

static uint8_t current_phase()
{
  return (s_step == ST_BASELINE) ? PH_BASELINE : PH_DRAIN;
}

// Sampling cadence: every second while a step is still being identified, the
// slow interval once the discharge is the only thing happening.
// Below this the curve stops being flat and starts falling off - 3.41 V at
// the measured scale. Run 1 crossed it with about 20 minutes left and the
// whole interesting part was covered by some 30 samples. The knee is exactly
// where a percentage mapping needs resolution, so sampling tightens there.
#define KNEE_MV      1980
#define KNEE_PERIOD_S   5

static bool should_sample(uint32_t now, uint32_t last, uint32_t pin_mv)
{
  if (s_step == ST_IDLE || s_step == ST_DONE || s_step == ST_UNPLUG ||
      s_step == ST_CHARGE)
    return false;

  uint32_t period = 1000UL;
  if (s_step == ST_DRAIN)
    period = (pin_mv < KNEE_MV ? KNEE_PERIOD_S : s_interval_s) * 1000UL;

  return now - last >= period;
}

void setup()
{
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) delay(10);

  silence_amp();

  adc1_config_width(ADC_WIDTH_BIT_12);
  adc1_config_channel_atten(BAT_CHANNEL, ADC_ATTEN_DB_11); // ~0-3.1 V
  esp_adc_cal_value_t cal_type =
      esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_BIT_12, 1100, &s_cal);

  store_load();
  Serial.println();
  Serial.println("=== battery lab ===");

  // Whether the millivolts mean anything in absolute terms depends on what the
  // chip was calibrated with. Two Point and eFuse Vref are burned in at the
  // factory; "default Vref" means the 1100 mV guess above is all there is, and
  // the reading can be several percent out. Worth knowing before arguing with
  // a multimeter.
  switch (cal_type) {
    case ESP_ADC_CAL_VAL_EFUSE_TP:   Serial.println("adc cal: eFuse Two Point"); break;
    case ESP_ADC_CAL_VAL_EFUSE_VREF: Serial.println("adc cal: eFuse Vref"); break;
    default:                         Serial.println("adc cal: DEFAULT VREF (uncalibrated!)"); break;
  }
  Serial.printf("adc now: raw %u -> %u mV\n", (unsigned)read_pin_raw(), read_pin_mv());
  if (s_count) Serial.printf("stored log: %u samples, step %u\n", s_count, s_saved_step);

  if (!board_begin()) {
    Serial.println("board_begin() failed");
    while (true) delay(1000);
  }
  build_ui();

  // Pulling the cable resets the panel, so the reboot right after step 3 is
  // the normal path, not an accident - and an overnight run may brown out
  // again near the bottom. Either way the wizard picks the run back up by
  // itself rather than waiting at a screen nobody is watching.
  if (s_saved_step == (uint8_t)ST_DRAIN || s_saved_step == (uint8_t)ST_UNPLUG) {
    s_run_started = millis();
    s_t_offset = s_count ? s_log[s_count - 1].t_s + s_interval_s : 0;
    enter_step(ST_DRAIN);
    store_append(s_t_offset, read_pin_mv(), PH_RESUME);
    Serial.printf("resumed the discharge run at t+%lu s\n", (unsigned long)s_t_offset);
  } else {
    enter_step(ST_IDLE);
    store_dump(); // only reaches a host that is actually listening
  }
}

void loop()
{
  static uint32_t last_read = 0;
  static uint32_t last_sample = 0;
  static uint32_t last_flush = 0;
  static uint32_t pin_mv = 0;

  uint32_t now = millis();

  if (now - last_read >= 500) {
    last_read = now;
    pin_mv = read_pin_mv();

    lv_label_set_text_fmt(s_volt_label, "%u mV", pin_mv);
    // Labelled as provisional on purpose: on the cable this number is not the
    // battery at all, and even on battery the scale is not settled yet.
    lv_label_set_text_fmt(s_sub_label, "~%.2f V  (x%.3f gecici, dogrulanmadi)",
                          pin_mv * BAT_SCALE / 1000.0f, BAT_SCALE);

    if (s_step == ST_DRAIN || s_step == ST_BASELINE) {
      uint32_t mins = (now - s_run_started) / 60000;
      lv_label_set_text_fmt(s_foot_label, "%u ornek  |  %lu dk  |  aralik %u s",
                            s_count, (unsigned long)mins, s_interval_s);
    } else {
      lv_label_set_text_fmt(s_foot_label, "%u ornek kayitli", s_count);
    }

    tick_logic(pin_mv);

    // Eyes on the run from the desk, but only while a host is actually there:
    // writing to a CDC with nobody attached stalls the loop, and the whole
    // discharge phase runs with the cable out.
    static uint32_t last_print = 0;
    if (Serial && now - last_print >= 5000) {
      last_print = now;
      Serial.printf("step %d | pin %u mV | %u samples\n", (int)s_step, pin_mv, s_count);
    }
  }

  if (should_sample(now, last_sample, pin_mv)) {
    last_sample = now;
    store_append(s_t_offset + (now - s_run_started) / 1000, (uint16_t)pin_mv, current_phase());
  }

  // Flushing every couple of minutes rather than every sample: a brownout at
  // the bottom of the discharge should cost minutes, not the run, and NVS is
  // flash that gets tired.
  if (now - last_flush > 120000) {
    last_flush = now;
    store_save();
  }

  board_flush();
  delay(5);
}
