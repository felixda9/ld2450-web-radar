# CLAUDE.md

Arduino sketch: an ESP32 reads an HLK-LD2450 radar over UART, tracks people and serves a live web page.

- `LD2450_ESP32_WebRadar/LD2450_ESP32_WebRadar.ino`: firmware
- `LD2450_ESP32_WebRadar/page.h`: the web page, one `PROGMEM` string

## Build

```
arduino-cli compile --fqbn esp32:esp32:esp32 LD2450_ESP32_WebRadar
arduino-cli upload  --fqbn esp32:esp32:esp32 -p COM6 LD2450_ESP32_WebRadar
```

Needs the WebSockets library by Links2004. The Arduino IDE bundles `arduino-cli` under `resources/app/lib/backend/resources/`.

## Rules

- Keep every function below the structs in the `.ino`. The generated prototypes use `Det`.
- Keep both files pure ASCII. Don't edit them with `Set-Content` or `Out-File`, which add a BOM.
- Credentials stay in `arduino_secrets.h`, which is gitignored.
- The LD2450 stores its mode and zones in its own flash. Show what it reports, never what was last sent.
- The page works offline: no external fonts, scripts or images.
- Keep UI text, comments and docs short.

## Coordinates

`x` is sideways, `y` is forward, in mm. Bearing is `atan2(x, y)`. `mirror` negates `x` while parsing, so everything after that shares one frame. Zone corners stay in the radar's own frame.

## Tuning

Tune from a capture, not by feel:

1. `curl "http://radar.local/log?clear=1"`
2. Walk the paths that matter
3. `curl http://radar.local/log > capture.csv`
4. Set `coast` from the dropout lengths and `az` from the bearing jitter

The commands are listed in README.md. Values are saved 3 s after the last change.

## When tracking looks wrong

1. `/log`: if the raw columns (`d0x`...) are empty (-32768), the radar never saw the person.
2. `mod.mode` in `/targets`: 1 is single, 2 is multi.
3. `mod.zt`: above 0 means a zone filter is hiding people.
4. Check that the board stands on its short edge and is aimed at the room.
