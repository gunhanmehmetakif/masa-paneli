#include "theme.h"
#include <Preferences.h>

// Dark is the default: the panel lives on a desk next to a monitor and that is
// where it spends its life. Light is the same design at the same contrast
// ratios - the roles below hold their meaning in both, so no widget has to
// know which one is on.
static const Palette PALETTE_DARK = {
    0x0A0C10,  // screen
    0x14181F,  // surface
    0x1E232C,  // surfaceAlt
    0x2A303A,  // pressed
    0x232935,  // border
    0x252B36,  // track
    0xF2F5F8,  // text
    0x9AA4B2,  // textDim
    0x646E7C,  // textFaint
    0xF0913F,  // accent
    0x3B2717,  // accentSoft
    0x0A0C10,  // onAccent
    0xFFFFFF,  // knob
    0x4ED9C0,  // ok
    0xF2545B,  // warn
};

// Not white-on-white: the page is a shade of grey so the cards read as raised.
// The accent darkens, because the dark theme's amber on white is unreadable.
static const Palette PALETTE_LIGHT = {
    0xF1F3F6,  // screen
    0xFFFFFF,  // surface
    0xE7EAEF,  // surfaceAlt
    0xD6DBE3,  // pressed
    0xDFE3E9,  // border
    0xDDE2E9,  // track
    0x161A20,  // text
    0x5A6472,  // textDim
    0x8A93A0,  // textFaint
    0xC96A15,  // accent
    0xFBE7D2,  // accentSoft
    0xFFFFFF,  // onAccent
    0xFFFFFF,  // knob
    0x0E9C86,  // ok
    0xD22F3A,  // warn
};

lv_style_t st_screen, st_card, st_header;
lv_style_t st_btn, st_btn_pressed, st_btn_checked, st_ring, st_primary, st_chip;
lv_style_t st_muted_fill;
lv_style_t st_text, st_text_dim, st_text_faint, st_text_accent, st_text_on_accent;
lv_style_t st_track, st_indicator, st_knob;

static ThemeMode s_mode = THEME_DARK;
static const Palette *s_pal = &PALETTE_DARK;

#define THEME_MAX_HOOKS 8
static ThemeHook s_hooks[THEME_MAX_HOOKS];
static uint8_t s_hookCount = 0;

static const char *NVS_NS = "sideband";
static const char *NVS_KEY = "theme";

const Palette &theme() { return *s_pal; }
ThemeMode theme_mode() { return s_mode; }

void theme_on_change(ThemeHook hook)
{
  if (s_hookCount < THEME_MAX_HOOKS) s_hooks[s_hookCount++] = hook;
}

// Everything here is theme-independent: shape, weight, spacing. Only the
// colours are rewritten later, so this runs exactly once.
// A press has to read back on a panel with no travel, so buttons dip inwards
// and fade rather than snapping to another colour.
static lv_style_transition_dsc_t s_press_trans;
static const lv_style_prop_t s_press_props[] = {
    LV_STYLE_BG_COLOR, LV_STYLE_TRANSFORM_WIDTH, LV_STYLE_TRANSFORM_HEIGHT,
    (lv_style_prop_t)0};

static void build_styles()
{
  lv_style_transition_dsc_init(&s_press_trans, s_press_props, lv_anim_path_ease_out, 90, 0, NULL);

  lv_style_init(&st_screen);
  lv_style_set_bg_opa(&st_screen, LV_OPA_COVER);

  lv_style_init(&st_card);
  lv_style_set_bg_opa(&st_card, LV_OPA_COVER);
  lv_style_set_radius(&st_card, 14);
  lv_style_set_border_width(&st_card, 1);
  lv_style_set_shadow_width(&st_card, 0);

  lv_style_init(&st_header);
  lv_style_set_bg_opa(&st_header, LV_OPA_COVER);
  lv_style_set_radius(&st_header, 0);
  lv_style_set_border_width(&st_header, 1);
  lv_style_set_border_side(&st_header, LV_BORDER_SIDE_BOTTOM);

  lv_style_init(&st_btn);
  lv_style_set_bg_opa(&st_btn, LV_OPA_COVER);
  lv_style_set_radius(&st_btn, 10);
  lv_style_set_border_width(&st_btn, 0);
  lv_style_set_shadow_width(&st_btn, 0);

  lv_style_set_transition(&st_btn, &s_press_trans);

  lv_style_init(&st_btn_pressed);
  lv_style_set_bg_opa(&st_btn_pressed, LV_OPA_COVER);
  lv_style_set_transform_width(&st_btn_pressed, -2);
  lv_style_set_transform_height(&st_btn_pressed, -2);

  lv_style_init(&st_btn_checked);
  lv_style_set_bg_opa(&st_btn_checked, LV_OPA_COVER);

  // A pinned choice keeps its outline whatever else it is doing, so the ring
  // is its own state (USER_1) rather than a variant of "selected".
  lv_style_init(&st_ring);
  lv_style_set_border_width(&st_ring, 2);
  lv_style_set_border_opa(&st_ring, LV_OPA_COVER);

  lv_style_init(&st_primary);
  lv_style_set_bg_opa(&st_primary, LV_OPA_COVER);
  lv_style_set_border_width(&st_primary, 0);
  lv_style_set_shadow_width(&st_primary, 0);
  lv_style_set_transition(&st_primary, &s_press_trans);

  lv_style_init(&st_muted_fill);
  lv_style_set_bg_opa(&st_muted_fill, LV_OPA_COVER);

  lv_style_init(&st_chip);
  lv_style_set_bg_opa(&st_chip, LV_OPA_COVER);
  lv_style_set_radius(&st_chip, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&st_chip, 0);

  lv_style_init(&st_text);
  lv_style_init(&st_text_dim);
  lv_style_init(&st_text_faint);
  lv_style_init(&st_text_accent);
  lv_style_init(&st_text_on_accent);

  lv_style_init(&st_track);
  lv_style_set_bg_opa(&st_track, LV_OPA_COVER);

  lv_style_init(&st_indicator);
  lv_style_set_bg_opa(&st_indicator, LV_OPA_COVER);

  lv_style_init(&st_knob);
  lv_style_set_bg_opa(&st_knob, LV_OPA_COVER);
  lv_style_set_border_width(&st_knob, 2);
  lv_style_set_border_opa(&st_knob, LV_OPA_COVER);
}

static void apply_palette()
{
  const Palette &p = *s_pal;

  lv_style_set_bg_color(&st_screen, lv_color_hex(p.screen));

  lv_style_set_bg_color(&st_card, lv_color_hex(p.surface));
  lv_style_set_border_color(&st_card, lv_color_hex(p.border));

  lv_style_set_bg_color(&st_header, lv_color_hex(p.surface));
  lv_style_set_border_color(&st_header, lv_color_hex(p.border));

  lv_style_set_bg_color(&st_btn, lv_color_hex(p.surfaceAlt));
  lv_style_set_bg_color(&st_btn_pressed, lv_color_hex(p.pressed));
  lv_style_set_bg_color(&st_btn_checked, lv_color_hex(p.accentSoft));
  lv_style_set_border_color(&st_ring, lv_color_hex(p.accent));
  lv_style_set_bg_color(&st_primary, lv_color_hex(p.accent));
  lv_style_set_bg_color(&st_chip, lv_color_hex(p.accentSoft));
  lv_style_set_bg_color(&st_muted_fill, lv_color_hex(p.textFaint));

  lv_style_set_text_color(&st_text, lv_color_hex(p.text));
  lv_style_set_text_color(&st_text_dim, lv_color_hex(p.textDim));
  lv_style_set_text_color(&st_text_faint, lv_color_hex(p.textFaint));
  lv_style_set_text_color(&st_text_accent, lv_color_hex(p.accent));
  lv_style_set_text_color(&st_text_on_accent, lv_color_hex(p.onAccent));

  lv_style_set_bg_color(&st_track, lv_color_hex(p.track));
  lv_style_set_bg_color(&st_indicator, lv_color_hex(p.accent));
  lv_style_set_bg_color(&st_knob, lv_color_hex(p.knob));
  lv_style_set_border_color(&st_knob, lv_color_hex(p.accent));

  // NULL = every object using any style. Cheaper than it sounds: LVGL only
  // invalidates, the repaint happens in the next lv_timer_handler().
  lv_obj_report_style_change(NULL);

  for (uint8_t i = 0; i < s_hookCount; i++) s_hooks[i]();
}

void theme_init()
{
  build_styles();

  Preferences prefs;
  if (prefs.begin(NVS_NS, true))
  {
    s_mode = prefs.getUChar(NVS_KEY, THEME_DARK) == THEME_LIGHT ? THEME_LIGHT : THEME_DARK;
    prefs.end();
  }
  s_pal = (s_mode == THEME_LIGHT) ? &PALETTE_LIGHT : &PALETTE_DARK;
  apply_palette();
}

void theme_set(ThemeMode mode)
{
  if (mode == s_mode) return;
  s_mode = mode;
  s_pal = (mode == THEME_LIGHT) ? &PALETTE_LIGHT : &PALETTE_DARK;
  apply_palette();

  Preferences prefs;
  if (prefs.begin(NVS_NS, false))
  {
    prefs.putUChar(NVS_KEY, (uint8_t)mode);
    prefs.end();
  }
}

void theme_toggle()
{
  theme_set(s_mode == THEME_DARK ? THEME_LIGHT : THEME_DARK);
}
