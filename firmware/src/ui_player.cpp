#include "ui_internal.h"
#include "state.h"
#include "audio.h"
#include <Arduino.h>
#include <stdio.h>

static lv_obj_t *art_img;
static lv_obj_t *art_placeholder;
static lv_obj_t *title_label;
static lv_obj_t *artist_label;
static lv_obj_t *source_chip;
static lv_obj_t *source_label;
static lv_obj_t *t_elapsed_label;
static lv_obj_t *t_total_label;
static lv_obj_t *progress_slider;
static lv_obj_t *play_icon_label;
static lv_obj_t *vol_icon_label;
static lv_obj_t *vol_slider;
static lv_obj_t *vol_label;

// The descriptor stays alive for as long as the image is shown - LVGL reads
// through it on every redraw, so it must not be a local.
static lv_img_dsc_t art_dsc;

// While a finger is down on a slider the desktop must not fight it, and for a
// moment after release the desktop is still reporting the pre-change value -
// so each slider owns its widget until the round trip lands.
#define SETTLE_MS 1500

static bool     s_seekDragging = false;
static uint32_t s_seekHoldUntil = 0;
static bool     s_volDragging = false;
static uint32_t s_volHoldUntil = 0;
static uint32_t s_volSentAtMs = 0;   // rate limit for drag-time volume updates

static const char *volume_symbol(uint8_t v)
{
  if (v == 0) return LV_SYMBOL_MUTE;
  return v < 55 ? LV_SYMBOL_VOLUME_MID : LV_SYMBOL_VOLUME_MAX;
}

static bool seek_owned_by_user()
{
  return s_seekDragging || (int32_t)(s_seekHoldUntil - millis()) > 0;
}

static bool volume_owned_by_user()
{
  return s_volDragging || (int32_t)(s_volHoldUntil - millis()) > 0;
}

static void refresh_progress()
{
  if (seek_owned_by_user()) return; // the finger decides where the knob sits

  const NowPlaying &np = state_np();
  char buf[16];
  uint32_t pos = state_position_ms();

  ui_fmt_time(pos, buf, sizeof(buf));
  lv_label_set_text(t_elapsed_label, buf);

  ui_fmt_time(np.durMs, buf, sizeof(buf));
  lv_label_set_text(t_total_label, buf);

  // Track the position in whole seconds so a long track still scrubs smoothly;
  // percent alone would quantise a 4-minute song to ~2.4 s per step.
  lv_slider_set_range(progress_slider, 0, np.durMs ? (int32_t)(np.durMs / 1000) : 1);
  lv_slider_set_value(progress_slider, (int32_t)(pos / 1000), LV_ANIM_OFF);
}

static void refresh_volume()
{
  if (volume_owned_by_user()) return;

  uint8_t v = state_np().volume;
  lv_slider_set_value(vol_slider, v, LV_ANIM_OFF);
  lv_label_set_text_fmt(vol_label, "%d", v);
  lv_label_set_text(vol_icon_label, volume_symbol(v));
}

// The title scrolls, and lv_label_set_text restarts that animation - so at
// 2.5 frames a second a long title would freeze on its first few characters
// forever. Only rewrite when the track behind it actually changed.
static void sync_track_text()
{
  const NowPlaying &np = state_np();
  const char *title;
  const char *artist = "";

  if (!state_link_up())
  {
    // Two different problems that look identical from the sofa. With no
    // network the panel cannot be reached at all and the fix is the cable;
    // with a network it is reachable and the bridge is simply not running.
    title = link_needs_network() ? "Ag yok - USB kablosunu tak"
                                 : "Kopru calismiyor";
  }
  else if (!np.hasSession)
  {
    title = state_sources().lock >= 0 ? "Kilitli kaynak susuyor" : "Calan bir sey yok";
  }
  else
  {
    title = np.title[0] ? np.title : "--";
    artist = np.artist;
  }

  lv_label_set_text(title_label, title);
  lv_label_set_text(artist_label, artist);

  bool show_source = state_link_up() && np.hasSession && np.source[0];
  lv_label_set_text(source_label, show_source ? np.source : "");
  if (show_source) lv_obj_clear_flag(source_chip, LV_OBJ_FLAG_HIDDEN);
  else             lv_obj_add_flag(source_chip, LV_OBJ_FLAG_HIDDEN);
}

static void sync_now_playing()
{
  static uint32_t seen_serial = 0;
  uint32_t serial = state_track_serial();
  if (serial != seen_serial)
  {
    seen_serial = serial;
    sync_track_text();
  }

  lv_label_set_text(play_icon_label,
                    state_np().playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
  refresh_progress();
  refresh_volume();
}

// Cover art, straight from the link's reassembly buffer - no copy, LVGL reads
// the pixels in place.
static void sync_artwork()
{
  const uint8_t *pixels = state_artwork();
  if (!pixels)
  {
    lv_obj_add_flag(art_img, LV_OBJ_FLAG_HIDDEN); // fall back to the plain tile
    lv_obj_clear_flag(art_placeholder, LV_OBJ_FLAG_HIDDEN);
    return;
  }

  art_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
  art_dsc.header.always_zero = 0;
  art_dsc.header.w = ART_SIZE;
  art_dsc.header.h = ART_SIZE;
  art_dsc.data_size = ART_BYTES;
  art_dsc.data = pixels;

  // Same descriptor address every time, so the decoded copy LVGL is holding
  // must be dropped or the previous cover would stay on screen.
  lv_img_cache_invalidate_src(&art_dsc);
  lv_img_set_src(art_img, &art_dsc);
  lv_obj_add_flag(art_placeholder, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(art_img, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(art_img);
}

// ---- Controls ----

static void cb_seek(lv_event_t *e)
{
  lv_event_code_t code = lv_event_get_code(e);
  uint32_t target = (uint32_t)lv_slider_get_value(progress_slider) * 1000;

  if (code == LV_EVENT_PRESSED)
  {
    s_seekDragging = true;
  }
  else if (code == LV_EVENT_VALUE_CHANGED)
  {
    // Live read-out of where the finger would land, without committing to it.
    char buf[16];
    ui_fmt_time(target, buf, sizeof(buf));
    lv_label_set_text(t_elapsed_label, buf);
  }
  else if (code == LV_EVENT_PRESS_LOST)
  {
    // LVGL cancels a press without ever sending RELEASED; without this branch
    // the drag flag stays stuck and the bar stops following the song.
    s_seekDragging = false;
    refresh_progress();
  }
  else if (code == LV_EVENT_RELEASED)
  {
    s_seekDragging = false;
    const NowPlaying &np = state_np();
    if (!np.hasSession || !np.durMs)
    {
      refresh_progress();
      return;
    }
    // Assume the seek lands, so the local clock keeps running from the new
    // spot; the hold window covers the round trip during which the desktop is
    // still reporting the old position.
    state_assume_position(target);
    s_seekHoldUntil = millis() + SETTLE_MS;

    audio_click(1600.0f, 25);
    link_send_seek(target);
  }
}

static void cb_volume(lv_event_t *e)
{
  lv_event_code_t code = lv_event_get_code(e);
  uint8_t value = (uint8_t)lv_slider_get_value(vol_slider);

  if (code == LV_EVENT_PRESSED)
  {
    s_volDragging = true;
  }
  else if (code == LV_EVENT_VALUE_CHANGED)
  {
    lv_label_set_text_fmt(vol_label, "%d", value);
    lv_label_set_text(vol_icon_label, volume_symbol(value));
    // Follow the finger, but LVGL fires this per pixel - throttle so a fast
    // drag cannot outrun the link.
    uint32_t now = millis();
    if (now - s_volSentAtMs >= 60)
    {
      s_volSentAtMs = now;
      state_assume_volume(value);
      link_send_volume(value);
    }
  }
  else if (code == LV_EVENT_PRESS_LOST || code == LV_EVENT_RELEASED)
  {
    s_volDragging = false;
    s_volHoldUntil = millis() + SETTLE_MS;
    state_assume_volume(value);
    lv_label_set_text_fmt(vol_label, "%d", value);
    // The final value always goes out, throttled or not.
    if (code == LV_EVENT_RELEASED) link_send_volume(value);
  }
}

// The header carries the same three buttons, so the commands live in ui.cpp
// and both callers repaint from the model afterwards.
static void cb_prev(lv_event_t *e) { ui_cmd_prev(); }
static void cb_next(lv_event_t *e) { ui_cmd_next(); }
static void cb_play_pause(lv_event_t *e) { ui_cmd_toggle(); }

// ---- Layout ----
// 456 x 210, in three bands: the track, the timeline, the controls.
#define TRACK_TEXT_W (UI_PAGE_W - ART_SIZE - 14)

static void build_track_band(lv_obj_t *page)
{
  lv_obj_t *row = ui_row(page, ART_SIZE, 14);

  // The cover sits in a rounded, filled tile: the fill is the placeholder for
  // tracks with no artwork, and clip_corner rounds the photo to match it.
  lv_obj_t *art = lv_obj_create(row);
  lv_obj_remove_style_all(art);
  lv_obj_add_style(art, &st_card, 0);
  lv_obj_set_size(art, ART_SIZE, ART_SIZE);
  lv_obj_set_style_radius(art, 12, 0);
  lv_obj_set_style_border_width(art, 0, 0);
  lv_obj_set_style_clip_corner(art, true, 0);
  lv_obj_clear_flag(art, LV_OBJ_FLAG_SCROLLABLE);

  art_placeholder = ui_label(art, LV_SYMBOL_AUDIO, &lv_font_montserrat_28, &st_text_faint);
  lv_obj_center(art_placeholder);

  art_img = lv_img_create(art);
  lv_obj_center(art_img);
  lv_obj_add_flag(art_img, LV_OBJ_FLAG_HIDDEN); // until a cover arrives

  lv_obj_t *col = ui_col(row, 7);

  // Real track names run far past the panel, so the labels are capped at the
  // width left over beside the cover and long titles scroll instead.
  title_label = ui_label(col, "--", &lv_font_montserrat_20, &st_text);
  lv_obj_set_width(title_label, TRACK_TEXT_W);
  lv_label_set_long_mode(title_label, LV_LABEL_LONG_SCROLL_CIRCULAR);

  artist_label = ui_label(col, "", &lv_font_montserrat_16, &st_text_dim);
  lv_obj_set_width(artist_label, TRACK_TEXT_W);
  lv_label_set_long_mode(artist_label, LV_LABEL_LONG_DOT);

  // Which app the sound is coming from belongs next to the track, not with the
  // link state up in the header.
  source_chip = ui_box(col);
  lv_obj_add_style(source_chip, &st_chip, 0);
  lv_obj_set_size(source_chip, LV_SIZE_CONTENT, 22);
  lv_obj_set_style_pad_hor(source_chip, 10, 0);
  lv_obj_set_flex_flow(source_chip, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(source_chip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(source_chip, LV_OBJ_FLAG_HIDDEN);

  source_label = ui_label(source_chip, "", &lv_font_montserrat_14, &st_text_accent);
}

static void build_timeline_band(lv_obj_t *page)
{
  lv_obj_t *row = ui_row(page, 24, 10);

  t_elapsed_label = ui_label(row, "0:00", &lv_font_montserrat_14, &st_text_faint);
  lv_obj_set_width(t_elapsed_label, 38);

  progress_slider = ui_slider(row, 8);
  lv_obj_set_flex_grow(progress_slider, 1);
  lv_slider_set_range(progress_slider, 0, 1);
  lv_slider_set_value(progress_slider, 0, LV_ANIM_OFF);
  lv_obj_add_event_cb(progress_slider, cb_seek, LV_EVENT_PRESSED, NULL);
  lv_obj_add_event_cb(progress_slider, cb_seek, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_add_event_cb(progress_slider, cb_seek, LV_EVENT_RELEASED, NULL);
  lv_obj_add_event_cb(progress_slider, cb_seek, LV_EVENT_PRESS_LOST, NULL);

  t_total_label = ui_label(row, "0:00", &lv_font_montserrat_14, &st_text_faint);
  lv_obj_set_width(t_total_label, 38);
  lv_obj_set_style_text_align(t_total_label, LV_TEXT_ALIGN_RIGHT, 0);
}

static void build_control_band(lv_obj_t *page)
{
  lv_obj_t *row = ui_row(page, 60, 24);

  // Transport left, level right: one control bar rather than a stack of rows,
  // which is what buys the cover its 96 px further up.
  lv_obj_t *transport = ui_box(row);
  lv_obj_set_size(transport, 180, 60);
  lv_obj_set_flex_flow(transport, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(transport, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(transport, 16, 0);

  lv_obj_t *btn_prev = ui_circle_btn(transport, 44, LV_SYMBOL_PREV, &lv_font_montserrat_16, false, NULL);
  lv_obj_t *btn_play = ui_circle_btn(transport, 56, LV_SYMBOL_PLAY, &lv_font_montserrat_20, true, &play_icon_label);
  lv_obj_t *btn_next = ui_circle_btn(transport, 44, LV_SYMBOL_NEXT, &lv_font_montserrat_16, false, NULL);

  lv_obj_add_event_cb(btn_prev, cb_prev, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(btn_play, cb_play_pause, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(btn_next, cb_next, LV_EVENT_CLICKED, NULL);

  lv_obj_t *level = ui_box(row);
  lv_obj_set_height(level, 40);
  lv_obj_set_flex_grow(level, 1);
  lv_obj_set_flex_flow(level, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(level, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(level, 10, 0);

  vol_icon_label = ui_label(level, LV_SYMBOL_VOLUME_MAX, &lv_font_montserrat_16, &st_text_dim);
  lv_obj_set_width(vol_icon_label, 20);

  vol_slider = ui_slider(level, 10);
  lv_obj_set_flex_grow(vol_slider, 1);
  lv_slider_set_range(vol_slider, 0, 100);
  lv_slider_set_value(vol_slider, 0, LV_ANIM_OFF);
  lv_obj_add_event_cb(vol_slider, cb_volume, LV_EVENT_PRESSED, NULL);
  lv_obj_add_event_cb(vol_slider, cb_volume, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_add_event_cb(vol_slider, cb_volume, LV_EVENT_RELEASED, NULL);
  lv_obj_add_event_cb(vol_slider, cb_volume, LV_EVENT_PRESS_LOST, NULL);

  vol_label = ui_label(level, "0", &lv_font_montserrat_14, &st_text_faint);
  lv_obj_set_width(vol_label, 30);
  lv_obj_set_style_text_align(vol_label, LV_TEXT_ALIGN_RIGHT, 0);
}

void ui_player_build(lv_obj_t *page)
{
  build_track_band(page);
  build_timeline_band(page);
  build_control_band(page);

  state_observe(ST_NOW_PLAYING, sync_now_playing);
  state_observe(ST_ARTWORK, sync_artwork);

  sync_track_text();
}

void ui_player_tick()
{
  if (!state_has_frame() || !state_link_up()) return;
  refresh_progress();
  refresh_volume();
}
