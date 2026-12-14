#include "ui_internal.h"
#include "state.h"
#include "audio.h"

// One button per entry the bridge can list, built up front and hidden until a
// list arrives: creating widgets from a link callback would mean allocating on
// the LVGL thread every few seconds for no gain.
static lv_obj_t *out_btn[DEV_MAX];
static lv_obj_t *out_label[DEV_MAX];
static lv_obj_t *src_btn[DEV_MAX + 1];    // +1 for the "Oto" entry
static lv_obj_t *src_label[DEV_MAX + 1];

static void sync_devices()
{
  const DeviceList &outs = state_outputs();
  for (int i = 0; i < DEV_MAX; i++)
  {
    if (i >= outs.count)
    {
      lv_obj_add_flag(out_btn[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_label_set_text(out_label[i], outs.names[i]);
    // For an output there is nothing to distinguish: what Windows uses is what
    // the user picked.
    ui_choice_state(out_btn[i], out_label[i], i == outs.active, i == outs.active);
    lv_obj_clear_flag(out_btn[i], LV_OBJ_FLAG_HIDDEN);
  }

  const DeviceList &srcs = state_sources();
  // Slot 0 is always "Oto"; the sessions follow it.
  ui_choice_state(src_btn[0], src_label[0], srcs.lock < 0, srcs.lock < 0);
  lv_obj_clear_flag(src_btn[0], LV_OBJ_FLAG_HIDDEN);

  for (int i = 0; i < DEV_MAX; i++)
  {
    lv_obj_t *btn = src_btn[i + 1];
    if (i >= srcs.count)
    {
      lv_obj_add_flag(btn, LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_label_set_text(src_label[i + 1], srcs.names[i]);
    // Here the two facts differ: the fill is whatever is making sound, the ring
    // is what the user pinned.
    ui_choice_state(btn, src_label[i + 1], i == srcs.active, i == srcs.lock);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_HIDDEN);
  }
}

static void cb_output(lv_event_t *e)
{
  int index = (int)(intptr_t)lv_event_get_user_data(e);
  if (index < 0 || index >= state_outputs().count) return;
  audio_click(2000.0f, 30);
  // Paint the choice straight away; the bridge confirms it on the next list.
  state_assume_output((uint8_t)index);
  sync_devices();
  link_send_output((uint8_t)index);
}

static void cb_source(lv_event_t *e)
{
  // Slot 0 is "Oto", so the session index is one less.
  int slot = (int)(intptr_t)lv_event_get_user_data(e);
  int index = slot - 1;
  if (index >= state_sources().count) return;
  audio_click(index < 0 ? 1400.0f : 2000.0f, 30);
  state_assume_source_lock((int8_t)index);
  sync_devices();
  link_send_source((int8_t)index);
}

// A choose-one card: caption above, the row of entries below sharing the full
// width. Giving each picker its own page is what makes the buttons wide enough
// for a device name to survive.
static lv_obj_t *make_picker(lv_obj_t *page, const char *caption)
{
  lv_obj_t *card = ui_card(page, lv_pct(100), 84, 10, 8);
  ui_caption(card, caption);

  lv_obj_t *row = ui_row(card, 38, 8);
  return row;
}

void ui_devices_build(lv_obj_t *page)
{
  lv_obj_t *outs = make_picker(page, "SES CIKISI");
  for (int i = 0; i < DEV_MAX; i++)
  {
    out_btn[i] = ui_choice(outs, cb_output, i, &out_label[i]);
    lv_obj_add_flag(out_btn[i], LV_OBJ_FLAG_HIDDEN);
  }

  lv_obj_t *srcs = make_picker(page, "KAYNAK");
  for (int i = 0; i < DEV_MAX + 1; i++)
  {
    src_btn[i] = ui_choice(srcs, cb_source, i, &src_label[i]);
    lv_obj_add_flag(src_btn[i], LV_OBJ_FLAG_HIDDEN);
  }
  lv_label_set_text(src_label[0], "Oto");
  lv_obj_clear_flag(src_btn[0], LV_OBJ_FLAG_HIDDEN);

  lv_obj_t *hint = ui_label(page, "Oto: bilgisayarda ne calarsa panel onu izler",
                            &lv_font_montserrat_14, &st_text_faint);
  lv_obj_set_width(hint, lv_pct(100));
  lv_label_set_long_mode(hint, LV_LABEL_LONG_DOT);

  state_observe(ST_DEVICES, sync_devices);
  sync_devices();
}
