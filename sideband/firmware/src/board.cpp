#include "board.h"
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <lvgl.h>
#include "touch.h"

// Display bring-up follows the vendor reference
// (profi-max/JC4827W543_4.3inch_ESP32S3_board).
#define GFX_BL 1

static Arduino_DataBus *bus = new Arduino_ESP32QSPI(
    45 /* cs */, 47 /* sck */, 21 /* d0 */, 48 /* d1 */, 40 /* d2 */, 39 /* d3 */);
static Arduino_GFX *g = new Arduino_NV3041A(bus, GFX_NOT_DEFINED /* RST */, 0 /* rotation */, true /* IPS */);
static Arduino_GFX *gfx = new Arduino_Canvas(480 /* width */, 272 /* height */, g);

static lv_disp_draw_buf_t draw_buf;
static lv_color_t *disp_draw_buf;
static lv_disp_drv_t disp_drv;

static void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p)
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

// A GT911 that has wedged reports the same point forever. LVGL then believes a
// finger is still down and stops issuing clicks anywhere on screen, while the
// display keeps updating - which looks exactly like "the buttons died".
#define TOUCH_STUCK_MS 6000

static uint32_t s_pressStartMs = 0;

static void my_touchpad_read(lv_indev_drv_t *indev_driver, lv_indev_data_t *data)
{
  bool pressed = touch_has_signal() && touch_touched();

  if (pressed)
  {
    uint32_t now = millis();
    if (!s_pressStartMs) s_pressStartMs = now;

    if (now - s_pressStartMs > TOUCH_STUCK_MS)
    {
      // Nothing in this UI is held for six seconds, so treat it as a fault and
      // rebuild the controller rather than staying deaf until the next reboot.
      Serial.println("touch: takildi, yeniden baslatiliyor");
      s_pressStartMs = 0;
      data->state = LV_INDEV_STATE_REL;
      touch_bringup();
      return;
    }

    data->state = LV_INDEV_STATE_PR;
    data->point.x = touch_last_x;
    data->point.y = touch_last_y;
  }
  else
  {
    s_pressStartMs = 0;
    data->state = LV_INDEV_STATE_REL;
  }
}

bool board_begin()
{
  if (!gfx->begin())
  {
    Serial.println("gfx->begin() failed!");
    return false;
  }
  gfx->fillScreen(BLACK);

  pinMode(GFX_BL, OUTPUT);
  digitalWrite(GFX_BL, HIGH);

  touch_init(gfx->width(), gfx->height(), gfx->getRotation());

  lv_init();
  uint32_t screenWidth = gfx->width();
  uint32_t screenHeight = gfx->height();
  uint32_t bufSize = screenWidth * 40;

  disp_draw_buf = (lv_color_t *)heap_caps_malloc(sizeof(lv_color_t) * bufSize,
                                                 MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!disp_draw_buf)
  {
    disp_draw_buf = (lv_color_t *)heap_caps_malloc(sizeof(lv_color_t) * bufSize, MALLOC_CAP_8BIT);
  }
  if (!disp_draw_buf)
  {
    Serial.println("LVGL disp_draw_buf allocate failed!");
    return false;
  }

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

  return true;
}

void board_flush()
{
  lv_timer_handler();
  gfx->flush();
}
