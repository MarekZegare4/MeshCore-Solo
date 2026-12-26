#pragma once
// Alerts > Until read: a conversation so set has its sound played again and
// again until someone is there: a key or a touch (opening the conversation
// takes one), or the app reading it. Not by its unread count: a message wakes
// the screen, and a conversation left open there draws it, read by nobody.
// Which conversation and when; the sound is the frontend's. In millis, not
// kept across a restart.

class UntilRead {
public:
  static const uint32_t GAP_MS      = 5000;
  static const uint32_t FAST_MS     = 5 * 60000;   // so often this long after the last message,
  static const uint32_t SLOW_GAP_MS = 60000;       // then once a minute, for the battery's sake
  static const uint32_t THERE_MS    = 30000;       // a key this recent: whoever has it open is reading

  // `in_view`: in the conversation on the screen now.
  void arrived(uint32_t now, bool in_view, const uint8_t* dm_key, int channel) {
    if (in_view && _input && now - _input_at < THERE_MS) return;
    _on = _fast = true;
    _since = now;
    _next = now + GAP_MS;
    _ch = (int16_t)channel;
    if (dm_key) memcpy(_key, dm_key, sizeof(_key));
  }
  void stop() { _on = false; }
  // A key or a touch. True when it was on: what plays now can stop too.
  bool input(uint32_t now) {
    const bool was = _on;
    _input = true;
    _input_at = now;
    _on = false;
    return was;
  }
  bool due(uint32_t now) {
    if (_input && now - _input_at >= THERE_MS) _input = false;   // before the difference wraps
    if (!_on || (int32_t)(now - _next) < 0) return false;
    if (_fast && now - _since >= FAST_MS) _fast = false;
    _next = now + (_fast ? GAP_MS : SLOW_GAP_MS);
    return true;
  }
  int channel() const { return _ch; }          // -1: the contact of key()
  const uint8_t* key() const { return _key; }

private:
  bool     _on = false;
  bool     _fast = true;
  bool     _input = false;
  uint8_t  _key[4] = {};
  int16_t  _ch = -1;
  uint32_t _since = 0, _next = 0, _input_at = 0;
};
