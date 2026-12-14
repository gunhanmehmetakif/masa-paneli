/*******************************************************************************
 * battery_test.cpp - is the battery divider real, and what does it read?
 *
 * The schematic (JC4827W543-1.png, "Extended IO") wires the cell to IO5:
 *
 *     BAT --[R26 33K]--+--[R27 100K]-- GND
 *                      +--[R25  0R ]-- IO5
 *
 * Two things need measuring before any UI can show a percentage:
 *
 *   1. Whether R25/R26/R27 are populated on this unit, and in what values.
 *      The board is one PCB sold in several assembly variants (the
 *      resistive-touch chip is absent on ours), so drawn footprints prove
 *      nothing. The first reading came in at 2077 mV, which is 2.76 V of cell
 *      through the schematic's 1.33 - impossible for a pack on charge - and
 *      4.15 V through a 1:2 divider, which is exactly where a charging cell
 *      sits. So the populated values are in question, not just their presence.
 *   2. The real scale factor, which is what the UI would trust.
 *
 * Both fall out of the pin's source resistance: 33K||100K = 25K, 100K||100K =
 * 50K, nothing at all = open. Measure it by fighting the pin with the chip's
 * own ~45K internal pull and seeing how far it moves.
 *
 * This deliberately does NOT use Arduino's analogRead(). That path calls
 * pinMode(pin, ANALOG) on every single read (esp32-hal-adc.c ->
 * __adcAttachPin), and ANALOG mode clears both pull enables - so a pull set
 * before the read is gone by the time the conversion happens, and the test
 * silently measures nothing. The IDF driver leaves the pad alone between
 * conversions, so the pull survives.
 *
 *     pio run -e battery_test -t upload -t monitor
 ******************************************************************************/
#include <Arduino.h>
#include "driver/adc.h"
#include "driver/rtc_io.h"
#include "esp_adc_cal.h"

#define BAT_GPIO    GPIO_NUM_5
#define BAT_CHANNEL ADC1_CHANNEL_4 // GPIO1..GPIO10 are ADC1_CH0..CH9 on the S3

// ADC1, so this keeps working with Wi-Fi up. ADC2 would not.
static esp_adc_cal_characteristics_t s_cal;

// The internal pull is spec'd loosely (~45K), so the source resistance it
// implies is an order-of-magnitude answer, not a precision one. That is
// enough: the candidates sit 25K apart.
#define INTERNAL_PULL_OHMS 45000.0f

// Averaged, because a 25K source into the ADC's sample cap is noisy.
static uint32_t read_raw(int samples = 64)
{
  uint32_t sum = 0;
  for (int i = 0; i < samples; i++) {
    sum += adc1_get_raw(BAT_CHANNEL);
    delayMicroseconds(200);
  }
  return sum / samples;
}

static uint32_t raw_to_mv(uint32_t raw)
{
  return esp_adc_cal_raw_to_voltage(raw, &s_cal);
}

// Settling time after switching the pull: tens of K into whatever stray
// capacitance the trace has. Generous rather than clever.
static uint32_t read_pulled_down()
{
  rtc_gpio_pulldown_en(BAT_GPIO);
  delay(50);
  uint32_t mv = raw_to_mv(read_raw());
  rtc_gpio_pulldown_dis(BAT_GPIO);
  delay(50);
  return mv;
}

static uint32_t read_pulled_up()
{
  rtc_gpio_pullup_en(BAT_GPIO);
  delay(50);
  uint32_t mv = raw_to_mv(read_raw());
  rtc_gpio_pullup_dis(BAT_GPIO);
  delay(50);
  return mv;
}

// What the pulls fail to do says what is holding the pin, and by how much.
static void pull_test()
{
  uint32_t floating = raw_to_mv(read_raw());
  uint32_t pulled_down = read_pulled_down();
  uint32_t pulled_up = read_pulled_up();

  Serial.println("-- pull test --");
  Serial.printf("  floating  : %4u mV\n", floating);
  Serial.printf("  pull-down : %4u mV\n", pulled_down);
  Serial.printf("  pull-up   : %4u mV\n", pulled_up);

  int32_t swing = (int32_t)pulled_up - (int32_t)pulled_down;

  // A pull that changes nothing at all means the pull never took effect -
  // that is a broken measurement, not a stiff source. Say so instead of
  // reporting a confident 0 ohms.
  if (swing < 15 && (int32_t)floating - (int32_t)pulled_down < 15) {
    Serial.println("  INCONCLUSIVE: the pin did not move at all. The pull is not");
    Serial.println("                reaching the pad - do not read anything into this.");
    Serial.println();
    return;
  }

  if (pulled_down < 200 && pulled_up > 3000) {
    Serial.println("  VERDICT: pin follows both rails -> NOTHING attached.");
    Serial.println("           R25/R26/R27 not populated. No battery sense on this unit.");
    Serial.println();
    return;
  }

  // Vdown = Vth * Rpull / (Rpull + Rsource) -> Rsource = Rpull * (Vth - Vdown) / Vdown
  float r_source = INTERNAL_PULL_OHMS * ((float)floating - pulled_down) / (float)pulled_down;
  Serial.printf("  source resistance ~ %.1f K", r_source / 1000.0f);
  if (r_source > 15000.0f && r_source < 37000.0f)
    Serial.println("  -> matches 33K||100K = 24.8K, scale x1.33");
  else if (r_source >= 37000.0f && r_source < 75000.0f)
    Serial.println("  -> matches 100K||100K = 50K, scale x2.0");
  else
    Serial.println("  -> matches neither candidate; report the number");

  Serial.printf("  cell if x1.33: %.3f V | cell if x2.0: %.3f V\n",
                floating * 1.33f / 1000.0f, floating * 2.00f / 1000.0f);
  Serial.println();
}

void setup()
{
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);

  adc1_config_width(ADC_WIDTH_BIT_12);
  adc1_config_channel_atten(BAT_CHANNEL, ADC_ATTEN_DB_11); // ~0-3.1 V
  esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_BIT_12, 1100, &s_cal);

  Serial.println();
  Serial.println("=== JC4827W543 battery divider probe (IO5, ADC1_CH4) ===");
  Serial.println("ADC full scale is ~3100 mV: a pin reading at or above that is clipping.");
  Serial.println();

  delay(200);
  pull_test();

  Serial.println("-- continuous --");
  Serial.println("Pull test repeats every 15 s. On charge the cell climbs and then");
  Serial.println("plateaus at 4.20 V, which names the scale on its own.");
  Serial.println();
}

void loop()
{
  // The boot banner is easy to miss - the board is up before a monitor can
  // attach - so the identifying test repeats rather than running once.
  static uint32_t last_pull_test = 0;
  if (millis() - last_pull_test > 15000) {
    last_pull_test = millis();
    pull_test();
  }

  uint32_t raw = read_raw();
  uint32_t pin_mv = raw_to_mv(raw);

  Serial.printf("t+%4lus | raw %4u | pin %4u mV | x1.33 -> %.3f V | x2.0 -> %.3f V%s\n",
                millis() / 1000, raw, pin_mv,
                pin_mv * 1.33f / 1000.0f, pin_mv * 2.00f / 1000.0f,
                pin_mv >= 3050 ? "  <- near ADC ceiling" : "");
  delay(1000);
}
