#include "ui.h"
#include "ui_internal.h"
#include "state.h"
#include "audio.h"
#include "battery.h"
#include <Arduino.h>
#include <stdio.h>

#define PAGE_COUNT 3

static lv_obj_t *s_tiles;
static lv_obj_t *s_dot[PAGE_COUNT];
static int s_page = 0;

static lv_obj_t *s_status_group;  // the dot and the state word
static lv_obj_t *s_link_dot;
static lv_obj_t *s_state_label;
static lv_obj_t *s_mini_group;    // transport + time, shown away from the player
static lv_obj_t *s_mini_play_icon;
static lv_obj_t *s_mini_time;
static lv_obj_t *s_head_bar;      // playback position, drawn into the hairline
static lv_obj_t *s_batt_label;    // the panel's own pack, not the headset's
static lv_obj_t *s_clock_label;
static lv_obj_t *s_header;
static lv_obj_t *s_theme_btn;
static lv_obj_t *s_menu_btn;
static lv_obj_t *s_moon;          // crescent bite out of the theme button's disc

// ---- Shared transport ----

void ui_fmt_time(uint32_t ms, char *out, size_t cap)
{
  uint32_t total = ms / 1000;
  snprintf(out, cap, "%u:%02u", total / 60, total % 60);
}

void ui_cmd_prev()
{
  audio_click(1800.0f, 30);
  link_send(CMD_PREV);
}

void ui_cmd_next()
{
  audio_click(1800.0f, 30);
  link_send(CMD_NEXT);
}

void ui_cmd_toggle()
{
  // Flip immediately so the button feels responsive; the next frame from the
  // desktop is authoritative and corrects us if the command was swallowed
  // (nothing playing, app closed, and so on).
  bool assume_playing = !state_np().playing;
  state_assume_playing(assume_playing);
  audio_click(assume_playing ? 2200.0f : 1400.0f, 40);
  link_send(CMD_TOGGLE);
  state_notify(ST_NOW_PLAYING); // the page and the header both hold a play icon
}

// ---- Header ----

// Away from the player page the header stops describing playback and starts
// driving it - but only while there is something to drive. With the bridge
// down or nothing playing there is no transport to offer, so the state word
// comes back and says why.
static bool transport_mode()
{
  return s_page != 0 && state_link_up() && state_np().hasSession;
}

static void sync_head_bar()
{
  const NowPlaying &np = state_np();
  uint32_t pos = state_position_ms();
  char elapsed[16], total[16];

  ui_fmt_time(pos, elapsed, sizeof(elapsed));
  if (np.durMs)
  {
    ui_fmt_time(np.durMs, total, sizeof(total));
    lv_label_set_text_fmt(s_mini_time, "%s / %s", elapsed, total);
    lv_bar_set_value(s_head_bar, (int32_t)((uint64_t)pos * 1000 / np.durMs), LV_ANIM_OFF);
  }
  else
  {
    // A live stream has no end; showing "0:00" for one would be a lie.
    lv_label_set_text(s_mini_time, elapsed);
    lv_bar_set_value(s_head_bar, 0, LV_ANIM_OFF);
  }
}

static void sync_status()
{
  const NowPlaying &np = state_np();
  bool mini = transport_mode();

  if (mini)
  {
    lv_obj_add_flag(s_status_group, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_mini_group, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_head_bar, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_mini_play_icon, np.playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    sync_head_bar();
    return;
  }

  lv_obj_add_flag(s_mini_group, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(s_head_bar, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(s_status_group, LV_OBJ_FLAG_HIDDEN);

  uint32_t colour;
  const char *word;
  if (!state_link_up())    { colour = theme().warn;    word = "BAGLI DEGIL"; }
  else if (!np.hasSession) { colour = theme().ok;      word = "BOSTA"; }
  else if (np.playing)     { colour = theme().accent;  word = "CALIYOR"; }
  else                     { colour = theme().textDim; word = "DURAKLADI"; }

  lv_obj_set_style_bg_color(s_link_dot, lv_color_hex(colour), 0);
  lv_label_set_text(s_state_label, word);
}

static void cb_mini_prev(lv_event_t *e) { ui_cmd_prev(); }
static void cb_mini_next(lv_event_t *e) { ui_cmd_next(); }
static void cb_mini_toggle(lv_event_t *e) { ui_cmd_toggle(); }

// The panel's own pack. Deliberately unlike SysInfo::battery, which is the
// desktop's headset and lives on the system page - this one is about whether
// the panel in your hand is about to go dark.
//
// No percentage while the cable is in. Charge current lifts the cell about
// 190 mV through its own resistance, and the panel's load leaves the pack at
// the same moment, so the discharge curve reads the result far too high - the
// same pack showed 4% on battery and 30% a second after plugging in. A number
// that jumps 26 points on a cable is worse than no number, so charging shows
// a filling-battery animation instead - it says "charging" without claiming a
// level the voltage can't back up. Once the charger reaches its CV point the
// animation stops on a static "DOLU": there is nothing left to watch fill.
static void sync_battery()
{
  int8_t pct = battery_percent();
  if (pct < 0)
  {
    lv_label_set_text(s_batt_label, "");
    return;
  }

  if (battery_charging())
  {
    if (battery_full())
    {
      lv_label_set_text_fmt(s_batt_label, "%s %s", LV_SYMBOL_BATTERY_FULL, "DOLU");
    }
    else
    {
      static const char *FRAMES[] = {
        LV_SYMBOL_BATTERY_EMPTY, LV_SYMBOL_BATTERY_1, LV_SYMBOL_BATTERY_2,
        LV_SYMBOL_BATTERY_3, LV_SYMBOL_BATTERY_FULL,
      };
      const uint32_t FRAME_N  = sizeof(FRAMES) / sizeof(FRAMES[0]);
      const uint32_t STEP_MS  = 450;
      uint32_t frame = (millis() / STEP_MS) % FRAME_N;
      lv_label_set_text_fmt(s_batt_label, "%s %s", LV_SYMBOL_CHARGE, FRAMES[frame]);
    }
    lv_obj_set_style_text_color(s_batt_label, lv_color_hex(theme().accent), 0);
    return;
  }

  const char *sym = pct >= 80 ? LV_SYMBOL_BATTERY_FULL
                    : pct >= 55 ? LV_SYMBOL_BATTERY_3
                    : pct >= 30 ? LV_SYMBOL_BATTERY_2
                    : pct >= 15 ? LV_SYMBOL_BATTERY_1
                                : LV_SYMBOL_BATTERY_EMPTY;

  lv_label_set_text_fmt(s_batt_label, "%s %d%%", sym, pct);

  // Below 15% the cell has about an hour left and then falls off a cliff -
  // 360 mV in the last stretch, measured. That is worth a colour.
  lv_obj_set_style_text_color(s_batt_label,
                              lv_color_hex(pct < 15 ? theme().warn : theme().textDim), 0);
}

static void sync_clock()
{
  lv_label_set_text(s_clock_label,
                    state_has_sys() && state_sys().clock[0] ? state_sys().clock : "--:--");
}

// Dark shows a crescent, light a full disc. The bite is a circle filled with
// the button's own colour, so it only has to be repainted when that changes.
static void sync_theme_btn()
{
  lv_obj_set_style_bg_color(s_moon, lv_color_hex(theme().surfaceAlt), 0);
  if (theme_mode() == THEME_DARK) lv_obj_clear_flag(s_moon, LV_OBJ_FLAG_HIDDEN);
  else                            lv_obj_add_flag(s_moon, LV_OBJ_FLAG_HIDDEN);
}

static void cb_menu(lv_event_t *e)
{
  audio_click(2000.0f, 25);
  ui_menu_toggle();
}

static void cb_theme(lv_event_t *e)
{
  audio_click(2400.0f, 25);
  theme_toggle();
  link_log("tema: %s", theme_mode() == THEME_DARK ? "koyu" : "acik");
}

static void build_header(lv_obj_t *scr)
{
  lv_obj_t *header = lv_obj_create(scr);
  s_header = header;
  lv_obj_remove_style_all(header);
  lv_obj_add_style(header, &st_header, 0);
  lv_obj_set_pos(header, 0, 0);
  lv_obj_set_size(header, UI_W, UI_HEADER_H);
  lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_left(header, UI_PAD_X, 0);
  lv_obj_set_style_pad_right(header, 5, 0);
  lv_obj_set_style_pad_column(header, 9, 0);
  lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);

  // Two things can stand at the left of the bar, never both: what the desktop
  // is doing, or the controls for it.
  s_status_group = ui_box(header);
  lv_obj_set_size(s_status_group, LV_SIZE_CONTENT, 24);
  lv_obj_set_flex_flow(s_status_group, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(s_status_group, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(s_status_group, 9, 0);

  s_link_dot = ui_dot(s_status_group, 9);
  s_state_label = ui_label(s_status_group, "BAGLANIYOR", &lv_font_montserrat_14, &st_text);
  lv_obj_set_style_text_letter_space(s_state_label, 1, 0);

  s_mini_group = ui_box(header);
  lv_obj_set_size(s_mini_group, LV_SIZE_CONTENT, 30);
  lv_obj_set_flex_flow(s_mini_group, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(s_mini_group, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(s_mini_group, 7, 0);
  lv_obj_add_flag(s_mini_group, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t *mini_prev = ui_circle_btn(s_mini_group, 28, LV_SYMBOL_PREV, &lv_font_montserrat_14, false, NULL);
  lv_obj_t *mini_play = ui_circle_btn(s_mini_group, 30, LV_SYMBOL_PLAY, &lv_font_montserrat_14, true, &s_mini_play_icon);
  lv_obj_t *mini_next = ui_circle_btn(s_mini_group, 28, LV_SYMBOL_NEXT, &lv_font_montserrat_14, false, NULL);
  lv_obj_add_event_cb(mini_prev, cb_mini_prev, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(mini_play, cb_mini_toggle, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(mini_next, cb_mini_next, LV_EVENT_CLICKED, NULL);

  s_mini_time = ui_label(s_mini_group, "0:00", &lv_font_montserrat_14, &st_text_dim);
  lv_obj_set_style_pad_left(s_mini_time, 4, 0);

  lv_obj_t *spacer = ui_box(header);
  lv_obj_set_height(spacer, 1);
  lv_obj_set_flex_grow(spacer, 1);

  // Left of the clock on purpose. The right of the bar has 7 px of slack once
  // the theme and menu buttons are placed - log_layout() measures it - while
  // the spacer here is 251 px wide even with the transport showing. Putting
  // the badge in the spacer costs the right edge nothing.
  s_batt_label = ui_label(header, "", &lv_font_montserrat_14, &st_text_dim);

  s_clock_label = ui_label(header, "--:--", &lv_font_montserrat_16, &st_text_dim);

  // Top right, as far from the pages' own controls as the panel allows.
  lv_obj_t *btn = lv_btn_create(header);
  s_theme_btn = btn;
  lv_obj_remove_style_all(btn);
  lv_obj_add_style(btn, &st_btn, 0);
  lv_obj_add_style(btn, &st_btn_pressed, LV_STATE_PRESSED);
  lv_obj_set_size(btn, 32, 32);
  lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
  lv_obj_add_event_cb(btn, cb_theme, LV_EVENT_CLICKED, NULL);

  lv_obj_t *disc = ui_box(btn);
  lv_obj_set_size(disc, 16, 16);
  lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
  lv_obj_add_style(disc, &st_indicator, 0);
  lv_obj_center(disc);

  s_moon = ui_box(disc);
  lv_obj_set_size(s_moon, 13, 13);
  lv_obj_set_style_radius(s_moon, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(s_moon, LV_OPA_COVER, 0);
  lv_obj_align(s_moon, LV_ALIGN_CENTER, 5, -3);

  // Right of the theme toggle: the way to the desktop's own apps.
  s_menu_btn = ui_circle_btn(header, 32, LV_SYMBOL_LIST, &lv_font_montserrat_14, false, NULL);
  lv_obj_add_event_cb(s_menu_btn, cb_menu, LV_EVENT_CLICKED, NULL);

  // Position, drawn as the header's own hairline filling up with accent. It
  // belongs to the screen rather than the bar so the header's padding cannot
  // shorten it, and it is created after the header so it lands on top.
  s_head_bar = lv_bar_create(scr);
  lv_obj_remove_style_all(s_head_bar);           // leaves the track invisible
  lv_obj_add_style(s_head_bar, &st_indicator, LV_PART_INDICATOR);
  lv_obj_set_size(s_head_bar, UI_W, 3);
  lv_obj_set_pos(s_head_bar, 0, UI_HEADER_H - 3);
  lv_bar_set_range(s_head_bar, 0, 1000);         // per mille, so no re-ranging per track
  lv_bar_set_value(s_head_bar, 0, LV_ANIM_OFF);
  lv_obj_add_flag(s_head_bar, LV_OBJ_FLAG_HIDDEN);
}

// ---- Pages ----

static lv_obj_t *make_page(uint8_t col, lv_dir_t dir, lv_coord_t gap)
{
  lv_obj_t *page = lv_tileview_add_tile(s_tiles, col, 0, dir);
  lv_obj_add_style(page, &st_screen, 0);
  lv_obj_set_style_pad_left(page, UI_PAD_X, 0);
  lv_obj_set_style_pad_right(page, UI_PAD_X, 0);
  lv_obj_set_style_pad_top(page, UI_PAD_TOP, 0);
  lv_obj_set_style_pad_bottom(page, UI_PAD_BOTTOM, 0);
  lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(page, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(page, gap, 0);
  // The tile scrolls horizontally to change page; it must not also scroll its
  // own contents, or a mistimed swipe leaves the page shifted.
  lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
  return page;
}

static void sync_dots()
{
  lv_obj_t *active = lv_tileview_get_tile_act(s_tiles);
  if (!active) return;
  lv_coord_t w = lv_obj_get_width(s_tiles);
  s_page = w ? lv_obj_get_x(active) / w : 0;

  for (int i = 0; i < PAGE_COUNT; i++)
  {
    bool here = (i == s_page);
    // The live page is a stretched pill, the others stay dots - readable from
    // across a desk in a way three same-sized circles are not.
    lv_obj_set_width(s_dot[i], here ? 16 : 6);
    if (here) lv_obj_add_state(s_dot[i], LV_STATE_CHECKED);
    else      lv_obj_clear_state(s_dot[i], LV_STATE_CHECKED);
  }
}

static void cb_page_changed(lv_event_t *e)
{
  sync_dots();
  sync_status(); // which half of the header is on depends on the page
}

static void build_dots(lv_obj_t *scr)
{
  lv_obj_t *dots = ui_box(scr);
  lv_obj_set_size(dots, 90, 8);
  lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -5);
  lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(dots, 7, 0);
  lv_obj_clear_flag(dots, LV_OBJ_FLAG_CLICKABLE);

  for (int i = 0; i < PAGE_COUNT; i++)
  {
    s_dot[i] = ui_box(dots);
    lv_obj_set_size(s_dot[i], 6, 6);
    lv_obj_set_style_radius(s_dot[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_add_style(s_dot[i], &st_muted_fill, 0);
    lv_obj_add_style(s_dot[i], &st_indicator, LV_STATE_CHECKED);
  }
}

// LVGL will happily lay a row out past the bottom of a page and nothing on
// screen says so - the content is simply clipped. Measure instead: print what
// each page actually used, and let the bridge log carry it to the desk.
static void log_layout()
{
  lv_obj_update_layout(s_tiles);
  static const char *name[PAGE_COUNT] = {"calan", "sistem", "cihazlar"};
  const lv_coord_t limit = UI_PAD_TOP + UI_PAGE_H;

  for (int i = 0; i < PAGE_COUNT; i++)
  {
    lv_obj_t *page = lv_obj_get_child(s_tiles, i);
    if (!page) continue;

    lv_coord_t used = 0;
    uint32_t n = lv_obj_get_child_cnt(page);
    for (uint32_t c = 0; c < n; c++)
    {
      lv_obj_t *child = lv_obj_get_child(page, c);
      lv_coord_t bottom = lv_obj_get_y(child) + lv_obj_get_height(child);
      if (bottom > used) used = bottom;
    }
    link_log("ui: %s sayfasi %d/%d px%s", name[i], (int)used, (int)limit,
                  used > limit ? "  TASIYOR" : "");
  }

  // The header carries its busier half only away from the player page, and it
  // is hidden at boot - so show it for one measurement rather than finding out
  // on the panel that the transport pushed the clock off the edge.
  lv_obj_clear_flag(s_mini_group, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(s_status_group, LV_OBJ_FLAG_HIDDEN);
  lv_obj_update_layout(s_header);

  lv_coord_t mini_right = lv_obj_get_x(s_mini_group) + lv_obj_get_width(s_mini_group);
  lv_coord_t batt_left = lv_obj_get_x(s_batt_label);
  lv_coord_t clock_left = lv_obj_get_x(s_clock_label);
  lv_coord_t edge = lv_obj_get_x(s_menu_btn) + lv_obj_get_width(s_menu_btn);

  // The battery badge grows and shrinks with the digits it holds, so the gap
  // it leaves the transport is worth printing: it is the one that closes first.
  link_log("ui: ust cubuk kumanda %d px, batarya %d px, saat %d px, sag kenar %d/%d px%s%s",
                (int)mini_right, (int)batt_left, (int)clock_left,
                (int)edge, UI_W - UI_PAD_X,
                edge > UI_W - UI_PAD_X ? "  TASIYOR" : "",
                batt_left < mini_right ? "  BATARYA KUMANDAYA GIRDI" : "");

  lv_obj_add_flag(s_mini_group, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(s_status_group, LV_OBJ_FLAG_HIDDEN);
}

void ui_build()
{
  lv_obj_t *scr = lv_scr_act();
  lv_obj_add_style(scr, &st_screen, 0);
  lv_obj_set_style_pad_all(scr, 0, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

  build_header(scr);

  s_tiles = lv_tileview_create(scr);
  lv_obj_remove_style_all(s_tiles);
  lv_obj_add_style(s_tiles, &st_screen, 0);
  lv_obj_set_pos(s_tiles, 0, UI_HEADER_H);
  lv_obj_set_size(s_tiles, UI_W, UI_H - UI_HEADER_H);
  lv_obj_set_scrollbar_mode(s_tiles, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(s_tiles, cb_page_changed, LV_EVENT_VALUE_CHANGED, NULL);

  ui_player_build (make_page(0, LV_DIR_RIGHT, 12));
  ui_system_build (make_page(1, (lv_dir_t)(LV_DIR_LEFT | LV_DIR_RIGHT), 10));
  ui_devices_build(make_page(2, LV_DIR_LEFT, 10));

  // The dots ride on the screen rather than inside a page, so they stay put
  // while the pages slide underneath.
  build_dots(scr);
  sync_dots();

  // Last, so it lands on top of the pages it covers.
  ui_menu_build(scr);

  state_observe(ST_NOW_PLAYING, sync_status);
  state_observe(ST_SYSTEM, sync_clock);
  theme_on_change(sync_status);
  theme_on_change(sync_theme_btn);
  theme_on_change(sync_battery);

  sync_status();
  sync_theme_btn();
  sync_battery();
  log_layout();

  link_log("tema: %s (kayitli)", theme_mode() == THEME_DARK ? "koyu" : "acik");
}

void ui_tick()
{
  static uint32_t last = 0;
  uint32_t now = millis();
  if (now - last < 250) return;
  last = now;

  // The panel boots before the bridge opens the port, so the report printed in
  // ui_build() usually falls on the floor. Print it again whenever the bridge
  // turns up - that is the copy that reaches bridge.log.
  static bool was_up = false;
  bool up = state_link_up();
  if (up && !was_up) log_layout();
  was_up = up;

  ui_player_tick();

  // Nothing pushes the pack's charge at us - there is no frame to observe and
  // no interrupt - so the badge is repainted on the same tick as everything
  // else. battery_poll() only samples once a second underneath this.
  sync_battery();

  // The header's clock of its own: the position it shows has to run between
  // frames just like the player page's bar does.
  if (transport_mode() && state_has_frame()) sync_head_bar();
}
