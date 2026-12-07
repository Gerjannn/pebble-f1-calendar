#pragma once
#include <pebble.h>

void session_window_push(int event_index);
// Called after the phone delivered new data.
void session_window_data_changed(bool season_changed);
