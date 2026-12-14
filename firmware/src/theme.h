/*******************************************************************************
 * theme.h - one place where every colour on the panel is decided.
 *
 * Widgets never name a hex value. They either add one of the shared styles
 * below, or - when the colour depends on live state, like a status dot that
 * follows playback - read the active palette through theme() and register a
 * hook so they get repainted when the user flips the theme.
 *
 * Switching themes is therefore a property rewrite plus one report call, not a
 * walk of the widget tree. The choice survives a reboot (NVS).
 ******************************************************************************/
#pragma once
#include <lvgl.h>
#include <stdint.h>

struct Palette
{
  uint32_t screen;      // page background
  uint32_t surface;     // card and header fill
  uint32_t surfaceAlt;  // secondary button fill
  uint32_t pressed;     // secondary button while a finger is on it
  uint32_t border;      // hairline around a surface
  uint32_t track;       // unfilled part of a slider or bar
  uint32_t text;        // primary copy
  uint32_t textDim;     // secondary copy
  uint32_t textFaint;   // captions, timestamps
  uint32_t accent;      // brand colour, primary action
  uint32_t accentSoft;  // accent at low emphasis - the fill of a chosen chip
  uint32_t onAccent;    // copy drawn on top of `accent`
  uint32_t knob;        // slider handle
  uint32_t ok;          // healthy, idle
  uint32_t warn;        // link down, battery low
};

enum ThemeMode : uint8_t
{
  THEME_DARK = 0,
  THEME_LIGHT = 1,
};

// ---- Shared styles ----
// Colour only, with the few structural properties (radius, hairline) that are
// part of the same decision. Layout stays local to each widget.
extern lv_style_t st_screen;       // the page itself
extern lv_style_t st_card;         // raised surface: fill + radius + hairline
extern lv_style_t st_header;       // full-width bar: fill + bottom hairline
extern lv_style_t st_btn;          // secondary button
extern lv_style_t st_btn_pressed;  //   ... add with LV_STATE_PRESSED
extern lv_style_t st_btn_checked;  //   ... add with LV_STATE_CHECKED
extern lv_style_t st_ring;         // accent outline, add with LV_STATE_USER_1
extern lv_style_t st_primary;      // the one accent-filled action per screen
extern lv_style_t st_chip;         // small accent-tinted pill
extern lv_style_t st_muted_fill;   // filled shape at low emphasis (idle page dot)

extern lv_style_t st_text;         // primary copy
extern lv_style_t st_text_dim;
extern lv_style_t st_text_faint;
extern lv_style_t st_text_accent;
extern lv_style_t st_text_on_accent;

extern lv_style_t st_track;        // slider / bar background, LV_PART_MAIN
extern lv_style_t st_indicator;    //   ... filled part, LV_PART_INDICATOR
extern lv_style_t st_knob;         //   ... handle, LV_PART_KNOB

const Palette &theme();
ThemeMode theme_mode();

// Build the styles and restore the saved mode. Call once, before build_ui().
void theme_init();

void theme_set(ThemeMode mode);
void theme_toggle();

// Colours that cannot live in a shared style are repainted from here.
typedef void (*ThemeHook)();
void theme_on_change(ThemeHook hook);
