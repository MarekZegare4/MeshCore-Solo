#pragma once
#include "../Features.h"
// A repeater's neighbours, asked from this device (Nodes > a repeater > Its
// neighbours; Admin > Routing): the repeaters it hears directly, how well and
// how long ago. Any login on it will do, a guest's too; one that won't tell
// says nothing, as one out of reach.
//
// It answers a page at a time (REQ_TYPE_GET_NEIGHBOURS, some 14 a packet), in
// the order asked for; the next page only when wanted (more()). One repeater
// at a time, kept until the next is asked.
//
// Header-only; include after MyMesh.h (UiCore.h does).

#include "../GeoUtils.h"
#include "../TextFit.h"
#include "ContactControl.h"

class Neighbours {
public:
  enum State : uint8_t { IDLE, WAITING, DONE, NO_REPLY, SEND_FAILED };
  enum Order : uint8_t { STRONGEST, LATEST, ORDERS };
  static const char* const* orderNames() {   // by what
    static const char* const N[ORDERS + 1] = { TRN("Signal"), TRN("Heard"), "" };
    return N;
  }
  static const int MAX = 50;        // as many as a repeater keeps (its MAX_NEIGHBOURS)
  static const int KEY_LEN = 4;     // of each one's key

  struct Entry {
    uint8_t  key[KEY_LEN];
    uint16_t mins;                  // since it was heard, when told; UNKNOWN: its clock was set meanwhile
    int8_t   snr_x4;
  };
  static const uint16_t UNKNOWN = 0xFFFF;

  Neighbours() { instance() = this; }

  void ask(const uint8_t* pub_key) {
    if (_state == WAITING && about(pub_key)) return;   // once is enough
    memcpy(_key, pub_key, sizeof(_key));
    _count = _fetched = _total = 0;
    send();
  }
  // The next page; also after one that never came.
  void more() { if (_state != WAITING && hasMore()) send(); }
  // All here: only put in order. Else asked for again, from the top.
  void setOrder(Order o) {
    if (o == _order) return;
    _order = o;
    if (_state == IDLE) return;
    if (_state == DONE && !hasMore()) { sort(); _seq++; return; }
    _count = _fetched = _total = 0;
    send();
  }

  void loop() { if (_state == WAITING && millis() - _sent_ms > _timeout_ms) set(NO_REPLY); }
#if FEAT_KID_MODE
  void resetState() { _state = IDLE; }
#endif

  bool  about(const uint8_t* pub_key) const { return _state != IDLE && memcmp(_key, pub_key, sizeof(_key)) == 0; }
  State state() const { return _state; }
  Order order() const { return _order; }
  uint8_t seq() const { return _seq; }              // moves with each change
  int   count() const { return _count; }
  bool  hasMore() const { return _fetched < _total && _count < MAX; }
  int   left() const  { return (_total < MAX ? _total : MAX) - _count; }
  const Entry& at(int i) const { return _e[i]; }

  void name(int i, char* out, size_t n) const { contactctl::hopName((KEY_LEN - 1) << 6 | 1, _e[i].key, 0, out, n); }
  // "5m", "3h", "2d"; "?" when it can't be told.
  void age(int i, char* out, size_t n) const {
    if (_e[i].mins == UNKNOWN) { snprintf(out, n, "?"); return; }
    const uint32_t secs = _e[i].mins * 60UL + (millis() - _heard_ms) / 1000;
    if (secs < 60) snprintf(out, n, "<1m");
    else geo::fmtAgeShort(out, (int)n, secs + 1, 1);
  }
  // "14 km  230 SW" from the repeater to it, both being contacts with a
  // position; false when not.
  bool where(int i, float& km, int& deg) const {
    const ContactInfo* a = the_mesh.lookupContactByPubKey(_key, PUB_KEY_SIZE);
    const ContactInfo* b = the_mesh.lookupContactByPubKey(_e[i].key, KEY_LEN);
    if (!a || !b || (!a->gps_lat && !a->gps_lon) || (!b->gps_lat && !b->gps_lon)) return false;
    km = geo::haversineKm(a->gps_lat, a->gps_lon, b->gps_lat, b->gps_lon);
    deg = geo::bearingDeg(a->gps_lat, a->gps_lon, b->gps_lat, b->gps_lon);
    return true;
  }

private:
  static const uint8_t REQ_TYPE_GET_NEIGHBOURS = 0x06;   // examples/simple_repeater
  static const int ENTRY = KEY_LEN + 4 + 1;              // on the air: the key, seconds, SNR

  uint8_t  _key[PUB_KEY_SIZE] = {};
  State    _state = IDLE;
  Order    _order = STRONGEST;
  uint8_t  _seq = 0;
  uint8_t  _count = 0;
  uint16_t _fetched = 0, _total = 0;   // entries told, one twice counted twice; how many it has
  uint32_t _sent_ms = 0, _timeout_ms = 0, _heard_ms = 0;
  Entry    _e[MAX];

  void set(State s) { _state = s; _seq++; }

  void send() {
    uint8_t d[11] = { REQ_TYPE_GET_NEIGHBOURS, 0 /* version */, (uint8_t)(MAX - _count) };
    memcpy(&d[3], &_fetched, 2);
    d[5] = _order == STRONGEST ? 2 : 0;
    d[6] = KEY_LEN;
    the_mesh.getRNG()->random(&d[7], 4);   // no two packets alike
    uint32_t est = 0;
    if (!the_mesh.sendUiRequest(_key, d, sizeof(d), onAnswer, &est)) { set(SEND_FAILED); return; }
    _sent_ms = millis();
    _timeout_ms = est + 2000;
    set(WAITING);
  }

  // An answer after the time was up counts as well.
  void take(const uint8_t* d, uint8_t len) {
    if (len < 4) { set(NO_REPLY); return; }
    uint16_t total, n;
    memcpy(&total, d, 2);
    memcpy(&n, d + 2, 2);
    if (n > (len - 4) / ENTRY) n = (len - 4) / ENTRY;
    if (!_count) _heard_ms = millis();
    const uint32_t since = (millis() - _heard_ms) / 60000;   // ages all count from the first page
    for (int i = 0; i < n && _count < MAX; i++) {
      const uint8_t* p = d + 4 + i * ENTRY;
      if (has(p)) continue;                // moved down a page meanwhile
      Entry& e = _e[_count++];
      uint32_t secs;
      memcpy(e.key, p, KEY_LEN);
      memcpy(&secs, p + KEY_LEN, 4);
      const uint32_t mins = secs / 60;
      e.mins = mins > 60UL * 24 * 40 ? UNKNOWN : (uint16_t)(mins > since ? mins - since : 0);
      e.snr_x4 = (int8_t)p[KEY_LEN + 4];
    }
    _fetched += n;
    _total = n ? total : _fetched;         // none on this page: that was all
    set(DONE);
  }
  bool has(const uint8_t* key) const {
    for (int i = 0; i < _count; i++) if (!memcmp(_e[i].key, key, KEY_LEN)) return true;
    return false;
  }
  void sort() {
    for (int i = 1; i < _count; i++) {     // insertion: few, and ties stay put
      const Entry e = _e[i];
      int j = i;
      for (; j > 0 && (_order == STRONGEST ? e.snr_x4 > _e[j - 1].snr_x4 : e.mins < _e[j - 1].mins); j--) _e[j] = _e[j - 1];
      _e[j] = e;
    }
  }

  static void onAnswer(const uint8_t* data, uint8_t len) { if (instance()) instance()->take(data, len); }
  static Neighbours*& instance() { static Neighbours* p = nullptr; return p; }
};
