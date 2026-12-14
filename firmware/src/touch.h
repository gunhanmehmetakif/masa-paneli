/*******************************************************************************
 *
 *  TouchLib     https://github.com/mmMicky/TouchLib
 Add Library from ZIP: TouchLib-main.zip
 *
 * Touch libraries:
 * XPT2046: https://github.com/PaulStoffregen/XPT2046_Touchscreen.git
 *
 * Capacitive touchscreen libraries
 * TouchLib: https://github.com/mmMicky/TouchLib.git
 ******************************************************************************/
#include "link.h"   // link_log(), so bring-up reaches the bridge log too

/* uncomment for XPT2046 */
// #define TOUCH_XPT2046
// #define TOUCH_XPT2046_SCK 12
// #define TOUCH_XPT2046_MISO 13
// #define TOUCH_XPT2046_MOSI 11
// #define TOUCH_XPT2046_CS 38
// #define TOUCH_XPT2046_INT 3
// #define TOUCH_XPT2046_ROTATION 0
// #define TOUCH_XPT2046_SAMPLES 50

 //uncomment for most capacitive touchscreen
 #define TOUCH_MODULES_GT911 // GT911 / CST_SELF / CST_MUTUAL / ZTW622 / L58 / FT3267 / FT5x06
 #define TOUCH_MODULE_ADDR GT911_SLAVE_ADDRESS1 // CTS328_SLAVE_ADDRESS / L58_SLAVE_ADDRESS / CTS826_SLAVE_ADDRESS / CTS820_SLAVE_ADDRESS / CTS816S_SLAVE_ADDRESS / FT3267_SLAVE_ADDRESS / FT5x06_ADDR / GT911_SLAVE_ADDRESS1 / GT911_SLAVE_ADDRESS2 / ZTW622_SLAVE1_ADDRESS / ZTW622_SLAVE2_ADDRESS
 #define TOUCH_SCL 4
 #define TOUCH_SDA 8
 #define TOUCH_RES 38
 #define TOUCH_INT 3

// Please fill below values from Arduino_GFX Example - TouchCalibration
bool touch_swap_xy = false;
int16_t touch_map_x1 = -1;
int16_t touch_map_x2 = -1;
int16_t touch_map_y1 = -1;
int16_t touch_map_y2 = -1;

int16_t touch_max_x = 0, touch_max_y = 0;
int16_t touch_raw_x = 0, touch_raw_y = 0;
int16_t touch_last_x = 0, touch_last_y = 0;

#if defined(TOUCH_XPT2046)
#include <XPT2046_Touchscreen.h>
#include <SPI.h>
XPT2046_Touchscreen ts(TOUCH_XPT2046_CS, TOUCH_XPT2046_INT);

#elif defined(TOUCH_MODULE_ADDR) // TouchLib
#include <Wire.h>
#include <TouchLib.h>

// The GT911 latches its I2C address from the INT pin while RESET is released:
// INT low selects 0x5D, INT high selects 0x14. The stock bring-up toggles RESET
// but leaves INT floating, so the address came out of reset at random - touch
// worked until a reboot happened to latch the other one, then stayed dead
// because nothing here ever checked that the chip answered. Drive INT
// deliberately, then probe the bus and believe whichever address replies.
TouchLib *touch = nullptr;
uint8_t touch_addr = 0;

static bool touch_probe(uint8_t addr)
{
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static void touch_hw_reset(bool select_high_addr)
{
#if (TOUCH_RES > 0)
  pinMode(TOUCH_INT, OUTPUT);
  pinMode(TOUCH_RES, OUTPUT);

  digitalWrite(TOUCH_INT, select_high_addr ? HIGH : LOW);
  digitalWrite(TOUCH_RES, LOW);
  delay(12);                                   // hold both low so the chip sees the reset
  digitalWrite(TOUCH_RES, HIGH);               // address is sampled on this edge
  delay(6);
  digitalWrite(TOUCH_INT, LOW);
  delay(55);                                   // datasheet: >50 ms before the chip talks
  pinMode(TOUCH_INT, INPUT);                   // hand INT back to the controller
  delay(55);
#endif
}

#endif // TouchLib

#if defined(TOUCH_MODULE_ADDR)
// Reset the controller, work out which address it came up on, and open the
// driver against it. Safe to call again later to recover a wedged panel.
bool touch_bringup()
{
  static bool wire_started = false;
  if (!wire_started)
  {
    Wire.begin(TOUCH_SDA, TOUCH_SCL);
    wire_started = true;
  }

  // Ask for 0x5D first because that is what this panel is wired for; if the
  // chip answers on the other address anyway, take it rather than fail.
  for (int attempt = 0; attempt < 2; attempt++)
  {
    touch_hw_reset(attempt == 1);

    uint8_t found = 0;
    if (touch_probe(GT911_SLAVE_ADDRESS1))      found = GT911_SLAVE_ADDRESS1;
    else if (touch_probe(GT911_SLAVE_ADDRESS2)) found = GT911_SLAVE_ADDRESS2;
    if (!found) continue;

    if (touch && found != touch_addr)
    {
      delete touch;
      touch = nullptr;
    }
    if (!touch)
    {
      touch = new TouchLib(Wire, TOUCH_SDA, TOUCH_SCL, found);
    }
    touch_addr = found;
    touch->init();
    link_log("touch: GT911 0x%02X adresinde hazir", found);
    return true;
  }

  link_log("touch: GT911 yanit vermiyor!");
  return false;
}
#endif

void touch_init(int16_t w, int16_t h, uint8_t r)
{
  touch_max_x = w - 1;
  touch_max_y = h - 1;
  if (touch_map_x1 == -1)
  {
    switch (r)
    {
    case 3:
      touch_swap_xy = true;
      touch_map_x1 = touch_max_x;
      touch_map_x2 = 0;
      touch_map_y1 = 0;
      touch_map_y2 = touch_max_y;
      break;
    case 2:
      touch_swap_xy = false;
      touch_map_x1 = touch_max_x;
      touch_map_x2 = 0;
      touch_map_y1 = touch_max_y;
      touch_map_y2 = 0;
      break;
    case 1:
      touch_swap_xy = true;
      touch_map_x1 = 0;
      touch_map_x2 = touch_max_x;
      touch_map_y1 = touch_max_y;
      touch_map_y2 = 0;
      break;
    default: // case 0:
      touch_swap_xy = false;
      touch_map_x1 = 0;
      touch_map_x2 = touch_max_x;
      touch_map_y1 = 0;
      touch_map_y2 = touch_max_y;
      break;
    }
  }

#if defined(TOUCH_XPT2046)
  SPI.begin(TOUCH_XPT2046_SCK, TOUCH_XPT2046_MISO, TOUCH_XPT2046_MOSI, TOUCH_XPT2046_CS);
  ts.begin();
  ts.setRotation(TOUCH_XPT2046_ROTATION);

#elif defined(TOUCH_MODULE_ADDR) // TouchLib
  touch_bringup();
#endif // TouchLib
}

bool touch_has_signal()
{
#if defined(TOUCH_XPT2046)
  return ts.tirqTouched();

#elif defined(TOUCH_MODULE_ADDR) // TouchLib
  // TODO: implement TOUCH_INT
  return true;
#endif                           // TouchLib

  return false;
}

void translate_touch_raw()
{
  if (touch_swap_xy)
  {
    touch_last_x = map(touch_raw_y, touch_map_x1, touch_map_x2, 0, touch_max_x);
    touch_last_y = map(touch_raw_x, touch_map_y1, touch_map_y2, 0, touch_max_y);
  }
  else
  {
    touch_last_x = map(touch_raw_x, touch_map_x1, touch_map_x2, 0, touch_max_x);
    touch_last_y = map(touch_raw_y, touch_map_y1, touch_map_y2, 0, touch_max_y);
  }
  // Serial.printf("touch_raw_x: %d, touch_raw_y: %d, touch_last_x: %d, touch_last_y: %d\n", touch_raw_x, touch_raw_y, touch_last_x, touch_last_y);
}

bool touch_touched()
{
#if defined(TOUCH_XPT2046)
  if (ts.touched())
  {
    TS_Point p = ts.getPoint();
    touch_raw_x = p.x;
    touch_raw_y = p.y;
    int max_z = p.z;
    int count = 0;
    while ((ts.touched()) && (count < TOUCH_XPT2046_SAMPLES))
    {
      count++;

      TS_Point p = ts.getPoint();
      if (p.z > max_z)
      {
        touch_raw_x = p.x;
        touch_raw_y = p.y;
        max_z = p.z;
      }
      // Serial.printf("touch_raw_x: %d, touch_raw_y: %d, p.z: %d\n", touch_raw_x, touch_raw_y, p.z);
    }
    translate_touch_raw();
    return true;
  }
#elif defined(TOUCH_MODULE_ADDR) // TouchLib
  if (touch && touch->read())
  {
    TP_Point t = touch->getPoint(0);
    touch_raw_x = t.x;
    touch_raw_y = t.y;

    touch_last_x = touch_raw_x;
    touch_last_y = touch_raw_y;

    translate_touch_raw();
    return true;
  }

#endif // TouchLib

  return false;
}

bool touch_released()
{
#if defined(TOUCH_XPT2046)
  return true;

#elif defined(TOUCH_MODULE_ADDR) // TouchLib
  return false;
#endif                           // TouchLib

  return false;
}
