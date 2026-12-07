#pragma once
#include <pebble.h>

// Phone sync over AppMessage. Never blocks the UI: the watch shows bundled or
// cached data at once and only asks the phone when a refresh is due.
typedef void (*SyncChangedCallback)(bool season_changed);

void sync_init(SyncChangedCallback on_changed);
void sync_deinit(void);
