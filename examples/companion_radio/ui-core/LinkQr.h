#pragma once
// QR codes of links the phone app scans (docs/qr_codes.md): your own contact,
//   meshcore://contact/add?name=<name>&public_key=<hex>&type=1
// and a channel with its key, so someone else can join it,
//   meshcore://channel/add?name=<name>&secret=<hex>
// Made when shown (a name can change); both frontends draw them, one at a time.

#include "QrCodeGen.h"

namespace linkqr {

// Version 10 (57 modules) holds the longest link, low error correction; a
// short name gives a smaller code.
static const int MAX_VERSION = 10;

struct Code {
  uint8_t buf[qrcodegen_BUFFER_LEN_FOR_VERSION(MAX_VERSION)];
  int n = 0;   // modules a side, 0: none
  bool dark(int x, int y) const { return qrcodegen_getModule(buf, x, y); }
};
#ifndef PSRAM_BSS
#define PSRAM_BSS
#endif
static PSRAM_BSS Code s_code;   // the one on screen

static const char DIGITS[] = "0123456789abcdef";

// A name percent-encoded, at out + o; the new end.
inline size_t putName(char* out, size_t n, size_t o, const char* name) {
  for (const char* p = name; *p && o + 4 < n; p++) {
    unsigned char ch = (unsigned char)*p;
    if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') out[o++] = ch;
    else { out[o++] = '%'; out[o++] = DIGITS[ch >> 4]; out[o++] = DIGITS[ch & 15]; }
  }
  return o;
}
inline size_t putHex(char* out, size_t n, size_t o, const uint8_t* b, int len) {
  for (int i = 0; i < len && o + 3 < n; i++) { out[o++] = DIGITS[b[i] >> 4]; out[o++] = DIGITS[b[i] & 15]; }
  return o;
}

static const size_t LINK_BUF = 224;
inline void contactLink(char* out, size_t n) {
  size_t o = putName(out, n, snprintf(out, n, "meshcore://contact/add?name="), the_mesh.getNodeName());
  o += snprintf(out + o, n - o, "&public_key=");
  o = putHex(out, n, o, the_mesh.self_id.pub_key, PUB_KEY_SIZE);
  snprintf(out + o, n - o, "&type=%d", ADV_TYPE_CHAT);
}
// False with no such channel.
inline bool channelLink(int idx, char* out, size_t n) {
  ChannelDetails ch;
  if (!the_mesh.getChannel(idx, ch) || !ch.name[0]) return false;
  size_t o = putName(out, n, snprintf(out, n, "meshcore://channel/add?name="), ch.name);
  o += snprintf(out + o, n - o, "&secret=");
  out[putHex(out, n, o, ch.channel.secret, 16)] = '\0';
  return true;
}

inline bool encode(const char* text) {
  uint8_t tmp[sizeof(s_code.buf)];
  bool ok = qrcodegen_encodeText(text, tmp, s_code.buf, qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN, MAX_VERSION,
                                 qrcodegen_Mask_AUTO, true);
  s_code.n = ok ? qrcodegen_getSize(s_code.buf) : 0;
  return ok;
}
inline bool contact() {
  char text[LINK_BUF];
  contactLink(text, sizeof(text));
  return encode(text);
}
inline bool channel(int idx) {
  char text[LINK_BUF];
  return channelLink(idx, text, sizeof(text)) && encode(text);
}

}  // namespace linkqr
