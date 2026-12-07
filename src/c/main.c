#include <pebble.h>
#include "card_window.h"
#include "data.h"
#include "tracks.h"

static void init(void) {
  data_init();
  tracks_init();
  card_window_push();
}

static void deinit(void) {
  card_window_destroy();
  tracks_deinit();
  data_deinit();
  APP_LOG(APP_LOG_LEVEL_INFO, "Exit: heap used %d, free %d", (int)heap_bytes_used(),
          (int)heap_bytes_free());
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
