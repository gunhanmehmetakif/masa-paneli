/*******************************************************************************
 * ui_internal.h - shared between the UI translation units only.
 *
 * The widget factory below exists so the three pages describe layout, not
 * styling: every builder returns something already wearing the theme's shared
 * styles, so a colour is never named twice.
 ******************************************************************************/
#pragma once
#include <lvgl.h>
#include "theme.h"

// ---- Geometry. 480x272, and every page gets the same rectangle. ----
#define UI_W          480
#define UI_H          272
#define UI_HEADER_H    38
#define UI_PAD_X       12
#define UI_PAD_TOP      8
#define UI_PAD_BOTTOM  16   /* leaves the strip the page dots ride in */
#define UI_PAGE_W     (UI_W - 2 * UI_PAD_X)                             /* 456 */
#define UI_PAGE_H     (UI_H - UI_HEADER_H - UI_PAD_TOP - UI_PAD_BOTTOM) /* 210 */

// ---- Widget factory ----

// Invisible, unscrollable container - the thing flex layouts are built from.
lv_obj_t *ui_box(lv_obj_t *parent);

lv_obj_t *ui_row(lv_obj_t *parent, lv_coord_t h, lv_coord_t gap);
lv_obj_t *ui_col(lv_obj_t *parent, lv_coord_t gap);

// Raised surface: fill, radius, hairline, and a column layout inside.
lv_obj_t *ui_card(lv_obj_t *parent, lv_coord_t w, lv_coord_t h,
                  lv_coord_t pad, lv_coord_t gap);

lv_obj_t *ui_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                   lv_style_t *tone);

// Section heading: small, faint, letter-spaced.
lv_obj_t *ui_caption(lv_obj_t *parent, const char *text);

lv_obj_t *ui_circle_btn(lv_obj_t *parent, lv_coord_t d, const char *symbol,
                        const lv_font_t *font, bool primary, lv_obj_t **out_label);

lv_obj_t *ui_slider(lv_obj_t *parent, lv_coord_t h);
lv_obj_t *ui_bar(lv_obj_t *parent, lv_coord_t h);

// Filled circle. Callers that tint it by state own the colour.
lv_obj_t *ui_dot(lv_obj_t *parent, lv_coord_t d);

// One entry in a choose-one row. They share the row equally rather than sizing
// to their text, so the row stays put as device names come and go.
lv_obj_t *ui_choice(lv_obj_t *parent, lv_event_cb_t cb, int index, lv_obj_t **out_label);

// `active` is what the machine is doing now, `pinned` is what the user chose;
// the same thing for outputs, deliberately different for sources.
void ui_choice_state(lv_obj_t *btn, lv_obj_t *label, bool active, bool pinned);

// ---- Shared behaviour ----
// The player page and the header's mini control drive the same transport, so
// the command lives once and both call it. Each one repaints from the model
// afterwards rather than from what it just sent.
void ui_fmt_time(uint32_t ms, char *out, size_t cap);
void ui_cmd_prev();
void ui_cmd_next();
void ui_cmd_toggle();

// ---- Quick-launch menu ----
// A sheet over the whole screen, so it is built last and owns its own backdrop.
void ui_menu_build(lv_obj_t *scr);
void ui_menu_toggle();
bool ui_menu_is_open();

// ---- Pages ----
void ui_player_build(lv_obj_t *page);
void ui_player_tick();
void ui_system_build(lv_obj_t *page);
void ui_devices_build(lv_obj_t *page);
