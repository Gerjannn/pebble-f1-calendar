# F1 Race Calendar for Pebble Time 2

**F1 Race Calendar** is a Formula 1 calendar **watchapp** for the Pebble Time 2 (`emery`: 200×228, 64 colours,
touchscreen). Native C with the Pebble SDK (4.44) and PebbleKit JS for networking.

| Race card | Sprint weekend | Session list (times TBC) | Session list (test data) |
| --- | --- | --- | --- |
| ![](docs/screenshots/card_testing.png) | ![](docs/screenshots/card_r1_bahrain_sprint.png) | ![](docs/screenshots/sessions_times_tbc.png) | ![](docs/screenshots/sessions_testdata_24h_next.png) |

The last screenshot uses *test data* (real 2026 times shifted by 52 weeks, see
[Development](#development)); official 2027 session times were not published yet.
Demo: [`docs/screenshots/demo.gif`](docs/screenshots/demo.gif). More: [`docs/screenshots/`](docs/screenshots), all 25 cards in
[`all_race_cards.png`](docs/screenshots/all_race_cards.png), and every track in the
[contact sheet](docs/tracks_contact_sheet.png).

## Appstore

Listing text, banner, icons, screenshots and the demo GIF are in [`store/`](store); see
[`store/listing.md`](store/listing.md).

## Using it

**Screen 1, race card** (black): the track layout as a white line (red dot = start/finish),
the circuit name and the weekend dates as F1 publishes them (local to the track), with the
round and the number of rounds in red, e.g. `R3/24` (`TEST` for pre-season testing). The app opens on the current or next
event; once a season's last race is over it moves to the next season when that exists.

| Action | Buttons | Touch |
| --- | --- | --- |
| Previous event | UP | swipe down |
| Next event | DOWN | swipe up |
| Session times | SELECT | tap the card |
| Back / exit | BACK | |

At the first and last event the card gives a small bounce; there is no wrap-around.

**Screen 2, session times**: every session of the weekend in order (sprint weekends:
Practice 1, Sprint Qualifying, Sprint, Qualifying, Race; testing: Day 1 to Day 4), each with
weekday and start time in the watch's local time, 12 h or 24 h as set on the watch. The next
upcoming (or running) session has a red bar. `Times TBC` until times are published; times are
never estimated. Scroll with UP/DOWN or by dragging. BACK returns to the same race.

Touch is optional: everything works with buttons alone. Touches only navigate after the
watch has been woken (button press or wake gesture); that is PebbleOS behaviour.

## Install on the watch

The build output is `build/F1 calendar.pbw`; a copy is kept at
[`dist/f1-race-calendar.pbw`](dist/f1-race-calendar.pbw).

* **From your computer:** enable the developer connection in the Pebble phone app, note the
  phone's IP address, then run `pebble install --phone <phone-ip> dist/f1-race-calendar.pbw`.
* **From the phone:** copy `f1-race-calendar.pbw` to the phone and open it with the Pebble app.

The app needs the phone only to refresh times; without it the bundled calendar (or the last
cached data) shows straight away.

## Data

Authority, highest first:

1. **Official F1 calendar** (rounds, venues, weekend dates):
   <https://www.formula1.com/en/racing/2027> and
   <https://corp.formula1.com/2027-calendar-announced-with-10-sprint-events/>.
   Bundled in the app from [`data/calendar_2027.json`](data/calendar_2027.json) (checked
   7 Dec 2026), including pre-season testing in Bahrain (24-27 Feb). The weekend dates on the
   race card always come from this file, never from converted session times (Las Vegas, for
   example, falls on another day in Europe).
2. **[Jolpica F1 API](https://github.com/jolpica/jolpica-f1)** for session times, fetched by
   the phone at runtime: `https://api.jolpi.ca/ergast/f1/{season}.json`. API rounds are matched
   to bundled events by circuit; rounds at circuits not in the bundled calendar are ignored
   (and logged). For a season that is not bundled (a later one), the API also provides the
   rounds, names and dates (Jolpica's dates are UTC dates).

**Jolpica attribution.** Session times are provided by the
[Jolpica F1 API](https://github.com/jolpica/jolpica-f1), © Jolpica contributors, licensed
under [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/). Used in line with
the [Jolpica terms](https://github.com/jolpica/jolpica-f1/blob/main/TERMS.md): non-commercial
use only, one request per refresh, well inside the rate limits. This app is free and
non-commercial; do not sell it or its data.

Nothing is fetched from formula1.com or livetiming.formula1.com by the app.

### Sync and cache

* The phone fetches and parses the JSON and sends the watch one compact binary record per
  round (UTC epoch seconds, short strings, ≤128 B) over AppMessage, sending the next only after
  the watch acknowledged the previous.
* The watch stages the records and commits them only when the set is complete. An empty answer
  (2027 is empty in Jolpica today) or a failed fetch changes nothing; a round that lost its
  times keeps the cached ones.
* Cache: persist API, versioned format (`FORMAT_VERSION` in `src/c/data.c`), one key per round
  (each well under `PERSIST_DATA_MAX_LENGTH`, 256 B), about 1 KB in total for a season.
* Refresh only while the app is open: at most every 24 h, every 6 h in a race week (the next
  event starts within 7 days), and failed attempts at most once an hour. No background worker.

### Jolpica cross-check (7 Dec 2026)

* **2027:** the API returns **0 rounds** (`"total": "0"`), so all 24 official rounds and the
  testing are missing there. The app shows `Times TBC` until times appear.
* **2026** (for reference, 23 rounds): no Bahrain or Saudi Arabian GP; it lists Barcelona
  (`catalunya`), Zandvoort (`zandvoort`) and a "Bahrain Grand Prix in Malaysia" at Sepang,
  none of which are on the 2027 calendar. Portugal (`portimao`) and Türkiye (`istanbul`) are
  not in 2026; their 2027 circuitIds are assumed to follow Jolpica's historical ids.
* Venues verified on formula1.com: round 9 is the **Autódromo Internacional do Algarve
  (Portimão)**, not Estoril; round 17 is **Intercity Istanbul Park**.

## Track layouts

From [bacinger/f1-circuits](https://github.com/bacinger/f1-circuits) (GeoJSON), converted at
build time by [`tools/build_data.py`](tools/build_data.py):

1. equirectangular projection around each track (longitude scaled by cos(latitude));
2. rotation in 15° steps only where it makes the drawing at least 15% larger;
3. fit to the 184×124 px drawing box, Ramer-Douglas-Peucker simplification (0.9 px);
4. integer points packed into one raw resource, `resources/data/tracks.bin` (about 2 KB for
   24 tracks).

The watch reads only the visible track and its two neighbours from the resource, and draws
them as anti-aliased vector lines with integer maths only.

Review against the current configurations (lengths in the source data match the official
lengths of the current layouts, e.g. Albert Park after 2022, Yas Marina after 2021, Marina
Bay after 2023):

| Track | Status |
| --- | --- |
| 23 of 24 | Current layout, no issues seen in the contact sheet |
| `es-2026` Madring | **Flagged: check.** New venue (first race 2026); the source geometry may predate the final layout. Compare with the official map. |

No layout is missing. This check compares shapes and lengths, not official F1 artwork, which
the app does not use. No F1 logos or official artwork are included.

## Update for a new season

1. Copy `data/calendar_2027.json` to `data/calendar_<year>.json` and update `season`,
   `source`, and the events from the official calendar: `round` (0 = testing), `type`
   (`race`, `sprint` or `testing`), `name`, `circuit` (shown on the card), optional `short`
   (used when the name does not fit in two lines), `track` (a bacinger file id), `jolpica`
   (the API circuitId), `start`/`end` dates local to the track.
2. Point `SEASON_FILE` in `tools/build_data.py` at the new file.
3. For a new or changed circuit, download its GeoJSON from bacinger/f1-circuits into
   `tools/circuits/` (keep the `LICENSE.md`).
4. Run `python3 tools/build_data.py` (needs Pillow for the contact sheet). It regenerates
   `resources/data/tracks.bin`, `src/c/calendar_data.c`, `src/pkjs/circuits.js` and
   `docs/tracks_contact_sheet.png`. Check the contact sheet.
5. `pebble build`, test, and copy the `.pbw` to `dist/`.

Without an update the app keeps working: after the bundled season ends it asks Jolpica for the
next season and uses it once published.

## Development

```bash
pebble build
pebble install --emulator emery --vnc --logs
pebble screenshot --emulator emery --vnc --no-open shot.png
pebble emu-button --emulator emery --vnc click down
pebble emu-set-time --emulator emery --vnc 1805000000      # Unix UTC seconds
pebble emu-time-format --emulator emery --vnc --format 12h
python3 tools/vnc_touch.py 5901 swipe 100 190 100 50 150   # touch via the emulator's VNC
```

* `TEST_SOURCE_SEASON` in `src/pkjs/index.js` sends a past season's real times shifted by 52
  weeks, to test the session list before official times exist. **Keep it `null` in releases.**
* `ANIM_SLOW` in `src/c/layout.h` slows every transition down to inspect single frames.
* To start the emulator from a clean watch (first launch), stop it with `pebble kill` and delete
  `~/.local/share/pebble-sdk/<sdk>/emery/qemu_spi_flash.bin`.

Code map: `src/c/data.c` (calendar, cache, sync records), `tracks.c` (track resource and
drawing), `card_window.c` (screen 1, touch, animations), `session_window.c` (screen 2),
`sync.c` (AppMessage), `src/pkjs/index.js` (phone side).

## Testing

Done in the emery emulator (SDK 4.44):

* first launch with no cache: bundled 2027 calendar shown at once, opens on pre-season testing
  (7 Dec 2026); the fetch for 2027 comes back empty and the bundled data stays;
* offline after a sync: cached times shown at launch; an empty API answer kept the cache;
* longest circuit names: every name fits in two lines of Gothic 24 Bold (see
  `all_race_cards.png`); Spa uses its curated short form;
* sprint weekend session lists, `Times TBC`, next-session bar, 12 h and 24 h clock;
* first and last event bounce, no wrap-around; rapid presses (40 presses at 25 ms) end on the
  right card with no queued animations;
* season rollover to a following season (with test data);
* touch through VNC: swipe up/down moves exactly one event, tap opens the session list,
  dragging scrolls the session list;
* heap at exit: `Still allocated <0B>`.

**Not verified in the emulator:** real touch hardware feel (thresholds, flick speed), the
`non_navigational` behaviour before an interaction session (the emulator always reported
`0`), animation smoothness and battery use on the real watch, the real phone app's network
permission prompt, and real 2027 session times (none are published yet).

### Checklist for the real watch

- [ ] Install the `.pbw`; the app opens on the current or next event without the phone.
- [ ] UP/DOWN change event with the slide; bounce at the first and last event.
- [ ] SELECT opens the session list (squash/stretch); BACK returns to the same event.
- [ ] Swipe up = next, swipe down = previous, one event per swipe; a tap opens the list.
- [ ] Touching the screen of a sleeping watch does not navigate.
- [ ] The session list scrolls by dragging and with UP/DOWN.
- [ ] With touch disabled in Settings, everything still works with buttons.
- [ ] Session times match formula1.com in your time zone, in 12 h and 24 h.
- [ ] Once 2027 times are published: the next session has the red bar.
- [ ] Animations feel smooth; pressing fast never lags or queues.
- [ ] Battery over a day with normal use looks unchanged.

## Licences

* App code: see the repository owner.
* Track geometry: © 2019-2025 Tomislav Bacinger, MIT licence, see
  [`tools/circuits/LICENSE.md`](tools/circuits/LICENSE.md).
* Session data: Jolpica F1, CC BY-NC-SA 4.0 (see above).
* Formula 1, F1 and related marks are trademarks of Formula One Licensing B.V. This is an
  unofficial app, not affiliated with Formula 1.
