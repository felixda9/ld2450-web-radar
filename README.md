<h1 align="center">LD2450 Web Radar</h1>

<p align="center">
  Watch people move around a room, live in your browser.<br>
  An HLK-LD2450 mmWave radar and an ESP32. No cloud, no app.
</p>

<p align="center">
  <img src="docs/screenshot.png" alt="Three people on the radar plot, with the settings on the right">
</p>

- Follows up to 3 people at once, at about 11 updates per second
- Keeps track of who is who, even when the radar briefly loses someone
- Optional heatmap and distance graph
- Works on phone and desktop
- Settings change live and survive a reboot

## Wiring

<p align="center">
  <img src="docs/wiring.svg" alt="LD2450 5V to ESP32 VIN, RX to GPIO17, TX to GPIO16, GND to GND">
</p>

Connect all four wires. On other ESP32 boards, use the pins with the same GPIO numbers. The radar's 5V goes to **VIN**, which some boards label **5V**.

## Setup

1. In the Arduino IDE, install the **esp32** boards by Espressif and the **WebSockets** library by Markus Sattler (2.7 or newer).
2. Copy `arduino_secrets.h.example` to `arduino_secrets.h` and fill in your Wi-Fi.
3. Select **ESP32 Dev Module** and upload.
4. Open **http://radar.local**, or the address shown in the serial monitor (115200 baud).

## Placement

> [!IMPORTANT]
> Stand the radar on its **short edge**. On the long edge it can't tell left from right.

- Point it at the middle of the area you care about. **Aim** in the settings shows how far off it is.
- Put it where people walk towards it. It sees movement across its view much less well.
- Expect the full 120° only up close. The view gets narrower with distance.

## Settings

| | |
|---|---|
| **Range** | How far the plot reaches |
| **Raw points** | Show the radar's unfiltered readings |
| **Heatmap** | Show where people spend the most time |
| **Graph** | Show everyone's distance over the last minute |
| **Flip left and right** | Turn on or off if the dots move the wrong way |
| **Track** | Follow one person, or up to three |
| **Smoothing** | Higher is steadier, lower reacts faster |
| **Hold lost people** | How long someone stays on screen after the radar loses them |
| **Sideways jump** | How far someone can jump sideways and still count as the same person |

## API

| Address | |
|---|---|
| `GET /targets` | Current people, settings and radar state as JSON |
| `GET /log` | The last 2 minutes as CSV |
| `GET /log?clear=1` | Clear the log |
| `ws://radar.local:81` | Live JSON feed, also accepts the commands below |

<details>
<summary>WebSocket commands</summary>

<br>

| Command | Range | |
|---|---|---|
| `az=0.40` | 0.03 to 0.90 | Bearing smoothing, lower is smoother |
| `rg=0.55` | 0.05 to 0.95 | Distance smoothing, lower is smoother |
| `coast=12` | 0 to 60 | Frames to hold a lost person |
| `gx=1300` | 200 to 3000 | Sideways jump, mm |
| `gr=600` | 150 to 3000 | Distance jump, mm |
| `grow=0.3` | 0 to 3 | Extra jump allowed per held frame |
| `mirror=1` | 0 or 1 | Flip left and right |
| `prefs=reset` | | Reset all of the above |
| `mode=multi` | `single`, `multi` | Follow one person or three |
| `mod=query` | | Read the radar's settings |
| `mod=zoneoff` | | Turn off zone filters |
| `mod=factory` | | Factory reset the radar |

</details>

## License

[MIT](LICENSE)
