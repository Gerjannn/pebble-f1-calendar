#pragma once
#include <pebble.h>

void card_window_push(void);
void card_window_destroy(void);
// Called after the phone delivered new data.
void card_window_data_changed(bool season_changed);
