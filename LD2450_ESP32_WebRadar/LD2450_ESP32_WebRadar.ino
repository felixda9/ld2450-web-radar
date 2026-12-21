// HLK-LD2450 radar -> ESP32 -> live web plot
// Wiring and setup are in README.md. The web page is in page.h.

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <WebSocketsServer.h>
#include <Preferences.h>
#include <math.h>
#include "arduino_secrets.h"
#include "page.h"

#define USE_AP_MODE       0        // 1 = the ESP32 makes its own hotspot

#define RADAR_RX_PIN      16       // <- LD2450 TX
#define RADAR_TX_PIN      17       // -> LD2450 RX
#define RADAR_BAUD        256000

#define MAX_TRACKS        3        // the LD2450 reports 3 targets at most
#define FRAME_S           0.09f    // time between radar frames
#define RADAR_LOST_MS     1500
#define HALF_FOV_RAD      1.0472f  // 60 degrees
#define PUSH_IDLE_MS      500
#define PREFS_DEBOUNCE_MS 3000
#define WIFI_RETRY_MS     15000
#define LOG_ROWS          1500     // about 2 minutes

// No function may be defined above these structs: the Arduino build puts its
// generated prototypes before the first function, and they use Det.

struct Tuning {
  float alphaR    = 0.55f;         // range smoothing, higher = trust the radar more
  float alphaA    = 0.40f;         // bearing smoothing
  int   maxMiss   = 12;            // frames to coast through a dropout
  float gateRange = 600.0f;        // mm
  float gateCross = 1300.0f;       // mm
  float gateGrow  = 0.3f;          // gate growth per coasted frame
  bool  mirror    = true;
};

struct Det {
  int  x, y, speed, res;           // mm, mm, cm/s, mm
  bool valid;
};

struct Track {
  uint32_t id;                     // never reused
  int      rx, ry;                 // last raw position
  int      speed, res;
  float    r, a;                   // filtered range (mm) and bearing (rad)
  float    vr, va;
  float    pr, pa;                 // prediction for this frame
  int      miss;                   // frames since last seen
  bool     used;
};

struct LogRow {
  uint32_t ms;
  int16_t  dx[MAX_TRACKS], dy[MAX_TRACKS], ds[MAX_TRACKS];  // INT16_MIN = empty slot
  uint16_t tid[MAX_TRACKS];                                 // 0 = no track
  int16_t  tx[MAX_TRACKS], ty[MAX_TRACKS];
  uint8_t  tm[MAX_TRACKS];
};

HardwareSerial   Radar(2);
WebServer        server(80);
WebSocketsServer webSocket(81);
Preferences      prefs;

Tuning   g_cfg;
bool     g_prefsDirty   = false;
uint32_t g_prefsDirtyMs = 0;

Track    g_track[MAX_TRACKS];
uint32_t g_nextId = 1;

LogRow   g_log[LOG_ROWS];
uint16_t g_logHead  = 0;
uint16_t g_logCount = 0;

uint32_t g_frames         = 0;
uint32_t g_lastFrameMs    = 0;
uint32_t g_fpsWindowStart = 0;
uint32_t g_fpsCounter     = 0;
float    g_fps            = 0.0f;
uint32_t g_dropouts       = 0;
bool     g_dirty          = false;
uint32_t g_lastPushMs     = 0;
uint32_t g_wifiRetryMs    = 0;
int      g_rssi           = 0;      // dBm, 0 = not on Wi-Fi

// The module's own settings, as it last reported them.
uint8_t  g_modMode  = 0;           // 0 unknown, 1 single, 2 multi
int8_t   g_zoneType = -1;          // -1 unknown, 0 off, 1 include, 2 exclude
int16_t  g_zone[12] = {0};         // 3 x (x1, y1, x2, y2)
char     g_ackNote[40] = "none";
uint32_t g_queryAt  = 0;           // when to ask for them again, 0 = not planned

/* ---- saved tuning ---- */

static void prefsLoad() {
  prefs.begin("radar", true);
  g_cfg.alphaA    = prefs.getFloat("az",     g_cfg.alphaA);
  g_cfg.alphaR    = prefs.getFloat("rg",     g_cfg.alphaR);
  g_cfg.maxMiss   = prefs.getInt  ("coast",  g_cfg.maxMiss);
  g_cfg.gateCross = prefs.getFloat("gx",     g_cfg.gateCross);
  g_cfg.gateRange = prefs.getFloat("gr",     g_cfg.gateRange);
  g_cfg.gateGrow  = prefs.getFloat("grow",   g_cfg.gateGrow);
  g_cfg.mirror    = prefs.getBool ("mirror", g_cfg.mirror);
  prefs.end();
}

static void prefsSave() {
  prefs.begin("radar", false);
  prefs.putFloat("az",     g_cfg.alphaA);
  prefs.putFloat("rg",     g_cfg.alphaR);
  prefs.putInt  ("coast",  g_cfg.maxMiss);
  prefs.putFloat("gx",     g_cfg.gateCross);
  prefs.putFloat("gr",     g_cfg.gateRange);
  prefs.putFloat("grow",   g_cfg.gateGrow);
  prefs.putBool ("mirror", g_cfg.mirror);
  prefs.end();
}

/* ---- LD2450 commands ----
   FD FC FB FA | length (2) | command (2) | value | 04 03 02 01, little endian */

static const uint8_t CMD_OPEN[]    = { 0xFF, 0x00, 0x01, 0x00 };
static const uint8_t CMD_CLOSE[]   = { 0xFE, 0x00 };
static const uint8_t CMD_SINGLE[]  = { 0x80, 0x00 };
static const uint8_t CMD_MULTI[]   = { 0x90, 0x00 };
static const uint8_t CMD_GETMODE[] = { 0x91, 0x00 };
static const uint8_t CMD_GETZONE[] = { 0xC1, 0x00 };
static const uint8_t CMD_NOZONE[28] = { 0xC2, 0x00 };   // type 0, all corners 0
static const uint8_t CMD_FACTORY[] = { 0xA2, 0x00 };
static const uint8_t CMD_RESTART[] = { 0xA3, 0x00 };

static void radarCmd(const uint8_t* body, size_t len, uint32_t waitMs) {
  static const uint8_t head[4] = { 0xFD, 0xFC, 0xFB, 0xFA };
  static const uint8_t tail[4] = { 0x04, 0x03, 0x02, 0x01 };
  const uint8_t l[2] = { (uint8_t)(len & 0xFF), (uint8_t)(len >> 8) };
  Radar.write(head, 4);
  Radar.write(l, 2);
  Radar.write(body, len);
  Radar.write(tail, 4);
  Radar.flush();
  delay(waitMs);
}

static void radarQuery() {
  radarCmd(CMD_OPEN,    sizeof(CMD_OPEN),    80);
  radarCmd(CMD_GETMODE, sizeof(CMD_GETMODE), 120);
  radarCmd(CMD_GETZONE, sizeof(CMD_GETZONE), 120);
  radarCmd(CMD_CLOSE,   sizeof(CMD_CLOSE),   80);
}

static void radarSetMode(bool single) {
  radarCmd(CMD_OPEN,    sizeof(CMD_OPEN),    60);
  radarCmd(single ? CMD_SINGLE : CMD_MULTI, 2, 60);
  radarCmd(CMD_GETMODE, sizeof(CMD_GETMODE), 120);
  radarCmd(CMD_CLOSE,   sizeof(CMD_CLOSE),   60);
}

static void radarClearZones() {
  radarCmd(CMD_OPEN,    sizeof(CMD_OPEN),    80);
  radarCmd(CMD_NOZONE,  sizeof(CMD_NOZONE),  150);
  radarCmd(CMD_GETZONE, sizeof(CMD_GETZONE), 120);
  radarCmd(CMD_CLOSE,   sizeof(CMD_CLOSE),   80);
}

static void radarFactoryReset() {
  radarCmd(CMD_OPEN,    sizeof(CMD_OPEN),    80);
  radarCmd(CMD_FACTORY, sizeof(CMD_FACTORY), 200);
  radarCmd(CMD_CLOSE,   sizeof(CMD_CLOSE),   80);
  radarCmd(CMD_OPEN,    sizeof(CMD_OPEN),    80);
  radarCmd(CMD_RESTART, sizeof(CMD_RESTART), 200);
  g_modMode  = 0;
  g_zoneType = -1;
  g_queryAt  = millis() + 3000;    // once it has rebooted
}

static void handleAck(const uint8_t* p, uint16_t len) {
  if (len < 4) return;
  uint16_t word   = (uint16_t)(p[0] | (p[1] << 8));
  uint16_t status = (uint16_t)(p[2] | (p[3] << 8));

  snprintf(g_ackNote, sizeof(g_ackNote), "0x%04X st=%u len=%u", word, status, len);
  if (status != 0) return;

  if (word == 0x0191 && len >= 6) {
    g_modMode = p[4];
    g_dirty   = true;
  } else if (word == 0x01C1 && len >= 30) {
    g_zoneType = (int8_t)p[4];
    for (int i = 0; i < 12; i++)
      g_zone[i] = (int16_t)(p[6 + i * 2] | (p[7 + i * 2] << 8));
    g_dirty = true;
  }
}

/* ---- tracker ---- */

static void clearTracks() {
  for (int t = 0; t < MAX_TRACKS; t++) g_track[t].used = false;
}

static float betaOf(float a) { return a * a / (2.0f - a); }

static void updateTracks(const Det* det, float dt) {
  const float bR = betaOf(g_cfg.alphaR);
  const float bA = betaOf(g_cfg.alphaA);

  float mr[MAX_TRACKS], ma[MAX_TRACKS];
  bool  detUsed[MAX_TRACKS]    = { false, false, false };
  bool  trkMatched[MAX_TRACKS] = { false, false, false };

  for (int i = 0; i < MAX_TRACKS; i++) {
    Track& k = g_track[i];
    if (k.used) {
      k.pr = fmaxf(k.r + k.vr * dt, 0.0f);
      k.pa = k.a + k.va * dt;
    }
    if (det[i].valid) {
      mr[i] = hypotf(det[i].x, det[i].y);
      ma[i] = atan2f(det[i].x, det[i].y);
    }
  }

  // Match closest pairs first. Bearing is much noisier than range, so the gate
  // is wide sideways and tight in depth. It grows while a track is coasting.
  for (;;) {
    float best = 1.0f;
    int   bt = -1, bd = -1;

    for (int t = 0; t < MAX_TRACKS; t++) {
      const Track& k = g_track[t];
      if (!k.used || trkMatched[t]) continue;
      float grow = 1.0f + g_cfg.gateGrow * k.miss;
      for (int d = 0; d < MAX_TRACKS; d++) {
        if (!det[d].valid || detUsed[d]) continue;
        float dr   = (mr[d] - k.pr) / (g_cfg.gateRange * grow);
        float dx   = k.pr * (ma[d] - k.pa) / (g_cfg.gateCross * grow);
        float cost = dr * dr + dx * dx;
        if (cost <= best) { best = cost; bt = t; bd = d; }
      }
    }
    if (bt < 0) break;

    Track& k = g_track[bt];
    float dr = mr[bd] - k.pr;
    float da = ma[bd] - k.pa;
    k.r   = k.pr + g_cfg.alphaR * dr;
    k.a   = k.pa + g_cfg.alphaA * da;
    k.vr += bR * dr / dt;
    k.va += bA * da / dt;
    k.rx = det[bd].x;         k.ry  = det[bd].y;
    k.speed = det[bd].speed;  k.res = det[bd].res;
    k.miss = 0;
    trkMatched[bt] = true;
    detUsed[bd]    = true;
  }

  // Tracks the radar lost keep gliding, slowing down, until they expire.
  for (int t = 0; t < MAX_TRACKS; t++) {
    Track& k = g_track[t];
    if (!k.used || trkMatched[t]) continue;

    if (k.miss == 0) g_dropouts++;
    k.r   = k.pr;
    k.a   = k.pa;
    k.vr *= 0.88f;
    k.va *= 0.88f;

    if (fabsf(k.a) > HALF_FOV_RAD) { k.a = copysignf(HALF_FOV_RAD, k.a); k.va = 0.0f; }
    if (k.r < 150.0f)              { k.r = 150.0f; k.vr = 0.0f; }
    if (++k.miss > g_cfg.maxMiss || k.r > 9000.0f) k.used = false;
  }

  // Leftover detections are new people. When every track is taken, the one
  // missing the longest gives up its place.
  for (int d = 0; d < MAX_TRACKS; d++) {
    if (!det[d].valid || detUsed[d]) continue;

    int slot = -1;
    for (int t = 0; t < MAX_TRACKS && slot < 0; t++)
      if (!g_track[t].used) slot = t;
    if (slot < 0) {
      for (int t = 0; t < MAX_TRACKS; t++)
        if (g_track[t].miss > 0 && (slot < 0 || g_track[t].miss > g_track[slot].miss)) slot = t;
    }
    if (slot < 0) continue;

    Track& k = g_track[slot];
    k = Track();
    k.id = g_nextId++;
    k.r  = mr[d];             k.a   = ma[d];
    k.rx = det[d].x;          k.ry  = det[d].y;
    k.speed = det[d].speed;   k.res = det[d].res;
    k.used  = true;
  }
}

static void logRow(const Det* det, uint32_t now) {
  LogRow& r = g_log[g_logHead];
  r.ms = now;

  for (int i = 0; i < MAX_TRACKS; i++) {
    r.dx[i] = det[i].valid ? det[i].x     : INT16_MIN;
    r.dy[i] = det[i].valid ? det[i].y     : INT16_MIN;
    r.ds[i] = det[i].valid ? det[i].speed : 0;

    const Track& k = g_track[i];
    r.tid[i] = k.used ? (uint16_t)k.id                     : 0;
    r.tx[i]  = k.used ? (int16_t)lroundf(k.r * sinf(k.a))  : 0;
    r.ty[i]  = k.used ? (int16_t)lroundf(k.r * cosf(k.a))  : 0;
    r.tm[i]  = k.used ? (uint8_t)min(k.miss, 255)          : 0;
  }

  g_logHead = (g_logHead + 1) % LOG_ROWS;
  if (g_logCount < LOG_ROWS) g_logCount++;
}

/* ---- LD2450 serial parser ----
   AA FF 03 00 | 3 x (x, y, speed, resolution: 2 bytes each) | 55 CC */

// Bit 15 set means positive, clear means negative.
static int decodeSigned(uint8_t lo, uint8_t hi) {
  int raw = lo | (hi << 8);
  return (raw & 0x8000) ? (raw & 0x7FFF) : -raw;
}

static void parseFrame(const uint8_t* payload) {
  Det det[MAX_TRACKS] = {};

  for (int i = 0; i < MAX_TRACKS; i++) {
    const uint8_t* p = &payload[i * 8];
    for (int b = 0; b < 8; b++) if (p[b]) det[i].valid = true;
    if (!det[i].valid) continue;

    det[i].x     = decodeSigned(p[0], p[1]);
    det[i].y     = decodeSigned(p[2], p[3]);
    det[i].speed = decodeSigned(p[4], p[5]);
    det[i].res   = p[6] | (p[7] << 8);
    if (g_cfg.mirror) det[i].x = -det[i].x;
  }

  // Frames that queued up behind a slow request arrive back to back, so the
  // clock says nothing about how far apart they really were.
  uint32_t now = millis();
  float dt = (now - g_lastFrameMs) / 1000.0f;
  if (dt < 0.05f || Radar.available() >= 30) dt = FRAME_S;
  if (dt > 0.50f) dt = 0.50f;

  updateTracks(det, dt);
  logRow(det, now);

  g_frames++;
  g_fpsCounter++;
  g_lastFrameMs = now;
  g_dirty = true;
}

static void radarPoll() {
  static const uint8_t HDR_DATA[4] = { 0xAA, 0xFF, 0x03, 0x00 };
  static const uint8_t HDR_ACK[4]  = { 0xFD, 0xFC, 0xFB, 0xFA };
  static const uint8_t END_ACK[4]  = { 0x04, 0x03, 0x02, 0x01 };

  static enum { HUNT, DATA, ACK } mode = HUNT;
  static uint8_t  win[4];
  static uint8_t  buf[80];
  static uint16_t idx = 0, ackLen = 0;

  while (Radar.available()) {
    uint8_t b = Radar.read();

    if (mode == HUNT) {
      win[0] = win[1]; win[1] = win[2]; win[2] = win[3]; win[3] = b;
      idx = 0;
      if      (!memcmp(win, HDR_DATA, 4)) mode = DATA;
      else if (!memcmp(win, HDR_ACK,  4)) mode = ACK;
      continue;
    }

    buf[idx++] = b;

    if (mode == DATA) {
      if (idx < 26) continue;
      mode = HUNT;
      if (buf[24] == 0x55 && buf[25] == 0xCC) parseFrame(buf);
      continue;
    }

    if (idx < 2) continue;
    if (idx == 2) {
      ackLen = buf[0] | (buf[1] << 8);
      if (ackLen + 6u > sizeof(buf)) mode = HUNT;
    } else if (idx == ackLen + 6) {
      mode = HUNT;
      if (!memcmp(&buf[2 + ackLen], END_ACK, 4)) handleAck(&buf[2], ackLen);
    }
  }
}

/* ---- HTTP ---- */

static size_t buildJson(char* out, size_t cap) {
  size_t n = 0;
  auto add = [&](const char* fmt, auto... args) {
    if (n < cap) n += snprintf(out + n, cap - n, fmt, args...);
  };

  add("{\"n\":%lu,\"fps\":%.1f,\"age\":%lu,\"drop\":%lu,\"up\":%lu,\"rssi\":%d,",
      (unsigned long)g_frames, g_fps,
      (unsigned long)(millis() - g_lastFrameMs), (unsigned long)g_dropouts,
      (unsigned long)(millis() / 1000), g_rssi);
  add("\"cfg\":{\"az\":%.2f,\"rg\":%.2f,\"coast\":%d,\"gx\":%d,\"gr\":%d,"
      "\"grow\":%.2f,\"mirror\":%d},\"t\":[",
      g_cfg.alphaA, g_cfg.alphaR, g_cfg.maxMiss, (int)g_cfg.gateCross,
      (int)g_cfg.gateRange, g_cfg.gateGrow, g_cfg.mirror ? 1 : 0);

  const char* sep = "";
  for (int t = 0; t < MAX_TRACKS; t++) {
    const Track& k = g_track[t];
    if (!k.used) continue;

    float s = sinf(k.a), c = cosf(k.a);
    add("%s{\"id\":%lu,\"c\":%d,\"x\":%d,\"y\":%d,\"fx\":%d,\"fy\":%d,"
        "\"vx\":%d,\"vy\":%d,\"s\":%d,\"r\":%d,\"m\":%d}",
        sep, (unsigned long)k.id, t, k.rx, k.ry,
        (int)lroundf(k.r * s), (int)lroundf(k.r * c),
        (int)lroundf(k.vr * s + k.r * k.va * c),
        (int)lroundf(k.vr * c - k.r * k.va * s),
        k.speed, k.res, k.miss);
    sep = ",";
  }

  add("],\"mod\":{\"mode\":%u,\"zt\":%d,\"ack\":\"%s\",\"z\":[",
      g_modMode, g_zoneType, g_ackNote);
  for (int i = 0; i < 12; i++) add(i ? ",%d" : "%d", g_zone[i]);
  add("%s", "]}}");

  return n < cap ? n : 0;
}

static void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", PAGE);
}

static void handleTargets() {
  char json[1024];
  if (buildJson(json, sizeof(json))) server.send(200, "application/json", json);
  else                               server.send(500, "text/plain", "");
}

static void handleLog() {
  if (server.hasArg("clear")) {
    g_logHead = 0; g_logCount = 0; g_dropouts = 0;
    server.send(200, "text/plain", "cleared\n");
    return;
  }

  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/csv", "");

  char line[256];
  snprintf(line, sizeof(line),
           "# mirror=%d modmode=%u zonetype=%d az=%.2f rg=%.2f coast=%d "
           "gx=%d gr=%d grow=%.2f empty=%d\n",
           g_cfg.mirror ? 1 : 0, g_modMode, g_zoneType,
           g_cfg.alphaA, g_cfg.alphaR, g_cfg.maxMiss,
           (int)g_cfg.gateCross, (int)g_cfg.gateRange, g_cfg.gateGrow, INT16_MIN);
  server.sendContent(line);
  server.sendContent("ms,d0x,d0y,d0s,d1x,d1y,d1s,d2x,d2y,d2s,"
                     "t0id,t0x,t0y,t0m,t1id,t1x,t1y,t1m,t2id,t2x,t2y,t2m\n");

  uint16_t start = (g_logCount < LOG_ROWS) ? 0 : g_logHead;
  String chunk;
  chunk.reserve(1800);

  for (uint16_t n = 0; n < g_logCount; n++) {
    const LogRow& r = g_log[(start + n) % LOG_ROWS];
    int p = snprintf(line, sizeof(line), "%lu", (unsigned long)r.ms);
    for (int i = 0; i < MAX_TRACKS; i++)
      p += snprintf(line + p, sizeof(line) - p, ",%d,%d,%d", r.dx[i], r.dy[i], r.ds[i]);
    for (int i = 0; i < MAX_TRACKS; i++)
      p += snprintf(line + p, sizeof(line) - p, ",%u,%d,%d,%u",
                    r.tid[i], r.tx[i], r.ty[i], r.tm[i]);

    chunk += line;
    chunk += '\n';
    if (chunk.length() > 1400) { server.sendContent(chunk); chunk = ""; }
  }
  if (chunk.length()) server.sendContent(chunk);
  server.sendContent("");
}

/* ---- WebSocket commands, "key=value" ---- */

static bool applyTuning(const char* key, float v) {
  if      (!strcmp(key, "az"))    g_cfg.alphaA    = constrain(v, 0.03f, 0.90f);
  else if (!strcmp(key, "rg"))    g_cfg.alphaR    = constrain(v, 0.05f, 0.95f);
  else if (!strcmp(key, "coast")) g_cfg.maxMiss   = (int)constrain(v, 0.0f, 60.0f);
  else if (!strcmp(key, "gx"))    g_cfg.gateCross = constrain(v, 200.0f, 3000.0f);
  else if (!strcmp(key, "gr"))    g_cfg.gateRange = constrain(v, 150.0f, 3000.0f);
  else if (!strcmp(key, "grow"))  g_cfg.gateGrow  = constrain(v, 0.0f, 3.0f);
  else if (!strcmp(key, "mirror")) {
    if (g_cfg.mirror != (v != 0.0f)) clearTracks();
    g_cfg.mirror = (v != 0.0f);
  }
  else return false;
  return true;
}

static void wsEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t len) {
  if (type == WStype_CONNECTED) {
    if (!g_modMode && !g_queryAt) g_queryAt = millis() + 500;
    return;
  }
  if (type != WStype_TEXT || len == 0) return;

  char cmd[48];
  size_t n = min(len, sizeof(cmd) - 1);
  memcpy(cmd, payload, n);
  while (n && isspace((unsigned char)cmd[n - 1])) n--;
  cmd[n] = '\0';

  char* val = strchr(cmd, '=');
  if (!val) return;
  *val++ = '\0';

  float v = atof(val);
  if (isfinite(v) && applyTuning(cmd, v)) {
    g_prefsDirty   = true;
    g_prefsDirtyMs = millis();
  }
  else if (!strcmp(cmd, "mode")) {
    if      (!strcmp(val, "single")) radarSetMode(true);
    else if (!strcmp(val, "multi"))  radarSetMode(false);
  }
  else if (!strcmp(cmd, "mod")) {
    if      (!strcmp(val, "query"))   radarQuery();
    else if (!strcmp(val, "zoneoff")) radarClearZones();
    else if (!strcmp(val, "factory")) radarFactoryReset();
  }
  else if (!strcmp(cmd, "prefs") && !strcmp(val, "reset")) {
    prefs.begin("radar", false);
    prefs.clear();
    prefs.end();
    g_prefsDirty = false;
    g_cfg = Tuning();
    clearTracks();
  }
  g_dirty = true;
}

/* ---- setup and loop ---- */

static void wifiStart() {
#if USE_AP_MODE
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.printf("Hotspot \"%s\", open http://%s/\n", AP_SSID,
                WiFi.softAPIP().toString().c_str());
#else
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);            // power saving makes the live feed stutter
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Joining Wi-Fi");
  uint32_t started = millis();
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print('.');
    if (millis() - started > WIFI_RETRY_MS) {
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASS);
      started = millis();
    }
  }
  Serial.printf("\nOpen http://%s/\n", WiFi.localIP().toString().c_str());
#endif
}

void setup() {
  Serial.begin(115200);
  delay(300);

  prefsLoad();

  Radar.setRxBufferSize(2048);     // must come before begin()
  Radar.begin(RADAR_BAUD, SERIAL_8N1, RADAR_RX_PIN, RADAR_TX_PIN);

  wifiStart();
  if (MDNS.begin("radar")) Serial.println("Also at http://radar.local/");

  server.on("/", handleRoot);
  server.on("/targets", handleTargets);
  server.on("/log", handleLog);
  server.begin();

  webSocket.begin();
  webSocket.onEvent(wsEvent);
  webSocket.enableHeartbeat(10000, 3000, 2);   // drop browsers that went away

  uint32_t now = millis();
  g_lastFrameMs = g_fpsWindowStart = g_lastPushMs = g_wifiRetryMs = now;
  g_queryAt = now + 1500;
}

void loop() {
  radarPoll();
  server.handleClient();
  webSocket.loop();

  uint32_t now = millis();

  if (now - g_fpsWindowStart >= 1000) {
    g_fps = g_fpsCounter * 1000.0f / (now - g_fpsWindowStart);
    g_fpsCounter = 0;
    g_fpsWindowStart = now;
    g_rssi = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
  }

  if (now - g_lastFrameMs > RADAR_LOST_MS) clearTracks();

  if (g_queryAt && (int32_t)(now - g_queryAt) >= 0) {
    g_queryAt = 0;
    radarQuery();
  }

  if (g_prefsDirty && now - g_prefsDirtyMs > PREFS_DEBOUNCE_MS) {
    g_prefsDirty = false;
    prefsSave();
  }

#if !USE_AP_MODE
  if (WiFi.status() == WL_CONNECTED) {
    g_wifiRetryMs = now;
  } else if (now - g_wifiRetryMs > WIFI_RETRY_MS) {
    g_wifiRetryMs = now;
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }
#endif

  if (g_dirty || now - g_lastPushMs >= PUSH_IDLE_MS) {
    g_dirty = false;
    g_lastPushMs = now;
    if (webSocket.connectedClients() > 0) {
      char json[1024];
      size_t n = buildJson(json, sizeof(json));
      if (n) webSocket.broadcastTXT((uint8_t*)json, n);
    }
  }
}
