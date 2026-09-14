#include "ui_internal.h"
#include "state.h"
#include "audio.h"
#include <string.h>

// The quick-launch menu: a sheet that drops out of the header's menu button,
// holding one tile per app the bridge said it can start. A tile is the app's
// own logo and nothing else - no name, because the logo is the thing you
// recognise from across a desk.
//
// The panel holds no paths and no app names of its own. It sends an index and
// the PC decides what that means, so adding an entry never costs a reflash.

#define TILE       60
#define TILE_GAP   10
#define TILE_COLS   3
#define SHEET_W    (TILE_COLS * TILE + (TILE_COLS - 1) * TILE_GAP + 2 * 12)

static lv_obj_t *s_backdrop;   // owns the sheet, so hiding one hides both
static lv_obj_t *s_tile[APP_MAX];
static lv_obj_t *s_tile_img[APP_MAX];
static lv_obj_t *s_tile_text[APP_MAX];
static lv_obj_t *s_empty_label;
static bool s_open = false;

// One descriptor per tile, alive for as long as its image is on screen - LVGL
// reads through it on every redraw, so it cannot be a local.
static lv_img_dsc_t s_icon_dsc[APP_MAX];

static void menu_close()
{
  if (!s_open) return;
  s_open = false;
  lv_obj_add_flag(s_backdrop, LV_OBJ_FLAG_HIDDEN);
}

static void cb_backdrop(lv_event_t *e)
{
  // Anywhere outside the sheet dismisses it - including the menu button, which
  // the backdrop now covers. That makes the button read as a toggle.
  audio_click(1500.0f, 20);
  menu_close();
}

static void cb_launch(lv_event_t *e)
{
  int index = (int)(intptr_t)lv_event_get_user_data(e);
  if (index < 0 || index >= state_apps().count) return;
  audio_click(2200.0f, 35);
  link_send_app((uint8_t)index);
  menu_close();
}

// Without a logo the tile still has to say which app it is: the name's
// initials, up to three characters, which is what fits a 60 px square.
static void set_initials(lv_obj_t *label, const char *name)
{
  char buf[4] = {0};
  int out = 0;
  bool at_word_start = true;

  for (const char *p = name; *p && out < 3; p++)
  {
    if (*p == ' ') { at_word_start = true; continue; }
    if (at_word_start)
    {
      buf[out++] = (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
      at_word_start = false;
    }
  }
  lv_label_set_text(label, out ? buf : "?");
}

static void sync_apps()
{
  const AppList &apps = state_apps();

  for (int i = 0; i < APP_MAX; i++)
  {
    if (i >= apps.count)
    {
      lv_obj_add_flag(s_tile[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_clear_flag(s_tile[i], LV_OBJ_FLAG_HIDDEN);

    const uint8_t *pixels = state_app_icon((uint8_t)i);
    if (!pixels)
    {
      set_initials(s_tile_text[i], apps.names[i]);
      lv_obj_add_flag(s_tile_img[i], LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(s_tile_text[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }

    s_icon_dsc[i].header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    s_icon_dsc[i].header.always_zero = 0;
    s_icon_dsc[i].header.w = ICON_SIZE;
    s_icon_dsc[i].header.h = ICON_SIZE;
    s_icon_dsc[i].data_size = ICON_BYTES;
    s_icon_dsc[i].data = pixels;

    // Same descriptor address every time, so the decoded copy LVGL is holding
    // has to be dropped or the previous logo would stay on screen.
    lv_img_cache_invalidate_src(&s_icon_dsc[i]);
    lv_img_set_src(s_tile_img[i], &s_icon_dsc[i]);
    lv_obj_add_flag(s_tile_text[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_tile_img[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(s_tile_img[i]);
  }

  // An empty sheet would look broken; say why it is empty instead.
  if (apps.count) lv_obj_add_flag(s_empty_label, LV_OBJ_FLAG_HIDDEN);
  else            lv_obj_clear_flag(s_empty_label, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *make_tile(lv_obj_t *parent, int index)
{
  lv_obj_t *btn = lv_btn_create(parent);
  lv_obj_remove_style_all(btn);
  lv_obj_add_style(btn, &st_btn, 0);
  lv_obj_add_style(btn, &st_btn_pressed, LV_STATE_PRESSED);
  lv_obj_set_size(btn, TILE, TILE);
  lv_obj_set_style_radius(btn, 16, 0);
  lv_obj_add_event_cb(btn, cb_launch, LV_EVENT_CLICKED, (void *)(intptr_t)index);

  s_tile_img[index] = lv_img_create(btn);
  lv_obj_center(s_tile_img[index]);
  lv_obj_add_flag(s_tile_img[index], LV_OBJ_FLAG_HIDDEN);

  s_tile_text[index] = ui_label(btn, "", &lv_font_montserrat_20, &st_text_accent);
  lv_obj_center(s_tile_text[index]);
  return btn;
}

void ui_menu_build(lv_obj_t *scr)
{
  s_backdrop = ui_box(scr);
  lv_obj_set_size(s_backdrop, UI_W, UI_H);
  lv_obj_set_pos(s_backdrop, 0, 0);
  lv_obj_set_style_bg_color(s_backdrop, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(s_backdrop, LV_OPA_50, 0);
  lv_obj_add_flag(s_backdrop, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(s_backdrop, cb_backdrop, LV_EVENT_CLICKED, NULL);
  lv_obj_add_flag(s_backdrop, LV_OBJ_FLAG_HIDDEN);

  // Hangs off the button that opened it, rather than floating in the middle.
  lv_obj_t *sheet = ui_card(s_backdrop, SHEET_W, LV_SIZE_CONTENT, 12, 8);
  lv_obj_align(sheet, LV_ALIGN_TOP_RIGHT, -UI_PAD_X, UI_HEADER_H + 6);

  ui_caption(sheet, "UYGULAMALAR");

  // Wrapping keeps the sheet three tiles wide however many the bridge offers.
  lv_obj_t *grid = ui_box(sheet);
  lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_column(grid, TILE_GAP, 0);
  lv_obj_set_style_pad_row(grid, TILE_GAP, 0);

  for (int i = 0; i < APP_MAX; i++)
  {
    s_tile[i] = make_tile(grid, i);
    lv_obj_add_flag(s_tile[i], LV_OBJ_FLAG_HIDDEN);
  }

  s_empty_label = ui_label(sheet, "kopru uygulama bildirmedi",
                           &lv_font_montserrat_14, &st_text_faint);

  state_observe(ST_APPS, sync_apps);
  sync_apps();
}

void ui_menu_toggle()
{
  if (s_open)
  {
    menu_close();
    return;
  }
  s_open = true;
  lv_obj_clear_flag(s_backdrop, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(s_backdrop);
}

bool ui_menu_is_open() { return s_open; }
