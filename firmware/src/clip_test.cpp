/*******************************************************************************
 * Sideband - speaker quality probe.
 *
 * Answers one question before any USB-audio work is attempted: what does real
 * recorded sound actually sound like through the onboard NS4168 + LS-2415
 * (mono, ~1 W)? A clip lives in flash (clip_data.h, 22050 Hz mono 16-bit) and
 * is pushed straight at I2S. No display, no LVGL, no touch - fast to build,
 * and nothing else is competing for the peripheral.
 *
 * Serial commands (115200 baud):
 *   p   play the clip once
 *   l   loop the clip until stopped
 *   s   stop
 *   0-9 output gain, 0 = mute .. 9 = full scale (starts at 6)
 *   t   1 kHz reference tone, 500 ms - a clean signal to compare against
 *
 * The amp has no shutdown pin (CTRL sits on VOUT-BAT behind 1M), so idle hiss
 * cannot be gated in software; that is part of what we are listening for.
 ******************************************************************************/
#include <Arduino.h>
#include <I2S.h>
#include <math.h>
#include "clip_data.h"

// Verified against the pin table: IO2=SPECK_LRCLK, IO41=SPECK_DIN,
// IO42=SPECK_BCLK. Same three the main firmware uses.
#define I2S_BCLK_PIN 42
#define I2S_WS_PIN    2
#define I2S_DOUT_PIN 41

// The Arduino I2S wrapper hands writes to a ring buffer sized
// _i2s_dma_buffer_size * bytes_per_sample * 2 buffers * 2 channels - 1 KB with
// the library's default of 128 frames. write_blocking() waits forever
// (portMAX_DELAY) for room, so a write as large as that buffer never returns
// and playback stalls with the DMA looping its last block. Ask for 512-frame
// DMA buffers (4 KB of ring) before begin(), and keep each write well under it.
#define DMA_FRAMES   512
#define BLOCK_FRAMES 64

static bool     i2s_ready = false;
static bool     playing   = false;
static bool     looping   = false;
static uint32_t cursor    = 0;
static int      gain_step = 6;   // of 9
static uint32_t next_report = 0;

// NS4168 is mono and reads the left slot; both slots get the same sample so a
// board revision with a summing amp behaves identically.
static int16_t block[BLOCK_FRAMES * 2];

static void i2s_silence(int frames)
{
  static const int16_t zero_frame[2] = {0, 0};
  for (int i = 0; i < frames; i++)
  {
    I2S.write_blocking((const void *)zero_frame, sizeof(zero_frame));
  }
}

static void play_tone(float freqHz, int durMs)
{
  const int n = CLIP_RATE * durMs / 1000;
  const float amp = 12000.0f * gain_step / 9.0f;
  for (int i = 0; i < n; i++)
  {
    float t = (float)i / CLIP_RATE;
    float env = 1.0f - (float)i / n;
    int16_t s = (int16_t)(amp * env * sinf(2.0f * (float)PI * freqHz * t));
    int16_t frame[2] = {s, s};
    I2S.write_blocking((const void *)frame, sizeof(frame));
  }
  i2s_silence(2200);
}

// One block of the clip, mono expanded to both slots with the gain applied.
// Returns false at the end of the clip.
static bool push_block()
{
  uint32_t left = CLIP_SAMPLES - cursor;
  uint32_t n = left < BLOCK_FRAMES ? left : BLOCK_FRAMES;
  if (n == 0) return false;

  for (uint32_t i = 0; i < n; i++)
  {
    int32_t s = ((int32_t)clip_pcm[cursor + i] * gain_step) / 9;
    if (s > 32767) s = 32767;
    if (s < -32768) s = -32768;
    block[i * 2]     = (int16_t)s;
    block[i * 2 + 1] = (int16_t)s;
  }
  I2S.write_blocking((const void *)block, n * 2 * sizeof(int16_t));
  cursor += n;
  return true;
}

static void stop_playback()
{
  playing = false;
  looping = false;
  cursor = 0;
  i2s_silence(2200); // flush the DMA ring, else it repeats the last block
  Serial.println("durdu");
}

void setup()
{
  Serial.begin(115200);
  delay(1500);
  Serial.println();
  Serial.println("Sideband hoparlor testi");
  Serial.printf("klip: %d ornek, %d Hz, %.2f s, %d KB flash\n",
                CLIP_SAMPLES, CLIP_RATE, (float)CLIP_SAMPLES / CLIP_RATE,
                (int)(CLIP_SAMPLES * sizeof(int16_t) / 1024));

  I2S.setAllPins(I2S_BCLK_PIN, I2S_WS_PIN, I2S_DOUT_PIN, I2S_DOUT_PIN, -1);
  I2S.setBufferSize(DMA_FRAMES); // must precede begin(); see BLOCK_FRAMES above
  i2s_ready = I2S.begin(I2S_PHILIPS_MODE, CLIP_RATE, 16);
  Serial.printf("I2S.begin(%d Hz) -> %d\n", CLIP_RATE, i2s_ready);
  if (!i2s_ready) return;
  i2s_silence(2200);

  Serial.println("komutlar: p=cal  l=dongu  s=dur  0-9=ses  t=1kHz ton");
  Serial.printf("ses seviyesi %d/9\n", gain_step);
}

void loop()
{
  while (Serial.available())
  {
    int c = Serial.read();
    if (c == 'p' || c == 'l')
    {
      if (!i2s_ready) { Serial.println("I2S yok"); continue; }
      cursor = 0;
      next_report = 0;
      playing = true;
      looping = (c == 'l');
      Serial.println(looping ? "dongu basladi" : "caliyor");
    }
    else if (c == 's')
    {
      stop_playback();
    }
    else if (c >= '0' && c <= '9')
    {
      gain_step = c - '0';
      Serial.printf("ses seviyesi %d/9\n", gain_step);
    }
    else if (c == 't')
    {
      if (!i2s_ready) { Serial.println("I2S yok"); continue; }
      playing = false;
      Serial.println("1 kHz ton");
      play_tone(1000.0f, 500);
    }
  }

  if (playing)
  {
    // Report progress against the wall clock: if the two ever diverge, the
    // feed is stalling rather than playing.
    uint32_t sec = cursor / CLIP_RATE;
    if (sec >= next_report)
    {
      Serial.printf("%lu s / %d s (t=%lu ms)\n", (unsigned long)sec,
                    CLIP_SAMPLES / CLIP_RATE, (unsigned long)millis());
      next_report = sec + 2;
    }
  }

  if (playing && !push_block())
  {
    if (looping)
    {
      cursor = 0;
      next_report = 0;
    }
    else
    {
      playing = false;
      i2s_silence(2200);
      Serial.println("bitti");
    }
  }
}
