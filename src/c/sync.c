#include "sync.h"
#include "data.h"

// Message flow (keys in package.json):
//   phone -> watch  STATUS=READY                       PebbleKit JS is up
//   watch -> phone  CMD=CMD_FETCH, SEASON              only when a refresh is due
//   phone -> watch  STATUS=BEGIN, SEASON, TOTAL
//   phone -> watch  STATUS=RECORD, INDEX, DATA         one round per message, next on ack
//   phone -> watch  STATUS=END, TOTAL                  watch commits if complete
//   phone -> watch  STATUS=EMPTY | ERROR, SEASON       nothing changes

enum { CMD_FETCH = 1 };
enum { ST_READY = 1, ST_BEGIN = 2, ST_RECORD = 3, ST_END = 4, ST_EMPTY = 5, ST_ERROR = 6 };

static SyncChangedCallback s_on_changed;
static bool s_in_progress;
static uint16_t s_requested;

static void request_if_due(void) {
  time_t now = time(NULL);
  if (s_in_progress || !data_refresh_due(now)) return;
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
  s_requested = data_request_season(now);
  dict_write_uint8(it, MESSAGE_KEY_CMD, CMD_FETCH);
  dict_write_uint16(it, MESSAGE_KEY_SEASON, s_requested);
  if (app_message_outbox_send() == APP_MSG_OK) {
    s_in_progress = true;
    data_mark_attempt(now);
    APP_LOG(APP_LOG_LEVEL_INFO, "Sync: requested season %d", s_requested);
  }
}

static int32_t get_int(DictionaryIterator *it, uint32_t key, int32_t def) {
  Tuple *t = dict_find(it, key);
  if (!t) return def;
  switch (t->type) {
    case TUPLE_INT:
    case TUPLE_UINT:
      if (t->length == 1) return t->type == TUPLE_INT ? t->value->int8 : t->value->uint8;
      if (t->length == 2) return t->type == TUPLE_INT ? t->value->int16 : t->value->uint16;
      return t->type == TUPLE_INT ? t->value->int32 : (int32_t)t->value->uint32;
    default:
      return def;
  }
}

static void inbox_received(DictionaryIterator *it, void *ctx) {
  int status = get_int(it, MESSAGE_KEY_STATUS, 0);
  switch (status) {
    case ST_READY:
      request_if_due();
      break;
    case ST_BEGIN:
      data_update_begin(get_int(it, MESSAGE_KEY_SEASON, 0), get_int(it, MESSAGE_KEY_TOTAL, 0));
      break;
    case ST_RECORD: {
      Tuple *d = dict_find(it, MESSAGE_KEY_DATA);
      if (d && d->type == TUPLE_BYTE_ARRAY) {
        data_update_add(get_int(it, MESSAGE_KEY_INDEX, 255), d->value->data, d->length);
      }
      break;
    }
    case ST_END: {
      s_in_progress = false;
      uint16_t before = data_season();
      if (data_update_commit(time(NULL)) && s_on_changed) {
        s_on_changed(data_season() != before);
      }
      break;
    }
    case ST_EMPTY:
      s_in_progress = false;
      data_update_abort();
      data_update_empty(time(NULL));
      APP_LOG(APP_LOG_LEVEL_INFO, "Sync: season %d has no data yet", (int)get_int(it, MESSAGE_KEY_SEASON, 0));
      break;
    case ST_ERROR:
      s_in_progress = false;
      data_update_abort();
      APP_LOG(APP_LOG_LEVEL_WARNING, "Sync: phone could not fetch data");
      break;
  }
}

static void outbox_failed(DictionaryIterator *it, AppMessageResult reason, void *ctx) {
  s_in_progress = false;
}

void sync_init(SyncChangedCallback on_changed) {
  s_on_changed = on_changed;
  app_message_register_inbox_received(inbox_received);
  app_message_register_outbox_failed(outbox_failed);
  app_message_open(256, 64);
}

void sync_deinit(void) {
  app_message_deregister_callbacks();
}
