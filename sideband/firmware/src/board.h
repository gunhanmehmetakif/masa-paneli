/*******************************************************************************
 * board.h - the panel itself: NV3041A over QSPI, GT911 touch, and the LVGL
 * plumbing between them.
 *
 * board_begin() returns with LVGL initialised and a display + input device
 * registered, so the UI can be built straight after. Nothing above this file
 * knows about Arduino_GFX or the touch controller.
 ******************************************************************************/
#pragma once
#include <stdint.h>

bool board_begin();

// Run LVGL's timers and push the canvas to the panel. Call every loop().
void board_flush();
