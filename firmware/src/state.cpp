#include "state.h"
#include <Arduino.h>
#include <string.h>

#define MAX_OBSERVERS 4

static StateCb s_obs[ST_EVENT_COUNT][MAX_OBSERVERS];
static uint8_t s_obsCount[ST_EVENT_COUNT];

static NowPlaying s_np = {};
static uint32_t   s_npAtMs = 0;
static bool       s_haveFrame = false;
static uint32_t   s_trackSerial = 0;

static SysInfo s_sys = {};
static bool    s_haveSys = false;

static const uint8_t *s_art = NULL;

static DeviceList s_outs = {};
static DeviceList s_srcs = {};
static AppList    s_apps = {};

static bool s_lastLinkUp = false;

static void emit(StateEvent ev)
{
  for (uint8_t i = 0; i < s_obsCount[ev]; i++) s_obs[ev][i]();
}

void state_observe(StateEvent ev, StateCb cb)
{
  if (s_obsCount[ev] < MAX_OBSERVERS) s_obs[ev][s_obsCount[ev]++] = cb;
}

void state_notify(StateEvent ev) { emit(ev); }

const NowPlaying &state_np() { return s_np; }
bool state_has_frame() { return s_haveFrame; }
bool state_link_up() { return link_connected(); }
uint32_t state_track_serial() { return s_trackSerial; }
const SysInfo &state_sys() { return s_sys; }
bool state_has_sys() { return s_haveSys; }
const uint8_t *state_artwork() { return s_art; }
const DeviceList &state_outputs() { return s_outs; }
const DeviceList &state_sources() { return s_srcs; }
const AppList &state_apps() { return s_apps; }
const uint8_t *state_app_icon(uint8_t index) { return link_app_icon(index); }

uint32_t state_position_ms()
{
  uint32_t pos = s_np.posMs;
  if (s_np.playing) pos += millis() - s_npAtMs;
  if (s_np.durMs && pos > s_np.durMs) pos = s_np.durMs;
  return pos;
}

static void on_now_playing(const NowPlaying &np)
{
  bool changed = strcmp(s_np.title, np.title) != 0 ||
                 strcmp(s_np.artist, np.artist) != 0 ||
                 s_np.hasSession != np.hasSession;

  s_np = np;
  s_npAtMs = millis();
  s_haveFrame = true;
  if (changed) s_trackSerial++;

  emit(ST_NOW_PLAYING);
}

static void on_artwork(const uint8_t *pixels, bool valid)
{
  s_art = valid ? pixels : NULL;
  emit(ST_ARTWORK);
}

static void on_sys(const SysInfo &sys)
{
  s_sys = sys;
  s_haveSys = true;
  emit(ST_SYSTEM);
}

static void on_devices(const DeviceList &list, bool isSource)
{
  if (isSource)
  {
    // The wording for "nothing is playing" depends on whether a source is
    // pinned, so a list change is a now-playing change too.
    s_srcs = list;
    s_trackSerial++;
    emit(ST_DEVICES);
    emit(ST_NOW_PLAYING);
    return;
  }
  s_outs = list;
  emit(ST_DEVICES);
}

static void on_apps(const AppList &list)
{
  s_apps = list;
  emit(ST_APPS);
}

// An icon lands after the list it belongs to, so the menu simply redraws from
// the model - one more event type would buy nothing here.
static void on_app_icon(uint8_t index)
{
  (void)index;
  emit(ST_APPS);
}

void state_begin()
{
  link_on_now_playing(on_now_playing);
  link_on_artwork(on_artwork);
  link_on_sys(on_sys);
  link_on_devices(on_devices);
  link_on_apps(on_apps);
  link_on_app_icon(on_app_icon);
  s_lastLinkUp = link_connected();
}

void state_tick()
{
  bool up = link_connected();
  if (up == s_lastLinkUp) return;
  s_lastLinkUp = up;
  // The panel says something different with the bridge gone, so the track text
  // has to be rewritten even though no frame arrived.
  s_trackSerial++;
  emit(ST_NOW_PLAYING);
}

void state_assume_playing(bool playing)
{
  s_np.playing = playing;
  s_npAtMs = millis();
}

void state_assume_position(uint32_t posMs)
{
  s_np.posMs = posMs;
  s_npAtMs = millis();
}

void state_assume_volume(uint8_t volume)
{
  s_np.volume = volume;
}

void state_assume_source_lock(int8_t index)
{
  s_srcs.lock = index;
}

void state_assume_output(uint8_t index)
{
  s_outs.active = (int8_t)index;
}
