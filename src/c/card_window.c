#include "card_window.h"
#include "data.h"
#include "layout.h"
#include "session_window.h"
#include "tracks.h"

static Window *s_window;
static Layer *s_card_layer;
static int s_index;

// One animation at a time. New input completes it at once (jumps to its end
// state) and starts the next one, so inputs never queue.
typedef enum { ANIM_NONE, ANIM_DRAW, ANIM_BOUNCE, ANIM_SLIDE, ANIM_SQUASH, ANIM_STRETCH } AnimKind;
static Animation *s_anim;
static AnimKind s_kind;
static int32_t s_p;          // linear progress 0..ANIMATION_NORMALIZED_MAX
static int s_dir;            // -1 previous / +1 next
static int s_from_index;     // outgoing card while sliding
static bool s_returning;     // session list is open; stretch back in on appear

#if defined(PBL_TOUCH)
static bool s_touch_subscribed;
static bool s_touch_non_nav;  // current gesture started without an interaction session
static Recognizer *s_swipe;
static Recognizer *s_tap;
#endif

// Text layout of the visible card, computed once per card.
typedef struct {
  int index;
  const char *name;
  GFont font;
  int name_h;
  char dates[24];
  char label[12];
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
    snprintf(ct->label, sizeof(ct->label), "R%d/%d", ev->round, data_round_count());
  }
}

static CardText *text_for(int index) {
  if (s_text[0].index == index) return &s_text[0];
  if (s_text[1].index != index) layout_text(&s_text[1], index);
  return &s_text[1];
}

#define P_MAX ANIMATION_NORMALIZED_MAX

// Easing in fixed point (0..P_MAX). Out-back overshoots slightly past 1.
static int32_t ease_out(int32_t t) {
  int32_t u = P_MAX - t;
  return P_MAX - (int32_t)(((int64_t)u * u / P_MAX) * u / P_MAX);  // cubic out
}

static int32_t ease_in(int32_t t) {
  return (int32_t)((int64_t)t * t / P_MAX);
}

static int32_t ease_out_back(int32_t t) {
  // 1 + c3 (t-1)^3 + c1 (t-1)^2 with c1 = OVERSHOOT/1000, c3 = c1 + 1
  int64_t u = t - P_MAX;
  int64_t u2 = u * u / P_MAX;
  int64_t u3 = u2 * u / P_MAX;
  const int64_t c1 = OVERSHOOT_MILLI, c3 = OVERSHOOT_MILLI + 1000;
  return (int32_t)(P_MAX + (c3 * u3 + c1 * u2) / 1000);
}

// Portion [start, start+len] of the timeline (in ms of total `dur`), as 0..P_MAX.
static int32_t phase(int32_t p, int start_ms, int len_ms, int dur_ms) {
  int32_t t = (int64_t)p * dur_ms / P_MAX - start_ms;
  if (t <= 0) return 0;
  if (t >= len_ms) return P_MAX;
  return (int64_t)t * P_MAX / len_ms;
}

// Draw one card. `track_dy`/`text_dy` shift the parts vertically, `progress`
// draws part of the lap, sx/sy squash the track, `text` hides the labels.
static void draw_card(GContext *ctx, int index, int track_dy, int text_dy, int progress, int sx,
                      int sy, bool text) {
  const Event *ev = data_event(index);
  if (!ev) return;
  CardText *ct = text_for(index);

  tracks_draw(ctx, ev->track, GPoint(TRACK_X, TRACK_Y + track_dy), progress, sx, sy);
  if (!text) return;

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
  const int one = TRACK_SCALE_ONE, full = TRACK_PROGRESS_FULL;
  switch (s_kind) {
    case ANIM_DRAW:
      draw_card(ctx, s_index, 0, 0, ease_out(s_p) * full / P_MAX, one, one, true);
      break;
    case ANIM_BOUNCE: {
      // A quick push against the edge and back: parabola 0 -> 1 -> 0.
      int32_t bump = (int64_t)4 * s_p * (P_MAX - s_p) / P_MAX;
      int px = -s_dir * BOUNCE_PX * bump / P_MAX;
      draw_card(ctx, s_index, px, px, full, one, one, true);
      break;
    }
    case ANIM_SLIDE: {
      // The card moves in the scroll direction with a slight overshoot; the
      // text trails the track; the new track draws itself as it arrives.
      int32_t e = ease_out_back(phase(s_p, 0, SLIDE_MS, CHANGE_MS));
      int32_t te = ease_out_back(phase(s_p, TEXT_DELAY_MS, SLIDE_MS, CHANGE_MS));
      int32_t d = ease_out(s_p);
      int out_track = -s_dir * SLIDE_PX * e / P_MAX;
      int out_text = -s_dir * SLIDE_PX * te / P_MAX;
      draw_card(ctx, s_from_index, out_track, out_text, full, one, one, true);
      draw_card(ctx, s_index, out_track + s_dir * SLIDE_PX, out_text + s_dir * SLIDE_PX,
                d * full / P_MAX, one, one, true);
      break;
    }
    case ANIM_SQUASH: {
      // Squash towards a horizontal line while stretching a little in width.
      int32_t q = ease_in(s_p);
      int sy = one - (one - SQUASH_MIN) * q / P_MAX;
      int sx = one + SQUASH_WIDEN * q / P_MAX;
      draw_card(ctx, s_index, 0, 0, full, sx, sy, s_p < P_MAX / 3);
      break;
    }
    case ANIM_STRETCH: {
      int32_t q = ease_out_back(s_p);
      int sy = SQUASH_MIN + (one - SQUASH_MIN) * q / P_MAX;
      int sx = one + SQUASH_WIDEN * (P_MAX - s_p) / P_MAX;
      int text_dy = (TEXT_BOTTOM - TEXT_TOP) * (P_MAX - ease_out(s_p)) / P_MAX / 3;
      draw_card(ctx, s_index, 0, text_dy, full, sx, sy, s_p > P_MAX / 4);
      break;
    }
    default:
      draw_card(ctx, s_index, 0, 0, full, one, one, true);
      break;
  }
}

// ---------------------------------------------------------------------------
// Animations

static void anim_complete(void) {
  AnimKind kind = s_kind;
  s_kind = ANIM_NONE;
  s_p = P_MAX;
  if (s_card_layer) layer_mark_dirty(s_card_layer);
  if (kind == ANIM_SQUASH) {
    s_returning = true;
    session_window_push(s_index);
  }
}

// Jump the running animation to its end state at once.
static void stop_animation(void) {
  if (s_anim) {
    Animation *a = s_anim;
    s_anim = NULL;
    animation_unschedule(a);
  }
  if (s_kind != ANIM_NONE) anim_complete();
}

static void anim_stopped(Animation *anim, bool finished, void *ctx) {
  if (s_anim != anim) return;  // stopped by stop_animation(), already handled
  s_anim = NULL;
  anim_complete();
}

static void anim_update(Animation *anim, const AnimationProgress p) {
  s_p = p;
  layer_mark_dirty(s_card_layer);
}

static const AnimationImplementation ANIM_IMPL = {.update = anim_update};

static void start_animation(AnimKind kind, uint32_t ms) {
  stop_animation();
  s_kind = kind;
  s_p = 0;
  s_anim = animation_create();
  if (!s_anim) {
    anim_complete();
    return;
  }
  animation_set_implementation(s_anim, &ANIM_IMPL);
  animation_set_duration(s_anim, ms * ANIM_SLOW);
  animation_set_curve(s_anim, AnimationCurveLinear);  // easing is applied per part above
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
  s_dir = dir;
  int next = s_index + dir;
  if (next < 0 || next >= data_count()) {
    start_animation(ANIM_BOUNCE, BOUNCE_MS);  // no wrap-around
    return;
  }
  // Keep the outgoing card's text layout for the transition.
  s_text[1] = s_text[0];
  s_from_index = s_index;
  s_index = next;
  layout_text(&s_text[0], next);
  retain_tracks();
  start_animation(ANIM_SLIDE, CHANGE_MS);
}

static void open_sessions(void) {
  stop_animation();
  start_animation(ANIM_SQUASH, SQUASH_MS);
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
  s_swipe = swipe;
  s_tap = tap;
  // Recognizers are exclusive by default: a flick completes the swipe, a
  // touch that does not move completes the tap. (recognizer_set_fail_after(tap,
  // swipe) stopped taps from ever completing in the 4.44 emulator.)
  window_attach_recognizer(window, swipe);
  window_attach_recognizer(window, tap);
}

static void touch_teardown(Window *window) {
  // The window should free attached recognizers on unload, but in the 4.44
  // emulator they were still allocated at exit (232 B), so free them here.
  if (s_swipe) { window_detach_recognizer(window, s_swipe); recognizer_destroy(s_swipe); }
  if (s_tap) { window_detach_recognizer(window, s_tap); recognizer_destroy(s_tap); }
  s_swipe = s_tap = NULL;
}
#endif

static void window_appear(Window *window) {
  if (s_returning) {
    s_returning = false;
    start_animation(ANIM_STRETCH, STRETCH_MS);
  } else {
    start_animation(ANIM_DRAW, DRAW_MS);  // the first track draws itself on launch
  }
#if defined(PBL_TOUCH)
  if (touch_service_is_enabled() && !s_touch_subscribed) {
    touch_service_subscribe(touch_handler, NULL);
    s_touch_subscribed = true;
  }
#endif
}

static void window_disappear(Window *window) {
  if (s_anim) {
    Animation *a = s_anim;
    s_anim = NULL;
    animation_unschedule(a);
  }
  s_kind = ANIM_NONE;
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
#if defined(PBL_TOUCH)
  touch_teardown(window);
#endif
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
