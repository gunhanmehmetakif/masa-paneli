#include "audio.h"
#include <Arduino.h>
#include <I2S.h>
#include <math.h>

// Pins verified against the JC4827W543 schematic (ESP32-4827A043 v0.2, "Audio"
// block); each reaches the amp through a 0R link:
//   IO42 -> BCLK, IO2 -> LRCLK/WS, IO41 -> DIN
// The amp's CTRL pin sits on VOUT-BAT behind a 1M pull-up, so it is always
// enabled - there is no shutdown GPIO to drive. No MCLK either.
#define I2S_BCLK_PIN 42
#define I2S_WS_PIN    2
#define I2S_DOUT_PIN 41
#define AUDIO_SAMPLE_RATE 16000

static bool audio_ready = false;

struct ClickReq
{
  float freqHz;
  int durMs;
};
static QueueHandle_t click_queue = NULL;

// I2S keeps its DMA ring buffer looping whatever was last written whenever we
// aren't actively feeding it - so idle time must be filled with real silence,
// otherwise the amp repeats stale/garbage samples as a constant chatter.
static void i2s_silence(int frames)
{
  if (!audio_ready) return;
  static const int16_t zero_frame[2] = {0, 0};
  for (int i = 0; i < frames; i++)
  {
    I2S.write_blocking((const void *)zero_frame, sizeof(zero_frame));
  }
}

// NS4168 is mono and reads the left slot; we write both slots the same so the
// board revisions that carry a stereo-summing amp behave identically.
static void render_click(float freqHz, int durMs)
{
  const int n = AUDIO_SAMPLE_RATE * durMs / 1000;
  for (int i = 0; i < n; i++)
  {
    float t = (float)i / AUDIO_SAMPLE_RATE;
    float env = 1.0f - (float)i / n; // linear fade-out, avoids a pop at the end
    int16_t s = (int16_t)(12000.0f * env * sinf(2.0f * (float)PI * freqHz * t));
    int16_t frame[2] = {s, s}; // L, R
    I2S.write_blocking((const void *)frame, sizeof(frame));
  }
  i2s_silence(2200); // flush the ring buffer back to silence so it doesn't loop the tone
}

static void audio_task(void *arg)
{
  ClickReq req;
  for (;;)
  {
    if (xQueueReceive(click_queue, &req, portMAX_DELAY) == pdTRUE)
    {
      render_click(req.freqHz, req.durMs);
    }
  }
}

void audio_begin()
{
  // sck(BCLK), fs(WS), sd(shared), outSd, inSd(unused, TX only)
  I2S.setAllPins(I2S_BCLK_PIN, I2S_WS_PIN, I2S_DOUT_PIN, I2S_DOUT_PIN, -1);
  audio_ready = I2S.begin(I2S_PHILIPS_MODE, AUDIO_SAMPLE_RATE, 16);
  if (!audio_ready)
  {
    Serial.println("I2S init failed");
    return;
  }
  i2s_silence(2200); // prime the DMA buffer with real silence, not garbage (ring buffer holds ~2048 frames)

  click_queue = xQueueCreate(4, sizeof(ClickReq));
  if (!click_queue)
  {
    Serial.println("click queue alloc failed");
    audio_ready = false;
    return;
  }
  // Core 0: LVGL and the display flush own core 1, keep them uncontended.
  xTaskCreatePinnedToCore(audio_task, "audio", 4096, NULL, 2, NULL, 0);
  Serial.printf("Audio ready (BCLK=%d WS=%d DOUT=%d @%d Hz)\n",
                I2S_BCLK_PIN, I2S_WS_PIN, I2S_DOUT_PIN, AUDIO_SAMPLE_RATE);
}

void audio_click(float freqHz, int durMs)
{
  if (!audio_ready) return;
  ClickReq req = {freqHz, durMs};
  xQueueSend(click_queue, &req, 0); // drop when saturated rather than stall LVGL
}
