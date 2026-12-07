#include "card_window.h"
#include "data.h"
#include "layout.h"
#include "session_window.h"
#include "tracks.h"

static Window *s_window;
static Layer *s_card_layer;
static int s_index;

// Running animation (only one at a time; new input cancels it at once).
static Animation *s_anim;
static int s_bounce_dir;     // -1 / +1 while bouncing at an edge
static int s_bounce_px;      // current bounce offset

#if defined(PBL_TOUCH)
static bool s_touch_subscribed;
static bool s_touch_non_nav;  // current gesture started without an interaction session
#endif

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
  draw_card(ctx, s_index, s_bounce_px, s_bounce_px, TRACK_PROGRESS_FULL);
}

// ---------------------------------------------------------------------------
// Animations

static void stop_animation(void) {
  if (s_anim) {
    Animation *a = s_anim;
    s_anim = NULL;
    animation_unschedule(a);  // the stopped handler resets the state
  }
  s_bounce_px = 0;
  s_bounce_dir = 0;
}

static void anim_stopped(Animation *anim, bool finished, void *ctx) {
  if (s_anim == anim) s_anim = NULL;
  s_bounce_px = 0;
  if (s_card_layer) layer_mark_dirty(s_card_layer);
}

static void bounce_update(Animation *anim, const AnimationProgress p) {
  // A quick push against the edge and back: parabola 0 -> 1 -> 0.
  int32_t bump = (int32_t)4 * p * (ANIMATION_NORMALIZED_MAX - p) / ANIMATION_NORMALIZED_MAX;
  s_bounce_px = -s_bounce_dir * BOUNCE_PX * bump / ANIMATION_NORMALIZED_MAX;
  layer_mark_dirty(s_card_layer);
}

static const AnimationImplementation BOUNCE_IMPL = {.update = bounce_update};

static void start_bounce(int dir) {
  s_bounce_dir = dir;
  s_anim = animation_create();
  animation_set_implementation(s_anim, &BOUNCE_IMPL);
  animation_set_duration(s_anim, BOUNCE_MS);
  animation_set_curve(s_anim, AnimationCurveEaseOut);
  animation_set_handlers(s_anim, (AnimationHandlers){.stopped = anim_stopped}, NULL);
  animation_schedule(s_anim);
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

// ---------------------------------------------------------------------------
// Input: buttons and touch map onto the same two actions.

static void go(int dir) {
  stop_animation();
  int next = s_index + dir;
  if (next < 0 || next >= data_count()) {
    start_bounce(dir);  // no wrap-around
    return;
  }
  show_index(next);
}

static void open_sessions(void) {
  stop_animation();
  layer_mark_dirty(s_card_layer);
  session_window_push(s_index);
}

static void up_handler(ClickRecognizerRef r, void *ctx) { go(-1); }
static void down_handler(ClickRecognizerRef r, void *ctx) { go(1); }
static void select_handler(ClickRecognizerRef r, void *ctx) { open_sessions(); }

#if defined(PBL_TOUCH)
static void touch_handler(const TouchEvent *event, void *ctx) {
  // Remember whether this gesture may navigate; recognizers report later.
  if (event->type == TouchEvent_Touchdown) s_touch_non_nav = event->non_navigational;
}

static void swipe_handler(const Recognizer *recognizer, RecognizerEvent event) {
  if (event != RecognizerEvent_Completed || s_touch_non_nav) return;
  SwipeDirection d = swipe_recognizer_get_direction(recognizer);
  // Content follows the finger: swipe up shows the next race, swipe down the previous.
  if (d == SwipeDirection_Up) go(1);
  else if (d == SwipeDirection_Down) go(-1);
}

static void tap_handler(const Recognizer *recognizer, RecognizerEvent event) {
  if (event != RecognizerEvent_Completed || s_touch_non_nav) return;
  open_sessions();
}

static void touch_setup(Window *window) {
  window_set_touch_bridge_disabled(window, true);
  Recognizer *swipe = swipe_recognizer_create(swipe_handler, NULL,
                                              SwipeDirection_Up | SwipeDirection_Down);
  Recognizer *tap = tap_recognizer_create(tap_handler, NULL);
  // Recognizers are exclusive by default: a flick completes the swipe, a
  // touch that does not move completes the tap. (recognizer_set_fail_after(tap,
  // swipe) stopped taps from ever completing in the 4.44 emulator.)
  window_attach_recognizer(window, swipe);
  window_attach_recognizer(window, tap);
}
#endif

static void window_appear(Window *window) {
#if defined(PBL_TOUCH)
  if (touch_service_is_enabled() && !s_touch_subscribed) {
    touch_service_subscribe(touch_handler, NULL);
    s_touch_subscribed = true;
  }
#endif
}

static void window_disappear(Window *window) {
  stop_animation();
#if defined(PBL_TOUCH)
  if (s_touch_subscribed) {
    touch_service_unsubscribe();
    s_touch_subscribed = false;
  }
#endif
}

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
#if defined(PBL_TOUCH)
  touch_setup(window);
#endif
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
    .appear = window_appear,
    .disappear = window_disappear,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
}

void card_window_destroy(void) {
  if (s_window) window_destroy(s_window);
  s_window = NULL;
}

void card_window_data_changed(bool season_changed) {
  if (!s_card_layer) return;
  stop_animation();
  if (season_changed) s_index = data_initial_index(time(NULL));
  if (s_index >= data_count()) s_index = data_count() - 1;
  show_index(s_index);
}
