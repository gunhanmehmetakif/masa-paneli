/*******************************************************************************
 * state.h - what the desktop is doing, as one model the views read from.
 *
 * The link delivers frames; this file keeps the latest of each, extrapolates
 * the playback position between them, and lets views subscribe. Views never
 * touch link.h: they pull through the getters here and repaint when told.
 *
 * Everything runs on the LVGL thread - link_poll() fires its callbacks there -
 * so no locking is needed.
 ******************************************************************************/
#pragma once
#include "link.h"

enum StateEvent : uint8_t
{
  ST_NOW_PLAYING = 0,  // a new frame landed (or the link came and went)
  ST_ARTWORK,          // the cover changed, state_artwork() has the pixels
  ST_SYSTEM,           // clock / cpu / ram / net / battery
  ST_DEVICES,          // output or session list changed
  ST_APPS,             // the quick-launch menu list changed
  ST_EVENT_COUNT
};

typedef void (*StateCb)();

// Subscribe to link.h. Call once, before the UI is built.
void state_begin();

// Detect the link coming or going. Call from loop().
void state_tick();

void state_observe(StateEvent ev, StateCb cb);

// Fire an event by hand. Used after an optimistic edit, so every view that
// shows the same fact - the player page and the header's mini control both
// draw the play icon - repaints from the model together.
void state_notify(StateEvent ev);

const NowPlaying &state_np();
bool state_has_frame();
bool state_link_up();

// Where playback actually is right now, extrapolated from the last frame - the
// bridge only pushes about twice a second, and a bar that steps looks broken.
uint32_t state_position_ms();

// Bumped whenever the track (or the reason there is no track) changes. The
// title label scrolls, and rewriting its text restarts that animation, so the
// view compares this against its own last-seen value instead of the strings.
uint32_t state_track_serial();

const SysInfo &state_sys();
bool state_has_sys();

// NULL when the current track has no cover.
const uint8_t *state_artwork();

const DeviceList &state_outputs();
const DeviceList &state_sources();
const AppList &state_apps();

// ICON_BYTES of pixels for menu entry `index`, or NULL if the bridge sent none.
const uint8_t *state_app_icon(uint8_t index);

// Optimistic local edits. A control has to feel instant, so it writes what it
// expects here and the next frame from the desktop corrects it if the command
// was swallowed (nothing playing, app closed, and so on).
void state_assume_playing(bool playing);
void state_assume_position(uint32_t posMs);
void state_assume_volume(uint8_t volume);
void state_assume_source_lock(int8_t index);
void state_assume_output(uint8_t index);
