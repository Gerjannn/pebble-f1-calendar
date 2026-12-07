#include "card_window.h"
#include "data.h"
#include "layout.h"
#include "session_window.h"
#include "tracks.h"

static Window *s_window;
static Layer *s_card_layer;
static int s_index;

// Text layout of the visible card, computed once per card.
typedef struct {
  int index;
  const char *name;
  GFont font;
  int name_h;
  char dates[24];
  char label[8];
} CardText;

static CardText s_text[2];  // [0] = current card, [1] = spare for transitions

static void layout_text(CardText *ct, int index) {
  const Event *ev = data_event(index);
  ct->index = index;
  if (!ev) return;
  GRect box = GRect(0, 0, TEXT_W, 400);
  GFont bold24 = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  const int two_lines = NAME_LINE_H * 2 + 4;
  // Full circuit name if it fits in two lines, else the curated short form,
  // else a smaller font. Never truncated.
  const char *cands[] = {ev->circuit, ev->circuit_short};
  ct->name = NULL;
  for (int i = 0; i < 2 && !ct->name; i++) {
    GSize sz = graphics_text_layout_get_content_size(cands[i], bold24, box, GTextOverflowModeWordWrap,
                                                     GTextAlignmentCenter);
    if (sz.h <= two_lines) {
      ct->name = cands[i];
      ct->font = bold24;
      ct->name_h = sz.h;
    }
  }
  if (!ct->name) {
    ct->name = ev->circuit_short;
    ct->font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
    ct->name_h = graphics_text_layout_get_content_size(ct->name, ct->font, box,
                                                       GTextOverflowModeWordWrap,
                                                       GTextAlignmentCenter).h;
  }
  data_format_dates(ev, ct->dates, sizeof(ct->dates));
  if (ev->type == EVENT_TESTING) {
    strncpy(ct->label, "TEST", sizeof(ct->label));
  } else {
    snprintf(ct->label, sizeof(ct->label), "R%d", ev->round);
  }
}

static CardText *text_for(int index) {
  if (s_text[0].index == index) return &s_text[0];
  if (s_text[1].index != index) layout_text(&s_text[1], index);
  return &s_text[1];
}

// Draw one card. `track_dy`/`text_dy` shift the parts vertically (transitions).
static void draw_card(GContext *ctx, int index, int track_dy, int text_dy, int progress) {
  const Event *ev = data_event(index);
  if (!ev) return;
  CardText *ct = text_for(index);

  tracks_draw(ctx, ev->track, GPoint(TRACK_X, TRACK_Y + track_dy), progress, TRACK_SCALE_ONE,
              TRACK_SCALE_ONE);

  GFont date_font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  int block_h = ct->name_h + DATE_GAP + DATE_H;
  int y = TEXT_TOP + (TEXT_BOTTOM - TEXT_TOP - block_h) / 2 + text_dy;

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, ct->name, ct->font, GRect(TEXT_X, y - NAME_TOP_PAD, TEXT_W, ct->name_h + 8),
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

  // "R5  12 - 14 Mar", the round label in red, centred as one line.
  int dy = y + ct->name_h + DATE_GAP - DATE_TOP_PAD;
  GRect big = GRect(0, 0, TEXT_W, 40);
  int lw = graphics_text_layout_get_content_size(ct->label, date_font, big, GTextOverflowModeFill,
                                                 GTextAlignmentLeft).w;
  int dw = graphics_text_layout_get_content_size(ct->dates, date_font, big, GTextOverflowModeFill,
                                                 GTextAlignmentLeft).w;
  int x = TEXT_X + (TEXT_W - (lw + LABEL_GAP + dw)) / 2;
  graphics_context_set_text_color(ctx, GColorRed);
  graphics_draw_text(ctx, ct->label, date_font, GRect(x, dy, lw + 4, DATE_H + 8),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  graphics_context_set_text_color(ctx, GColorLightGray);
  graphics_draw_text(ctx, ct->dates, date_font, GRect(x + lw + LABEL_GAP, dy, dw + 4, DATE_H + 8),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
}

static void card_update_proc(Layer *layer, GContext *ctx) {
  draw_card(ctx, s_index, 0, 0, TRACK_PROGRESS_FULL);
}

static void retain_tracks(void) {
  const Event *c = data_event(s_index);
  const Event *p = data_event(s_index - 1);
  const Event *n = data_event(s_index + 1);
  tracks_retain(c ? c->track : NO_TRACK, p ? p->track : NO_TRACK, n ? n->track : NO_TRACK);
}

static void show_index(int index) {
  s_index = index;
  layout_text(&s_text[0], index);
  s_text[1].index = -1;
  retain_tracks();
  layer_mark_dirty(s_card_layer);
}

static void go(int dir) {
  int next = s_index + dir;
  if (next < 0 || next >= data_count()) return;
  show_index(next);
}

static void up_handler(ClickRecognizerRef r, void *ctx) { go(-1); }
static void down_handler(ClickRecognizerRef r, void *ctx) { go(1); }
static void select_handler(ClickRecognizerRef r, void *ctx) { session_window_push(s_index); }

static void click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_UP, up_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, down_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_handler);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_card_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_card_layer, card_update_proc);
  layer_add_child(root, s_card_layer);
  s_text[0].index = s_text[1].index = -1;
  show_index(s_index);
}

static void window_unload(Window *window) {
  layer_destroy(s_card_layer);
  s_card_layer = NULL;
}

void card_window_push(void) {
  s_index = data_initial_index(time(NULL));
  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_click_config_provider(s_window, click_config);
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
}

void card_window_destroy(void) {
  if (s_window) window_destroy(s_window);
  s_window = NULL;
}

void card_window_data_changed(void) {
  if (!s_card_layer) return;
  if (s_index >= data_count()) s_index = data_count() - 1;
  show_index(s_index);
}
