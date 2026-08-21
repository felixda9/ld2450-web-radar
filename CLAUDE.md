# CLAUDE.md

Guidance for working in this repository.

## What this is

Single-sketch Arduino project: an ESP32 reads an HLK-LD2450 mmWave radar over UART, tracks targets, and serves a live web plot. Everything lives in `LD2450_ESP32_WebRadar/LD2450_ESP32_WebRadar.ino`, including the web page as a `PROGMEM` string.

## Build and flash

The Arduino IDE bundles `arduino-cli`, which picks up the IDE's installed cores automatically:

```
"$ARDUINO_IDE/resources/app/lib/backend/resources/arduino-cli.exe" \
  compile --fqbn esp32:esp32:esp32 LD2450_ESP32_WebRadar

"$ARDUINO_IDE/resources/app/lib/backend/resources/arduino-cli.exe" \
  upload --fqbn esp32:esp32:esp32 -p COM6 LD2450_ESP32_WebRadar
```

Requires the WebSockets library by Links2004 (`arduino-cli lib install WebSockets`).

## Gotchas

**Function ordering.** The `.ino` preprocessor injects generated prototypes above the first function definition in the file, and those prototypes reference `Det`. Any function defined before `struct Det` causes `'Det' was not declared in this scope`. Keep all function definitions below the structs.

**Never edit this file with `Set-Content` or `Out-File`.** They write a UTF-8 BOM and can mangle non-ASCII characters. The sketch is pure ASCII and should stay that way. Use the editing tools.

**Credentials.** `arduino_secrets.h` is gitignored. Do not move credentials back into the `.ino`.

**The LD2450 keeps its own persistent config.** Tracking mode and zone filters live in the module's flash and survive reflashing the ESP32. The firmware queries the real state 1.5 s after boot rather than assuming it. Do not reintroduce code that infers module state from what we last commanded.

## Changing tracker parameters

Do not tune by intuition. The parameters are set from measurements, and previous values calibrated against a different mounting were actively harmful.

To retune:

1. `curl http://radar.local/log?clear=1`
2. Walk the paths that matter, at realistic distances
3. `curl http://radar.local/log > capture.csv`
4. Set `coast` from the actual dropout gap lengths, and `az` from the bearing jitter at range

Tuning is live over the WebSocket, so this needs no reflash:

```
az=0.40      bearing smoothing
rg=0.55      range smoothing
coast=12     frames to coast through a dropout
gx=1300      cross-range gate, mm
gr=600       along-range gate, mm
grow=0.3     gate expansion per coasted frame
mirror=1     flip the x axis
mode=multi   LD2450 tracking mode, writes to the module's flash
mod=query    read the module's real config
prefs=reset  clear saved tuning
```

Values persist to NVS, debounced 3 s. Compiled defaults only apply on first boot with empty NVS.

## Diagnosing before changing code

Most apparent tracker bugs in this project turned out to be sensor placement or module configuration. Check in this order:

1. Pull `/log` and look at the raw detection columns. If the module never saw the target, the tracker is not the problem.
2. Check `mod.mode` (1 is single target, 2 is multi). Single-target mode makes the module commit to one target and ignore everything else.
3. Check `mod.zt` for zone filters, which filter radar-side before the UART.
4. Check the mounting edge and the aim. See the mounting section of README.md.

## Coordinate conventions

`x` is lateral, `y` is forward, both in mm. Bearing is `atan2(x, y)`. The mirror flag negates `x` at the parse stage, so plot, readouts, aim assist, and the CSV log all share one frame of reference. CSV captures record the mirror state in their header line, because `x` signs are meaningless without it.
