# Appstore listing: F1 Race Calendar

Everything needed for a submission in the Developer Dashboard
(<https://developer.repebble.com/guides/appstore-publishing/preparing-a-submission/>).

| Field | Value |
| --- | --- |
| App name | F1 Race Calendar |
| Type | Watchapp |
| Platform | emery (Pebble Time 2) |
| Category | Daily |
| Version | 1.0.0 |
| .pbw | `dist/f1-race-calendar.pbw` |
| Website URL | https://github.com/Gerjannn/pebble-f1-calendar |
| Source code URL | https://github.com/Gerjannn/pebble-f1-calendar |

## Description

Plain text, paste as is:

```
The 2027 Formula 1 season on your wrist.

Every race weekend gets its own card: the circuit drawn as a clean line, the circuit name, the round (R3/24) and the weekend dates as the championship publishes them. The app opens on the current or next event, pre-season testing included, and moves on to the next season once the last race is over.

Press SELECT or tap the card for the session times: practice, sprint qualifying, sprint, qualifying and race, in your own time zone and in 12 or 24 hour format. The next session is marked in red. Official 2027 sprint, qualifying and race times are built in; practice times follow from the phone once published, and until then the list says "Times TBC". Times are never guessed.

- UP / DOWN or swipe to change race
- SELECT or tap for session times
- Works on first launch without your phone; the full calendar is built in
- Session times refresh from the phone at most once a day (every 6 hours in race week), only while the app is open
- Made for the Pebble Time 2: colour, touchscreen and buttons; everything also works with buttons alone

Session times: Jolpica F1 API (CC BY-NC-SA 4.0). Track layouts: bacinger/f1-circuits (MIT). Unofficial app, not affiliated with Formula 1. Formula 1 and F1 are trademarks of Formula One Licensing B.V.
```

## Release notes (1.1.0)

```
Official 2027 sprint, qualifying and race start times are now built in, shown in your time zone. Practice times follow from the phone once published. Sessions are always listed in weekend order.
```

## Release notes (1.0.0)

```
First release: the 2027 calendar with pre-season testing, track layouts, session times in your time zone, touch and button navigation.
```

## Images

| Image | File | Size |
| --- | --- | --- |
| Screenshot 1 | `store/screenshots/1_race_card_testing.png` | 200×228 |
| Screenshot 2 | `store/screenshots/2_race_card_sprint.png` | 200×228 |
| Screenshot 3 | `store/screenshots/3_sessions_times_tbc.png` | 200×228 |
| Screenshot 4 | `store/screenshots/4_sessions_next_session.png` | 200×228 |
| Screenshot 5 (GIF) | `store/screenshots/5_demo.gif` | 200×228, 14.6 s, loops |
| Banner | `store/banner_720x320.png` | 720×320 |
| Large icon | `store/icon_144.png` | 144×144 |
| Small icon | `store/icon_80.png` | 80×80 |

Screenshots and the GIF are unframed emulator captures at the exact display size, as the
appstore requires. Screenshot 4 shows the official 2027 times for the Saudi Arabian Grand Prix
(watch set to CET).

Regenerate:

* banner and icons: `python3 store/make_assets.py`
* GIF: install on the emery emulator (`pebble install --emulator emery --vnc`), then
  `~/.local/share/pipx/venvs/pebble-tool/bin/python tools/capture_gif.py <monitor-port> store/screenshots/5_demo.gif`
  (the monitor port is in `ps aux | grep qemu-pebble`, `-monitor tcp::PORT`)
* screenshots: `pebble screenshot --emulator emery --vnc --no-open <file>.png`

## Before submitting

* The "F1" name: Formula 1 trademarks are strict about third-party use. The listing states
  the app is unofficial, uses no logos or official artwork, but the name itself could still
  be challenged. A neutral name ("Race Calendar", "Grand Prix Calendar") avoids that risk.
* Jolpica data is non-commercial only (CC BY-NC-SA 4.0): keep the app free.
* Bump `version` in `package.json` for every new release.
