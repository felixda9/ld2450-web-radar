/*
   HLK-LD2450 24 GHz mmWave radar -> ESP32 -> live web plot

   Board:  ESP32 Dev Module (WROOM-32)
   Serves: http://radar.local/ or http://<esp-ip>/
           WebSocket feed and control on port 81
           JSON snapshot on /targets, CSV flight recorder on /log

   Wiring
     LD2450 5V  -> ESP32 5V (VIN)      module needs 5V, logic is 3.3V
     LD2450 GND -> ESP32 GND
     LD2450 TX  -> ESP32 GPIO16 (RX2)
     LD2450 RX  -> ESP32 GPIO17 (TX2)  required for the config commands

   Requires the "WebSockets" library by Markus Sattler (Links2004) >= 2.7.
   Copy arduino_secrets.h.example to arduino_secrets.h and fill in your Wi-Fi.

   Mounting matters more than any setting in this file. Stand the board on
   its SHORT edge so the receive-array baseline is horizontal and it resolves
   azimuth. On the long edge it resolves elevation instead, and side-to-side
   movement barely registers. See README.md.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <WebSocketsServer.h>
#include <Preferences.h>
#include <math.h>
#include "arduino_secrets.h"

#define USE_AP_MODE 0                 // 1 = ESP32 makes its own hotspot

#define RADAR_RX_PIN 16               // ESP32 input  <- LD2450 TX
#define RADAR_TX_PIN 17               // ESP32 output -> LD2450 RX
#define RADAR_BAUD   256000           // LD2450 factory default

#define MAX_TRACKS   3                // the LD2450 never reports more than 3
#define PUSH_IDLE_MS 500              // heartbeat so the page sees a dead radar
#define HALF_FOV_RAD 1.0472f          // 60 degrees

// Tracker parameters. All live-tunable from the web page and persisted to NVS,
// so these are only the first-boot defaults. Range is the trustworthy axis and
// bearing the noisy one, which is why they are smoothed and gated separately.
float g_alphaR    = 0.55f;   // range smoothing, higher = trust the radar more
float g_alphaA    = 0.40f;   // bearing smoothing, higher = lighter filtering
int   g_maxMiss   = 12;      // frames to coast through a dropout before retiring
float g_gateRange = 600.0f;  // mm, along-range association gate
float g_gateCross = 1300.0f; // mm, cross-range association gate
float g_gateGrow  = 0.3f;    // gate expansion per coasted frame, 0 = fixed
bool  g_mirror    = true;    // flip x so the plot matches your view of the room

HardwareSerial   Radar(2);
WebServer        server(80);
WebSocketsServer webSocket(81);

// Tuning is saved to NVS so a power cycle does not silently revert it.
// Writes are debounced so dragging a slider does not hammer the flash.
Preferences prefs;
bool     g_prefsDirty   = false;
uint32_t g_prefsDirtyMs = 0;
#define PREFS_DEBOUNCE_MS 3000

struct Det {                 // one slot straight out of a radar frame
  int  x, y, speed, res;
  bool valid;
};

// Note on ordering: the .ino preprocessor injects generated prototypes above
// the first function in the file, and they reference Det, so no function may
// be defined before these structs.

struct Track {
  uint32_t id;               // never reused, so the page can key trails on it
  int      slot;             // stable colour slot 0..2
  int      rx, ry;           // last raw measurement, for the raw overlay
  int      speed, res;       // radial speed (cm/s) and gate size, as reported
  float    r, a;             // filtered polar state: mm, radians
  float    vr, va;           // filtered rates: mm/s, rad/s
  float    pr, pa;           // this frame's prediction (used for association)
  int      miss;             // consecutive frames with no matching detection
  bool     used;
};

static inline float betaOf(float a) { return a * a / (2.0f - a); }

static void prefsLoad() {
  prefs.begin("radar", true);                 // read-only
  g_alphaA    = prefs.getFloat("az",    g_alphaA);
  g_alphaR    = prefs.getFloat("rg",    g_alphaR);
  g_maxMiss   = prefs.getInt  ("coast", g_maxMiss);
  g_gateCross = prefs.getFloat("gx",    g_gateCross);
  g_gateRange = prefs.getFloat("gr",    g_gateRange);
  g_gateGrow  = prefs.getFloat("grow",  g_gateGrow);
  g_mirror    = prefs.getBool ("mirror", g_mirror);
  prefs.end();
}

static void prefsSave() {
  prefs.begin("radar", false);
  prefs.putFloat("az",    g_alphaA);
  prefs.putFloat("rg",    g_alphaR);
  prefs.putInt  ("coast", g_maxMiss);
  prefs.putFloat("gx",    g_gateCross);
  prefs.putFloat("gr",    g_gateRange);
  prefs.putFloat("grow",  g_gateGrow);
  prefs.putBool ("mirror", g_mirror);
  prefs.end();
  Serial.println("tuning saved to NVS");
}

static void prefsClear() {
  prefs.begin("radar", false);
  prefs.clear();
  prefs.end();
  Serial.println("tuning reset to compiled defaults (reboot to apply)");
}

Track    g_track[MAX_TRACKS];
bool     g_slotFree[MAX_TRACKS] = { true, true, true };
uint32_t g_nextId = 1;

// Flight recorder: raw detections logged next to what the tracker made of
// them, so you can tell "the module never saw you" apart from "the tracker
// dropped you". Ring buffer on the ESP32, dumped as CSV from /log.
#define LOG_ROWS 1500                       // about 2 min at 12 fps, 66 KB

struct LogRow {
  uint32_t ms;
  int16_t  dx[MAX_TRACKS], dy[MAX_TRACKS], ds[MAX_TRACKS];  // raw, INT16_MIN = empty slot
  uint16_t tid[MAX_TRACKS];                                 // track id, 0 = none
  int16_t  tx[MAX_TRACKS], ty[MAX_TRACKS];                  // filtered position
  uint8_t  tm[MAX_TRACKS];                                  // coast count
};

LogRow   g_log[LOG_ROWS];
uint16_t g_logHead  = 0;
uint32_t g_logCount = 0;

uint32_t g_frames = 0;
uint32_t g_fpsWindowStart = 0;
uint32_t g_fpsCounter = 0;
float    g_fps = 0.0f;
uint32_t g_lastFrameMs = 0;
uint32_t g_dropouts = 0;     // how often a track has had to coast
bool     g_dirty = false;
uint32_t g_lastPushMs = 0;
bool     g_singleMode = false;   // only what WE last commanded -- see g_modMode
uint32_t g_bootMs = 0;
bool     g_bootQueried = false;  // ask the module its real state once, at boot

/* ---------- LD2450 frame parser -------------------------------------
   30-byte frame:  AA FF 03 00 | 3 x 8-byte target | 55 CC
   Each target:    X(2) Y(2) speed(2) resolution(2), little endian.
   Sign trick: bit 15 set = positive, clear = negative magnitude.
   Empty slot = all eight bytes zero.
   ------------------------------------------------------------------- */

static const uint8_t HDR_DATA[4] = { 0xAA, 0xFF, 0x03, 0x00 };   // target frame
static const uint8_t HDR_ACK[4]  = { 0xFD, 0xFC, 0xFB, 0xFA };   // command reply

static uint8_t  g_win[4];        // rolling window used to spot either header
static uint8_t  g_rxMode = 0;    // 0 = hunting, 1 = target frame, 2 = ack frame
static uint8_t  g_buf[80];
static uint16_t g_idx = 0;
static uint16_t g_ackLen = 0;

/* What the module says about ITSELF. Until now we fired commands blind and
   never read a single reply, so its persistent config was invisible. */
uint8_t  g_modMode  = 0;         // 0 = unknown, 1 = single, 2 = multi
int8_t   g_zoneType = -1;        // -1 unknown, 0 disabled, 1 include, 2 exclude
int16_t  g_zone[12] = {0};       // 3 rectangles x (x1,y1,x2,y2)
char     g_ackNote[40] = "none";

static int decodeSigned(uint8_t lo, uint8_t hi) {
  uint16_t raw = (uint16_t)lo | ((uint16_t)hi << 8);
  if (raw & 0x8000) return (int)(raw & 0x7FFF);
  return -(int)raw;
}

/* ---------- LD2450 configuration commands ---------------------------
   Frame: FD FC FB FA | len(2, LE) | word(2, LE) [+ value] | 04 03 02 01
   Single-target mode stops the module splitting one person into two
   during a lateral pass, which is a common source of ID churn.
   ------------------------------------------------------------------- */

static void ld2450Cmd(const uint8_t* body, size_t len) {
  static const uint8_t head[4] = { 0xFD, 0xFC, 0xFB, 0xFA };
  static const uint8_t tail[4] = { 0x04, 0x03, 0x02, 0x01 };
  uint8_t l[2] = { (uint8_t)(len & 0xFF), (uint8_t)(len >> 8) };
  Radar.write(head, 4);
  Radar.write(l, 2);
  Radar.write(body, len);
  Radar.write(tail, 4);
  Radar.flush();
}

static void ld2450SetMode(bool single) {
  const uint8_t enable[4] = { 0xFF, 0x00, 0x01, 0x00 };   // enable config
  const uint8_t mode[2]   = { (uint8_t)(single ? 0x80 : 0x90), 0x00 };
  const uint8_t done[2]   = { 0xFE, 0x00 };               // end config

  ld2450Cmd(enable, 4); delay(60);
  ld2450Cmd(mode,   2); delay(60);
  ld2450Cmd(done,   2); delay(60);

  g_singleMode = single;
  Serial.printf("LD2450 -> %s-target mode\n", single ? "single" : "multi");
}

// 0x91 query tracking mode, 0xC1 query zone config -- both answer with an ACK
// frame that handleAck() decodes, which is how we finally get to see the
// module's persistent settings instead of guessing at them.
static void ld2450Query() {
  const uint8_t enable[4] = { 0xFF, 0x00, 0x01, 0x00 };
  const uint8_t qMode[2]  = { 0x91, 0x00 };
  const uint8_t qZone[2]  = { 0xC1, 0x00 };
  const uint8_t done[2]   = { 0xFE, 0x00 };

  ld2450Cmd(enable, 4); delay(80);
  ld2450Cmd(qMode,  2); delay(120);
  ld2450Cmd(qZone,  2); delay(120);
  ld2450Cmd(done,   2); delay(80);
}

// 0xC2 with region type 0 and all-zero rectangles = filtering off entirely.
static void ld2450ClearZones() {
  const uint8_t enable[4] = { 0xFF, 0x00, 0x01, 0x00 };
  uint8_t clear[28] = { 0xC2, 0x00 };        // rest already zero
  const uint8_t done[2]   = { 0xFE, 0x00 };

  ld2450Cmd(enable, 4); delay(80);
  ld2450Cmd(clear, 28); delay(150);
  ld2450Cmd(done,   2); delay(80);
  Serial.println("LD2450 -> region filtering cleared");
}

static void ld2450Factory() {
  const uint8_t enable[4] = { 0xFF, 0x00, 0x01, 0x00 };
  const uint8_t reset[2]  = { 0xA2, 0x00 };
  const uint8_t restart[2]= { 0xA3, 0x00 };
  const uint8_t done[2]   = { 0xFE, 0x00 };

  ld2450Cmd(enable,  4); delay(80);
  ld2450Cmd(reset,   2); delay(200);
  ld2450Cmd(done,    2); delay(80);
  ld2450Cmd(enable,  4); delay(80);
  ld2450Cmd(restart, 2); delay(200);
  Serial.println("LD2450 -> factory reset + restart");
}

static void handleAck(const uint8_t* p, uint16_t len) {
  if (len < 4) return;
  uint16_t word   = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
  uint16_t status = (uint16_t)p[2] | ((uint16_t)p[3] << 8);   // 0 = success

  snprintf(g_ackNote, sizeof(g_ackNote), "0x%04X st=%u len=%u", word, status, len);
  if (status != 0) return;

  if (word == 0x0191 && len >= 6) {                 // query tracking mode
    g_modMode = p[4];                               // 1 = single, 2 = multi
  } else if (word == 0x01C1 && len >= 30) {         // query zone config
    g_zoneType = (int8_t)p[4];
    for (int i = 0; i < 12; i++)
      g_zone[i] = (int16_t)((uint16_t)p[6 + i*2] | ((uint16_t)p[7 + i*2] << 8));
  }
}

/* ---------- nearest-neighbour association + polar alpha-beta --------- */

static void updateTracks(Det* det, float dt) {
  const float bR = betaOf(g_alphaR);
  const float bA = betaOf(g_alphaA);

  // 1. predict every live track forward one frame
  for (int t = 0; t < MAX_TRACKS; t++) {
    if (!g_track[t].used) continue;
    g_track[t].pr = g_track[t].r + g_track[t].vr * dt;
    g_track[t].pa = g_track[t].a + g_track[t].va * dt;
  }

  // 2. measurements in polar, where the error structure actually lives
  float mr[MAX_TRACKS], ma[MAX_TRACKS];
  for (int d = 0; d < MAX_TRACKS; d++) {
    if (!det[d].valid) continue;
    mr[d] = sqrtf((float)det[d].x * det[d].x + (float)det[d].y * det[d].y);
    ma[d] = atan2f((float)det[d].x, (float)det[d].y);
  }

  bool detUsed[MAX_TRACKS]    = { false, false, false };
  bool trkMatched[MAX_TRACKS] = { false, false, false };

  // 3. greedy global assignment under an ELLIPTICAL gate: a target is
  //    allowed to slide a long way sideways but not to jump in range.
  for (;;) {
    float best = -1.0f;
    int   bt = -1, bd = -1;

    for (int t = 0; t < MAX_TRACKS; t++) {
      if (!g_track[t].used || trkMatched[t]) continue;
      for (int d = 0; d < MAX_TRACKS; d++) {
        if (!det[d].valid || detUsed[d]) continue;
        // A track that has been coasting has a much larger position
        // uncertainty than one just measured, so its gate has to grow with
        // it -- otherwise the target we re-acquire after a dropout falls
        // outside the gate and spawns a duplicate instead of matching.
        float grow   = 1.0f + g_gateGrow * g_track[t].miss;
        float gR     = g_gateRange * grow;
        float gX     = g_gateCross * grow;
        float dr     = mr[d] - g_track[t].pr;
        float dcross = g_track[t].pr * (ma[d] - g_track[t].pa);
        float cost   = (dr / gR) * (dr / gR) + (dcross / gX) * (dcross / gX);
        if (best < 0.0f || cost < best) { best = cost; bt = t; bd = d; }
      }
    }
    if (bt < 0 || best > 1.0f) break;      // best is the global min: all fail

    Track& k = g_track[bt];
    float  dr = mr[bd] - k.pr;
    float  da = ma[bd] - k.pa;

    k.r  = k.pr + g_alphaR * dr;
    k.vr = k.vr + bR * dr / dt;
    k.a  = k.pa + g_alphaA * da;
    k.va = k.va + bA * da / dt;

    k.rx = det[bd].x; k.ry = det[bd].y;
    k.speed = det[bd].speed; k.res = det[bd].res;
    k.miss = 0;

    trkMatched[bt] = true;
    detUsed[bd]    = true;
  }

  // 4. unmatched tracks COAST on the prediction instead of freezing, so a
  //    target keeps gliding through a Doppler dropout. Bleed the velocity
  //    off so a bad estimate cannot fly the ghost across the room.
  for (int t = 0; t < MAX_TRACKS; t++) {
    if (!g_track[t].used || trkMatched[t]) continue;
    Track& k = g_track[t];

    if (k.miss == 0) g_dropouts++;
    k.r   = k.pr;
    k.a   = k.pa;
    k.vr *= 0.88f;
    k.va *= 0.88f;

    if (k.a >  HALF_FOV_RAD) { k.a =  HALF_FOV_RAD; k.va = 0.0f; }
    if (k.a < -HALF_FOV_RAD) { k.a = -HALF_FOV_RAD; k.va = 0.0f; }
    if (k.r < 150.0f)        { k.r = 150.0f;        k.vr = 0.0f; }

    if (++k.miss > g_maxMiss || k.r > 9000.0f) {
      g_slotFree[k.slot] = true;
      k.used = false;
    }
  }

  // 5. leftover detections are targets we have not seen before
  for (int d = 0; d < MAX_TRACKS; d++) {
    if (!det[d].valid || detUsed[d]) continue;
    for (int t = 0; t < MAX_TRACKS; t++) {
      if (g_track[t].used) continue;

      int slot = 0;
      while (slot < MAX_TRACKS && !g_slotFree[slot]) slot++;
      if (slot >= MAX_TRACKS) slot = 0;      // cannot happen, but stay in range
      g_slotFree[slot] = false;

      Track& k = g_track[t];
      k.id    = g_nextId++;
      k.slot  = slot;
      k.r     = mr[d];
      k.a     = ma[d];
      k.vr    = 0.0f;
      k.va    = 0.0f;
      k.rx    = det[d].x; k.ry = det[d].y;
      k.speed = det[d].speed; k.res = det[d].res;
      k.miss  = 0;
      k.used  = true;
      break;
    }
  }
}

static void logRow(Det* det, uint32_t now) {
  LogRow& r = g_log[g_logHead];
  r.ms = now;

  for (int i = 0; i < MAX_TRACKS; i++) {
    r.dx[i] = det[i].valid ? (int16_t)det[i].x     : INT16_MIN;
    r.dy[i] = det[i].valid ? (int16_t)det[i].y     : INT16_MIN;
    r.ds[i] = det[i].valid ? (int16_t)det[i].speed : 0;

    Track& k = g_track[i];
    if (k.used) {
      r.tid[i] = (uint16_t)k.id;
      r.tx[i]  = (int16_t)lroundf(k.r * sinf(k.a));
      r.ty[i]  = (int16_t)lroundf(k.r * cosf(k.a));
      r.tm[i]  = (uint8_t)(k.miss > 255 ? 255 : k.miss);
    } else {
      r.tid[i] = 0; r.tx[i] = 0; r.ty[i] = 0; r.tm[i] = 0;
    }
  }

  g_logHead = (g_logHead + 1) % LOG_ROWS;
  if (g_logCount < LOG_ROWS) g_logCount++;
}

static void parseFrame(const uint8_t* payload) {     // 24 bytes, header stripped
  Det det[MAX_TRACKS];

  for (int i = 0; i < MAX_TRACKS; i++) {
    const uint8_t* p = &payload[i * 8];
    bool empty = true;
    for (int b = 0; b < 8; b++) if (p[b]) { empty = false; break; }

    if (empty) {
      det[i].valid = false;
      det[i].x = det[i].y = det[i].speed = det[i].res = 0;
    } else {
      det[i].x     = decodeSigned(p[0], p[1]);
      det[i].y     = decodeSigned(p[2], p[3]);
      det[i].speed = decodeSigned(p[4], p[5]);
      det[i].res   = (int)((uint16_t)p[6] | ((uint16_t)p[7] << 8));
      det[i].valid = true;
      if (g_mirror) det[i].x = -det[i].x;   // see g_mirror: one frame of reference
    }
  }

  uint32_t now = millis();
  float dt = (now - g_lastFrameMs) / 1000.0f;
  if (dt < 0.02f) dt = 0.02f;
  if (dt > 0.50f) dt = 0.50f;

  updateTracks(det, dt);
  logRow(det, now);

  g_frames++;
  g_fpsCounter++;
  g_lastFrameMs = now;
  g_dirty = true;
}

static void radarPoll() {
  while (Radar.available()) {
    uint8_t b = Radar.read();

    if (g_rxMode == 0) {                        // hunting for either header
      g_win[0] = g_win[1]; g_win[1] = g_win[2]; g_win[2] = g_win[3]; g_win[3] = b;
      if      (!memcmp(g_win, HDR_DATA, 4)) { g_rxMode = 1; g_idx = 0; }
      else if (!memcmp(g_win, HDR_ACK,  4)) { g_rxMode = 2; g_idx = 0; g_ackLen = 0; }
      continue;
    }

    if (g_rxMode == 1) {                        // 24 payload bytes + 55 CC
      g_buf[g_idx++] = b;
      if (g_idx == 26) {
        if (g_buf[24] == 0x55 && g_buf[25] == 0xCC) parseFrame(g_buf);
        g_rxMode = 0;
      }
      continue;
    }

    // g_rxMode == 2: command reply. First two bytes are the payload length.
    g_buf[g_idx++] = b;
    if (g_idx == 2) {
      g_ackLen = (uint16_t)g_buf[0] | ((uint16_t)g_buf[1] << 8);
      if (g_ackLen + 6 > sizeof(g_buf)) g_rxMode = 0;   // nonsense: resync
      continue;
    }
    if (g_idx >= 2 + g_ackLen + 4) {
      const uint8_t* tail = &g_buf[2 + g_ackLen];
      if (tail[0] == 0x04 && tail[1] == 0x03 && tail[2] == 0x02 && tail[3] == 0x01)
        handleAck(&g_buf[2], g_ackLen);
      g_rxMode = 0;
      continue;
    }
    if (g_idx >= sizeof(g_buf)) g_rxMode = 0;   // runaway guard
  }

  uint32_t now = millis();
  if (now - g_fpsWindowStart >= 1000) {
    g_fps = g_fpsCounter * 1000.0f / (now - g_fpsWindowStart);
    g_fpsCounter = 0;
    g_fpsWindowStart = now;
  }
}

/* ---------- JSON ---------------------------------------------------- */

static size_t buildJson(char* out, size_t cap) {
  size_t n = 0;
  int    w;

  w = snprintf(out + n, cap - n,
               "{\"fps\":%.1f,\"age\":%lu,\"drop\":%lu,\"single\":%d,"
               "\"cfg\":{\"az\":%.2f,\"rg\":%.2f,\"coast\":%d,\"gx\":%d,\"gr\":%d,\"grow\":%.1f,\"mirror\":%d},\"t\":[",
               g_fps, (unsigned long)(millis() - g_lastFrameMs),
               (unsigned long)g_dropouts, g_singleMode ? 1 : 0,
               g_alphaA, g_alphaR, g_maxMiss,
               (int)g_gateCross, (int)g_gateRange, g_gateGrow, g_mirror ? 1 : 0);
  if (w < 0 || (size_t)w >= cap - n) return cap - 1;
  n += w;

  bool first = true;
  for (int t = 0; t < MAX_TRACKS; t++) {
    Track& k = g_track[t];
    if (!k.used) continue;

    float sa = sinf(k.a), ca = cosf(k.a);
    int fx = (int)lroundf(k.r * sa);
    int fy = (int)lroundf(k.r * ca);
    // cartesian velocity from the polar rates, so the page can show the
    // lateral component -- the number that actually matters here
    int vx = (int)lroundf(k.vr * sa + k.r * k.va * ca);
    int vy = (int)lroundf(k.vr * ca - k.r * k.va * sa);

    w = snprintf(out + n, cap - n,
                 "%s{\"id\":%lu,\"c\":%d,\"x\":%d,\"y\":%d,\"fx\":%d,\"fy\":%d,"
                 "\"vx\":%d,\"vy\":%d,\"s\":%d,\"r\":%d,\"m\":%d}",
                 first ? "" : ",",
                 (unsigned long)k.id, k.slot,
                 k.rx, k.ry, fx, fy, vx, vy, k.speed, k.res, k.miss);
    if (w < 0 || (size_t)w >= cap - n) break;      // drop rather than truncate
    n += w;
    first = false;
  }

  w = snprintf(out + n, cap - n, "],\"mod\":{\"mode\":%u,\"zt\":%d,\"ack\":\"%s\",\"z\":[",
               g_modMode, g_zoneType, g_ackNote);
  if (w < 0 || (size_t)w >= cap - n) { snprintf(out + n, cap - n, "]}"); return n + 2; }
  n += w;
  for (int i = 0; i < 12; i++) {
    w = snprintf(out + n, cap - n, "%s%d", i ? "," : "", g_zone[i]);
    if (w < 0 || (size_t)w >= cap - n) break;
    n += w;
  }

  w = snprintf(out + n, cap - n, "]}}");
  if (w > 0 && (size_t)w < cap - n) n += w;
  return n;
}

static void handleTargets() {
  char json[1024];
  buildJson(json, sizeof(json));
  server.send(200, "application/json", json);
}

// Streamed in chunks: the whole dump is ~45 KB, far too big for one send().
static void handleLog() {
  if (server.hasArg("clear")) {
    g_logHead = 0; g_logCount = 0; g_dropouts = 0;
    server.send(200, "text/plain", "cleared\n");
    return;
  }

  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/csv", "");

  // Self-describing header: x sign depends on the mirror setting, so a log
  // read back later is meaningless without knowing which handedness it is in.
  {
    char meta[200];
    snprintf(meta, sizeof(meta),
             "# mirror=%d modmode=%u zonetype=%d az=%.2f rg=%.2f coast=%d "
             "gx=%d gr=%d grow=%.1f empty=%d\n",
             g_mirror ? 1 : 0, g_modMode, g_zoneType,
             g_alphaA, g_alphaR, g_maxMiss,
             (int)g_gateCross, (int)g_gateRange, g_gateGrow, INT16_MIN);
    server.sendContent(meta);
  }
  server.sendContent("ms,d0x,d0y,d0s,d1x,d1y,d1s,d2x,d2y,d2s,"
                     "t0id,t0x,t0y,t0m,t1id,t1x,t1y,t1m,t2id,t2x,t2y,t2m\n");

  uint16_t start = (g_logCount < LOG_ROWS) ? 0 : g_logHead;
  String chunk;
  chunk.reserve(1800);

  for (uint32_t n = 0; n < g_logCount; n++) {
    LogRow& r = g_log[(start + n) % LOG_ROWS];
    char line[256];
    int p = snprintf(line, sizeof(line), "%lu", (unsigned long)r.ms);
    for (int i = 0; i < MAX_TRACKS; i++)
      p += snprintf(line + p, sizeof(line) - p, ",%d,%d,%d", r.dx[i], r.dy[i], r.ds[i]);
    for (int i = 0; i < MAX_TRACKS; i++)
      p += snprintf(line + p, sizeof(line) - p, ",%u,%d,%d,%u",
                    r.tid[i], r.tx[i], r.ty[i], r.tm[i]);
    snprintf(line + p, sizeof(line) - p, "\n");

    chunk += line;
    if (chunk.length() > 1400) { server.sendContent(chunk); chunk = ""; }
  }
  if (chunk.length()) server.sendContent(chunk);
  server.sendContent("");                  // terminate the chunked response
}

/* ---------- WebSocket control -------------------------------------- */

static void wsEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t len) {
  if (type != WStype_TEXT || len == 0) return;

  char cmd[48];
  size_t n = len < sizeof(cmd) - 1 ? len : sizeof(cmd) - 1;
  memcpy(cmd, payload, n);
  cmd[n] = '\0';

  const char* eq = strchr(cmd, '=');
  if (!eq) return;
  float v = atof(eq + 1);

  if      (!strncmp(cmd, "az=",    3)) g_alphaA    = constrain(v, 0.03f, 0.90f);
  else if (!strncmp(cmd, "rg=",    3)) g_alphaR    = constrain(v, 0.05f, 0.95f);
  else if (!strncmp(cmd, "coast=", 6)) g_maxMiss   = (int)constrain(v, 0.0f, 60.0f);
  else if (!strncmp(cmd, "gx=",    3)) g_gateCross = constrain(v, 200.0f, 3000.0f);
  else if (!strncmp(cmd, "gr=",    3)) g_gateRange = constrain(v, 150.0f, 3000.0f);
  else if (!strncmp(cmd, "grow=",  5)) g_gateGrow  = constrain(v, 0.0f, 3.0f);
  else if (!strncmp(cmd, "mirror=",7)) {
    g_mirror = (v != 0.0f);
    for (int t = 0; t < MAX_TRACKS; t++) {      // old tracks are in the old
      g_track[t].used = false;                  // handedness: drop them so the
      g_slotFree[t]   = true;                   // flip cannot corrupt matching
    }
  }
  else if (!strncmp(cmd, "mode=",  5)) ld2450SetMode(!strncmp(eq + 1, "single", 6));
  else if (!strncmp(cmd, "mod=",   4)) {
    if      (!strncmp(eq + 1, "query",   5)) ld2450Query();
    else if (!strncmp(eq + 1, "zoneoff", 7)) { ld2450ClearZones(); ld2450Query(); }
    else if (!strncmp(eq + 1, "factory", 7)) ld2450Factory();
  }
  else if (!strncmp(cmd, "prefs=", 6)) {
    if (!strncmp(eq + 1, "reset", 5)) prefsClear();
  }
  else return;

  g_prefsDirty   = true;                // persist, debounced (see loop)
  g_prefsDirtyMs = millis();
  g_dirty        = true;                // echo the new config back promptly
}

/* ---------- the page ------------------------------------------------ */

static const char PAGE[] PROGMEM = R"HTMLPAGE(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>LD2450 tracking</title>
<style>
  :root{
    --void:#0d151d; --panel:#141f2b; --rule:#2b3f52;
    --ink:#dbe7f2; --dim:#7d93a8;
    --t1:#4dd8ff; --t2:#ffb340; --t3:#ff6b8a;
    --mono:ui-monospace,"SF Mono",Menlo,Consolas,"DejaVu Sans Mono",monospace;
  }
  *{box-sizing:border-box}
  html,body{height:100%}
  body{margin:0;background:var(--void);color:var(--ink);
       font-family:var(--mono);font-size:13px;
       display:flex;flex-direction:column;overflow:hidden}
  header{display:flex;align-items:baseline;gap:14px;flex-wrap:wrap;
         padding:14px 18px;border-bottom:1px solid var(--rule);flex:0 0 auto}
  h1{margin:0;font-size:14px;font-weight:600;letter-spacing:.14em;text-transform:uppercase}
  .meta{color:var(--dim);letter-spacing:.06em}
  .dot{display:inline-block;width:7px;height:7px;border-radius:50%;
       background:var(--t1);margin-right:6px;vertical-align:middle}
  .dot.stale{background:#42525f}
  .tag{font-size:10px;letter-spacing:.1em;text-transform:uppercase;
       border:1px solid var(--rule);border-radius:2px;padding:2px 6px;color:var(--dim)}
  .tag.ws{border-color:#2b6b52;color:#5fd6a3}
  main{flex:1;display:flex;min-height:0}
  #plot{flex:1 1 460px;min-width:0;height:100%;display:block;background:var(--void)}
  footer{border-top:1px solid var(--rule);padding:9px 18px;color:var(--dim);
         font-size:11px;word-break:break-all;line-height:1.6;flex:0 0 auto}
  footer b{color:var(--t2);font-weight:600}
  aside{flex:0 0 288px;border-left:1px solid var(--rule);padding:16px 18px;
        background:var(--panel);overflow-y:auto}
  .card{border-left:2px solid var(--rule);padding:0 0 0 11px;margin-bottom:16px}
  .card.c0{border-color:var(--t1)} .card.c1{border-color:var(--t2)}
  .card.c2{border-color:var(--t3)}
  .card.coast{opacity:.5}
  .card h2{margin:0 0 7px;font-size:11px;letter-spacing:.14em;color:var(--dim);
           text-transform:uppercase;font-weight:600}
  .card.c0 h2{color:var(--t1)} .card.c1 h2{color:var(--t2)}
  .card.c2 h2{color:var(--t3)}
  .card h2 small{opacity:.6;font-weight:400;letter-spacing:.06em}
  .row{display:flex;justify-content:space-between;line-height:1.75}
  .row span:first-child{color:var(--dim)}
  .off{color:#5a7086;line-height:1.75}
  hr{border:0;border-top:1px solid var(--rule);margin:20px 0 4px}
  label{display:flex;justify-content:space-between;color:var(--dim);font-size:11px;
        letter-spacing:.12em;text-transform:uppercase;margin:16px 0 7px}
  label b{color:var(--ink);font-weight:600;letter-spacing:0}
  select{width:100%;background:var(--void);color:var(--ink);font-family:var(--mono);
         font-size:13px;border:1px solid var(--rule);padding:7px 8px;border-radius:2px}
  input[type=range]{width:100%;accent-color:var(--t1);background:transparent}
  .btns{display:flex;gap:8px}
  button{flex:1;background:var(--void);color:var(--dim);font-family:var(--mono);
         font-size:12px;border:1px solid var(--rule);padding:7px 4px;border-radius:2px;
         cursor:pointer}
  button.on{border-color:var(--t1);color:var(--t1)}
  .hint{color:#5a7086;font-size:10px;line-height:1.6;margin-top:6px}
  @media (max-width:760px){
    html,body{height:auto}
    body{overflow:auto}
    main{flex-wrap:wrap}
    #plot{flex:1 1 100%;height:60vh}
    aside{flex:1 1 100%;border-left:0;border-top:1px solid var(--rule)}
  }
  @media (prefers-reduced-motion:reduce){*{transition:none!important}}
</style>
</head>
<body>
<header>
  <h1>LD2450 &middot; live tracking</h1>
  <span class="meta"><span class="dot stale" id="dot"></span><span id="link">connecting</span></span>
  <span class="meta" id="rate">&mdash; frames/s</span>
  <span class="meta" id="drops">&mdash;</span>
  <span class="tag" id="transport">&mdash;</span>
</header>

<main>
  <canvas id="plot"></canvas>
  <aside>
    <div class="card" id="aligncard">
      <h2>Aim assist <small id="alignstate"></small></h2>
      <div id="alignbody"></div>
    </div>
    <div id="cards"></div>
    <hr>

    <label for="range">Plot range</label>
    <select id="range">
      <option value="3000">3 m</option>
      <option value="6000" selected>6 m</option>
      <option value="8000">8 m</option>
    </select>

    <label for="disp">Show</label>
    <select id="disp">
      <option value="f" selected>filtered</option>
      <option value="b">filtered + raw</option>
      <option value="r">raw only</option>
    </select>

    <label>Left / right</label>
    <div class="btns">
      <button id="bmirror">mirrored</button>
      <button id="bdirect">as radar sees</button>
    </div>
    <div class="hint">Mirrored matches what YOU see facing the module.
      Switch if the dot moves the wrong way.</div>

    <label for="az">Bearing smoothing <b id="azv">0.45</b></label>
    <input type="range" id="az" min="0.03" max="0.90" step="0.01" value="0.45">
    <div class="hint">Lower = steadier sideways, more lag.</div>

    <label for="ct">Coast through dropout <b id="ctv">6</b></label>
    <input type="range" id="ct" min="0" max="40" step="1" value="6">
    <div class="hint">Frames to keep gliding when the radar loses you.</div>

    <label for="gx">Cross-range gate <b id="gxv">1300</b></label>
    <input type="range" id="gx" min="200" max="3000" step="50" value="1300">
    <div class="hint">How far sideways a target may jump and stay itself.</div>

    <label>Radar mode</label>
    <div class="btns">
      <button id="bsingle">single</button>
      <button id="bmulti">multi</button>
    </div>
    <div class="hint">Single-target stops the module splitting one person
      into two during a lateral pass.</div>

    <label>Module config <b id="modstate">unknown</b></label>
    <div class="btns">
      <button id="bquery">read</button>
      <button id="bzone">zones off</button>
    </div>
    <div class="btns" style="margin-top:8px">
      <button id="bfactory">factory reset</button>
    </div>
    <div class="hint" id="zoneinfo">Press <b>read</b> to ask the module what
      its persistent settings actually are.</div>
  </aside>
</main>
<footer id="dbg">starting up</footer>

<script>
const COLORS   = ['#4dd8ff','#ffb340','#ff6b8a'];
const HALF_FOV = 60;              // LD2450 covers about +/-60 degrees
const TRAIL    = 60;              // points kept per track
const STALE_MS = 1500;
const LOOKAHEAD = 0.45;           // seconds the velocity vector projects ahead

const cv  = document.getElementById('plot');
const ctx = cv.getContext('2d');
const dbg = document.getElementById('dbg');

const trails = new Map();         // track id -> [{x,y}, ...]
let maxRange = 6000;
let disp     = 'f';
let latest   = null;
let lastMsg  = 0;

document.getElementById('range').onchange = e => {
  maxRange = +e.target.value;
  trails.clear();
};
document.getElementById('disp').onchange = e => { disp = e.target.value; };

/* ---- canvas sizing: only touch the bitmap when it actually changed ---- */
let cssW = 0, cssH = 0, dpr = 1, lastSize = '';
function fit(){
  const b = cv.getBoundingClientRect();
  const d = window.devicePixelRatio || 1;
  // If layout hands back nothing usable, fall back rather than draw into a
  // zero-pixel bitmap (which looks exactly like a broken page).
  const w = b.width  > 40 ? b.width  : Math.max(320, window.innerWidth - 320);
  const h = b.height > 40 ? b.height : 520;
  if (Math.abs(w - cssW) < 0.5 && Math.abs(h - cssH) < 0.5 && d === dpr) return;
  cssW = w; cssH = h; dpr = d;
  cv.width = Math.round(w * d); cv.height = Math.round(h * d);
  ctx.setTransform(d, 0, 0, d, 0, 0);
  lastSize = Math.round(w) + '\u00d7' + Math.round(h);
}
if (window.ResizeObserver) new ResizeObserver(fit).observe(cv);
window.addEventListener('resize', fit);

function draw(){
  fit();
  const W = cssW, H = cssH;
  const ox = W/2, oy = 30;                       // module sits top-centre
  const sinFov = Math.sin(HALF_FOV*Math.PI/180);
  const scale = Math.min((H - 70)/maxRange, (W/2 - 30)/(maxRange*sinFov));

  ctx.clearRect(0,0,W,H);
  ctx.lineWidth = 1;
  ctx.font = '10px ui-monospace,monospace';

  const stale = !latest || (performance.now() - lastMsg) > STALE_MS;
  ctx.globalAlpha = stale ? 0.45 : 1;

  // range arcs, one per metre. Labels ride the left edge of the fan so they
  // never collide with target readouts near the centre line.
  const la = (-HALF_FOV + 7)*Math.PI/180;
  for(let m = 1; m*1000 <= maxRange; m++){
    const rad = m*1000*scale;
    ctx.beginPath();
    ctx.arc(ox, oy, rad, (90-HALF_FOV)*Math.PI/180, (90+HALF_FOV)*Math.PI/180);
    ctx.strokeStyle = '#2f465c'; ctx.stroke();
    ctx.fillStyle = '#68809a';
    ctx.fillText(m+' m', ox + Math.sin(la)*rad + 5, oy + Math.cos(la)*rad - 5);
  }

  // bearing lines
  for(let a = -HALF_FOV; a <= HALF_FOV; a += 30){
    const t = a*Math.PI/180, rad = maxRange*scale;
    ctx.beginPath(); ctx.moveTo(ox, oy);
    ctx.lineTo(ox + Math.sin(t)*rad, oy + Math.cos(t)*rad);
    ctx.strokeStyle = a === 0 ? '#3d5a75' : '#2a3f52'; ctx.stroke();
  }

  ctx.beginPath(); ctx.arc(ox, oy, 5, 0, 7); ctx.fillStyle = '#9db3c7'; ctx.fill();

  if (stale){
    ctx.globalAlpha = 1;
    ctx.fillStyle = '#5a7086';
    ctx.font = '11px ui-monospace,monospace';
    ctx.fillText('no radar data', ox - 34, oy + 60);
    return;                                       // never plot frozen targets
  }

  // trails, keyed by track id so a target keeps its history and its colour
  for (const [id, tr] of trails){
    for(let k = 0; k < tr.length; k++){
      const p = tr[k];
      ctx.beginPath();
      ctx.arc(ox + p.x*scale, oy + p.y*scale, 2, 0, 7);
      ctx.fillStyle = tr.color;
      ctx.globalAlpha = 0.05 + 0.4*(k/tr.length);
      ctx.fill();
    }
  }
  ctx.globalAlpha = 1;

  for (const t of latest.t){
    const col = COLORS[t.c % 3];
    const coasting = t.m > 0;

    // the raw measurement, so the jitter the filter is removing is visible
    if (disp !== 'f'){
      const rxp = ox + t.x*scale, ryp = oy + t.y*scale;
      ctx.globalAlpha = 0.5;
      ctx.strokeStyle = col; ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(rxp-4, ryp-4); ctx.lineTo(rxp+4, ryp+4);
      ctx.moveTo(rxp+4, ryp-4); ctx.lineTo(rxp-4, ryp+4);
      ctx.stroke();
      ctx.globalAlpha = 1;
    }
    if (disp === 'r') continue;

    const px = ox + t.fx*scale, py = oy + t.fy*scale;
    ctx.globalAlpha = coasting ? 0.4 : 1;

    ctx.beginPath(); ctx.arc(px, py, 16, 0, 7);
    ctx.strokeStyle = col;
    ctx.globalAlpha = coasting ? 0.14 : 0.35;
    ctx.stroke();
    ctx.globalAlpha = coasting ? 0.4 : 1;

    ctx.beginPath(); ctx.arc(px, py, 5, 0, 7);
    ctx.fillStyle = col; ctx.fill();

    // true cartesian velocity vector -- shows lateral motion, which the
    // module's own radial "speed" field cannot represent at all
    // vx/vy are mm/s, so this literally points at where the target will be
    // in LOOKAHEAD seconds, clamped so a sprint does not draw off-screen
    if (Math.hypot(t.vx, t.vy) > 60){
      let ex = t.vx*LOOKAHEAD*scale, ey = t.vy*LOOKAHEAD*scale;
      const L = Math.hypot(ex, ey);
      if (L > 60){ ex = ex*60/L; ey = ey*60/L; }
      ctx.beginPath();
      ctx.moveTo(px, py);
      ctx.lineTo(px + ex, py + ey);
      ctx.strokeStyle = col; ctx.lineWidth = 2; ctx.stroke();
      ctx.lineWidth = 1;
    }

    const txt = (Math.hypot(t.fx,t.fy)/1000).toFixed(2)+' m';
    ctx.font = '11px ui-monospace,monospace';
    const tw = ctx.measureText(txt).width;
    ctx.fillStyle = 'rgba(13,21,29,.82)';
    ctx.fillRect(px + 17, py - 8, tw + 8, 15);
    ctx.fillStyle = col;
    ctx.fillText(txt, px + 21, py + 3);
    ctx.globalAlpha = 1;
  }
}

/* ---- data in -------------------------------------------------------- */
const row = (k,v) => '<div class="row"><span>'+k+'</span><span>'+v+'</span></div>';
let cfgSynced = false;

/* ---- aim assist -----------------------------------------------------
   The usable cone narrows sharply with distance (measured: about +/-20
   deg at 2 m against +/-60 at arm's length), so it matters a lot that
   the boresight points down the middle of where people actually walk.
   Collect the bearing of every FAR detection and show the running
   median: rotate the module until it reads ~0 and the narrow far-field
   cone is centred on your space. Near detections are ignored -- at 30 cm
   everything is in view and it tells you nothing about aim.          */
const FAR_MM = 1500, FAR_KEEP = 240;
const farB = [];

function alignHtml(){
  if (farB.length < 15)
    return '<div class="off">walk 1.5 m+ away<br>'+farB.length+' / 15 samples</div>';
  const s = [...farB].sort((a,b)=>a-b);
  const med = s[Math.floor(s.length/2)];
  const spread = s[Math.floor(s.length*0.9)] - s[Math.floor(s.length*0.1)];
  let verdict;
  if (Math.abs(med) < 5)
    verdict = '<b style="color:#5fd6a3">centred &mdash; leave it</b>';
  else
    verdict = 'off by <b>'+Math.abs(med).toFixed(0)+'&deg;</b><br>' +
              '<span style="color:#7d93a8">rotate until this reads 0</span>';
  return row('samples', farB.length) +
         row('median bearing', med.toFixed(1)+'&deg;') +
         row('spread', spread.toFixed(0)+'&deg;') +
         '<div style="margin-top:8px;line-height:1.5">'+verdict+'</div>';
}

function render(d){
  latest  = d;
  lastMsg = performance.now();
  const live = d.age < 1000;

  document.getElementById('dot').className = 'dot' + (live ? '' : ' stale');
  document.getElementById('link').textContent = live ? 'streaming' : 'no radar data';
  document.getElementById('rate').textContent = d.fps.toFixed(1) + ' frames/s';
  document.getElementById('drops').textContent = d.drop + ' dropouts';

  // adopt the board's config once, so the sliders show the truth on load
  if (!cfgSynced && d.cfg){
    cfgSynced = true;
    setSlider('az', d.cfg.az, 2);
    setSlider('ct', d.cfg.coast, 0);
    setSlider('gx', d.cfg.gx, 0);
  }
  // Prefer what the MODULE reported (mod.mode) over what we think we sent.
  // Its tracking mode lives in its own flash and outlives our firmware.
  const realSingle = d.mod && d.mod.mode ? (d.mod.mode === 1) : d.single;
  document.getElementById('bsingle').className = realSingle ? 'on' : '';
  document.getElementById('bmulti').className  = realSingle ? '' : 'on';
  document.getElementById('bmirror').className = d.cfg.mirror ? 'on' : '';
  document.getElementById('bdirect').className = d.cfg.mirror ? '' : 'on';

  // what the MODULE reports about itself, not what we think we told it
  if (d.mod){
    const MODE = {0:'unknown', 1:'SINGLE target', 2:'MULTI target'};
    const ZT   = {'-1':'unknown', 0:'off', 1:'INCLUDE only', 2:'EXCLUDE'};
    document.getElementById('modstate').textContent = MODE[d.mod.mode] || '?';
    const zt = ZT[String(d.mod.zt)] || '?';
    let zi = 'zone filter: <b>'+zt+'</b> &middot; ack '+d.mod.ack;
    if (d.mod.zt > 0){
      for (let i = 0; i < 3; i++){
        const r = d.mod.z.slice(i*4, i*4+4);
        if (r.some(v => v !== 0)) zi += '<br>rect'+(i+1)+': ('+r[0]+','+r[1]+')-('+r[2]+','+r[3]+')';
      }
    }
    document.getElementById('zoneinfo').innerHTML = zi;
  }

  const seen = new Set();
  let html = '';

  for (const t of d.t){
    seen.add(t.id);
    // only FAR detections say anything about where the beam is pointed
    const rngMm = Math.hypot(t.fx, t.fy);
    if (t.m === 0 && rngMm > FAR_MM){
      farB.push(Math.atan2(t.fx, t.fy)*180/Math.PI);
      if (farB.length > FAR_KEEP) farB.shift();
    }

    // the filtered position stays meaningful while coasting, which is the
    // whole point of extrapolating, so the trail keeps growing either way
    let tr = trails.get(t.id);
    if (!tr){ tr = []; tr.color = COLORS[t.c % 3]; trails.set(t.id, tr); }
    tr.push({x:t.fx, y:t.fy});
    if (tr.length > TRAIL) tr.shift();
    html += '<div class="card c'+(t.c%3)+(t.m ? ' coast' : '')+'">' +
            '<h2>Track '+t.id+' <small>'+(t.m ? 'coasting '+t.m : 'locked')+'</small></h2>' +
            row('range',   (Math.hypot(t.fx,t.fy)/1000).toFixed(2)+' m') +
            row('bearing', (Math.atan2(t.fx,t.fy)*180/Math.PI).toFixed(0)+'&deg;') +
            row('x / y',   t.fx+' / '+t.fy+' mm') +
            row('lateral', (t.vx/1000).toFixed(2)+' m/s') +
            row('radial',  (t.s/100).toFixed(2)+' m/s') +
            row('gate',    t.r+' mm') + '</div>';
  }
  if (!d.t.length) html = '<div class="card"><h2>Targets</h2><div class="off">no target</div></div>';

  document.getElementById('cards').innerHTML = html;
  document.getElementById('alignbody').innerHTML = alignHtml();
  document.getElementById('alignstate').textContent =
    farB.length >= 15 ? '' : 'need far samples';
  for (const id of trails.keys()) if (!seen.has(id)) trails.delete(id);

  dbg.innerHTML = 'canvas <b>'+lastSize+'</b> css px &middot; tracks <b>'+d.t.length+
                  '</b> &middot; az <b>'+d.cfg.az.toFixed(2)+'</b> coast <b>'+d.cfg.coast+
                  '</b> gx <b>'+d.cfg.gx+'</b> &middot; ' + JSON.stringify(d.t);
}

window.onerror = (m,src,line) => { dbg.innerHTML = '<b>script error</b> '+m+' (line '+line+')'; };

// Draw on the display's clock, not the network's.
(function frame(){ draw(); requestAnimationFrame(frame); })();

/* ---- transport: WebSocket, with polling as a safety net -------------- */
const tag = document.getElementById('transport');
let ws = null, wsOk = false, retry = 0, pollTimer = null;

function setTransport(name, good){
  tag.textContent = name;
  tag.className = 'tag' + (good ? ' ws' : '');
}
function send(s){ if (wsOk && ws && ws.readyState === 1) ws.send(s); }

function setSlider(id, val, digits){
  const el = document.getElementById(id);
  el.value = val;
  document.getElementById(id+'v').textContent = (+val).toFixed(digits);
}
function bind(id, key, digits){
  const el = document.getElementById(id);
  el.oninput = () => {
    document.getElementById(id+'v').textContent = (+el.value).toFixed(digits);
    send(key+'='+el.value);
  };
}
bind('az','az',2); bind('ct','coast',0); bind('gx','gx',0);
document.getElementById('bsingle').onclick = () => send('mode=single');
document.getElementById('bmulti').onclick  = () => send('mode=multi');
document.getElementById('bmirror').onclick = () => { trails.clear(); farB.length = 0; send('mirror=1'); };
document.getElementById('bdirect').onclick = () => { trails.clear(); farB.length = 0; send('mirror=0'); };
document.getElementById('bquery').onclick  = () => send('mod=query');
document.getElementById('bzone').onclick   = () => send('mod=zoneoff');
document.getElementById('bfactory').onclick= () => send('mod=factory');

function startPolling(){
  if (pollTimer) return;
  setTransport('http poll', false);
  (async function poll(){
    pollTimer = 1;
    try{
      const r = await fetch('/targets', {cache:'no-store'});
      render(await r.json());
    }catch(e){
      document.getElementById('link').textContent = 'lost connection to ESP32';
      document.getElementById('dot').className = 'dot stale';
    }
    if (!wsOk) setTimeout(poll, 90); else pollTimer = null;
  })();
}

function connect(){
  try{
    ws = new WebSocket('ws://' + location.hostname + ':81/');
  }catch(e){ startPolling(); return; }

  ws.onopen = () => { wsOk = true; retry = 0; setTransport('websocket', true); };
  ws.onmessage = e => { try { render(JSON.parse(e.data)); } catch(err){} };
  ws.onclose = () => {
    wsOk = false;
    setTransport('reconnecting', false);
    startPolling();
    retry = Math.min(retry + 1, 6);
    setTimeout(connect, 400 * retry);
  };
  ws.onerror = () => { try { ws.close(); } catch(e){} };
}
connect();
setTimeout(() => { if (!wsOk) startPolling(); }, 2500);
</script>
</body>
</html>)HTMLPAGE";

static void handleRoot() {
  server.send_P(200, "text/html", PAGE);
}

/* ---------- setup / loop ------------------------------------------- */

void setup() {
  Serial.begin(115200);
  delay(300);

  prefsLoad();          // saved tuning wins over the compiled defaults

  Radar.setRxBufferSize(2048);                       // must precede begin()
  Radar.begin(RADAR_BAUD, SERIAL_8N1, RADAR_RX_PIN, RADAR_TX_PIN);

#if USE_AP_MODE
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.printf("AP \"%s\" up, open http://%s/\n", AP_SSID,
                WiFi.softAPIP().toString().c_str());
#else
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Joining Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) { delay(400); Serial.print('.'); }
  Serial.printf("\nOpen http://%s/\n", WiFi.localIP().toString().c_str());
#endif

  if (MDNS.begin("radar")) Serial.println("Also at http://radar.local/");

  server.on("/", handleRoot);
  server.on("/targets", handleTargets);
  server.on("/log", handleLog);
  server.begin();

  webSocket.begin();
  webSocket.onEvent(wsEvent);
  Serial.println("WebSocket feed + control on port 81");

  g_lastFrameMs    = millis();
  g_fpsWindowStart = millis();
  g_lastPushMs     = millis();
  g_bootMs         = millis();
}

void loop() {
  radarPoll();
  server.handleClient();
  webSocket.loop();

  uint32_t now = millis();

  // Ask the module what it is ACTUALLY set to, once, shortly after boot.
  // Tracking mode lives in the LD2450's own flash and survives reflashing the
  // ESP32, so assuming it from our own defaults has been wrong before. Done
  // from loop() rather than setup() so the replies are read as they arrive
  // instead of sitting in the UART buffer while Wi-Fi connects.
  if (!g_bootQueried && now - g_bootMs > 1500) {
    g_bootQueried = true;
    ld2450Query();
  }

  if (g_prefsDirty && now - g_prefsDirtyMs > PREFS_DEBOUNCE_MS) {
    g_prefsDirty = false;
    prefsSave();
  }
  // Push on every new frame; also tick over when the radar goes quiet so the
  // page can tell "nothing moving" apart from "the feed died".
  if (g_dirty || now - g_lastPushMs >= PUSH_IDLE_MS) {
    g_dirty = false;
    g_lastPushMs = now;
    if (webSocket.connectedClients() > 0) {
      char json[1024];
      size_t n = buildJson(json, sizeof(json));
      webSocket.broadcastTXT((uint8_t*)json, n);
    }
  }
}
