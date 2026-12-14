/*******************************************************************************
 * Sideband — bare-minimum, screen-free I2S noise isolation test.
 * No display, no LVGL, no touch - just Serial + I2S so we can flip states
 * in a couple seconds each and listen.
 *
 * Serial commands (115200 baud):
 *   0 = GPIO 6/7/15 left as plain floating INPUT, I2S never touched at all
 *   1 = I2S.begin(), then idle (no data written)
 *   2 = I2S.begin(), continuously feed zero samples until next command
 *   3 = I2S.end() - driver fully uninstalled
 *   t = play one 300ms 1000Hz test tone (auto i2s_start()s first)
 ******************************************************************************/
#include <Arduino.h>
#include <I2S.h>
#include <math.h>

// Correct pins per Guition's official "4.3 inches IO pin distribution.xlsx":
// IO2=SPECK_LRCLK, IO41=SPECK_DIN, IO42=SPECK_BCLK (GPIO 6/7/15 are NOT
// connected to the speaker amp at all - that was pulled from an unrelated
// board reference and explains why the tone was inaudible on those pins).
#define I2S_BCLK_PIN 42
#define I2S_WS_PIN   2
#define I2S_DOUT_PIN 41

static bool i2s_running = false;
static int mode = -1;
static float tone_phase = 0.0f;

static void i2s_start()
{
  if (i2s_running) return;
  I2S.setAllPins(I2S_BCLK_PIN, I2S_WS_PIN, I2S_DOUT_PIN, I2S_DOUT_PIN, -1);
  i2s_running = I2S.begin(I2S_PHILIPS_MODE, 16000, 16);
  Serial.printf("I2S.begin() -> %d\n", i2s_running);
}

static void i2s_stop()
{
  if (i2s_running)
  {
    I2S.end();
    i2s_running = false;
    Serial.println("I2S.end()");
  }
}

static void release_pins()
{
  i2s_stop();
  pinMode(I2S_BCLK_PIN, INPUT);
  pinMode(I2S_WS_PIN, INPUT);
  pinMode(I2S_DOUT_PIN, INPUT);
}

void setup()
{
  Serial.begin(115200);
  delay(300);
  release_pins();
  mode = 0;
  Serial.println();
  Serial.println("READY.");
  Serial.println("0=GPIO float(hicbir sey)  1=I2S bosta  2=surekli 0 besle  3=I2S.end()  t=1000Hz ton");
}

void loop()
{
  if (Serial.available())
  {
    char c = Serial.read();
    switch (c)
    {
      case '0':
        release_pins();
        mode = 0;
        Serial.println(">> 0: GPIO float, I2S hic baslatilmadi");
        break;
      case '1':
        i2s_start();
        mode = 1;
        Serial.println(">> 1: I2S bosta (acik, veri yok)");
        break;
      case '2':
        i2s_start();
        mode = 2;
        Serial.println(">> 2: surekli 0 orneği besleniyor");
        break;
      case '3':
        release_pins();
        mode = 3;
        Serial.println(">> 3: I2S.end() - tamamen kapali");
        break;
      case '4':
        i2s_start();
        mode = 4;
        tone_phase = 0.0f;
        Serial.println(">> 4: SUREKLI ton (523Hz) - baska komut gelene kadar calar");
        break;
      case 't':
      {
        i2s_start();
        Serial.println(">> ton: 300ms @1000Hz");
        const int n = 16000 * 300 / 1000;
        for (int i = 0; i < n; i++)
        {
          float t = (float)i / 16000.0f;
          int16_t s = (int16_t)(14000.0f * sinf(2.0f * (float)PI * 1000.0f * t));
          int16_t f[2] = {s, s};
          I2S.write_blocking((const void *)f, sizeof(f));
        }
        Serial.println("   ton bitti");
        break;
      }
      default:
        break;
    }
  }

  if (mode == 2)
  {
    static const int16_t z[2] = {0, 0};
    I2S.write_blocking((const void *)z, sizeof(z));
  }
  else if (mode == 4)
  {
    const int sampleRate = 16000;
    const float freqHz = 523.0f; // C5
    for (int i = 0; i < 160; i++) // ~10ms chunk per loop iteration
    {
      int16_t s = (int16_t)(14000.0f * sinf(tone_phase));
      tone_phase += 2.0f * (float)PI * freqHz / sampleRate;
      if (tone_phase > 2.0f * (float)PI) tone_phase -= 2.0f * (float)PI;
      int16_t frame[2] = {s, s};
      I2S.write_blocking((const void *)frame, sizeof(frame));
    }
  }
}
