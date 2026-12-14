#pragma once
#include <pebble.h>

// Event types (bundled calendar and wire format flags).
#define EVENT_RACE    0
#define EVENT_SPRINT  1
#define EVENT_TESTING 2

// Session types. Values are part of the wire/persist format: append only.
enum {
  SESS_FP1 = 0,
  SESS_FP2 = 1,
  SESS_FP3 = 2,
  SESS_SPRINT_QUALI = 3,
  SESS_SPRINT = 4,
  SESS_QUALI = 5,
  SESS_RACE = 6,
  SESS_DAY1 = 7,  // pre-season testing day 1..4
  SESS_DAY2 = 8,
  SESS_DAY3 = 9,
  SESS_DAY4 = 10,
  SESS_TYPE_COUNT
};

#define MAX_SESSIONS 6
#define MAX_EVENTS 30
#define NO_TRACK 0xFF

typedef struct {
  uint8_t round;
  uint8_t type;
  uint8_t track;
  uint8_t start_mon, start_day, end_mon, end_day;  // local to the track, as F1 publishes
  const char *name;
  const char *circuit;
  const char *circuit_short;
  // Official start times (UTC epoch, 0 = not published = TBC), converted from
  // local track time by tools/build_data.py. Practice is never bundled.
  uint32_t sprint_start, quali_start, race_start;
} BundledEvent;

extern const uint16_t BUNDLED_SEASON;
extern const uint8_t BUNDLED_COUNT;
extern const BundledEvent BUNDLED_EVENTS[];

typedef struct {
  uint8_t type;
  time_t start;  // UTC epoch seconds, 0 = not published (TBC)
} Session;

typedef struct {
  uint8_t round;
  uint8_t type;
  uint8_t track;
  uint8_t start_mon, start_day, end_mon, end_day;
  uint8_t num_sessions;
  Session sessions[MAX_SESSIONS];
  const char *name;
  const char *circuit;
  const char *circuit_short;
} Event;

void data_init(void);
void data_deinit(void);

uint16_t data_season(void);
int data_count(void);
// Number of championship rounds in the season (highest round number).
int data_round_count(void);
const Event *data_event(int index);

// Index of the current or next event at `now`, or the last one if all are over.
int data_initial_index(time_t now);
bool data_event_is_over(const Event *ev, time_t now);
// Index of the next upcoming (or running) session, or -1.
int data_next_session(const Event *ev, time_t now);
bool data_event_has_times(const Event *ev);

void data_format_dates(const Event *ev, char *buf, size_t size);
const char *data_session_name(uint8_t type);

// ---- Sync support (phone -> watch) ----
bool data_refresh_due(time_t now);
uint16_t data_request_season(time_t now);
void data_mark_attempt(time_t now);
void data_update_begin(uint16_t season, uint8_t total);
bool data_update_add(uint8_t index, const uint8_t *blob, size_t len);
// Returns true if the visible data changed.
bool data_update_commit(time_t now);
void data_update_abort(void);
void data_update_empty(time_t now);
