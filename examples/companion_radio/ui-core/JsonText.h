#pragma once
// JSON for a backup file (the configurator's, ui-core/BackupFile.h): a writer
// to any sink and a reader that walks the text where it lies, nothing copied
// or allocated. Enough JSON for files that tools write: objects, arrays,
// strings (\uXXXX and surrogate pairs to UTF-8), numbers, true / false / null.
//
//   jsonw::Writer w(put, ctx);   put(ctx, bytes, n) gets the text in pieces
//   w.obj(); w.key("name"); w.str("x"); w.end(); ...   commas come by themselves
//
//   jsonr::Value v = jsonr::parse(text, len);   v.ok(): a value was there
//   v["key"], v.at(i), for (jsonr::Iter it(v); it.next(); ) it.key / it.value
//   v.str(buf, n), v.num(), v.i32(), v.boolean()
//
// Pure; test/test_firmware_backup checks it.

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace jsonw {

using Put = void (*)(void* ctx, const char* s, size_t n);

class Writer {
public:
  Writer(Put put, void* ctx) : _put(put), _ctx(ctx) { }

  void obj()   { value(); out("{", 1); push(true); }
  void arr()   { value(); out("[", 1); push(false); }
  void end() {
    if (_depth == 0) return;
    --_depth;
    out(_depth < DEPTH && _obj_stack[_depth] ? "}" : "]", 1);
  }
  void key(const char* k) {
    comma();
    quoted(k, strlen(k));
    out(":", 1);
    _after_key = true;
  }
  void str(const char* s)            { str(s, strlen(s)); }
  void str(const char* s, size_t n)  { value(); quoted(s, n); }
  void raw(const char* number)       { value(); out(number, strlen(number)); }   // a number as text
  void num(long v)                   { char b[24]; snprintf(b, sizeof(b), "%ld", v); raw(b); }
  void boolean(bool v)               { raw(v ? "true" : "false"); }
  void hex(const uint8_t* p, size_t n) {
    value();
    static const char H[] = "0123456789abcdef";
    char b[2];
    out("\"", 1);
    for (size_t i = 0; i < n; i++) { b[0] = H[p[i] >> 4]; b[1] = H[p[i] & 15]; out(b, 2); }
    out("\"", 1);
  }

private:
  static const int DEPTH = 16;
  Put _put;
  void* _ctx;
  bool _obj_stack[DEPTH];
  bool _first[DEPTH];
  int _depth = 0;
  bool _after_key = false;

  void out(const char* s, size_t n) { _put(_ctx, s, n); }
  void push(bool is_obj) {
    if (_depth < DEPTH) { _obj_stack[_depth] = is_obj; _first[_depth] = true; }
    _depth++;
  }
  void comma() {
    if (_depth == 0 || _depth > DEPTH) return;
    if (!_first[_depth - 1]) out(",", 1);
    _first[_depth - 1] = false;
  }
  void value() {
    if (_after_key) { _after_key = false; return; }
    comma();
  }
  void quoted(const char* s, size_t n) {
    out("\"", 1);
    size_t from = 0;
    for (size_t i = 0; i < n; i++) {
      const unsigned char c = (unsigned char)s[i];
      if (c >= 0x20 && c != '"' && c != '\\') continue;
      if (i > from) out(s + from, i - from);
      char e[8];
      if (c == '"') out("\\\"", 2);
      else if (c == '\\') out("\\\\", 2);
      else if (c == '\n') out("\\n", 2);
      else if (c == '\r') out("\\r", 2);
      else if (c == '\t') out("\\t", 2);
      else { snprintf(e, sizeof(e), "\\u%04x", c); out(e, 6); }
      from = i + 1;
    }
    if (n > from) out(s + from, n - from);
    out("\"", 1);
  }
};

}  // namespace jsonw

namespace jsonr {

enum Kind : uint8_t { NONE, OBJECT, ARRAY, STRING, NUMBER, TRUE_, FALSE_, NUL };

inline const char* ws(const char* p, const char* e) {
  while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
  return p;
}

// Past one value from p (whitespace first skipped); nullptr if it isn't one.
inline const char* skip(const char* p, const char* e, int depth = 0) {
  p = ws(p, e);
  if (p >= e || depth > 32) return nullptr;
  const char c = *p;
  if (c == '"') {
    for (p++; p < e; p++) {
      if (*p == '\\') { if (++p >= e) return nullptr; continue; }
      if (*p == '"') return p + 1;
    }
    return nullptr;
  }
  if (c == '{' || c == '[') {
    const char close = c == '{' ? '}' : ']';
    p = ws(p + 1, e);
    if (p < e && *p == close) return p + 1;
    while (p < e) {
      if (c == '{') {
        p = ws(p, e);
        if (p >= e || *p != '"') return nullptr;
        p = skip(p, e, depth + 1);   // the key
        if (!p) return nullptr;
        p = ws(p, e);
        if (p >= e || *p != ':') return nullptr;
        p++;
      }
      p = skip(p, e, depth + 1);
      if (!p) return nullptr;
      p = ws(p, e);
      if (p >= e) return nullptr;
      if (*p == close) return p + 1;
      if (*p != ',') return nullptr;
      p++;
    }
    return nullptr;
  }
  if (c == '-' || (c >= '0' && c <= '9')) {
    p++;
    while (p < e && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) p++;
    return p;
  }
  if (e - p >= 4 && !memcmp(p, "true", 4)) return p + 4;
  if (e - p >= 5 && !memcmp(p, "false", 5)) return p + 5;
  if (e - p >= 4 && !memcmp(p, "null", 4)) return p + 4;
  return nullptr;
}

inline void putUtf8(uint32_t cp, char* out, size_t cap, size_t& o) {
  char b[4];
  int n;
  if (cp < 0x80) { b[0] = (char)cp; n = 1; }
  else if (cp < 0x800) { b[0] = (char)(0xC0 | cp >> 6); b[1] = (char)(0x80 | (cp & 63)); n = 2; }
  else if (cp < 0x10000) { b[0] = (char)(0xE0 | cp >> 12); b[1] = (char)(0x80 | (cp >> 6 & 63)); b[2] = (char)(0x80 | (cp & 63)); n = 3; }
  else { b[0] = (char)(0xF0 | cp >> 18); b[1] = (char)(0x80 | (cp >> 12 & 63)); b[2] = (char)(0x80 | (cp >> 6 & 63)); b[3] = (char)(0x80 | (cp & 63)); n = 4; }
  for (int i = 0; i < n; i++) { if (o + 1 < cap) out[o] = b[i]; o++; }
}

inline int hex4(const char* p, const char* e) {
  if (e - p < 4) return -1;
  int v = 0;
  for (int i = 0; i < 4; i++) {
    const char c = p[i];
    v <<= 4;
    if (c >= '0' && c <= '9') v |= c - '0';
    else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
    else return -1;
  }
  return v;
}

inline bool isValidJsonNum(const char* p, size_t n) {
  if (!p || !n) return false;
  size_t i = 0;
  if (p[i] == '-') { if (++i >= n) return false; }
  if (p[i] == '0') {
    i++;
  } else if (p[i] >= '1' && p[i] <= '9') {
    while (i < n && p[i] >= '0' && p[i] <= '9') i++;
  } else {
    return false;
  }
  if (i < n && p[i] == '.') {
    i++;
    if (i >= n || p[i] < '0' || p[i] > '9') return false;
    while (i < n && p[i] >= '0' && p[i] <= '9') i++;
  }
  if (i < n && (p[i] == 'e' || p[i] == 'E')) {
    i++;
    if (i < n && (p[i] == '+' || p[i] == '-')) i++;
    if (i >= n || p[i] < '0' || p[i] > '9') return false;
    while (i < n && p[i] >= '0' && p[i] <= '9') i++;
  }
  return i == n;
}

class Iter;

class Value {
public:
  Value() { }
  Value(const char* p, const char* e) : _p(p), _e(e) { }

  bool ok() const { return _p && _p < _e; }
  Kind kind() const {
    if (!ok()) return NONE;
    switch (*_p) {
      case '{': return OBJECT;
      case '[': return ARRAY;
      case '"': return STRING;
      case 't': return TRUE_;
      case 'f': return FALSE_;
      case 'n': return NUL;
      default:  return NUMBER;
    }
  }
  bool isObject() const { return kind() == OBJECT; }
  bool isArray() const  { return kind() == ARRAY; }
  bool isString() const { return kind() == STRING; }
  bool isNumber() const { return kind() == NUMBER; }

  // The member named k (an object's), or a value that isn't ok().
  inline Value operator[](const char* k) const;
  // An array's i-th, or not ok().
  inline Value at(int i) const;
  inline int size() const;   // an array's or object's count

  // The text where it lies: a number's, or a string's still escaped (quotes
  // left off). For a number put back as it came.
  const char* text() const { return _p; }
  size_t textLen() const {
    const char* q = skip(_p, _e);
    if (!q) return 0;
    return kind() == STRING ? (size_t)(q - _p - 2) : (size_t)(q - _p);
  }
  const char* stringStart() const { return kind() == STRING ? _p + 1 : _p; }

  // A string unescaped to UTF-8 into out (NUL-terminated, cut to cap - 1).
  // Its full length; -1 if not a string.
  long str(char* out, size_t cap) const { return strImpl(out, cap, false); }
  // Like str(), but also returns -1 if the JSON string contains an embedded NUL (\u0000).
  long strClean(char* out, size_t cap) const { return strImpl(out, cap, true); }
  double num(double fallback = 0) const {
    if (kind() != NUMBER) return fallback;
    char b[64];
    const size_t n = textLen();
    if (n == 0 || n >= sizeof(b) || !isValidJsonNum(_p, n)) return fallback;
    memcpy(b, _p, n);
    b[n] = '\0';
    char* end = nullptr;
    const double v = strtod(b, &end);
    return (end == b || *end || !isfinite(v)) ? fallback : v;
  }
  bool isFiniteNumber() const {
    return kind() == NUMBER && isfinite(num(NAN));
  }
  long i32(long fallback = 0) const {
    if (kind() != NUMBER) return fallback;
    const double d = num(NAN);
    if (!isfinite(d)) return fallback;
    if (d >= 2147483647.0) return 2147483647L;
    if (d <= -2147483647.0) return -2147483647L;
    return d >= 0 ? (long)(d + 0.5) : -(long)(-d + 0.5);
  }
  uint32_t u32(uint32_t fallback = 0) const {
    if (kind() != NUMBER) return fallback;
    const double d = num(NAN);
    if (!isfinite(d)) return fallback;
    if (d <= 0.0) return 0;
    if (d >= 4294967295.0) return 0xFFFFFFFFUL;
    return (uint32_t)(d + 0.5);
  }
  // Exact signed 32-bit RFC-8259 integer token only (no leading zeros, decimals, exponents, or overflow).
  bool tryExactInt(long& out) const {
    if (kind() != NUMBER) return false;
    const char* p = _p;
    const char* end = _p + textLen();
    bool neg = false;
    if (p < end && *p == '-') { neg = true; p++; }
    if (p >= end || *p < '0' || *p > '9') return false;
    if (*p == '0' && p + 1 < end) return false;
    uint32_t acc = 0;
    const uint32_t limit = neg ? 2147483648UL : 2147483647UL;
    while (p < end) {
      if (*p < '0' || *p > '9') return false;
      const uint32_t d = (uint32_t)(*p++ - '0');
      if (acc > (limit - d) / 10) return false;
      acc = acc * 10 + d;
    }
    out = neg ? (acc == 2147483648UL ? (-2147483647L - 1L) : -(long)acc) : (long)acc;
    return true;
  }
  long exactInt(long fallback = 0) const {
    long v = fallback;
    return tryExactInt(v) ? v : fallback;
  }
  // Exact unsigned 32-bit RFC-8259 integer token only (0..4294967295, no sign/leading zeros/decimals/exponents).
  bool tryExactU32(uint32_t& out) const {
    if (kind() != NUMBER) return false;
    const char* p = _p;
    const char* end = _p + textLen();
    if (p >= end || *p < '0' || *p > '9') return false;
    if (*p == '0' && p + 1 < end) return false;
    uint32_t acc = 0;
    while (p < end) {
      if (*p < '0' || *p > '9') return false;
      const uint32_t d = (uint32_t)(*p++ - '0');
      if (acc > (0xFFFFFFFFUL - d) / 10UL) return false;
      acc = acc * 10UL + d;
    }
    out = acc;
    return true;
  }
  bool boolean() const { return kind() == TRUE_; }

private:
  friend class Iter;
  long strImpl(char* out, size_t cap, bool reject_nul) const {
    if (cap) out[0] = '\0';
    if (kind() != STRING) return -1;
    const char* p = _p + 1;
    size_t o = 0;
    while (p < _e && *p != '"') {
      if (*p != '\\') {
        if (reject_nul && *p == '\0') { if (cap) out[0] = '\0'; return -1; }
        if (o + 1 < cap) out[o] = *p;
        o++; p++;
        continue;
      }
      if (++p >= _e) {
        if (reject_nul) { if (cap) out[0] = '\0'; return -1; }
        break;
      }
      const char c = *p++;
      if (reject_nul && c == '\0') { if (cap) out[0] = '\0'; return -1; }
      switch (c) {
        case 'n': putUtf8('\n', out, cap, o); break;
        case 'r': putUtf8('\r', out, cap, o); break;
        case 't': putUtf8('\t', out, cap, o); break;
        case 'b': putUtf8('\b', out, cap, o); break;
        case 'f': putUtf8('\f', out, cap, o); break;
        case 'u': {
          int cp = hex4(p, _e);
          if (cp < 0) {
            if (reject_nul) { if (cap) out[0] = '\0'; return -1; }
            break;
          }
          p += 4;
          if (cp == 0 && reject_nul) { if (cap) out[0] = '\0'; return -1; }
          if (cp >= 0xD800 && cp < 0xDC00 && _e - p >= 6 && p[0] == '\\' && p[1] == 'u') {
            const int lo = hex4(p + 2, _e);
            if (lo >= 0xDC00 && lo < 0xE000) {
              putUtf8(0x10000 + (((uint32_t)cp - 0xD800) << 10) + ((uint32_t)lo - 0xDC00), out, cap, o);
              p += 6;
              break;
            }
          }
          if (reject_nul && cp >= 0xD800 && cp <= 0xDFFF) { if (cap) out[0] = '\0'; return -1; }
          putUtf8((uint32_t)cp, out, cap, o);
          break;
        }
        default: putUtf8((unsigned char)c, out, cap, o); break;   // \" \\ \/
      }
    }
    if (reject_nul && (p >= _e || *p != '"')) { if (cap) out[0] = '\0'; return -1; }
    if (cap) out[o < cap ? o : cap - 1] = '\0';
    return (long)o;
  }
  const char* _p = nullptr;
  const char* _e = nullptr;
};

// Each member of an object (key, value) or element of an array (value).
class Iter {
public:
  explicit Iter(const Value& v) : _e(v._e) {
    const Kind k = v.kind();
    if (k != OBJECT && k != ARRAY) { _p = nullptr; return; }
    _obj = k == OBJECT;
    _p = ws(v._p + 1, _e);
    if (_p < _e && *_p == (_obj ? '}' : ']')) _p = nullptr;
  }
  bool next() {
    if (!_p) return false;
    if (_obj) {
      const char* k = ws(_p, _e);
      const char* q = skip(k, _e);
      if (!q || *k != '"') { _p = nullptr; return false; }
      key = Value(k, _e);
      q = ws(q, _e);
      if (q >= _e || *q != ':') { _p = nullptr; return false; }
      _p = q + 1;
    }
    const char* v = ws(_p, _e);
    const char* q = skip(v, _e);
    if (!q) { _p = nullptr; return false; }
    value = Value(v, _e);
    q = ws(q, _e);
    if (q < _e && *q == ',') _p = q + 1;
    else _p = nullptr;   // the close (or a fault): this was the last
    return true;
  }
  // Is the key k (ASCII keys, as backups have)?
  bool keyIs(const char* k) const {
    const size_t n = strlen(k);
    return key.ok() && key.textLen() == n && !memcmp(key.stringStart(), k, n);
  }
  Value key, value;

private:
  const char* _p;
  const char* _e;
  bool _obj = false;
};

inline Value Value::operator[](const char* k) const {
  if (kind() != OBJECT) return Value();
  for (Iter it(*this); it.next(); )
    if (it.keyIs(k)) return it.value;
  return Value();
}

inline Value Value::at(int i) const {
  if (kind() != ARRAY) return Value();
  int n = 0;
  for (Iter it(*this); it.next(); n++)
    if (n == i) return it.value;
  return Value();
}

inline int Value::size() const {
  int n = 0;
  for (Iter it(*this); it.next(); ) n++;
  return n;
}

// The whole text as one value (a file's).
inline Value parse(const char* text, size_t len) {
  const char* e = text + len;
  const char* p = ws(text, e);
  if (!skip(p, e)) return Value();
  return Value(p, e);
}

// A server's answer read without walking it all: the first "key":"value" at or
// after `from`, its escapes as they lie. False when absent or longer than out.
inline bool findStr(const char* from, const char* key, char* out, size_t n) {
  char pat[40];
  snprintf(pat, sizeof(pat), "\"%s\":\"", key);
  const char* p = strstr(from, pat);
  if (!p) return false;
  p += strlen(pat);
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < n) out[i++] = *p++;
  out[i] = '\0';
  return *p == '"';
}

}  // namespace jsonr
