/*******************************************************************************
 * Sideband — isolated I2S audio test
 *
 * Standalone from the main UI on purpose: 4 big on-screen buttons, each
 * driving the I2S peripheral a different way, so we can figure out exactly
 * what makes the onboard-amp/LS-2415 speaker hiss/whine when idle.
 *
 *   1) BOSTA (no feed)     - I2S.begin() once, then nothing. Baseline.
 *   2) SUREKLI 0           - keep feeding zero-sample frames every loop().
 *   3) SUREKLI TON         - keep feeding a continuous 440Hz tone.
 *   4) I2S KAPALI          - I2S.end() while idle; begin()+tone+end() on tap.
 *
 * Whichever mode is actually silent at rest tells us the real fix.
 ******************************************************************************/
#include <Arduino_GFX_Library.h>
#include <lvgl.h>
#include <I2S.h>
#include <math.h>
#include "touch.h"

#define I2S_BCLK_PIN 42
#define I2S_WS_PIN    2
#define I2S_DOUT_PIN 41

// ---- Display bring-up (identical to main.cpp) ----
#define GFX_BL 1
Arduino_DataBus *bus = new Arduino_ESP32QSPI(45, 47, 21, 48, 40, 39);
Arduino_GFX *g = new Arduino_NV3041A(bus, GFX_NOT_DEFINED, 0, true);
Arduino_GFX *gfx = new Arduino_Canvas(480, 272, g);

static uint32_t screenWidth, screenHeight, bufSize;
static lv_disp_draw_buf_t draw_buf;
static lv_color_t *disp_draw_buf;
static lv_disp_drv_t disp_drv;

void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p)
{
  uint32_t w = (area->x2 - area->x1 + 1);
  uint32_t h = (area->y2 - area->y1 + 1);
#if (LV_COLOR_16_SWAP != 0)
  gfx->draw16bitBeRGBBitmap(area->x1, area->y1, (uint16_t *)&color_p->full, w, h);
#else
  gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t *)&color_p->full, w, h);
#endif
  lv_disp_flush_ready(disp);
}

void my_touchpad_read(lv_indev_drv_t *indev_driver, lv_indev_data_t *data)
{
  if (touch_has_signal() && touch_touched())
  {
    data->state = LV_INDEV_STATE_PR;
    data->point.x = touch_last_x;
    data->point.y = touch_last_y;
  }
  else
  {
    data->state = LV_INDEV_STATE_REL;
  }
}

// ---- Audio test modes ----
enum AudioMode { MODE_IDLE_NOFEED, MODE_CONT_SILENCE, MODE_CONT_TONE, MODE_I2S_STOPPED };
static AudioMode mode = MODE_IDLE_NOFEED;
static bool i2s_running = false;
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
  if (!i2s_running) return;
  I2S.end();
  i2s_running = false;
  Serial.println("I2S.end()");
}

// write a small chunk so loop() keeps LVGL responsive between chunks
static void feed_silence_chunk(int frames)
{
  static const int16_t z[2] = {0, 0};
  for (int i = 0; i < frames; i++) I2S.write_blocking((const void *)z, sizeof(z));
}

static void feed_tone_chunk(int frames, float freqHz, float amp)
{
  const int sampleRate = 16000;
  for (int i = 0; i < frames; i++)
  {
    int16_t s = (int16_t)(amp * sinf(tone_phase));
    tone_phase += 2.0f * (float)PI * freqHz / sampleRate;
    if (tone_phase > 2.0f * (float)PI) tone_phase -= 2.0f * (float)PI;
    int16_t frame[2] = {s, s};
    I2S.write_blocking((const void *)frame, sizeof(frame));
  }
}

// one-shot click used in MODE_I2S_STOPPED
static void one_shot_click()
{
  i2s_start();
  feed_tone_chunk(16000 * 40 / 1000, 1800.0f, 12000.0f); // 40ms @1800Hz
  feed_silence_chunk(400);
  i2s_stop();
}

// ---- UI ----
static lv_obj_t *status_label;
static lv_obj_t *mode_labels[4];

static void set_status(const char *txt)
{
  lv_label_set_text(status_label, txt);
}

static void select_mode(AudioMode m)
{
  mode = m;
  for (int i = 0; i < 4; i++)
  {
    lv_obj_set_style_border_color(mode_labels[i], lv_color_hex(i == (int)m ? 0xE8934A : 0x2A2830), 0);
  }
  switch (m)
  {
    case MODE_IDLE_NOFEED:
      i2s_start();
      set_status("BOSTA: I2S acik, hic veri gonderilmiyor. Uguldyor mu?");
      break;
    case MODE_CONT_SILENCE:
      i2s_start();
      set_status("SUREKLI 0: her loop'ta sifir ornek gonderiliyor. Sessiz mi?");
      break;
    case MODE_CONT_TONE:
      i2s_start();
      set_status("SUREKLI TON: 440Hz calmali. Net/duyulabilir mi?");
      break;
    case MODE_I2S_STOPPED:
      i2s_stop();
      set_status("I2S KAPALI: bostaykey tam sessiz olmali. Ekrana dokun = tik sesi.");
      break;
  }
}

static void cb_mode_btn(lv_event_t *e)
{
  int idx = (int)(intptr_t)lv_event_get_user_data(e);
  select_mode((AudioMode)idx);
}

static void cb_screen_click(lv_event_t *e)
{
  if (mode == MODE_I2S_STOPPED)
  {
    one_shot_click();
  }
}

static void build_ui()
{
  lv_obj_t *scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x0D1015), 0);
  lv_obj_set_style_pad_all(scr, 14, 0);
  lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(scr, 12, 0);
  lv_obj_add_event_cb(scr, cb_screen_click, LV_EVENT_CLICKED, NULL);

  lv_obj_t *title = lv_label_create(scr);
  lv_obj_set_style_text_color(title, lv_color_hex(0xF2ECE1), 0);
  lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
  lv_label_set_text(title, "Ses Testi");

  status_label = lv_label_create(scr);
  lv_obj_set_style_text_color(status_label, lv_color_hex(0x9096A3), 0);
  lv_obj_set_style_text_font(status_label, &lv_font_montserrat_14, 0);
  lv_label_set_long_mode(status_label, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(status_label, lv_pct(100));

  const char *names[4] = {"1: Bosta", "2: Surekli 0", "3: Surekli Ton", "4: I2S Kapali"};
  lv_obj_t *grid = lv_obj_create(scr);
  lv_obj_remove_style_all(grid);
  lv_obj_set_size(grid, lv_pct(100), 150);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(grid, LV_OBJ_FLAG_SCROLLABLE);

  for (int i = 0; i < 4; i++)
  {
    lv_obj_t *btn = lv_btn_create(grid);
    lv_obj_set_size(btn, 210, 60);
    lv_obj_set_style_radius(btn, 10, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x2A2830), 0);
    lv_obj_set_style_border_width(btn, 2, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(0x2A2830), 0);
    lv_obj_add_event_cb(btn, cb_mode_btn, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, names[i]);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xF2ECE1), 0);
    lv_obj_center(lbl);
    mode_labels[i] = btn;
  }
}

void setup()
{
  Serial.begin(115200);
  delay(200);
  Serial.println("Sideband I2S audio test boot");

  if (!gfx->begin()) Serial.println("gfx->begin() failed!");
  gfx->fillScreen(BLACK);
  pinMode(GFX_BL, OUTPUT);
  digitalWrite(GFX_BL, HIGH);

  touch_init(gfx->width(), gfx->height(), gfx->getRotation());

  lv_init();
  screenWidth = gfx->width();
  screenHeight = gfx->height();
  bufSize = screenWidth * 40;
  disp_draw_buf = (lv_color_t *)heap_caps_malloc(sizeof(lv_color_t) * bufSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!disp_draw_buf) disp_draw_buf = (lv_color_t *)heap_caps_malloc(sizeof(lv_color_t) * bufSize, MALLOC_CAP_8BIT);

  lv_disp_draw_buf_init(&draw_buf, disp_draw_buf, NULL, bufSize);
  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = screenWidth;
  disp_drv.ver_res = screenHeight;
  disp_drv.flush_cb = my_disp_flush;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_drv_register(&disp_drv);

  static lv_indev_drv_t indev_drv;
  lv_indev_drv_init(&indev_drv);
  indev_drv.type = LV_INDEV_TYPE_POINTER;
  indev_drv.read_cb = my_touchpad_read;
  lv_indev_drv_register(&indev_drv);

  build_ui();
  select_mode(MODE_IDLE_NOFEED);

  Serial.println("Setup done");
}

void loop()
{
  lv_timer_handler();
  gfx->flush();

  switch (mode)
  {
    case MODE_CONT_SILENCE:
      feed_silence_chunk(160); // ~10ms worth, keeps ring buffer freshly zero
      break;
    case MODE_CONT_TONE:
      feed_tone_chunk(160, 440.0f, 14000.0f);
      break;
    default:
      break;
  }

  delay(5);
}
