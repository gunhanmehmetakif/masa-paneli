#include "ui_internal.h"

lv_obj_t *ui_box(lv_obj_t *parent)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

lv_obj_t *ui_row(lv_obj_t *parent, lv_coord_t h, lv_coord_t gap)
{
  lv_obj_t *row = ui_box(parent);
  lv_obj_set_size(row, lv_pct(100), h);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, gap, 0);
  return row;
}

lv_obj_t *ui_col(lv_obj_t *parent, lv_coord_t gap)
{
  lv_obj_t *col = ui_box(parent);
  lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(col, gap, 0);
  return col;
}

lv_obj_t *ui_card(lv_obj_t *parent, lv_coord_t w, lv_coord_t h,
                  lv_coord_t pad, lv_coord_t gap)
{
  lv_obj_t *card = lv_obj_create(parent);
  lv_obj_remove_style_all(card);
  lv_obj_add_style(card, &st_card, 0);
  lv_obj_set_size(card, w, h);
  lv_obj_set_style_pad_all(card, pad, 0);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(card, gap, 0);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  return card;
}

lv_obj_t *ui_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                   lv_style_t *tone)
{
  lv_obj_t *l = lv_label_create(parent);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  if (tone) lv_obj_add_style(l, tone, 0);
  return l;
}

lv_obj_t *ui_caption(lv_obj_t *parent, const char *text)
{
  lv_obj_t *l = ui_label(parent, text, &lv_font_montserrat_14, &st_text_faint);
  lv_obj_set_style_text_letter_space(l, 2, 0);
  return l;
}

lv_obj_t *ui_circle_btn(lv_obj_t *parent, lv_coord_t d, const char *symbol,
                        const lv_font_t *font, bool primary, lv_obj_t **out_label)
{
  lv_obj_t *btn = lv_btn_create(parent);
  lv_obj_remove_style_all(btn);
  lv_obj_add_style(btn, primary ? &st_primary : &st_btn, 0);
  lv_obj_add_style(btn, &st_btn_pressed, LV_STATE_PRESSED);
  lv_obj_set_size(btn, d, d);
  lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);

  lv_obj_t *lbl = ui_label(btn, symbol, font, primary ? &st_text_on_accent : &st_text);
  lv_obj_center(lbl);
  if (out_label) *out_label = lbl;
  return btn;
}

// An 8 px track is far below a fingertip, so the grab area is grown well past
// what is drawn - the bar can be caught anywhere along its row.
static void style_track(lv_obj_t *o, lv_coord_t h)
{
  lv_obj_remove_style_all(o);
  lv_obj_add_style(o, &st_track, LV_PART_MAIN);
  lv_obj_add_style(o, &st_indicator, LV_PART_INDICATOR);
  lv_obj_set_height(o, h);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
}

lv_obj_t *ui_slider(lv_obj_t *parent, lv_coord_t h)
{
  lv_obj_t *s = lv_slider_create(parent);
  style_track(s, h);
  lv_obj_add_style(s, &st_knob, LV_PART_KNOB);
  lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_pad_all(s, 6, LV_PART_KNOB);
  lv_obj_set_ext_click_area(s, 14);
  return s;
}

lv_obj_t *ui_bar(lv_obj_t *parent, lv_coord_t h)
{
  lv_obj_t *b = lv_bar_create(parent);
  style_track(b, h);
  lv_bar_set_range(b, 0, 100);
  lv_bar_set_value(b, 0, LV_ANIM_OFF);
  return b;
}

lv_obj_t *ui_dot(lv_obj_t *parent, lv_coord_t d)
{
  lv_obj_t *dot = ui_box(parent);
  lv_obj_set_size(dot, d, d);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
  return dot;
}

lv_obj_t *ui_choice(lv_obj_t *parent, lv_event_cb_t cb, int index, lv_obj_t **out_label)
{
  lv_obj_t *btn = lv_btn_create(parent);
  lv_obj_remove_style_all(btn);
  lv_obj_add_style(btn, &st_btn, 0);
  lv_obj_add_style(btn, &st_btn_pressed, LV_STATE_PRESSED);
  lv_obj_add_style(btn, &st_btn_checked, LV_STATE_CHECKED);
  lv_obj_add_style(btn, &st_ring, LV_STATE_USER_1);
  lv_obj_set_height(btn, LV_PCT(100));
  lv_obj_set_flex_grow(btn, 1);
  lv_obj_set_style_pad_hor(btn, 6, 0);
  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);

  lv_obj_t *label = lv_label_create(btn);
  lv_obj_add_style(label, &st_text_dim, 0);
  lv_obj_add_style(label, &st_text, LV_STATE_CHECKED);
  lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
  lv_obj_set_width(label, lv_pct(100));
  lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(label, "");
  lv_obj_center(label);
  if (out_label) *out_label = label;
  return btn;
}

void ui_choice_state(lv_obj_t *btn, lv_obj_t *label, bool active, bool pinned)
{
  // Two orthogonal facts, so two states: the fill says what is live, the ring
  // says what the user chose. Both colours come from the theme's styles, which
  // is why nothing here has to be repainted when the theme flips.
  if (active)
  {
    lv_obj_add_state(btn, LV_STATE_CHECKED);
    lv_obj_add_state(label, LV_STATE_CHECKED);
  }
  else
  {
    lv_obj_clear_state(btn, LV_STATE_CHECKED);
    lv_obj_clear_state(label, LV_STATE_CHECKED);
  }

  if (pinned) lv_obj_add_state(btn, LV_STATE_USER_1);
  else        lv_obj_clear_state(btn, LV_STATE_USER_1);
}
