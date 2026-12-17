/*
 * GDFU proxy mode for MeshCore companions (nRF52 / Bluefruit and ESP32 / Bluedroid).
 * See GdfuProxy.h.
 * Implemented from the GDFU protocol documents (BLE: gdfu-proxy PROTOCOL_BLE.md,
 * RF: gdfu-bootloader PROTOCOL_DFU_GFSK.md). MIT, like the rest of MeshCore.
 */
#if defined(GDFU_PROXY) && (defined(NRF52_PLATFORM) || defined(ESP32))

#include "GdfuProxy.h"
#include <helpers/Watchdog.h>
#include <stdarg.h>
#include "GdfuRadio.h"
#include "gdfu_frame.h"
#include <SPI.h>
#include <helpers/ui/DisplayDriver.h>

#if defined(NRF52_PLATFORM)
  #include <bluefruit.h>
  #include <Adafruit_LittleFS.h>
  #include <InternalFileSystem.h>
  using namespace Adafruit_LittleFS_Namespace;
  #define GDFU_LOCK()    taskENTER_CRITICAL()
  #define GDFU_UNLOCK()  taskEXIT_CRITICAL()
#else
  #include <BLEDevice.h>
  #include <BLEServer.h>
  #include <BLE2902.h>
  #include <Preferences.h>
  #include <esp_mac.h>
  #include <esp_random.h>
  static portMUX_TYPE g_gdfu_mux = portMUX_INITIALIZER_UNLOCKED;
  #define GDFU_LOCK()    portENTER_CRITICAL(&g_gdfu_mux)
  #define GDFU_UNLOCK()  portEXIT_CRITICAL(&g_gdfu_mux)
#endif

namespace {

// ---------------------------------------------------------------- protocol constants
enum : uint8_t { ST_IDLE = 0x01, ST_BUSY = 0x02, ST_STREAMING = 0x03, ST_ERROR = 0x04 };
enum : uint8_t { CMD_SELECT = 0x01, CMD_START = 0x02, CMD_ABORT = 0x03, CMD_RESET_RADIO = 0x04, CMD_FINISH = 0x05 };
enum : uint8_t { E_TXP_RANGE = GDFU_E_TXP_RANGE, E_TARGET = GDFU_E_TARGET, E_SESSION = GDFU_E_SESSION,
                 E_MALFORMED = GDFU_E_MALFORMED, E_RETRY = GDFU_E_RETRY, E_RADIO = GDFU_E_RADIO };
enum : uint8_t { FE_COMMAND = 1, FE_BUSY = 2, FE_NO_SPACE = 4 };

const uint8_t  kMaxRetries      = 5;
const uint32_t kStartTotalMs    = 30000;   // erase of the target app area ~85 ms/page before its ACK
const uint32_t kStartResendMs   = 2500;    // duplicates of START are re-ACKed by the target
const uint32_t kTxPowerAckMs    = 10000;
const uint32_t kDataTotalMs     = 10000;
const uint32_t kDataResendMs    = 400;
const uint32_t kFinishTotalMs   = 10000;
const uint32_t kAbortAckMs      = 2000;
const uint32_t kSessionTimeout  = 30000;
const uint32_t kBeaconTtlMs     = 15000;
const uint32_t kIdleResetMs     = 20UL * 60UL * 1000UL;   // leave proxy mode after 20 min with no app
const uint16_t kMaxChunk        = 192;
const uint8_t  kQueueChunks     = 8;
const uint8_t  kMaxTargets      = 16;
const char*    kTxPowerFile     = "/gdfu_txp";

// 7e4c2a10-8b31-4f9d-a600-00000000xxxx, little-endian for Bluefruit
#define GDFU_UUID(x) { (uint8_t)((x) & 0xFF), (uint8_t)((x) >> 8), 0x00, 0x00, 0x00, 0x00, 0x00, 0xa6, \
                       0x9d, 0x4f, 0x31, 0x8b, 0x10, 0x2a, 0x4c, 0x7e }
const uint8_t U_SVC[16]   = GDFU_UUID(0x0000);
const uint8_t U_VER[16]   = GDFU_UUID(0x0001);
const uint8_t U_REL[16]   = GDFU_UUID(0x0002);
const uint8_t U_RCFG[16]  = GDFU_UUID(0x0010);
const uint8_t U_TXP[16]   = GDFU_UUID(0x0011);
const uint8_t U_DISC[16]  = GDFU_UUID(0x0020);
const uint8_t U_CMD[16]   = GDFU_UUID(0x0030);
const uint8_t U_DATA[16]  = GDFU_UUID(0x0031);
const uint8_t U_STAT[16]  = GDFU_UUID(0x0032);
const uint8_t U_FCMD[16]  = GDFU_UUID(0x0040);
const uint8_t U_FDATA[16] = GDFU_UUID(0x0041);
const uint8_t U_FSTAT[16] = GDFU_UUID(0x0042);
const uint8_t U_FSTOR[16] = GDFU_UUID(0x0043);

#if defined(ESP32)
// Bluedroid takes the UUID as a string; rebuilt from the little-endian bytes above.
BLEUUID uuidOf(const uint8_t* le) {
  char s[37];
  snprintf(s, sizeof(s), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
           le[15], le[14], le[13], le[12], le[11], le[10], le[9], le[8], le[7], le[6],
           le[5], le[4], le[3], le[2], le[1], le[0]);
  return BLEUUID(std::string(s));
}
#endif

// ---------------------------------------------------------------- state
const GdfuProxyBoardConfig* g_cfg = nullptr;
DisplayDriver* g_disp = nullptr;
GdfuProxyDrawFn g_draw = nullptr;   // the firmware's own screen, if it has one
GdfuRadio* g_radio = nullptr;

#if defined(NRF52_PLATFORM)
BLEService*        s_svc;
#else
BLEServer*         s_server;
BLEService*        s_svc;
#endif
BLECharacteristic *c_ver, *c_rel, *c_rcfg, *c_txp, *c_disc, *c_cmd, *c_data, *c_stat;
BLECharacteristic *c_fcmd, *c_fdata, *c_fstat, *c_fstor;

volatile bool     g_connected = false;
volatile bool     g_disconnect_req = false;
uint32_t          g_last_app_ms = 0;

uint8_t           g_profile = 1;
uint8_t           g_tx_dbm = 10;
volatile bool     g_radio_reinit = false;
volatile bool     g_save_txp = false;

// STATUS
volatile uint8_t  g_state = ST_IDLE;
volatile uint8_t  g_err = 0;
volatile uint32_t g_accepted = 0;
uint32_t          g_confirmed = 0;
volatile bool     g_flow_busy = false;
volatile bool     g_status_dirty = true;

// command slot
volatile bool     g_cmd_pending = false;
uint16_t          g_cmd_len = 0;
volatile bool     g_abort_req = false;
volatile bool     g_chain_running = false;
bool              g_finish_pending = false;

// session
bool              g_streaming = false;     // after SET_TX_POWER ACK, until FINISH/ABORT/error
bool              g_session_open = false;  // after START ACK
uint32_t          g_target = 0;
uint64_t          g_session = 0;
uint32_t          g_seq = 0;
uint32_t          g_last_target_ms = 0;
uint32_t          g_total = 0;             // sum of image sizes from START (progress only)
bool              g_done_ok = false;

// data queue (written in the BLE callback task, consumed in the proxy loop)
struct Chunk { uint16_t len; uint8_t data[kMaxChunk]; };
volatile uint8_t  g_q_head = 0, g_q_count = 0;

// discovery table
struct Target { uint32_t id; uint8_t profile; int8_t rssi; uint8_t board; uint32_t seen; };
uint8_t           g_ntargets = 0;
uint32_t          g_rx_pkts = 0, g_rx_frames = 0, g_rx_beacons = 0;   // diagnostics

// radio buffers
// The proxy's buffers (~3.5 KB) live on the heap and exist only in proxy mode, so a
// normal boot of the companion doesn't pay for them in RAM.
struct ProxyWork {
  uint8_t      cmd_buf[1 + kMaxChunk];
  Chunk        q[kQueueChunks];
  Target       targets[kMaxTargets];
  uint8_t      txbuf[GDFU_MAX_FRAME_SIZE];
  uint8_t      rxbuf[256];
  gdfu_frame_t frame;     // scratch for building
  gdfu_frame_t rxframe;   // scratch for decoding
  uint8_t      payload[kMaxChunk + 4];
};
ProxyWork* W = nullptr;
#define g_cmd_buf (W->cmd_buf)
#define g_q       (W->q)
#define g_targets (W->targets)
#define g_txbuf   (W->txbuf)
#define g_rxbuf   (W->rxbuf)
#define g_frame   (W->frame)
#define g_rxframe (W->rxframe)

// ---------------------------------------------------------------- on-screen event log
char     g_log[3][24];
uint8_t  g_log_n = 0;      // entries used
uint8_t  g_log_head = 0;   // next slot
void logEvent(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(g_log[g_log_head], sizeof(g_log[0]), fmt, ap);
  va_end(ap);
  Serial.printf("[gdfu] %s\n", g_log[g_log_head]);
  g_log_head = (g_log_head + 1) % 3;
  if (g_log_n < 3) g_log_n++;
}
void drawScreen();
const char* pktName(uint8_t t) {
  switch (t) {
    case 2: return "START"; case 4: return "DATA"; case 5: return "ACK"; case 6: return "NACK";
    case 8: return "FINISH"; case 10: return "ABORT"; case 12: return "TXPWR"; default: return "?";
  }
}

// ---------------------------------------------------------------- helpers
inline void be16(uint8_t* p, uint16_t v) { p[0] = v >> 8; p[1] = v; }
inline void be32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
inline uint32_t rbe32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
inline uint32_t rle32(const uint8_t* p) { return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0]; }

// Characteristic value / notify, per BLE stack.
void chrSet(BLECharacteristic* c, const uint8_t* data, uint16_t len) {
#if defined(NRF52_PLATFORM)
  c->write(data, len);
#else
  c->setValue((uint8_t*)data, len);
#endif
}
void chrSet8(BLECharacteristic* c, uint8_t v) { chrSet(c, &v, 1); }

// Notify every connected central that subscribed (up to 2 connections in proxy mode).
void notifyAll(BLECharacteristic* c, const uint8_t* data, uint16_t len) {
#if defined(NRF52_PLATFORM)
  for (uint16_t h = 0; h < BLE_MAX_CONNECTION; h++) {
    if (Bluefruit.connected(h) && c->notifyEnabled(h)) c->notify(h, data, len);
  }
#else
  (void)data; (void)len;   // value already set with chrSet(); Bluedroid notifies every subscribed peer
  if (s_server && s_server->getConnectedCount() > 0) c->notify();
#endif
}

void setState(uint8_t st, uint8_t err) { g_state = st; g_err = err; g_status_dirty = true; }

uint8_t reportedState() {
  if (g_state == ST_STREAMING && g_flow_busy) return ST_BUSY;
  return g_state;
}

void publishStatus() {
  uint8_t b[10];
  b[0] = reportedState();
  be32(&b[1], g_accepted);
  be32(&b[5], g_confirmed);
  b[9] = g_err;
  chrSet(c_stat, b, sizeof(b));
  notifyAll(c_stat, b, sizeof(b));
  g_status_dirty = false;
}

void writeRadioConfig() {
  uint8_t b[18];
  b[0] = g_profile;
  be32(&b[1], GdfuRadio::profileFrequency(g_profile));
  b[5] = g_tx_dbm;
  be32(&b[6], 80000u);
  be32(&b[10], 28000u);
  be32(&b[14], 187200u);
  chrSet(c_rcfg, b, sizeof(b));
}

uint64_t randomSession() {
  uint64_t v = 0;
#if defined(ESP32)
  v = ((uint64_t)esp_random() << 32) | esp_random();
#else
  for (int tries = 0; tries < 50 && v == 0; tries++) {
    uint8_t avail = 0;
    sd_rand_application_bytes_available_get(&avail);
    if (avail >= 8 && sd_rand_application_vector_get((uint8_t*)&v, 8) == NRF_SUCCESS) break;
    delay(2);
  }
#endif
  if (v == 0) v = ((uint64_t)micros() << 32) ^ (uint64_t)millis() ^ 0x9E3779B97F4A7C15ULL;
  return v ? v : 1;
}

void clearQueue() {
  GDFU_LOCK();
  g_q_head = 0; g_q_count = 0; g_flow_busy = false;
  GDFU_UNLOCK();
}

void clearTransfer() {
  clearQueue();
  g_streaming = false;
  g_session_open = false;
  g_finish_pending = false;
  g_session = 0;
  g_status_dirty = true;
}

// ---------------------------------------------------------------- discovery
void onBeacon(const gdfu_frame_t& f, int8_t rssi) {
  if (f.target_id == 0) return;
  uint8_t const board = f.length >= 1 ? f.payload[0] : 0;
  uint32_t const now = millis();
  for (uint8_t i = 0; i < g_ntargets; i++) {
    if (g_targets[i].id == f.target_id) {
      g_targets[i].profile = (uint8_t)f.profile; g_targets[i].rssi = rssi;
      g_targets[i].board = board; g_targets[i].seen = now;
      return;
    }
  }
  uint8_t slot = g_ntargets;
  if (g_ntargets < kMaxTargets) {
    g_ntargets++;
  } else {  // table full: replace the oldest
    slot = 0;
    for (uint8_t i = 1; i < kMaxTargets; i++) if (g_targets[i].seen < g_targets[slot].seen) slot = i;
  }
  g_targets[slot] = { f.target_id, (uint8_t)f.profile, rssi, board, now };
}

void expireTargets() {
  uint32_t const now = millis();
  uint8_t j = 0;
  for (uint8_t i = 0; i < g_ntargets; i++) {
    if (now - g_targets[i].seen < kBeaconTtlMs) g_targets[j++] = g_targets[i];
  }
  g_ntargets = j;
}

bool targetLive(uint32_t id) {
  expireTargets();
  for (uint8_t i = 0; i < g_ntargets; i++) if (g_targets[i].id == id) return true;
  return false;
}

void publishDiscovery() {
  expireTargets();
  uint8_t b[1 + kMaxTargets * 8 + kMaxTargets];
  uint8_t const n = g_ntargets;
  uint32_t const now = millis();
  b[0] = n;
  for (uint8_t i = 0; i < n; i++) {
    uint8_t* e = &b[1 + i * 8];
    be32(e, g_targets[i].id);
    e[4] = g_targets[i].profile;
    e[5] = (uint8_t)g_targets[i].rssi;
    uint32_t const left = kBeaconTtlMs - (now - g_targets[i].seen);
    be16(&e[6], (uint16_t)((left + 999) / 1000));
  }
  for (uint8_t i = 0; i < n; i++) b[1 + n * 8 + i] = g_targets[i].board;
  uint16_t const len = 1 + n * 9;
  chrSet(c_disc, b, len);
  notifyAll(c_disc, b, len);
}

// ---------------------------------------------------------------- RF
// Decodes one received packet; beacons always go to the discovery table.
// The loop's watchdog (helpers/Watchdog.h, 30 s) is started first thing in setup(), before
// the proxy takes over, so the proxy feeds it: in its loop and while waiting for replies.
// An e-ink refresh is covered by setup()'s busy pump (DISPLAY_HAS_BUSY_PUMP), set before too.
static inline void gdfuFeedWatchdog() { watchdog::feed(); }

bool rxFrame(uint32_t timeout_ms) {
  gdfuFeedWatchdog();
  size_t len = 0;
  int8_t rssi = 0;
  if (!g_radio->recv(g_rxbuf, sizeof(g_rxbuf), &len, &rssi, timeout_ms)) return false;
  g_rx_pkts++;
  if (!gdfu_frame_decode(g_rxbuf, len, &g_rxframe)) return false;
  g_rx_frames++;
  if (g_rxframe.type == GDFU_PKT_BEACON) { g_rx_beacons++; onBeacon(g_rxframe, rssi); }
  return true;
}

enum { RF_TIMEOUT = 0, RF_ACK = 1, RF_ABORTED = -1000 };

// Sends one frame and waits up to total_ms for its ACK/NACK, re-sending the *same* frame (same
// sequence) every resend_ms. The target re-ACKs duplicates of START, SET_TX_POWER, DATA and FINISH,
// so a lost frame or a lost ACK costs one resend interval instead of a full timeout.
// Returns RF_ACK, -nack_code, RF_TIMEOUT or RF_ABORTED.
uint32_t g_last_draw_ms = 0;
// E-ink: a refresh blocks for ~0.5 s and the status lines change all the time, so redraw
// at most every 5 s there (OLED/TFT: every second).
uint32_t drawIntervalMs() { return (g_disp && g_disp->isEink()) ? 5000u : 1000u; }
int exchange(uint8_t type, uint32_t offset, const uint8_t* payload, uint16_t len, uint32_t total_ms,
             uint32_t resend_ms, uint32_t* ack_offset, bool abortable) {
  memset(&g_frame, 0, sizeof(g_frame));
  g_frame.type = (gdfu_packet_type_t)type;
  g_frame.profile = (gdfu_profile_id_t)g_profile;
  g_frame.target_id = g_target;
  g_frame.session_id = g_session;
  g_frame.sequence = g_seq;
  g_frame.offset = offset;
  g_frame.length = len;
  if (len) memcpy(g_frame.payload, payload, len);
  size_t n = 0;
  if (!gdfu_frame_encode(&g_frame, g_txbuf, sizeof(g_txbuf), &n)) return -(int)E_MALFORMED;

  // Screen refresh only here, right before transmitting: while waiting for a reply the radio
  // must stay in RX (a TFT redraw takes tens of ms).
  if (millis() - g_last_draw_ms >= drawIntervalMs()) { g_last_draw_ms = millis(); drawScreen(); }

  uint32_t const t0 = millis();
  uint8_t sends = 0;
  uint32_t next_tx = t0;
  while (millis() - t0 < total_ms) {
    if (abortable && g_abort_req) return RF_ABORTED;
    if ((int32_t)(millis() - next_tx) >= 0) {
      delay(4);   // turnaround guard: let the target get back into RX after its last TX
      bool const sent = g_radio->send(g_txbuf, n, 200);
      sends++;
      if (type != GDFU_PKT_DATA || g_seq < 4 || (g_seq % 50) == 0 || !sent || sends > 2)
        logEvent("TX %s s%lu%s%s", pktName(type), (unsigned long)g_seq, sends > 1 ? " re" : "", sent ? "" : " FAIL");
      if (!sent) return -(int)E_RADIO;
      next_tx = millis() + resend_ms;
    }
    int32_t const until_tx = (int32_t)(next_tx - millis());
    uint32_t const left = total_ms - (millis() - t0);
    uint32_t win = left < 100 ? left : 100;
    if (until_tx > 0 && (uint32_t)until_tx < win) win = until_tx;
    if (win == 0) win = 1;
    if (!rxFrame(win)) continue;
    const gdfu_frame_t& r = g_rxframe;
    if (r.type != GDFU_PKT_BEACON && (r.type != GDFU_PKT_ACK || type != GDFU_PKT_DATA || g_seq < 4))
      logEvent("RX %s%s s%lu o%lu %lus", pktName(r.type), r.session_id == g_session ? "" : "!ses",
               (unsigned long)r.sequence, (unsigned long)r.offset, (unsigned long)((millis() - t0) / 1000));
    if (r.target_id != g_target || r.session_id != g_session || r.sequence != g_seq) continue;
    if (r.type == GDFU_PKT_ACK) {
      g_last_target_ms = millis();
      if (ack_offset) *ack_offset = r.offset;
      return RF_ACK;
    }
    if (r.type == GDFU_PKT_NACK) {
      g_last_target_ms = millis();
      return -(int)(r.offset ? r.offset : E_RETRY);
    }
  }
  logEvent("%s timeout x%u", pktName(type), sends);
  return RF_TIMEOUT;
}

void sendAbort(uint8_t attempts) {
  if (!g_session_open) return;
  g_seq++;
  for (uint8_t i = 0; i < attempts; i++) {
    if (exchange(GDFU_PKT_ABORT, 0, nullptr, 0, kAbortAckMs, kAbortAckMs, nullptr, false) == RF_ACK) break;
  }
}

uint8_t errFrom(int r) {
  if (r == RF_TIMEOUT) return E_RETRY;
  if (r < 0 && r > -256) return (uint8_t)(-r);
  return E_RETRY;
}

void failSession(uint8_t err) {
  logEvent("FAIL e%u at %lu", err, (unsigned long)g_confirmed);
  sendAbort(1);
  clearTransfer();
  setState(ST_ERROR, err);
}

// ---------------------------------------------------------------- command chains
void doStart(const uint8_t* payload, uint16_t len) {
  if (g_target == 0 || !targetLive(g_target)) { setState(ST_ERROR, E_TARGET); return; }
  if (len > kMaxChunk) { setState(ST_ERROR, E_MALFORMED); return; }
  g_log_n = 0; g_log_head = 0;
  logEvent("START pl=%u", len);

  uint8_t start[16];
  if (len == 16) {
    memcpy(start, payload, 16);
  } else {  // no payload: application-only probe
    memset(start, 0, sizeof(start));
    start[0] = 0x04;
  }
  g_total = rle32(&start[4]) + rle32(&start[8]) + rle32(&start[12]);

  clearTransfer();
  g_accepted = 0; g_confirmed = 0; g_done_ok = false;
  g_chain_running = true;
  setState(ST_BUSY, 0);
  publishStatus();

  g_session = randomSession();
  g_seq = 0;
  int r = exchange(GDFU_PKT_START, 0, start, sizeof(start), kStartTotalMs, kStartResendMs, nullptr, true);
  if (r != RF_ACK) logEvent("START %s", r == RF_TIMEOUT ? "no reply" : r == RF_ABORTED ? "app abort" : "error");
  if (r != RF_ACK) {
    g_chain_running = false;
    if (r == RF_ABORTED) { clearTransfer(); setState(ST_IDLE, 0); return; }
    clearTransfer();
    setState(ST_ERROR, errFrom(r));
    return;
  }
  g_session_open = true;
  g_last_target_ms = millis();

  g_seq++;
  uint8_t const p = g_tx_dbm;
  r = exchange(GDFU_PKT_SET_TX_POWER, 0, &p, 1, kTxPowerAckMs, 1000, nullptr, true);
  if (r != RF_ACK) logEvent("TXPWR %s", r == RF_TIMEOUT ? "no reply" : r == RF_ABORTED ? "app abort" : "error");
  g_chain_running = false;
  if (r != RF_ACK) {
    if (r == RF_ABORTED) { sendAbort(1); clearTransfer(); setState(ST_IDLE, 0); return; }
    failSession(errFrom(r));
    return;
  }
  g_streaming = true;
  setState(ST_STREAMING, 0);
}

void doFinish() {
  g_finish_pending = false;
  g_chain_running = true;
  setState(ST_BUSY, 0);
  publishStatus();
  g_seq++;
  int const r = exchange(GDFU_PKT_FINISH, g_confirmed, nullptr, 0, kFinishTotalMs, 1000, nullptr, true);
  g_chain_running = false;
  if (r == RF_ACK) {
    g_done_ok = true;
    clearTransfer();
    setState(ST_IDLE, 0);
  } else if (r == RF_ABORTED) {
    sendAbort(1); clearTransfer(); setState(ST_IDLE, 0);
  } else {
    failSession(errFrom(r));
  }
}

void pumpData() {
  if (g_q_count == 0) return;
  Chunk& c = g_q[g_q_head];
  uint8_t* const payload = W->payload;
  uint16_t len = c.len;
  memcpy(payload, c.data, len);
  if (g_confirmed > 0) {   // application bytes: word-aligned, pad the last chunk with 0xFF
    while (len & 3u) payload[len++] = 0xFF;
  }
  g_seq++;
  uint32_t ack = 0;
  int const r = exchange(GDFU_PKT_DATA, g_confirmed, payload, len, kDataTotalMs, kDataResendMs, &ack, true);
  if (r == RF_ACK) {
    GDFU_LOCK();
    g_q_head = (g_q_head + 1) % kQueueChunks;
    g_q_count--;
    g_flow_busy = false;
    GDFU_UNLOCK();
    g_confirmed = ack;
    g_status_dirty = true;
  } else if (r == RF_ABORTED) {
    // handled by the abort path in the main loop
  } else {
    failSession(errFrom(r));
  }
}

void handleCommand() {
  uint8_t const cmd = g_cmd_buf[0];
  const uint8_t* pl = &g_cmd_buf[1];
  uint16_t const pl_len = g_cmd_len ? g_cmd_len - 1 : 0;
  switch (cmd) {
    case CMD_SELECT:
      if (pl_len >= 4 && targetLive(rbe32(pl))) { g_target = rbe32(pl); setState(ST_IDLE, 0); }
      else setState(ST_ERROR, E_TARGET);
      break;
    case CMD_START:
      if (g_streaming || g_session_open) { setState(ST_BUSY, 0); break; }
      doStart(pl, pl_len);
      break;
    case CMD_FINISH:
      if (g_streaming) g_finish_pending = true;   // runs once the queue has drained
      else setState(ST_ERROR, E_SESSION);
      break;
    case CMD_RESET_RADIO:
      clearTransfer();
      g_radio_reinit = true;
      setState(ST_IDLE, 0);
      break;
    default:
      setState(ST_ERROR, E_MALFORMED);
      break;
  }
}

// ---------------------------------------------------------------- BLE callbacks (BLE task)
bool busyForConfig() { return g_cmd_pending || g_chain_running || g_streaming || g_session_open; }

volatile uint8_t g_nconn = 0;
void onBleConnect(uint16_t) {
  g_nconn++;
  g_connected = true;
  // keep advertising for a second central (the MeshCore app may reconnect too)
#if defined(NRF52_PLATFORM)
  if (g_nconn < 2) Bluefruit.Advertising.start(0);
#else
  if (g_nconn < 2) BLEDevice::startAdvertising();
#endif
  g_last_app_ms = millis();
}

void onBleDisconnect(uint16_t, uint8_t) {
  if (g_nconn) g_nconn--;
  g_connected = g_nconn > 0;
  if (!g_connected) g_disconnect_req = true;
  g_last_app_ms = millis();
#if defined(ESP32)
  BLEDevice::startAdvertising();   // Bluedroid stops advertising on connect; Bluefruit restarts by itself
#endif
}

void onCommandWrite(uint16_t, BLECharacteristic*, uint8_t* data, uint16_t len) {
  if (len == 0) return;
  g_last_app_ms = millis();
  if (data[0] == CMD_ABORT) { g_abort_req = true; logEvent("app ABORT"); return; }
  if (g_cmd_pending || g_chain_running) { g_status_dirty = true; return; }   // one chain at a time
  if (len > sizeof(g_cmd_buf)) len = sizeof(g_cmd_buf);
  memcpy(g_cmd_buf, data, len);
  g_cmd_len = len;
  g_cmd_pending = true;
}

void onDataWrite(uint16_t, BLECharacteristic*, uint8_t* data, uint16_t len) {
  g_last_app_ms = millis();
  if (!g_streaming || len == 0 || len > kMaxChunk) return;   // not forwarded before STREAMING
  GDFU_LOCK();
  if (g_q_count >= kQueueChunks) {
    g_flow_busy = true;
  } else {
    Chunk& c = g_q[(g_q_head + g_q_count) % kQueueChunks];
    memcpy(c.data, data, len);
    c.len = len;
    g_q_count++;
    g_accepted += len;
  }
  GDFU_UNLOCK();
  g_status_dirty = true;
}

void onRadioConfigWrite(uint16_t, BLECharacteristic*, uint8_t* data, uint16_t len) {
  if (len >= 1 && !busyForConfig() && data[0] >= 1 && data[0] <= 3 &&
      (g_cfg->profile_mask & (1u << (data[0] - 1)))) {
    g_profile = data[0];
    g_radio_reinit = true;
  } else if (busyForConfig()) {
    g_status_dirty = true;
  }
  writeRadioConfig();   // reads always show the effective value
}

void onTxPowerWrite(uint16_t, BLECharacteristic*, uint8_t* data, uint16_t len) {
  int8_t const v = len >= 1 ? (int8_t)data[0] : 0;
  if (busyForConfig()) {
    g_status_dirty = true;
  } else if (v >= 10 && v <= 22) {
    g_tx_dbm = (uint8_t)v;
    g_radio_reinit = true;
    g_save_txp = true;
  } else {
    setState(ST_ERROR, E_TXP_RANGE);
  }
  chrSet8(c_txp, g_tx_dbm);
  writeRadioConfig();
}

// File cache: not supported on nRF52 (no room). The app still streams the package over DATA_STREAM.
void onFileCommandWrite(uint16_t, BLECharacteristic*, uint8_t* data, uint16_t len) {
  uint8_t st[10] = { 0 };
  st[1] = FE_NO_SPACE;
  if (len >= 1 && data[0] == 1) {   // LIST_ENTRY: empty list
    st[1] = 0;
    uint8_t const none[5] = { 0, 0, 0, 0, 0 };
    chrSet(c_fdata, none, sizeof(none));
  } else if (len == 0) {
    st[1] = FE_COMMAND;
  } else if (busyForConfig()) {
    st[1] = FE_BUSY;
  }
  chrSet(c_fstat, st, sizeof(st));
}

// ---------------------------------------------------------------- setup
enum : uint8_t { P_R = 1, P_W = 2, P_WNR = 4, P_N = 8 };
typedef void (*gdfu_write_cb)(uint16_t, BLECharacteristic*, uint8_t*, uint16_t);

#if defined(NRF52_PLATFORM)
BLECharacteristic* mkChr(const uint8_t* uuid, uint8_t props, uint16_t maxlen, bool fixed, gdfu_write_cb cb) {
  uint8_t p = 0;
  if (props & P_R) p |= CHR_PROPS_READ;
  if (props & P_W) p |= CHR_PROPS_WRITE;
  if (props & P_WNR) p |= CHR_PROPS_WRITE_WO_RESP;
  if (props & P_N) p |= CHR_PROPS_NOTIFY;
  BLECharacteristic* c = new BLECharacteristic(BLEUuid(uuid));
  c->setProperties(p);
  c->setPermission(SECMODE_OPEN, (props & (P_W | P_WNR)) ? SECMODE_OPEN : SECMODE_NO_ACCESS);
  if (fixed) c->setFixedLen(maxlen); else c->setMaxLen(maxlen);
  if (cb) c->setWriteCallback(cb);
  c->begin();
  return c;
}
#else
class GdfuChrCb : public BLECharacteristicCallbacks {
public:
  explicit GdfuChrCb(gdfu_write_cb cb) : _cb(cb) {}
  void onWrite(BLECharacteristic* c) override {
    std::string v = c->getValue();
    _cb(0, c, (uint8_t*)v.data(), (uint16_t)v.size());
  }
private:
  gdfu_write_cb _cb;
};

class GdfuServerCb : public BLEServerCallbacks {
  void onConnect(BLEServer*) override { onBleConnect(0); }
  void onDisconnect(BLEServer*) override { onBleDisconnect(0, 0); }
};

BLECharacteristic* mkChr(const uint8_t* uuid, uint8_t props, uint16_t maxlen, bool fixed, gdfu_write_cb cb) {
  (void)maxlen; (void)fixed;
  uint32_t p = 0;
  if (props & P_R) p |= BLECharacteristic::PROPERTY_READ;
  if (props & P_W) p |= BLECharacteristic::PROPERTY_WRITE;
  if (props & P_WNR) p |= BLECharacteristic::PROPERTY_WRITE_NR;
  if (props & P_N) p |= BLECharacteristic::PROPERTY_NOTIFY;
  BLECharacteristic* c = s_svc->createCharacteristic(uuidOf(uuid), p);
  if (props & P_N) c->addDescriptor(new BLE2902());
  if (cb) c->setCallbacks(new GdfuChrCb(cb));
  return c;
}
#endif

void bleBegin() {
#if defined(NRF52_PLATFORM)
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);   // MTU 247
  Bluefruit.begin(2, 0);
  Bluefruit.setTxPower(4);
  // Use a different Bluetooth address than the companion. Phones cache the GATT table of a
  // bonded device by address: with the companion's address they keep showing its old services
  // (NUS/DFU) instead of the GDFU service, and the MeshCore app keeps reconnecting.
  {
    ble_gap_addr_t addr = Bluefruit.getAddr();
    addr.addr_type = BLE_GAP_ADDR_TYPE_RANDOM_STATIC;
    addr.addr[3] ^= 0x5A;
    addr.addr[4] ^= 0xA5;
    addr.addr[5] |= 0xC0;   // random static: two top bits set
    Bluefruit.setAddr(&addr);
  }
  Bluefruit.setName("GFSK DFU PROXY");
  Bluefruit.Periph.setConnectCallback(onBleConnect);
  Bluefruit.Periph.setDisconnectCallback(onBleDisconnect);
  s_svc = new BLEService(BLEUuid(U_SVC));
  s_svc->begin();
#else
  BLEDevice::init("GFSK DFU PROXY");
  BLEDevice::setMTU(247);
  s_server = BLEDevice::createServer();
  s_server->setCallbacks(new GdfuServerCb());
  s_svc = s_server->createService(uuidOf(U_SVC), 48);   // 13 characteristics + 3 CCCDs
#endif

  c_ver  = mkChr(U_VER,  P_R, 8, true, nullptr);
  c_rel  = mkChr(U_REL,  P_R, 32, false, nullptr);
  c_rcfg = mkChr(U_RCFG, P_R | P_W, 18, false, onRadioConfigWrite);
  c_txp  = mkChr(U_TXP,  P_R | P_W, 1, false, onTxPowerWrite);
  c_disc = mkChr(U_DISC, P_R | P_N, 1 + kMaxTargets * 9, false, nullptr);
  c_cmd  = mkChr(U_CMD,  P_W, 1 + kMaxChunk, false, onCommandWrite);
  c_data = mkChr(U_DATA, P_W | P_WNR, kMaxChunk, false, onDataWrite);
  c_stat = mkChr(U_STAT, P_R | P_N, 10, true, nullptr);
  c_fcmd = mkChr(U_FCMD, P_W, 1 + 4 + 4 + 1 + 1 + 64, false, onFileCommandWrite);
  c_fdata = mkChr(U_FDATA, P_R | P_W, 4 + 160, false, nullptr);
  c_fstat = mkChr(U_FSTAT, P_R, 10, true, nullptr);
  c_fstor = mkChr(U_FSTOR, P_R, 10, true, nullptr);

  uint8_t ver[8] = { 1, 1, 0, 0, 0, 0, 0, 0 };   // protocol 1, proxy fw 1.0.0
  be16(&ver[4], g_cfg->profile_mask);
  be16(&ver[6], kMaxChunk);
  chrSet(c_ver, ver, sizeof(ver));
  const char* rel = g_cfg->release ? g_cfg->release : "meshcore";
  chrSet(c_rel, (const uint8_t*)rel, strlen(rel));
  writeRadioConfig();
  chrSet8(c_txp, g_tx_dbm);
  uint8_t zero10[10] = { 0 };
  chrSet(c_fstat, zero10, sizeof(zero10));
  chrSet(c_fstor, zero10, sizeof(zero10));   // no package cache: 0 bytes, 0 files
  uint8_t none[5] = { 0 };
  chrSet(c_fdata, none, sizeof(none));
  publishStatus();
  publishDiscovery();

#if defined(NRF52_PLATFORM)
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addService(*s_svc);
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 244);
  Bluefruit.Advertising.setFastTimeout(30);
  Bluefruit.Advertising.start(0);
#else
  s_svc->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  // Same reason as on nRF52: own random-static address, so phones don't reuse the
  // companion's cached GATT table.
  {
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_BT);
    esp_bd_addr_t addr;
    for (int i = 0; i < 6; i++) addr[i] = mac[i];
    addr[2] ^= 0x5A;
    addr[1] ^= 0xA5;
    addr[0] |= 0xC0;   // random static: two top bits set
    adv->setDeviceAddress(addr, BLE_ADDR_TYPE_RANDOM);
  }
  adv->addServiceUUID(uuidOf(U_SVC));
  adv->setScanResponse(true);   // name goes in the scan response
  adv->setMinInterval(32);
  adv->setMaxInterval(244);
  BLEDevice::startAdvertising();
#endif
}

#if defined(NRF52_PLATFORM)
void loadTxPower() {
  InternalFS.begin();
  File f = InternalFS.open(kTxPowerFile, FILE_O_READ);
  if (f) {
    uint8_t v = 0;
    if (f.read(&v, 1) == 1 && v >= 10 && v <= 22) g_tx_dbm = v;
    f.close();
  }
}

void saveTxPower() {
  InternalFS.remove(kTxPowerFile);
  File f = InternalFS.open(kTxPowerFile, FILE_O_WRITE);
  if (f) { f.write(&g_tx_dbm, 1); f.close(); }
}

void restartBoard() { NVIC_SystemReset(); }
#else
void loadTxPower() {
  Preferences p;
  if (p.begin("gdfu", true)) {
    uint8_t const v = p.getUChar("txp", 0);
    if (v >= 10 && v <= 22) g_tx_dbm = v;
    p.end();
  }
}

void saveTxPower() {
  Preferences p;
  if (p.begin("gdfu", false)) { p.putUChar("txp", g_tx_dbm); p.end(); }
}

void restartBoard() { ESP.restart(); }
#endif

// ---------------------------------------------------------------- display
const char* stateName() {
  switch (reportedState()) {
    case ST_IDLE: return g_done_ok ? "DONE" : "IDLE";
    case ST_BUSY: return "BUSY";
    case ST_STREAMING: return "SENDING";
    default: return "ERROR";
  }
}

void drawScreen() {
  if (!g_disp) return;
  if (g_draw) {
    GdfuProxyStatus st;
    st.state = g_state == ST_ERROR ? GdfuProxyStatus::FAILED
             : g_streaming ? GdfuProxyStatus::SENDING
             : (g_state == ST_BUSY || g_chain_running) ? GdfuProxyStatus::BUSY
             : g_done_ok ? GdfuProxyStatus::DONE : GdfuProxyStatus::IDLE;
    st.err = g_err;
    st.app = g_connected;
    st.targets = g_ntargets;
    st.target = g_target;
    st.freq_hz = GdfuRadio::profileFrequency(g_profile);
    st.tx_dbm = g_tx_dbm + g_cfg->pa_gain_db;
    st.total = g_total;
    st.done = g_done_ok ? g_total : (g_confirmed < g_total ? g_confirmed : g_total);
    const uint32_t idle = millis() - g_last_app_ms;
    st.idle_left_s = (g_connected || g_streaming) ? 0 : idle < kIdleResetMs ? (kIdleResetMs - idle) / 1000 : 0;
    st.rx_pkts = g_rx_pkts; st.rx_frames = g_rx_frames; st.rx_beacons = g_rx_beacons;
    st.last_event = g_log_n ? g_log[(g_log_head + 2) % 3] : "";
    g_draw(*g_disp, st);
    return;
  }
  char line[40];
  int lh = g_disp->getLineHeight() + 2;   // OLED: 12 px as before; e-ink large font: taller
  if (lh < 12) lh = 12;
  g_disp->startFrame();
  g_disp->setColor(UIColor::primary_txt);
  g_disp->setTextSize(1);
  if (g_log_n == 0) {
    g_disp->setCursor(0, 0);
    g_disp->print("GDFU PROXY");
    snprintf(line, sizeof(line), "%lu.%03lu MHz %ddBm", (unsigned long)(GdfuRadio::profileFrequency(g_profile) / 1000000UL),
             (unsigned long)((GdfuRadio::profileFrequency(g_profile) / 1000UL) % 1000UL), g_tx_dbm + g_cfg->pa_gain_db);
    g_disp->setCursor(0, lh); g_disp->print(line);
    snprintf(line, sizeof(line), "App:%s  %s", g_connected ? "on" : "--", stateName());
    g_disp->setCursor(0, 2 * lh); g_disp->print(line);
    snprintf(line, sizeof(line), "T:%u rx%lu/%lu/%lu", g_ntargets, (unsigned long)g_rx_pkts,
             (unsigned long)g_rx_frames, (unsigned long)g_rx_beacons);
    g_disp->setCursor(0, 3 * lh); g_disp->print(line);
    g_disp->setCursor(0, 4 * lh); g_disp->print("RESET = exit");
  } else {
    // during / after an update: state + progress, then the last 3 radio events
    if (g_state == ST_ERROR) snprintf(line, sizeof(line), "%s e%u", stateName(), g_err);
    else if (g_total) snprintf(line, sizeof(line), "%s %lu%%", stateName(),
                               (unsigned long)(g_done_ok ? 100 : (uint64_t)g_confirmed * 100 / g_total));
    else snprintf(line, sizeof(line), "%s", stateName());
    g_disp->setCursor(0, 0); g_disp->print(line);
    snprintf(line, sizeof(line), "rx%lu/%lu/%lu", (unsigned long)g_rx_pkts, (unsigned long)g_rx_frames,
             (unsigned long)g_rx_beacons);
    g_disp->setCursor(0, lh); g_disp->print(line);
    for (uint8_t i = 0; i < g_log_n; i++) {
      uint8_t const idx = (g_log_head + 3 - g_log_n + i) % 3;
      g_disp->setCursor(0, (2 + i) * lh);
      g_disp->print(g_log[idx]);
    }
  }
  g_disp->endFrame();
}

}  // namespace

// ---------------------------------------------------------------- entry point
void gdfuProxyRun(const GdfuProxyBoardConfig& cfg, DisplayDriver* disp, GdfuProxyDrawFn draw) {
  gdfuFeedWatchdog();
  W = new ProxyWork();   // zeroed; never freed: the mode ends by reset
  g_cfg = &cfg;
  g_disp = disp;
  g_draw = draw;
  g_profile = cfg.default_profile;
  if (cfg.led >= 0) pinMode(cfg.led, OUTPUT);

  loadTxPower();

#ifdef SX126X_POWER_EN
  pinMode(SX126X_POWER_EN, OUTPUT);   // LoRa module / RF switch supply (RAK4631, T114)
  digitalWrite(SX126X_POWER_EN, HIGH);
  delay(10);
#endif

  static GdfuRadioPins pins;
  pins = { cfg.cs, cfg.reset, cfg.busy, cfg.dio1, cfg.rxen, cfg.reset_delay_ms, cfg.sck, cfg.miso, cfg.mosi };
  g_radio = new GdfuRadio(SPI, pins);
  bool radio_ok = g_radio->begin(g_profile, g_tx_dbm);

  bleBegin();
  if (!radio_ok) setState(ST_ERROR, E_RADIO);
  g_last_app_ms = millis();

  uint32_t last_pub = 0, last_led = 0;
  bool led_on = false;
  for (;;) {
    gdfuFeedWatchdog();
    if (g_radio_reinit) {
      g_radio_reinit = false;
      if (!g_radio->begin(g_profile, g_tx_dbm)) setState(ST_ERROR, E_RADIO);
    }
    if (g_save_txp) { g_save_txp = false; saveTxPower(); }

    if (g_abort_req) {
      g_abort_req = false;
      g_cmd_pending = false;
      sendAbort(1);
      clearTransfer();
      setState(ST_IDLE, 0);
    }
    if (g_disconnect_req) {
      g_disconnect_req = false;
      g_cmd_pending = false;
      sendAbort(kMaxRetries);
      clearTransfer();
      if (g_state != ST_ERROR) setState(ST_IDLE, 0);
    }

    if (g_cmd_pending) {
      handleCommand();
      g_cmd_pending = false;
    } else if (g_streaming) {
      if (g_q_count > 0) pumpData();
      else if (g_finish_pending) doFinish();
      else delay(2);
      if (g_streaming && millis() - g_last_target_ms > kSessionTimeout) failSession(E_SESSION);
    } else {
      rxFrame(50);   // listen for beacons
    }

    uint32_t const now = millis();
    if (g_status_dirty) publishStatus();
    if (now - last_pub >= 1000) {
      last_pub = now;
      publishDiscovery();
    }
    if (now - g_last_draw_ms >= drawIntervalMs()) {
      g_last_draw_ms = now;
      drawScreen();
    }
    if (cfg.led >= 0 && now - last_led >= (g_streaming ? 100u : 500u)) {
      last_led = now;
      led_on = !led_on;
      digitalWrite(cfg.led, led_on ? HIGH : LOW);
    }
    if (!g_connected && !g_streaming && now - g_last_app_ms > kIdleResetMs) {
      restartBoard();   // back to the normal companion
    }
  }
}

#if defined(NRF52_PLATFORM)
#ifdef NRF52_POWER_MANAGEMENT
extern uint8_t g_nrf52_shutdown_reason;
#endif

static void writeGpregret2(uint8_t v) {
  uint8_t sd_enabled = 0;
  sd_softdevice_is_enabled(&sd_enabled);
  if (sd_enabled) {
    sd_power_gpregret_clr(1, 0xFF);
    if (v) sd_power_gpregret_set(1, v);
  } else {
    NRF_POWER->GPREGRET2 = v;
  }
}

void gdfuProxyRequestBoot() { writeGpregret2(GDFU_PROXY_BOOT_MARK); }

bool gdfuProxyBootRequested() {
#ifdef NRF52_POWER_MANAGEMENT
  bool const req = g_nrf52_shutdown_reason == GDFU_PROXY_BOOT_MARK;
  if (req) g_nrf52_shutdown_reason = 0;
#else
  bool const req = NRF_POWER->GPREGRET2 == GDFU_PROXY_BOOT_MARK;
#endif
  if (req) writeGpregret2(0);
  return req;
}
#endif

#endif  // GDFU_PROXY && (NRF52_PLATFORM || ESP32)
