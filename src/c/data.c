#include "data.h"

// ---------------------------------------------------------------------------
// Record wire/persist format (records unchanged since version 1). The phone sends exactly this and the
// watch persists it as received (names stripped for the bundled season):
//   [0] round  [1] type  [2] track  [3] start_mon [4] start_day [5] end_mon [6] end_day
//   [7] n      then n * { u8 session type, u32 LE UTC epoch (0 = TBC) }
//   then optional "event name\0circuit name\0"
// ---------------------------------------------------------------------------

// Version 2: bundled official times arrived; caches written by earlier builds
// (which could hold shifted test-mode times) are dropped and refetched.
#define FORMAT_VERSION 2
#define KEY_META 1
#define KEY_REC_BASE 100
#define REC_MAX 128
#define REC_HEADER 8

#define HOUR 3600
#define DAY (24 * HOUR)

typedef struct __attribute__((packed)) {
  uint8_t version;
  uint8_t count;
  uint16_t season;
  uint32_t last_fetch;    // last valid answer from the API (even if empty)
  uint32_t last_attempt;  // last request sent to the phone
} Meta;

typedef struct {
  uint8_t len;
  uint8_t buf[REC_MAX];
} Rec;

static Meta s_meta;
static Rec *s_cache;        // s_meta.count records, heap
static Rec *s_staging;      // incoming update, heap
static uint8_t s_staging_total;
static uint16_t s_staging_season;
static uint32_t s_staging_mask;

static Event s_events[MAX_EVENTS];
static int s_count;
static uint16_t s_season;

static const char *const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

static const char *const SESSION_NAMES[SESS_TYPE_COUNT] = {
  "Practice 1", "Practice 2", "Practice 3", "Sprint Qualifying", "Sprint",
  "Qualifying", "Race", "Day 1", "Day 2", "Day 3", "Day 4",
};

const char *data_session_name(uint8_t type) {
  return type < SESS_TYPE_COUNT ? SESSION_NAMES[type] : "Session";
}

// ---------------------------------------------------------------------------
// Record parsing

static size_t bounded_len(const char *s, size_t max) {
  size_t n = 0;
  while (n < max && s[n]) n++;
  return n;
}

static uint32_t rd32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool rec_valid(const uint8_t *b, size_t len) {
  if (len < REC_HEADER || len > REC_MAX) return false;
  uint8_t n = b[7];
  if (n > MAX_SESSIONS || len < (size_t)(REC_HEADER + n * 5)) return false;
  if (b[1] > EVENT_TESTING) return false;
  if (b[3] < 1 || b[3] > 12 || b[5] < 1 || b[5] > 12) return false;
  return true;
}

static int rec_timed_sessions(const Rec *r) {
  int timed = 0;
  for (int i = 0; i < r->buf[7]; i++) {
    if (rd32(&r->buf[REC_HEADER + i * 5 + 1]) != 0) timed++;
  }
  return timed;
}

static void rec_sessions_to_event(const Rec *r, Event *ev) {
  ev->num_sessions = r->buf[7];
  for (int i = 0; i < ev->num_sessions; i++) {
    const uint8_t *p = &r->buf[REC_HEADER + i * 5];
    ev->sessions[i].type = p[0] < SESS_TYPE_COUNT ? p[0] : SESS_TYPE_COUNT;
    ev->sessions[i].start = (time_t)rd32(p + 1);
  }
}

// Names follow the sessions as two NUL-terminated strings, if present.
static void rec_names(const Rec *r, const char **name, const char **circuit) {
  size_t off = REC_HEADER + r->buf[7] * 5;
  *name = "Grand Prix";
  *circuit = "";
  if (off >= r->len) return;
  const char *a = (const char *)&r->buf[off];
  size_t alen = bounded_len(a, r->len - off);
  if (off + alen >= r->len) return;  // not terminated
  *name = a;
  off += alen + 1;
  if (off >= r->len) return;
  const char *b = (const char *)&r->buf[off];
  if (off + bounded_len(b, r->len - off) >= r->len) return;
  *circuit = b;
}

// ---------------------------------------------------------------------------
// Building the visible event list

static void default_sessions(Event *ev) {
  static const uint8_t RACE[] = {SESS_FP1, SESS_FP2, SESS_FP3, SESS_QUALI, SESS_RACE};
  static const uint8_t SPRINT[] = {SESS_FP1, SESS_SPRINT_QUALI, SESS_SPRINT, SESS_QUALI, SESS_RACE};
  static const uint8_t TEST[] = {SESS_DAY1, SESS_DAY2, SESS_DAY3, SESS_DAY4};
  const uint8_t *list = RACE;
  int n = sizeof(RACE);
  if (ev->type == EVENT_SPRINT) { list = SPRINT; n = sizeof(SPRINT); }
  if (ev->type == EVENT_TESTING) { list = TEST; n = sizeof(TEST); }
  ev->num_sessions = n;
  for (int i = 0; i < n; i++) {
    ev->sessions[i].type = list[i];
    ev->sessions[i].start = 0;
  }
}

static void build_bundled(void) {
  s_season = BUNDLED_SEASON;
  s_count = BUNDLED_COUNT < MAX_EVENTS ? BUNDLED_COUNT : MAX_EVENTS;
  for (int i = 0; i < s_count; i++) {
    const BundledEvent *b = &BUNDLED_EVENTS[i];
    Event *ev = &s_events[i];
    ev->round = b->round;
    ev->type = b->type;
    ev->track = b->track;
    ev->start_mon = b->start_mon;
    ev->start_day = b->start_day;
    ev->end_mon = b->end_mon;
    ev->end_day = b->end_day;
    ev->name = b->name;
    ev->circuit = b->circuit;
    ev->circuit_short = b->circuit_short;
    default_sessions(ev);
    for (int k = 0; k < ev->num_sessions; k++) {
      Session *se = &ev->sessions[k];
      if (se->type == SESS_SPRINT) se->start = b->sprint_start;
      if (se->type == SESS_QUALI) se->start = b->quali_start;
      if (se->type == SESS_RACE) se->start = b->race_start;
    }
  }
}

// Merge API session times into a bundled event, session by session: an API time
// replaces the bundled one only when the API actually has a time for it, so an
// empty or partial answer never wipes an official bundled time.
static void merge_sessions(const Rec *r, Event *ev) {
  for (int i = 0; i < r->buf[7]; i++) {
    const uint8_t *p = &r->buf[REC_HEADER + i * 5];
    uint8_t type = p[0];
    time_t t = (time_t)rd32(p + 1);
    if (type >= SESS_TYPE_COUNT) continue;
    int k = 0;
    while (k < ev->num_sessions && ev->sessions[k].type != type) k++;
    if (k == ev->num_sessions) {
      if (k >= MAX_SESSIONS) continue;
      ev->sessions[k].type = type;  // a session the bundled list does not have
      ev->sessions[k].start = 0;
      ev->num_sessions++;
    }
    if (t != 0) ev->sessions[k].start = t;
  }
  // Keep weekend order: by start time when both are known, else by session type
  // (types are numbered in weekend order). Insertion sort, at most 6 entries.
  for (int i = 1; i < ev->num_sessions; i++) {
    Session cur = ev->sessions[i];
    int j = i - 1;
    while (j >= 0) {
      const Session *o = &ev->sessions[j];
      bool after = (o->start && cur.start) ? o->start > cur.start : o->type > cur.type;
      if (!after) break;
      ev->sessions[j + 1] = ev->sessions[j];
      j--;
    }
    ev->sessions[j + 1] = cur;
  }
}

// Match an API record to a bundled event by circuit (testing kept apart from
// the race at the same track). A round at a circuit the bundled calendar does
// not have is ignored rather than guessed onto another event.
static int find_bundled(const uint8_t *b) {
  if (b[2] == NO_TRACK) return -1;
  bool testing = b[1] == EVENT_TESTING;
  for (int i = 0; i < s_count; i++) {
    if (s_events[i].track == b[2] && (s_events[i].type == EVENT_TESTING) == testing) return i;
  }
  return -1;
}

static bool bundled_all_over(time_t now);

static void build_events(time_t now) {
  build_bundled();
  if (!s_cache || s_meta.count == 0) return;

  if (s_meta.season == BUNDLED_SEASON) {
    for (int r = 0; r < s_meta.count; r++) {
      const Rec *rec = &s_cache[r];
      int i = find_bundled(rec->buf);
      if (i < 0) {
        APP_LOG(APP_LOG_LEVEL_INFO, "API round %d not in bundled calendar", rec->buf[0]);
        continue;
      }
      merge_sessions(rec, &s_events[i]);
    }
  } else if (s_meta.season > BUNDLED_SEASON && bundled_all_over(now)) {
    // A later season fetched from the API replaces the finished bundled one.
    s_season = s_meta.season;
    s_count = s_meta.count < MAX_EVENTS ? s_meta.count : MAX_EVENTS;
    for (int r = 0; r < s_count; r++) {
      const Rec *rec = &s_cache[r];
      Event *ev = &s_events[r];
      ev->round = rec->buf[0];
      ev->type = rec->buf[1];
      ev->track = rec->buf[2];
      ev->start_mon = rec->buf[3];
      ev->start_day = rec->buf[4];
      ev->end_mon = rec->buf[5];
      ev->end_day = rec->buf[6];
      rec_sessions_to_event(rec, ev);
      if (ev->num_sessions == 0) default_sessions(ev);
      rec_names(rec, &ev->name, &ev->circuit);
      ev->circuit_short = ev->circuit;
    }
  }
}

// ---------------------------------------------------------------------------
// Persistence

static void cache_free(void) {
  if (s_cache) free(s_cache);
  s_cache = NULL;
}

static void cache_load(void) {
  memset(&s_meta, 0, sizeof(s_meta));
  if (!persist_exists(KEY_META)) return;
  Meta m;
  if (persist_read_data(KEY_META, &m, sizeof(m)) != (int)sizeof(m) || m.version != FORMAT_VERSION ||
      m.count > MAX_EVENTS) {
    APP_LOG(APP_LOG_LEVEL_WARNING, "Cache format mismatch, ignoring");
    return;
  }
  s_meta = m;
  if (m.count == 0) return;
  s_cache = malloc(sizeof(Rec) * m.count);
  if (!s_cache) { s_meta.count = 0; return; }
  for (int i = 0; i < m.count; i++) {
    int len = persist_read_data(KEY_REC_BASE + i, s_cache[i].buf, REC_MAX);
    if (len < 0 || !rec_valid(s_cache[i].buf, len)) {
      APP_LOG(APP_LOG_LEVEL_WARNING, "Cache record %d invalid, dropping cache", i);
      cache_free();
      s_meta.count = 0;
      return;
    }
    s_cache[i].len = len;
  }
}

static void meta_save(void) {
  persist_write_data(KEY_META, &s_meta, sizeof(s_meta));
}

static void cache_save(uint8_t old_count) {
  for (int i = 0; i < s_meta.count; i++) {
    persist_write_data(KEY_REC_BASE + i, s_cache[i].buf, s_cache[i].len);
  }
  for (int i = s_meta.count; i < old_count; i++) persist_delete(KEY_REC_BASE + i);
  meta_save();
}

void data_init(void) {
  cache_load();
  build_events(time(NULL));
  APP_LOG(APP_LOG_LEVEL_INFO, "Data: season %d, %d events, cache %d recs (season %d)", s_season,
          s_count, s_meta.count, s_meta.season);
}

void data_deinit(void) {
  cache_free();
  data_update_abort();
}

// ---------------------------------------------------------------------------
// Queries

uint16_t data_season(void) { return s_season; }
int data_round_count(void) {
  int n = 0;
  for (int i = 0; i < s_count; i++) {
    if (s_events[i].type != EVENT_TESTING && s_events[i].round > n) n = s_events[i].round;
  }
  return n;
}
int data_count(void) { return s_count; }
const Event *data_event(int index) {
  return (index >= 0 && index < s_count) ? &s_events[index] : NULL;
}

static int session_minutes(uint8_t type) {
  switch (type) {
    case SESS_RACE: return 120;
    case SESS_DAY1: case SESS_DAY2: case SESS_DAY3: case SESS_DAY4: return 9 * 60;
    default: return 60;
  }
}

// Local midnight of a calendar day (watch time zone).
static time_t local_day(uint16_t year, uint8_t mon, uint8_t day) {
  struct tm t;
  memset(&t, 0, sizeof(t));
  t.tm_year = year - 1900;
  t.tm_mon = mon - 1;
  t.tm_mday = day;
  t.tm_isdst = -1;
  return mktime(&t);
}

bool data_event_is_over(const Event *ev, time_t now) {
  // With a published race time the weekend is over two hours after the start
  // of its last session. Without one, it is over after its final day.
  const Session *last = ev->num_sessions > 0 ? &ev->sessions[ev->num_sessions - 1] : NULL;
  if (last && last->start != 0) {
    return now >= last->start + session_minutes(last->type) * 60;
  }
  return now >= local_day(s_season, ev->end_mon, ev->end_day) + DAY;
}

static bool bundled_all_over(time_t now) {
  const BundledEvent *b = &BUNDLED_EVENTS[BUNDLED_COUNT - 1];
  return now >= local_day(BUNDLED_SEASON, b->end_mon, b->end_day) + DAY;
}

int data_initial_index(time_t now) {
  for (int i = 0; i < s_count; i++) {
    if (!data_event_is_over(&s_events[i], now)) return i;
  }
  return s_count > 0 ? s_count - 1 : 0;
}

int data_next_session(const Event *ev, time_t now) {
  for (int i = 0; i < ev->num_sessions; i++) {
    const Session *s = &ev->sessions[i];
    if (s->start != 0 && now < s->start + session_minutes(s->type) * 60) return i;
  }
  return -1;
}

bool data_event_has_times(const Event *ev) {
  for (int i = 0; i < ev->num_sessions; i++) {
    if (ev->sessions[i].start != 0) return true;
  }
  return false;
}

void data_format_dates(const Event *ev, char *buf, size_t size) {
  const char *sm = MONTHS[(ev->start_mon - 1) % 12];
  const char *em = MONTHS[(ev->end_mon - 1) % 12];
  if (ev->start_mon == ev->end_mon) {
    snprintf(buf, size, "%d - %d %s", ev->start_day, ev->end_day, em);
  } else {
    snprintf(buf, size, "%d %s - %d %s", ev->start_day, sm, ev->end_day, em);
  }
}

// ---------------------------------------------------------------------------
// Sync

static bool in_race_week(time_t now) {
  for (int i = 0; i < s_count; i++) {
    const Event *ev = &s_events[i];
    if (data_event_is_over(ev, now)) continue;
    time_t start = local_day(s_season, ev->start_mon, ev->start_day);
    return start - now < 7 * DAY;  // first unfinished event starts within a week
  }
  return false;
}

bool data_refresh_due(time_t now) {
  if (now - (time_t)s_meta.last_attempt < HOUR && (time_t)s_meta.last_attempt <= now) return false;
  if (s_meta.last_fetch == 0 || (time_t)s_meta.last_fetch > now) return true;
  time_t interval = in_race_week(now) ? 6 * HOUR : DAY;
  return now - (time_t)s_meta.last_fetch >= interval;
}

uint16_t data_request_season(time_t now) {
  if (s_count > 0 && data_event_is_over(&s_events[s_count - 1], now)) return s_season + 1;
  return s_season;
}

void data_mark_attempt(time_t now) {
  s_meta.version = FORMAT_VERSION;
  s_meta.last_attempt = now;
  meta_save();
}

void data_update_abort(void) {
  if (s_staging) free(s_staging);
  s_staging = NULL;
  s_staging_total = 0;
  s_staging_mask = 0;
}

void data_update_begin(uint16_t season, uint8_t total) {
  data_update_abort();
  s_staging_season = season;
  if (total == 0 || total > MAX_EVENTS) return;
  s_staging = malloc(sizeof(Rec) * total);
  if (!s_staging) return;
  s_staging_total = total;
}

bool data_update_add(uint8_t index, const uint8_t *blob, size_t len) {
  if (!s_staging || index >= s_staging_total || !rec_valid(blob, len)) return false;
  Rec *r = &s_staging[index];
  // The bundled season keeps its own names; store only round, dates and times.
  if (s_staging_season == BUNDLED_SEASON) len = REC_HEADER + blob[7] * 5;
  memcpy(r->buf, blob, len);
  r->len = len;
  s_staging_mask |= (1u << index);
  return true;
}

static bool same_event(const Rec *a, const Rec *b) {
  if ((a->buf[1] == EVENT_TESTING) != (b->buf[1] == EVENT_TESTING)) return false;
  if (a->buf[2] != NO_TRACK && b->buf[2] != NO_TRACK) return a->buf[2] == b->buf[2];
  return a->buf[0] == b->buf[0];
}

bool data_update_commit(time_t now) {
  s_meta.version = FORMAT_VERSION;
  uint32_t full = s_staging_total >= 32 ? 0xFFFFFFFFu : ((1u << s_staging_total) - 1);
  if (!s_staging || s_staging_total == 0 || s_staging_mask != full) {
    APP_LOG(APP_LOG_LEVEL_WARNING, "Update incomplete (%d recs), keeping cache", s_staging_total);
    data_update_abort();
    return false;
  }
  if (s_staging_season < s_meta.season || s_staging_season < BUNDLED_SEASON) {
    data_update_abort();
    return false;
  }
  bool same_season = s_cache && s_meta.season == s_staging_season;

  // Merge: new records win, unless they lost times we already had. Old records
  // of the same season that the API no longer lists are kept.
  Rec *merged = malloc(sizeof(Rec) * MAX_EVENTS);
  if (!merged) { data_update_abort(); return false; }
  int n = 0;
  for (int i = 0; i < s_staging_total && n < MAX_EVENTS; i++) {
    const Rec *nr = &s_staging[i];
    const Rec *keep = nr;
    if (same_season && rec_timed_sessions(nr) == 0) {
      for (int j = 0; j < s_meta.count; j++) {
        if (same_event(&s_cache[j], nr) && rec_timed_sessions(&s_cache[j]) > 0) keep = &s_cache[j];
      }
    }
    merged[n++] = *keep;
  }
  if (same_season) {
    for (int j = 0; j < s_meta.count && n < MAX_EVENTS; j++) {
      bool found = false;
      for (int i = 0; i < s_staging_total; i++) {
        if (same_event(&s_cache[j], &s_staging[i])) { found = true; break; }
      }
      if (!found) merged[n++] = s_cache[j];
    }
  }
  data_update_abort();

  uint8_t old_count = s_meta.count;
  cache_free();
  s_cache = malloc(sizeof(Rec) * n);
  if (!s_cache) { free(merged); s_meta.count = 0; return false; }
  memcpy(s_cache, merged, sizeof(Rec) * n);
  free(merged);
  s_meta.count = n;
  s_meta.season = s_staging_season;
  s_meta.last_fetch = now;
  cache_save(old_count);

  build_events(now);
  APP_LOG(APP_LOG_LEVEL_INFO, "Cache updated: season %d, %d recs", s_meta.season, n);
  return true;
}

// An empty answer is still a valid answer: remember it so we do not ask again
// before the refresh interval, but leave the cached data alone.
void data_update_empty(time_t now) {
  s_meta.version = FORMAT_VERSION;
  s_meta.last_fetch = now;
  meta_save();
}
