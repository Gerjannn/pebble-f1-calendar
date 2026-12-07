#pragma once
#include <pebble.h>

#define TRACK_PROGRESS_FULL 1024
#define TRACK_SCALE_ONE 1024

void tracks_init(void);
void tracks_deinit(void);
// Keep only these tracks loaded (the visible one and its two neighbours).
void tracks_retain(uint8_t a, uint8_t b, uint8_t c);
// Draw track `idx` with its box's top-left at `origin`. `progress` 0..TRACK_PROGRESS_FULL
// draws that fraction of the lap; sx/sy scale around the box centre (TRACK_SCALE_ONE = 1).
void tracks_draw(GContext *ctx, uint8_t idx, GPoint origin, int progress, int sx, int sy);
