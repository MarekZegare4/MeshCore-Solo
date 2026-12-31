#pragma once
#include "../Features.h"
// Ping engine: one on-device ping in flight at a time (MyMesh::sendPing), its
// result (RTT + SNR both ways) kept after the in-flight slot is released so the
// view can keep showing it. The reply arrives through MyMesh's ping callback,
// which is a plain function pointer -- routed here via a single static instance.
//
// The view gives up after timeoutMs() (from the airtime, so it scales with
// the spreading factor) and calls clear(). A view that went away without it
// doesn't hold the engine: a start well past the timeout takes the slot over.

class PingEngine {
public:
  enum StartResult : uint8_t { STARTED = 0, BUSY, SEND_FAILED };

  void begin(NodePrefs* prefs) { _prefs = prefs; instance() = this; }

  StartResult start(const uint8_t* pub_key) {
    if (!pub_key || !takeSlot()) return BUSY;

    _active = true;
    _tag = 0;
    _snr_out_x4 = 0;
    _snr_back_x4 = 0;
    _rtt_ms = 0;
    _n_hops = 0;

    // Always install the callback before sending so the response cannot race it.
    the_mesh.setPingCallback(onPingResult);
    // The trace's hash width follows the path hash mode; a trace has no 3-byte
    // width, so mode 2 pings with 4 bytes of the key.
    uint8_t mode = _prefs ? _prefs->path_hash_mode : 0;
    _timeout_ms = 3000;
    _tag = the_mesh.sendPing(pub_key, mode >= 2 ? 4 : mode + 1, &_timeout_ms);
    if (_tag == 0) {
      clear();
      return SEND_FAILED;
    }
    return STARTED;
  }

  // A trace over an explicit route (ui-core/PathEditor.h): `hops` hashes of
  // `width` (1, 2 or 4) bytes. The reply carries the SNR at every hop, kept
  // after the slot is released (hopCount() / hopSnrX4()).
  StartResult startTrace(const uint8_t* path, uint8_t hops, uint8_t width) {
    if (!path || !takeSlot()) return BUSY;
    _active = true;
    _tag = 0;
    _snr_out_x4 = _snr_back_x4 = 0;
    _rtt_ms = 0;
    _n_hops = 0;
    the_mesh.setPingCallback(onPingResult);
    _timeout_ms = 3000;
    _tag = the_mesh.sendTrace(path, hops, width, &_timeout_ms);
    if (_tag == 0) {
      clear();
      return SEND_FAILED;
    }
    return STARTED;
  }

  uint8_t hopCount() const { return _n_hops; }
  int16_t hopSnrX4(int i) const { return i >= 0 && i < _n_hops ? _hop_snr_x4[i] : 0; }

  // Release the in-flight slot (result values are kept).
  void clear() {
    if (_tag != 0) the_mesh.clearPingResult(_tag);
    _active = false;
    _tag = 0;
  }
#if FEAT_KID_MODE
  void resetState() { _active = false; _tag = 0; }
#endif

  bool isActive() const { return _active; }
  uint32_t timeoutMs() const { return _timeout_ms; }
  void getResult(int16_t& snr_out_x4, int16_t& snr_back_x4, uint32_t& rtt_ms) const {
    snr_out_x4 = _snr_out_x4;
    snr_back_x4 = _snr_back_x4;
    rtt_ms = _rtt_ms;
  }

private:
  // Free, or held by a ping / trace long past its timeout (its view left
  // without clear()): released and taken.
  bool takeSlot() {
    if (_active && millis() - _started_ms < _timeout_ms + 2000) return false;
    if (_active) clear();
    _started_ms = millis();
    return true;
  }

  void handleResult(uint32_t tag, int16_t snr_out_x4, int16_t snr_back_x4, uint32_t rtt_ms) {
    if (_active && _tag == tag) {
      _snr_out_x4 = snr_out_x4;
      _snr_back_x4 = snr_back_x4;
      _rtt_ms = rtt_ms;
      // Called before the mesh frees the slot: the per-hop SNRs are still there.
      const MyMesh::PingResult* r = the_mesh.getPingResult(tag);
      _n_hops = r ? r->n_snr : 0;
      for (int i = 0; i < _n_hops; i++) _hop_snr_x4[i] = (int16_t)r->snrs_x4[i];
      // Release the in-flight slot immediately; the view keeps the result values.
      clear();
    }
  }

  static void onPingResult(uint32_t tag, int16_t snr_out_x4, int16_t snr_back_x4, uint32_t rtt_ms) {
    if (instance()) instance()->handleResult(tag, snr_out_x4, snr_back_x4, rtt_ms);
  }

  static PingEngine*& instance() { static PingEngine* p = nullptr; return p; }

  NodePrefs* _prefs = nullptr;
  bool     _active = false;
  uint32_t _tag = 0;
  int16_t  _snr_out_x4 = 0;
  int16_t  _snr_back_x4 = 0;
  uint32_t _rtt_ms = 0;
  uint32_t _timeout_ms = 3000;
  uint32_t _started_ms = 0;
  uint8_t  _n_hops = 0;
  int16_t  _hop_snr_x4[TRACE_SNR_MAX];
};
