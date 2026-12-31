#pragma once
#include "../Features.h"
// Another node's status, asked from this device (Nodes > a contact > Ask
// status): its battery, uptime, what its radio hears, its sensors and its
// position. A repeater or a room is asked for its counters first, then for its
// telemetry; any other node has only the telemetry. Who gets an answer is up
// to the node: a companion's Settings > Privacy, a login on a repeater or a
// room; one that won't tell says nothing, as one out of reach.
//
// One asked at a time; the last answer is kept until the next one is asked.
// row() writes it out, a line at a time, for both frontends. A position told
// goes to the live ones (LiveTrack.h), so the list, the map and Navigate have it.
//
// Header-only; include after MyMesh.h (UiCore.h does).

#include "Telemetry.h"
#include "../LiveTrack.h"
#include "../GeoUtils.h"

class NodeStatus {
public:
  enum State : uint8_t { IDLE, WAITING, DONE, NO_REPLY, SEND_FAILED };

  void begin(LiveTrackStore* live) { _live = live; instance() = this; }

  void ask(const uint8_t* pub_key) {
    if (_state == WAITING && about(pub_key)) return;   // once is enough
    memcpy(_key, pub_key, sizeof(_key));
    _stats_len = _lpp_len = 0;
    ContactInfo* c = the_mesh.lookupContactByPubKey(_key, PUB_KEY_SIZE);
    _server = c && (c->type == ADV_TYPE_REPEATER || c->type == ADV_TYPE_ROOM);
    send(_server ? REQ_TYPE_GET_STATUS : REQ_TYPE_GET_TELEMETRY_DATA);
  }

  void loop() {
    if (_next_telemetry) {   // not from the answer's own callback: a packet sent deep in a received one's stack
      _next_telemetry = false;
      send(REQ_TYPE_GET_TELEMETRY_DATA);
    } else if (_state == WAITING && millis() - _sent_ms > _timeout_ms) {
      set(hasAnswer() ? DONE : NO_REPLY);
    }
  }
#if FEAT_KID_MODE
  void resetState() { _state = IDLE; _next_telemetry = false; }
#endif

  // Of this node: another's isn't shown for it.
  bool    about(const uint8_t* pub_key) const { return _state != IDLE && memcmp(_key, pub_key, sizeof(_key)) == 0; }
  State   state() const { return _state; }
  uint8_t seq() const   { return _seq; }        // moves with each change
  bool    hasAnswer() const { return _stats_len || _lpp_len; }
  uint32_t ageSecs() const { return (millis() - _heard_ms) / 1000; }
  bool    server() const { return _server; }    // a repeater or a room: answers those logged in to it

  // The answer's i-th line; false past the last.
  bool row(int i, const telemetry::Style& st, bool imperial, char* label, int label_n, char* value, int value_n) const {
    if (_stats_len) {
      const char* what = nullptr;
      switch (i) {
        case 0: what = TR("Battery"); snprintf(value, value_n, "%.2f V", u16(0) / 1000.0f); break;
        case 1: what = TR("Uptime"); fmtUptime(value, value_n, u32(20)); break;
        case 2: what = TR("Noise floor"); snprintf(value, value_n, "%d dBm", (int16_t)u16(4)); break;
        case 3: what = TR("Last heard"); snprintf(value, value_n, "%d dBm, %.1f dB", (int16_t)u16(6), (int16_t)u16(42) / 4.0f); break;
        case 4: what = TR("Packets in"); snprintf(value, value_n, "%lu", (unsigned long)u32(8)); break;
        case 5: what = TR("Packets out"); snprintf(value, value_n, "%lu", (unsigned long)u32(12)); break;
        case 6: what = TR("On the air"); snprintf(value, value_n, "%.1f%%", u32(20) ? 100.0f * u32(16) / u32(20) : 0.0f); break;
      }
      if (what) { textfit::copy(label, label_n, what); return true; }
      i -= 7;
    }
    LPPReader r(_lpp, _lpp_len);
    uint8_t ch, type;
    while (r.readHeader(ch, type)) {
      const bool battery = type == LPP_VOLTAGE && ch == TELEM_CHANNEL_SELF;
      const char* what = battery ? TR("Battery") : typeName(type);
      if (!what || (battery && _stats_len)) { r.skipData(type); continue; }
      if (i--) { r.skipData(type); continue; }
      telemetry::lppText(r, type, imperial, st, value, value_n);
      if (ch == TELEM_CHANNEL_SELF) textfit::copy(label, label_n, what);
      else textfit::fmt(label, label_n, "%s %u", what, ch);
      return true;
    }
    return false;
  }

private:
  static const char* typeName(uint8_t type) {
    const char* t = telemetry::typeName(type);
    return t ? i18n::tr(t) : nullptr;
  }
  static const int STATS_MIN = 44;   // up to the last SNR; a room's and a repeater's are the same that far

  LiveTrackStore* _live = nullptr;
  uint8_t  _key[PUB_KEY_SIZE] = {};
  State    _state = IDLE;
  uint8_t  _asked = 0;               // REQ_TYPE_* on its way
  bool     _server = false, _next_telemetry = false;
  uint8_t  _seq = 0;
  uint32_t _sent_ms = 0, _timeout_ms = 0, _heard_ms = 0;
  uint8_t  _stats[STATS_MIN];        // RepeaterStats (examples/simple_repeater), as sent
  uint8_t  _stats_len = 0;
  static const int LPP_MAX = MAX_PACKET_PAYLOAD - 4;
  uint8_t  _lpp[LPP_MAX + 9];        // zeroes after it: the reader takes a value cut short whole, a position's 9 bytes at most
  uint8_t  _lpp_len = 0;

  uint16_t u16(int at) const { uint16_t v; memcpy(&v, &_stats[at], 2); return v; }
  uint32_t u32(int at) const { uint32_t v; memcpy(&v, &_stats[at], 4); return v; }

  static void fmtUptime(char* out, int n, uint32_t s) {
    const unsigned d = s / 86400, h = s / 3600 % 24, m = s / 60 % 60;
    if (d)      snprintf(out, n, "%ud %uh", d, h);
    else if (h) snprintf(out, n, "%uh %um", h, m);
    else        snprintf(out, n, "%um", m);
  }

  void set(State s) { _state = s; _seq++; }

  void send(uint8_t req) {
    uint32_t est = 0;
    _asked = req;
    _next_telemetry = false;
    if (!the_mesh.sendUiRequest(_key, req, onAnswer, &est)) { set(hasAnswer() ? DONE : SEND_FAILED); return; }
    _sent_ms = millis();
    _timeout_ms = est + 2000;   // the node's own delay, and an answer longer than the question
    set(WAITING);
  }

  // An answer after the time was up counts as well.
  void take(const uint8_t* data, uint8_t len) {
    _heard_ms = millis();
    if (_asked == REQ_TYPE_GET_STATUS) {
      if (len < STATS_MIN) { set(NO_REPLY); return; }
      memcpy(_stats, data, STATS_MIN);
      _stats_len = STATS_MIN;
      _next_telemetry = true;
      set(WAITING);
      _sent_ms = millis();
      return;
    }
    _lpp_len = len < LPP_MAX ? len : LPP_MAX;
    memset(_lpp, 0, sizeof(_lpp));
    memcpy(_lpp, data, _lpp_len);
    LPPReader r(_lpp, _lpp_len);
    uint8_t ch, type;
    while (r.readHeader(ch, type)) {
      float lat, lon, alt;
      if (type != LPP_GPS) { r.skipData(type); continue; }
      if (!r.readGPS(lat, lon, alt) || fabsf(lat) > 90 || fabsf(lon) > 180) break;
      const ContactInfo* c = the_mesh.lookupContactByPubKey(_key, PUB_KEY_SIZE);
      if (_live && c && (lat != 0 || lon != 0))
        _live->update(_key, c->name, (int32_t)lroundf(lat * 1e6f), (int32_t)lroundf(lon * 1e6f), rtc_clock.getCurrentTime(), true);
      break;
    }
    set(DONE);
  }

  static void onAnswer(const uint8_t* data, uint8_t len) { if (instance()) instance()->take(data, len); }
  static NodeStatus*& instance() { static NodeStatus* p = nullptr; return p; }
};
