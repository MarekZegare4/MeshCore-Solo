#pragma once
// Language packs for the native firmware tests (Harness.h): a pack made here
// as tools/i18n.py makes one (i18n/LangPack.h has the layout), put on the
// device as the configurator does (CMD_LANG: begin, its bytes in frames, end).

#include "Harness.h"
#include "../../examples/companion_radio/i18n/LangPack.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace fw {

static const uint8_t CMD_LANG = 0x7C;
enum { L_INFO, L_BEGIN, L_DATA, L_END, L_DELETE, L_ABORT };

// English -> its translation; a plural's forms joined by '\0' (std::string keeps them).
using Rows = std::vector<std::pair<std::string, std::string>>;

inline Frame makePack(uint8_t id, const char* code, const char* name, uint8_t plural, const Rows& rows, uint32_t made = 1764720000) {
  std::vector<std::pair<uint32_t, std::string>> r;
  for (const auto& e : rows) r.push_back({ i18n::fnv1aRt(e.first.c_str()), e.second + std::string(1, '\0') });
  std::sort(r.begin(), r.end());
  std::string text;
  std::vector<uint32_t> offs;
  for (const auto& e : r) { offs.push_back((uint32_t)text.size()); text += e.second; }
  const uint32_t count = (uint32_t)r.size(), size = i18n::pack::HEADER + 8 * count + (uint32_t)text.size();
  Frame p(size, 0);
  memcpy(&p[0], "SLNG", 4);
  i18n::pack::wr32(&p[8], size);
  p[12] = 1; p[13] = id; p[14] = plural;
  i18n::pack::wr32(&p[16], count);
  i18n::pack::wr32(&p[20], made);
  strncpy((char*)&p[24], code, 7);
  strncpy((char*)&p[32], name, 31);
  for (uint32_t i = 0; i < count; i++) {
    i18n::pack::wr32(&p[64 + 4 * i], r[i].first);
    i18n::pack::wr32(&p[64 + 4 * count + 4 * i], offs[i]);
  }
  memcpy(&p[64 + 8 * count], text.data(), text.size());
  i18n::pack::wr32(&p[4], i18n::pack::crc32(&p[8], size - 8));
  return p;
}

inline Frame u32frame(uint8_t sub, uint32_t v) {
  return { CMD_LANG, sub, (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
}

// The pack sent as the configurator sends it: END's reply (RESP_CODE_LANG,
// END, id), or the frame that failed.
inline Frame sendPack(const Frame& pack, int per_frame = 168) {
  Frame r = ask(u32frame(L_BEGIN, (uint32_t)pack.size()));
  if (r.size() < 2 || r[0] != CMD_LANG) return r;
  for (size_t at = 0; at < pack.size(); at += per_frame) {
    Frame d = u32frame(L_DATA, (uint32_t)at);
    const size_t n = std::min(pack.size() - at, (size_t)per_frame);
    d.insert(d.end(), pack.begin() + at, pack.begin() + at + n);
    r = ask(d);
    if (r.empty() || r[0] != RESP_OK) return r;
  }
  return ask({ CMD_LANG, L_END });
}

// A plural's forms, as a row's translation.
inline std::string forms(std::initializer_list<const char*> f) {
  std::string s;
  for (const char* x : f) { if (!s.empty() || x != *f.begin()) s += '\0'; s += x; }
  return s;
}

// The test pack: a few Polish texts, as id 1 (languages.txt's pl).
inline Frame polish() {
  return makePack(1, "pl", "Polski", i18n::PL_SLAVIC,
                  { { "Sound", "D\xC5\xBAwi\xC4\x99k" },
                    { "%ld hop", forms({ "%ld przeskok", "%ld przeskoki", "%ld przeskok\xC3\xB3w" }) },
                    { "Never", "Nigdy" } });
}

}  // namespace fw
