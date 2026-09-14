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
 *   link.h    the wire to the desktop        (USB CDC today, Wi-Fi later)
 *   board.h   panel, touch and LVGL
 *   audio.h   the click the buttons make
 *   theme.h   every colour, light and dark
 *   state.h   what the desktop is doing, as a model the views read
 *   ui.h      the screen
 *
 * The order below matters: the link opens Serial, so it comes first and
 * everything after it can log. The theme has to exist before any widget is
 * created, because widgets carry its styles rather than colours of their own.
 ******************************************************************************/
#include <Arduino.h>
#include "link.h"
#include "board.h"
#include "audio.h"
#include "theme.h"
#include "state.h"
#include "ui.h"

void setup()
{
  link_begin(); // opens Serial - do this before anything wants to log
  delay(200);
  Serial.println("Sideband boot");

  if (!board_begin())
  {
    Serial.println("board bring-up failed");
    return;
  }

  audio_begin();

  theme_init();
  state_begin();
  ui_build();

  Serial.println("Setup done");
}

void loop()
{
  link_poll();   // fires the state callbacks on this thread
  state_tick();  // notices the bridge coming or going
  ui_tick();     // runs the progress bar between frames
  board_flush(); // LVGL timers, then the canvas to the panel
  delay(5);
}
