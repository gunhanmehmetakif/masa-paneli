/*******************************************************************************
 * Sideband - desktop companion display
 *
 * JC4827W543 (ESP32-S3-N4R8): 480x272 NV3041A over QSPI, GT911 capacitive
 * touch. The panel mirrors and controls whatever is playing on the desktop,
 * talking to a bridge process on the PC (bridge/sideband_bridge.py).
 *
 * This file is only the bring-up order. Everything else lives behind an
 * interface of its own:
 *
 *   link.h    the wire to the desktop        (USB CDC or Wi-Fi)
 *   wifi_store.h  which networks the panel may join, kept in NVS
 *   board.h   panel, touch and LVGL
 *   audio.h   the click the buttons make
 *   battery.h the panel's own pack, read off IO5
 *   theme.h   every colour, light and dark
 *   state.h   what the desktop is doing, as a model the views read
 *   ui.h      the screen
 *
 * The order below matters. The stored networks come first because a Wi-Fi
 * carrier reads them while it starts. The link is next: it opens Serial, so
 * everything after it can log. The theme has to exist before any widget is
 * created, because widgets carry its styles rather than colours of their own.
 ******************************************************************************/
#include <Arduino.h>
#include "link.h"
#include "wifi_store.h"
#include "board.h"
#include "audio.h"
#include "battery.h"
#include "theme.h"
#include "state.h"
#include "ui.h"

void setup()
{
  // Before the link: a Wi-Fi carrier reads the stored networks while coming
  // up, and this only touches NVS, so it needs no carrier of its own.
  wifi_store_begin();

  link_begin(); // opens Serial - do this before anything wants to log
  delay(200);
  link_log("Sideband boot");

  if (!board_begin())
  {
    link_log("board bring-up failed");
    return;
  }

  audio_begin();

  // Before the UI: the header's badge is built with a reading already in hand,
  // so it does not flash an empty slot on the first frame - and log_layout()
  // measures the bar with the badge at its real width.
  battery_begin();

  theme_init();
  state_begin();
  ui_build();

  link_log("Setup done");
}

void loop()
{
  link_poll();     // fires the state callbacks on this thread
  state_tick();    // notices the bridge coming or going
  battery_poll();  // samples the pack once a second
  ui_tick();     // runs the progress bar between frames
  board_flush(); // LVGL timers, then the canvas to the panel
  delay(5);
}
