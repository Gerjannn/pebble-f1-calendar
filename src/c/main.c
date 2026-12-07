#include <pebble.h>
#include "card_window.h"
#include "data.h"
#include "session_window.h"
#include "sync.h"
#include "tracks.h"

static void data_changed(bool season_changed) {
  card_window_data_changed(season_changed);
  session_window_data_changed(season_changed);
}

static void init(void) {
  data_init();
  tracks_init();
#if defined(PBL_TOUCH)
  // Lets the session list (MenuLayer) scroll by drag. The race card opts out
  // of the bridge and uses its own recognizers.
  app_touch_navigation_enable(true);
#endif
  card_window_push();
  sync_init(data_changed);
}

static void deinit(void) {
  sync_deinit();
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
