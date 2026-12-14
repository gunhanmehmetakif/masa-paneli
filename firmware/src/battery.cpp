/*******************************************************************************
 * battery.cpp - cell voltage on IO5, and a percentage from a measured curve.
 *
 * None of the constants here come from the schematic. That sheet draws the
 * divider as 33K over 100K hanging off the BAT net, which would be a scale of
 * 1.33 and a 25K source. Measured on this board: the source is 93-94K and the
 * scale is 1.721, which is what 160K over 220K gives. The parts fitted are not
 * the parts drawn. battery_lab.cpp (env battery_lab) is the bench that
 * established this, and the raw runs are in ../measurements/.
 *
 * The scale is a two-point calibration, both points taken with a meter on the
 * P6 BAT+ pad against the USB shell, and with the audio amp silenced - a
 * screaming amp drags the node around by hundreds of millivolts and ruined an
 * earlier attempt at this:
 *
 *     charger only, no pack : 4.20 V at 2440 mV on the pin -> 1.721
 *     pack connected        : 3.74 V at 2174 mV on the pin -> 1.720
 *
 * The chip reports DEFAULT VREF at boot - it has no factory ADC calibration -
 * so absolute millivolts carry Espressif's Vref spread. The meter calibrated
 * the whole chain end to end, which cancels that out, but only for this board.
 * Another unit needs its own two points.
 *
 * ADC1, deliberately: ADC2 stops working while Wi-Fi is up, and Wi-Fi is the
 * normal carrier here.
 ******************************************************************************/
#include "battery.h"
#include "link.h"
#include <Arduino.h>
#include "driver/adc.h"
#include "esp_adc_cal.h"
#include "esp_system.h"

#define BAT_CHANNEL ADC1_CHANNEL_4 // IO5. GPIO1..GPIO10 are ADC1_CH0..CH9.
#define BAT_SCALE   1.721f

static esp_adc_cal_characteristics_t s_cal;
static uint16_t s_mv = 0;          // smoothed cell millivolts
static bool     s_charging = false;
static bool     s_have = false;

// ---------------------------------------------------------------- the curve --

// Measured, not modelled. Run 2 (measurements/run2-discharge.csv) drained a
// full pack to the protection cutoff in 8 h 53 m with the backlight on, and
// these are the voltages at each tenth of that run - so the percentage counts
// down time remaining rather than volts, which is what anyone reading it
// actually wants to know. It falls at a fairly even rate as a result.
//
// Note the bottom: from 10% to 0% the cell drops 360 mV in under an hour. That
// cliff is why the low-battery warning sits at 15% and not lower.
// Cell millivolts, not pin millivolts - everything this file exposes is on the
// cell side of the divider, and a table in pin units next to an API in cell
// units is exactly the mix-up that shipped a "100%" badge on a 3.47 V pack.
struct Point { uint16_t mv; uint8_t pct; };

static const Point CURVE[] = {
  { 4051, 100 }, { 3975, 90 }, { 3915, 80 }, { 3846, 70 },
  { 3772,  60 }, { 3693, 50 }, { 3614, 40 }, { 3549, 30 },
  { 3494,  20 }, { 3404, 10 }, { 3363,  5 }, { 3045,  0 },
};
static const size_t CURVE_N = sizeof(CURVE) / sizeof(CURVE[0]);

static int8_t curve_percent(uint16_t mv)
{
  if (mv >= CURVE[0].mv) return 100;
  for (size_t i = 1; i < CURVE_N; i++) {
    if (mv >= CURVE[i].mv) {
      const Point &hi = CURVE[i - 1], &lo = CURVE[i];
      return lo.pct + (int32_t)(mv - lo.mv) * (hi.pct - lo.pct) / (hi.mv - lo.mv);
    }
  }
  return 0;
}

// ------------------------------------------------------------- is it charging --

// The charger gives the ESP32 no status line - no CHG pin, no I2C, its LED
// pins are unconnected - so this is inferred from the voltage alone.
//
// Two tells, either one is enough:
//
//   Level. Once the pack leaves the cable it never reads above 4.05 V again;
//   run 2 started its discharge there and fell from the first sample. Above
//   4.13 V it is the charger holding the node near its 4.20 V CV point.
//
//   Step. Plugging the cable in lifts the reading about 190 mV within seconds:
//   the charge current pushes the cell up through its own resistance, and the
//   panel's load moves off the pack at the same moment. Nothing a discharge
//   does comes close - the fastest fall measured anywhere in run 2 was 20 mV
//   per minute, at the very bottom of the cliff. So a rise of 40 mV inside
//   half a minute is the cable going in, and this is the signal that makes the
//   badge react while someone is still watching it.
//
//   Direction. On battery the curve is monotonic down, over nearly nine hours
//   of it. A sustained rise therefore cannot be a discharge. Slow fallback,
//   for a pack topped up so gently that no step shows.
//
// The slow window is ten minutes because the voltage does not move faster than
// that mid-range: charging lifts the cell about 7 mV per three minutes at
// 3.5 V, and run 2's discharge fell about 4 mV per three minutes through its
// flat stretch. A three-minute window at 14 mV - the first attempt - saw
// neither.
//
//   Host. A USB host holding the CDC open proves the cable is in. Sufficient,
//   never necessary: it was the first attempt at this on its own and it failed
//   in the normal case, because a bridge that reaches the panel over Wi-Fi
//   never opens the serial port at all.
//
// Cell millivolts throughout, like the curve above.
#define CHARGER_MV       4130
#define STEP_HISTORY       32   // seconds of smoothed readings kept
#define STEP_MV            40
#define TREND_PERIOD_MS 600000
#define TREND_MV           10

static void update_charging(uint16_t mv)
{
  uint32_t now = millis();

  // Serial is the USB CDC, read as a hardware fact rather than as the link's
  // carrier: a host cannot hold it open without bus power, so when it is true
  // the cable is in. It is only ever additive - link_mux.py picks one carrier,
  // and a bridge talking over Wi-Fi never opens the port, so false says
  // nothing at all and the detectors below carry the case.
  if (mv >= CHARGER_MV || Serial) { s_charging = true; return; }

  // Ring of the last half-minute, one entry per poll.
  static uint16_t hist[STEP_HISTORY];
  static uint8_t  head = 0;
  static uint8_t  filled = 0;

  if (filled == STEP_HISTORY)
  {
    int32_t step = (int32_t)mv - (int32_t)hist[head]; // oldest entry
    if (step > STEP_MV)       s_charging = true;
    else if (step < -STEP_MV) s_charging = false;
  }
  hist[head] = mv;
  head = (head + 1) % STEP_HISTORY;
  if (filled < STEP_HISTORY) filled++;

  static uint16_t ref_mv = 0;
  static uint32_t ref_at = 0;
  if (!ref_at) { ref_mv = mv; ref_at = now; return; }
  if (now - ref_at < TREND_PERIOD_MS) return;

  // Hysteresis by omission: drift smaller than the threshold leaves the last
  // verdict standing rather than flapping the icon back and forth.
  if (mv > ref_mv + TREND_MV)      s_charging = true;
  else if (mv + TREND_MV < ref_mv) s_charging = false;

  ref_mv = mv;
  ref_at = now;
}

// ------------------------------------------------------------------ sampling --

// A 93K source into the ADC's sample cap is noisy, so average hard. This runs
// on the UI thread, and 64 samples at 200 us is 13 ms - too long to do every
// frame, which is why the poll below is throttled to once a second.
static uint16_t read_cell_mv()
{
  uint32_t sum = 0;
  for (int i = 0; i < 64; i++) {
    sum += adc1_get_raw(BAT_CHANNEL);
    delayMicroseconds(200);
  }
  uint32_t pin_mv = esp_adc_cal_raw_to_voltage(sum / 64, &s_cal);
  return (uint16_t)(pin_mv * BAT_SCALE);
}

void battery_begin()
{
  adc1_config_width(ADC_WIDTH_BIT_12);
  adc1_config_channel_atten(BAT_CHANNEL, ADC_ATTEN_DB_11); // ~0-3.1 V at the pin

  esp_adc_cal_value_t cal =
      esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_BIT_12, 1100, &s_cal);

  s_mv = read_cell_mv();
  s_have = true;

  // At boot there is no step to see and no trend yet, so unless the pack is
  // already at the charger's CV point this starts by assuming battery. That is
  // the safer way round: claiming "charging" on a pack that is actually
  // draining would hide the number the user needs. The step detector settles
  // it within half a minute of the cable moving, and the trend within ten.
  //
  // The reset reason is logged because pulling the cable reboots the panel;
  // if that turns out to be a consistent brownout, it is a free boot-time
  // answer to the question above.
  s_charging = s_mv >= CHARGER_MV || (bool)Serial;

  link_log("batarya: %u mV, %%%d%s (reset %d, adc cal %s)", s_mv, battery_percent(),
           s_charging ? ", sarjda" : "", (int)esp_reset_reason(),
           cal == ESP_ADC_CAL_VAL_EFUSE_TP   ? "two point" :
           cal == ESP_ADC_CAL_VAL_EFUSE_VREF ? "efuse vref" : "DEFAULT (yok)");
}

void battery_poll()
{
  static uint32_t last = 0;
  uint32_t now = millis();
  if (now - last < 1000) return;
  last = now;

  uint16_t mv = read_cell_mv();

  // Slow exponential average. The pack sags under the backlight and recovers,
  // and a badge that twitched with every redraw would read as a fault. Nothing
  // here needs to be quick: the fastest real movement in nine hours of run 2
  // was about 20 mV per minute, right at the cliff.
  s_mv = s_have ? (uint16_t)((s_mv * 7 + mv) / 8) : mv;
  s_have = true;

  // Worth a line in bridge.log: the verdict is inferred from the curve rather
  // than sensed, so when the badge looks wrong this says what it decided and
  // on what reading.
  bool was = s_charging;
  update_charging(s_mv);
  if (s_charging != was)
    link_log("batarya: %s (%u mV, %%%d)", s_charging ? "sarja takildi" : "kablo cikti",
             s_mv, battery_percent());
}

int8_t battery_percent()
{
  if (!s_have) return -1;
  return curve_percent(s_mv);
}

bool battery_charging() { return s_charging; }

bool battery_full() { return s_mv >= CHARGER_MV; }

uint16_t battery_millivolts() { return s_mv; }
