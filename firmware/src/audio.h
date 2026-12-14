/*******************************************************************************
 * audio.h - touch feedback through the onboard NS4168 I2S amp.
 *
 * Synthesising a tone means blocking writes into the I2S DMA ring, which takes
 * the tone plus its silence flush (~175 ms). Doing that inside an LVGL event
 * callback freezes the screen for exactly that long, so audio_click() only
 * enqueues and a task on core 0 does the work.
 ******************************************************************************/
#pragma once

void audio_begin();

// Short decaying tone burst. Returns immediately - never blocks the UI thread.
void audio_click(float freqHz = 1800.0f, int durMs = 35);
