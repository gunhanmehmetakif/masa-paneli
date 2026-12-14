#include "ui_internal.h"
#include "state.h"

static lv_obj_t *clock_label;
static lv_obj_t *date_label;
static lv_obj_t *net_label;
static lv_obj_t *batt_label;
static lv_obj_t *cpu_bar, *cpu_label;
static lv_obj_t *ram_bar, *ram_label;

// caption on the left, value right-aligned on the right - the shape both the
// network and the battery line share.
static lv_obj_t *make_fact(lv_obj_t *parent, const char *caption, lv_obj_t **out_value)
{
  lv_obj_t *row = ui_row(parent, 24, 8);

  lv_obj_t *name = ui_caption(row, caption);
  lv_obj_set_width(name, 44);

  lv_obj_t *value = ui_label(row, "--", &lv_font_montserrat_16, &st_text_dim);
  lv_obj_set_flex_grow(value, 1);
  lv_obj_set_width(value, 0); // let flex-grow own it
  lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(value, LV_LABEL_LONG_DOT);
  if (out_value) *out_value = value;
  return row;
}

// A labelled meter: caption, bar, percentage. The number is set large because
// on a panel read from a metre away it is the only part that carries.
static lv_obj_t *make_meter(lv_obj_t *parent, const char *caption, lv_obj_t **out_value)
{
  lv_obj_t *row = ui_row(parent, 30, 12);

  lv_obj_t *name = ui_caption(row, caption);
  lv_obj_set_width(name, 40);

  lv_obj_t *bar = ui_bar(row, 10);
  lv_obj_set_flex_grow(bar, 1);

  lv_obj_t *value = ui_label(row, "--", &lv_font_montserrat_20, &st_text);
  lv_obj_set_width(value, 56);
  lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
  if (out_value) *out_value = value;
  return bar;
}

static const char *battery_symbol(int8_t pct)
{
  if (pct >= 80) return LV_SYMBOL_BATTERY_FULL;
  if (pct >= 60) return LV_SYMBOL_BATTERY_3;
  if (pct >= 40) return LV_SYMBOL_BATTERY_2;
  if (pct >= 20) return LV_SYMBOL_BATTERY_1;
  return LV_SYMBOL_BATTERY_EMPTY;
}

static void sync_sys()
{
  if (!state_has_sys())
  {
    lv_label_set_text(clock_label, "--:--");
    return;
  }
  const SysInfo &sys = state_sys();

  lv_label_set_text(clock_label, sys.clock[0] ? sys.clock : "--:--");
  lv_label_set_text(date_label, sys.date);

  if (sys.cpu >= 0)
  {
    lv_bar_set_value(cpu_bar, sys.cpu, LV_ANIM_OFF);
    lv_label_set_text_fmt(cpu_label, "%d%%", sys.cpu);
  }
  else
  {
    lv_bar_set_value(cpu_bar, 0, LV_ANIM_OFF);
    lv_label_set_text(cpu_label, "--");
  }

  if (sys.ram >= 0)
  {
    lv_bar_set_value(ram_bar, sys.ram, LV_ANIM_OFF);
    lv_label_set_text_fmt(ram_label, "%d%%", sys.ram);
  }
  else
  {
    lv_bar_set_value(ram_bar, 0, LV_ANIM_OFF);
    lv_label_set_text(ram_label, "--");
  }

  // Megabytes once the number would otherwise run to four digits.
  if (sys.netKBs >= 1024)
    lv_label_set_text_fmt(net_label, "%u.%u MB/s", sys.netKBs / 1024,
                          (sys.netKBs % 1024) * 10 / 1024);
  else
    lv_label_set_text_fmt(net_label, "%u KB/s", sys.netKBs);

  if (sys.battery >= 0)
  {
    lv_label_set_text_fmt(batt_label, "%s  %d%%  %s",
                          battery_symbol(sys.battery), sys.battery, sys.battName);
    // Below a fifth the number is the point, so make it the loud thing. This
    // colour is picked per state, which is why the theme has to re-run us.
    lv_obj_set_style_text_color(batt_label,
        lv_color_hex(sys.battery <= 20 ? theme().warn : theme().textDim), 0);
  }
  else
  {
    lv_label_set_text(batt_label, "pil bildiren cihaz yok");
    lv_obj_set_style_text_color(batt_label, lv_color_hex(theme().textFaint), 0);
  }
}

void ui_system_build(lv_obj_t *page)
{
  // ---- top band: what time it is, and how the machine feels ----
  lv_obj_t *band = ui_row(page, 86, 10);

  lv_obj_t *when = ui_card(band, 206, 86, 12, 4);
  clock_label = ui_label(when, "--:--", &lv_font_montserrat_28, &st_text);
  date_label = ui_label(when, "", &lv_font_montserrat_14, &st_text_dim);
  lv_obj_set_width(date_label, lv_pct(100));
  lv_label_set_long_mode(date_label, LV_LABEL_LONG_DOT);

  lv_obj_t *health = ui_card(band, 0, 86, 10, 8);
  lv_obj_set_flex_grow(health, 1);
  make_fact(health, "AG", &net_label);
  make_fact(health, "PIL", &batt_label);

  // ---- load ----
  lv_obj_t *load = ui_card(page, lv_pct(100), 108, 12, 12);
  cpu_bar = make_meter(load, "CPU", &cpu_label);
  ram_bar = make_meter(load, "RAM", &ram_label);

  state_observe(ST_SYSTEM, sync_sys);
  theme_on_change(sync_sys);
}
