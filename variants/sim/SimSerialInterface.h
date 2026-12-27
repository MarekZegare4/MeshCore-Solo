#pragma once

#include <helpers/BaseSerialInterface.h>
#include <string.h>
#ifdef SOLO_TEST_HOOKS
  #include <helpers/ArduinoSerialInterface.h>   // SerialTxStats g_serial_tx (target.cpp): the "usb" hook
#endif

// BaseSerialInterface for the sim build: no companion app ever connects, so
// this reports "not connected" (a test may say one did: connected()).
class SimSerialInterface : public BaseSerialInterface {
public:
  void begin() { }

  void enable() override { }
  void disable() override { }
  bool isEnabled() const override { return true; }    // so MultiSerialInterface polls it (sim_frame_send)
  static bool& connected() { static bool on = false; return on; }
  bool isConnected() const override { return connected(); }
  bool isWriteBusy() const override { return false; }
  // Sim tests (sim_frame_send / sim_frame_recv): one frame in, the replies
  // out, for the commands a client sends over USB (the site's Tools page). No app
  // pushes arrive here unless connected().
  size_t writeFrame(const uint8_t src[], size_t len) override {
#ifdef SOLO_TEST_HOOKS
    g_serial_tx.frames++;
    if (len > MAX_FRAME_SIZE || _out_len + 2 + len > sizeof(_out)) g_serial_tx.cut++;
#endif
    if (len > MAX_FRAME_SIZE || _out_len + 2 + len > sizeof(_out)) return 0;
    _out[_out_len++] = len & 0xFF;
    _out[_out_len++] = len >> 8;
    memcpy(&_out[_out_len], src, len);
    _out_len += len;
    return len;
  }
  size_t checkRecvFrame(uint8_t dest[]) override {
    if (!_in_len) return 0;
    size_t n = _in_len;
    memcpy(dest, _in, n);
    _in_len = 0;
    return n;
  }

  bool   queueIn(const uint8_t* f, size_t len) {
    if (_in_len || len == 0 || len > MAX_FRAME_SIZE) return false;
    memcpy(_in, f, len); _in_len = len; return true;
  }
  // As many whole frames as fit; the rest stays for the next call.
  size_t takeOut(uint8_t* dest, size_t cap) {
    size_t n = 0;
    while (n < _out_len) {
      const size_t f = 2 + (_out[n] | _out[n + 1] << 8);
      if (n + f > cap) break;
      n += f;
    }
    memcpy(dest, _out, n);
    memmove(_out, _out + n, _out_len - n);
    _out_len -= n;
    return n;
  }

private:
  uint8_t _in[MAX_FRAME_SIZE + 1];
  size_t  _in_len = 0;
  // A host that reads everything: room for the longest burst one command
  // writes before the next loop: "optsall" (a frame per settings key, ~30 KB);
  // the L2's screen asked for uncompressed, 150 KB and its frames' heads.
  uint8_t _out[192 * 1024];
  size_t  _out_len = 0;
};
