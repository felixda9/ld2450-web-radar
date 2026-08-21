# LD2450 Web Radar

Live people-tracking in a browser, using an HLK-LD2450 24 GHz mmWave radar and an ESP32.

The ESP32 parses the radar's serial stream, tracks targets with persistent IDs, and pushes them over a WebSocket to a self-contained web page. No cloud, no app, no external dependencies at runtime.

![Web UI](docs/web-ui.jpg)

## Features

- **Live plot** at about 12 fps over a WebSocket, with HTTP polling as an automatic fallback
- **Persistent track IDs** so a person keeps the same colour and trail instead of jumping between the radar's three slots
- **Polar tracking filter** that smooths range and bearing separately, because they are not equally trustworthy
- **Flight recorder** on the ESP32: a ring buffer of raw detections next to tracker output, dumped as CSV from `/log`
- **Live tuning** from the page over the WebSocket, persisted to NVS so it survives a reboot
- **Module introspection**: query the LD2450's real tracking mode and zone config instead of assuming them
- **Aim assist** that tells you when the radar is pointed down the middle of your space

## Hardware

| | |
|---|---|
| Radar | HLK-LD2450 (24 GHz, 3 targets, about 12 fps) |
| MCU | ESP32 Dev Module (WROOM-32) |

```
LD2450 5V  -> ESP32 5V (VIN)      module needs 5V, logic is 3.3V
LD2450 GND -> ESP32 GND
LD2450 TX  -> ESP32 GPIO16 (RX2)
LD2450 RX  -> ESP32 GPIO17 (TX2)  required for the config commands
```

Wiring the RX line is not optional. Without it you cannot read the module's configuration or change its tracking mode, and a module silently stuck in single-target mode looks exactly like broken code.

## Setup

1. Install the ESP32 board support package in the Arduino IDE.
2. Install the **WebSockets** library by Markus Sattler (Links2004), version 2.7 or later.
3. Copy `arduino_secrets.h.example` to `arduino_secrets.h` and fill in your Wi-Fi credentials.
4. Flash to an ESP32 Dev Module.
5. Open `http://radar.local/` or the IP printed on the serial console at 115200 baud.

## Mounting

This matters more than any setting in the firmware.

**Stand the board on its short edge.** The LD2450 derives bearing from the phase difference across its receive antennas, and that array runs along one axis of the board. On the short edge the baseline is horizontal and the module resolves azimuth, which is what a floor-plan plot needs. On the long edge the baseline is vertical, it resolves elevation instead, and walking side to side produces almost no angle change while range swings wildly. That failure mode looks like a broken tracker and is not one.

Two more things that are physics rather than bugs:

**The 120 degree field of view is a close-range figure.** Antenna gain peaks on boresight, so maximum detection range is greatest straight ahead and shrinks toward the edges. Measured on one unit, with the usable cone narrowing sharply with distance:

| Range | Widest bearing seen |
|---|---|
| 0.5 m | about 60 degrees |
| 1.5 m | about 22 degrees |
| 2.5 m | about 20 degrees |

So aim it. Use the aim assist panel: walk around at 1.5 m or more and rotate the module until the median bearing reads near zero.

**Tangential motion is the worst case.** This is a moving-target sensor that separates people from the background by Doppler shift. Walking toward or away produces a strong return. Walking across the beam at constant range produces almost none, and you become hard to distinguish from the wall behind you. Mount it so the traffic you care about has a radial component, ideally at the end of a path rather than beside it.

## Web interface

![Tracking view](docs/web-ui-tracking.jpg)

| Control | What it does |
|---|---|
| Plot range | 3 / 6 / 8 m plot scale |
| Show | Filtered position, raw measurement, or both overlaid |
| Left / right | Mirror the x axis so the plot matches your view facing the module |
| Bearing smoothing | Filter weight on the noisy axis. Lower is steadier but laggier |
| Coast through dropout | Frames to keep extrapolating when the radar loses a target |
| Cross-range gate | How far sideways a target may jump and still count as the same one |
| Radar mode | Single or multi target tracking, written to the module's own flash |
| Module config | Read the module's real settings, clear zone filters, factory reset |

## Endpoints

| Path | Returns |
|---|---|
| `/` | The web page |
| `/targets` | JSON snapshot of tracks, tuning, and module state |
| `/log` | Flight recorder as CSV, with a header line recording the config it was captured under |
| `/log?clear=1` | Clear and re-arm the recorder |
| `ws://<ip>:81/` | Live push feed, and the control channel for tuning commands |

## How the tracker works

The LD2450 reports up to three targets per frame, but it shuffles them between slots, so slot index is useless as an identity. Each frame the tracker:

1. Predicts every live track forward using its estimated velocity.
2. Matches detections to tracks by global greedy nearest neighbour, under an **elliptical** gate that is generous across range and tight along it. Bearing is the noisy axis, so lateral jitter should not be able to steal a track while a genuine range jump still should not match.
3. Updates matched tracks with an alpha-beta filter in **polar space**, so range and bearing can be smoothed by different amounts. The velocity term means steady motion is tracked without the lag that heavy smoothing normally costs.
4. **Coasts** unmatched tracks along their predicted path rather than freezing them, bleeding off velocity so a bad estimate cannot send a ghost across the room. The association gate grows while coasting, because a track that has not been measured for ten frames genuinely is less certain about where it is.
5. Spawns new tracks from whatever is left over, assigning a colour slot that stays fixed for the track's life.

Defaults are set from logged measurements rather than guesswork. If you change the mounting, re-measure: pull `/log`, look at the actual dropout gaps and bearing jitter, and tune from that.

## Debugging

The flight recorder exists because guessing is expensive. Pull a capture and the raw columns tell you immediately whether a problem is in the sensor or the software:

```
ms, d0x,d0y,d0s, d1x,d1y,d1s, d2x,d2y,d2s,  t0id,t0x,t0y,t0m, ...
    \_____ raw, straight off the LD2450 ___/  \__ what the tracker made of it __/
```

- Raw columns sweeping cleanly but track output not following means the tracker is at fault.
- Raw columns going to `-32768` (empty slot) mid-pass means the module genuinely stopped detecting, and no amount of filtering will recover it.
- All three slots empty when the room is empty is correct behaviour, and a good sanity check that the module is not locked onto clutter.

## Licence

MIT
