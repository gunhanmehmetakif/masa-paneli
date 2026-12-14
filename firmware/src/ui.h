/*******************************************************************************
 * ui.h - the screen.
 *
 * Three pages behind a fixed header: the player, a system dashboard and the
 * device pickers. The header carries the link state, the clock and the
 * light/dark toggle, and stays put while the pages slide underneath.
 ******************************************************************************/
#pragma once

void ui_build();

// Local refresh between frames from the desktop - the progress bar has to run,
// not step. Call from loop(); it throttles itself.
void ui_tick();
