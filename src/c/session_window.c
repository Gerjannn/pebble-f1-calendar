#include "session_window.h"
#include "data.h"

#define HEADER_H 46
#define ROW_H 54
#define ACCENT_W 6

static Window *s_window;
static MenuLayer *s_menu;
static int s_event;
static int s_next;  // next upcoming session row, -1 if none
static char s_header_sub[48];

static const Event *event(void) { return data_event(s_event); }

static void refresh_next(void) {
  const Event *ev = event();
  s_next = ev ? data_next_session(ev, time(NULL)) : -1;
  if (!ev) return;
  char dates[20];
  data_format_dates(ev, dates, sizeof(dates));
  if (ev->type == EVENT_TESTING) {
    snprintf(s_header_sub, sizeof(s_header_sub), "%s", dates);
  } else {
    snprintf(s_header_sub, sizeof(s_header_sub), "Round %d  ·  %s%s", ev->round, dates,
             ev->type == EVENT_SPRINT ? "  ·  Sprint" : "");
  }
}

static void format_start(time_t t, char *buf, size_t size) {
  struct tm *lt = localtime(&t);
  if (clock_is_24h_style()) {
    strftime(buf, size, "%a %H:%M", lt);
  } else {
    char tmp[24];
    strftime(tmp, sizeof(tmp), "%a %I:%M %p", lt);
    // "Fri 02:30 PM" -> "Fri 2:30 PM"
    if (tmp[4] == '0') {
      memmove(&tmp[4], &tmp[5], strlen(&tmp[5]) + 1);
    }
    strncpy(buf, tmp, size);
    buf[size - 1] = '\0';
  }
}

static uint16_t get_num_sections(MenuLayer *menu, void *ctx) { return 1; }

static uint16_t get_num_rows(MenuLayer *menu, uint16_t section, void *ctx) {
  const Event *ev = event();
  return ev ? ev->num_sessions : 0;
}

static int16_t get_header_height(MenuLayer *menu, uint16_t section, void *ctx) { return HEADER_H; }

static int16_t get_cell_height(MenuLayer *menu, MenuIndex *idx, void *ctx) { return ROW_H; }

static void draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *data) {
  const Event *ev = event();
  if (!ev) return;
  GRect b = layer_get_bounds(cell);
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, ev->name, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(8, 0, b.size.w - 16, 22), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  graphics_context_set_text_color(ctx, GColorLightGray);
  graphics_draw_text(ctx, s_header_sub, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(8, 21, b.size.w - 16, 18), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  graphics_context_set_fill_color(ctx, GColorRed);
  graphics_fill_rect(ctx, GRect(8, HEADER_H - 4, 28, 2), 0, GCornerNone);
}

static void draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  const Event *ev = event();
  if (!ev || idx->row >= ev->num_sessions) return;
  const Session *s = &ev->sessions[idx->row];
  GRect b = layer_get_bounds(cell);
  bool hl = menu_cell_layer_is_highlighted(cell);

  if (idx->row == s_next) {
    graphics_context_set_fill_color(ctx, GColorRed);
    graphics_fill_rect(ctx, GRect(0, 4, ACCENT_W, b.size.h - 8), 0, GCornerNone);
  }
  char when[24];
  if (s->start != 0) {
    format_start(s->start, when, sizeof(when));
  } else {
    strncpy(when, "Times TBC", sizeof(when));
  }
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, data_session_name(s->type), fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(14, -2, b.size.w - 20, 28), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  graphics_context_set_text_color(ctx, hl ? GColorWhite : GColorLightGray);
  graphics_draw_text(ctx, when, fonts_get_system_font(FONT_KEY_GOTHIC_18), GRect(14, 25, b.size.w - 20, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_menu, NULL, (MenuLayerCallbacks){
    .get_num_sections = get_num_sections,
    .get_num_rows = get_num_rows,
    .get_header_height = get_header_height,
    .get_cell_height = get_cell_height,
    .draw_header = draw_header,
    .draw_row = draw_row,
  });
  menu_layer_set_normal_colors(s_menu, GColorBlack, GColorWhite);
  menu_layer_set_highlight_colors(s_menu, GColorDarkGray, GColorWhite);
  menu_layer_set_click_config_onto_window(s_menu, window);
  layer_add_child(root, menu_layer_get_layer(s_menu));
  refresh_next();
  if (s_next > 0) {
    menu_layer_set_selected_index(s_menu, MenuIndex(0, s_next), MenuRowAlignCenter, false);
  }
}

static void window_unload(Window *window) {
  menu_layer_destroy(s_menu);
  s_menu = NULL;
  window_destroy(s_window);
  s_window = NULL;
}

void session_window_push(int event_index) {
  if (s_window || !data_event(event_index)) return;
  s_event = event_index;
  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
}

void session_window_data_changed(bool season_changed) {
  if (!s_menu) return;
  if (season_changed || !data_event(s_event)) {
    window_stack_remove(s_window, false);
    return;
  }
  refresh_next();
  menu_layer_reload_data(s_menu);
}
