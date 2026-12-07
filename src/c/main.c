#include <pebble.h>
#include "card_window.h"
#include "data.h"
#include "tracks.h"

static void init(void) {
  data_init();
  tracks_init();
#if defined(PBL_TOUCH)
  // Lets the session list (MenuLayer) scroll by drag. The race card opts out
  // of the bridge and uses its own recognizers.
  app_touch_navigation_enable(true);
#endif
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
