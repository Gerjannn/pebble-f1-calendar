#pragma once
// Screen 1 geometry (emery, 200x228). TRACK_BOX_* must match BOX_W/BOX_H in
// tools/build_data.py.
#define TRACK_BOX_W 184
#define TRACK_BOX_H 124
#define TRACK_X 8
#define TRACK_Y 10

#define TEXT_X 6
#define TEXT_W 188
#define TEXT_TOP 138
#define TEXT_BOTTOM 226
#define NAME_LINE_H 24
#define NAME_TOP_PAD 0
#define DATE_GAP 2
#define DATE_H 20
#define DATE_TOP_PAD 0
#define LABEL_GAP 8

// Animation tuning (ms / px). ANIM_SLOW > 1 slows every transition down, to
// inspect frames in the emulator.
#define ANIM_SLOW 1
#define BOUNCE_PX 10
#define BOUNCE_MS 220
#define CHANGE_MS 300        // whole race change, incl. the track drawing itself
#define SLIDE_MS 230         // card movement within CHANGE_MS
#define TEXT_DELAY_MS 50     // name and dates trail the track
#define SLIDE_PX 228
#define OVERSHOOT_MILLI 900  // out-back easing strength (1.70 is the classic value)
#define DRAW_MS 300          // track draws itself on launch
#define SQUASH_MS 140        // card -> session list
#define STRETCH_MS 220       // session list -> card
#define SQUASH_MIN 60        // of TRACK_SCALE_ONE (1024)
#define SQUASH_WIDEN 90
#define SESSIONS_OPEN_MS 180
#define SESSIONS_CLOSE_MS 120
