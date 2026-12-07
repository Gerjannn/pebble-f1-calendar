#include "tracks.h"
#include "data.h"

// resources/data/tracks.bin, written by tools/build_data.py:
//   "TRK1" u8 count, u8 box_w, u8 box_h, u8 pad, u16le offsets[count]
//   per track: u8 n, n * (u8 x, u8 y)

#define SLOTS 3
#define MAX_POINTS 255
#define HEADER 8

typedef struct {
  uint8_t idx;      // NO_TRACK = empty
  uint8_t n;
  uint8_t pts[MAX_POINTS * 2];
  uint16_t cum[MAX_POINTS];  // cumulative length in 1/16 px
} Slot;

static ResHandle s_res;
static uint8_t s_count, s_box_w, s_box_h;
static Slot *s_slots;
static uint32_t s_use_tick;
static uint32_t s_used[SLOTS];

static uint32_t isqrt(uint32_t v) {
  uint32_t r = 0, bit = 1u << 30;
  while (bit > v) bit >>= 2;
  while (bit) {
    if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; } else { r >>= 1; }
    bit >>= 2;
  }
  return r;
}

void tracks_init(void) {
  s_res = resource_get_handle(RESOURCE_ID_TRACKS);
  uint8_t hdr[HEADER];
  if (resource_load_byte_range(s_res, 0, hdr, HEADER) != HEADER || memcmp(hdr, "TRK1", 4) != 0) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "tracks.bin missing or bad");
    s_count = 0;
    return;
  }
  s_count = hdr[4];
  s_box_w = hdr[5];
  s_box_h = hdr[6];
  s_slots = malloc(sizeof(Slot) * SLOTS);
  for (int i = 0; i < SLOTS && s_slots; i++) s_slots[i].idx = NO_TRACK;
}

void tracks_deinit(void) {
  if (s_slots) free(s_slots);
  s_slots = NULL;
}

static bool load(Slot *s, uint8_t idx) {
  uint8_t off[2];
  if (resource_load_byte_range(s_res, HEADER + idx * 2, off, 2) != 2) return false;
  uint32_t pos = off[0] | (off[1] << 8);
  uint8_t n;
  if (resource_load_byte_range(s_res, pos, &n, 1) != 1) return false;
  if (resource_load_byte_range(s_res, pos + 1, s->pts, n * 2) != (size_t)(n * 2)) return false;
  s->n = n;
  s->idx = idx;
  uint32_t total = 0;
  s->cum[0] = 0;
  for (int i = 1; i < n; i++) {
    int dx = s->pts[i * 2] - s->pts[i * 2 - 2];
    int dy = s->pts[i * 2 + 1] - s->pts[i * 2 - 1];
    total += isqrt((dx * dx + dy * dy) * 256);
    s->cum[i] = total > 0xFFFF ? 0xFFFF : total;
  }
  return true;
}

static Slot *get(uint8_t idx) {
  if (!s_slots || idx >= s_count) return NULL;
  for (int i = 0; i < SLOTS; i++) {
    if (s_slots[i].idx == idx) { s_used[i] = ++s_use_tick; return &s_slots[i]; }
  }
  int victim = -1;
  for (int i = 0; i < SLOTS; i++) {
    if (s_slots[i].idx == NO_TRACK) { victim = i; break; }
  }
  if (victim < 0) {
    victim = 0;
    for (int i = 1; i < SLOTS; i++) {
      if (s_used[i] < s_used[victim]) victim = i;
    }
  }
  Slot *s = &s_slots[victim];
  s->idx = NO_TRACK;
  if (!load(s, idx)) return NULL;
  s_used[victim] = ++s_use_tick;
  return s;
}

void tracks_retain(uint8_t a, uint8_t b, uint8_t c) {
  if (!s_slots) return;
  // Drop anything else first so the loads below never evict a wanted track.
  for (int i = 0; i < SLOTS; i++) {
    uint8_t t = s_slots[i].idx;
    if (t != a && t != b && t != c) s_slots[i].idx = NO_TRACK;
  }
  get(c);
  get(b);
  get(a);
}

void tracks_draw(GContext *ctx, uint8_t idx, GPoint origin, int progress, int sx, int sy) {
  Slot *s = get(idx);
  if (!s || s->n < 2 || progress <= 0) return;
  if (progress > TRACK_PROGRESS_FULL) progress = TRACK_PROGRESS_FULL;
  int cx = s_box_w / 2, cy = s_box_h / 2;
#define TX(v) (origin.x + cx + (((int)(v) - cx) * sx) / TRACK_SCALE_ONE)
#define TY(v) (origin.y + cy + (((int)(v) - cy) * sy) / TRACK_SCALE_ONE)
  uint32_t target = (uint32_t)s->cum[s->n - 1] * progress / TRACK_PROGRESS_FULL;

  graphics_context_set_antialiased(ctx, true);
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 3);
  GPoint prev = GPoint(TX(s->pts[0]), TY(s->pts[1]));
  for (int i = 1; i < s->n; i++) {
    int x = s->pts[i * 2], y = s->pts[i * 2 + 1];
    GPoint p;
    bool last = false;
    if (s->cum[i] <= target) {
      p = GPoint(TX(x), TY(y));
    } else {
      // Partial final segment, interpolated in fixed point.
      int seg = s->cum[i] - s->cum[i - 1];
      int part = target - s->cum[i - 1];
      int px = s->pts[i * 2 - 2], py = s->pts[i * 2 - 1];
      int ix = px * 16 + ((x - px) * 16 * part) / (seg ? seg : 1);
      int iy = py * 16 + ((y - py) * 16 * part) / (seg ? seg : 1);
      p = GPoint(TX((ix + 8) / 16), TY((iy + 8) / 16));
      last = true;
    }
    graphics_draw_line(ctx, prev, p);
    prev = p;
    if (last) break;
  }
  // Start/finish marker.
  graphics_context_set_fill_color(ctx, GColorRed);
  graphics_fill_circle(ctx, GPoint(TX(s->pts[0]), TY(s->pts[1])), 3);
#undef TX
#undef TY
}
