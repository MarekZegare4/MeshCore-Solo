#pragma once
// Finding a node by a part of its name (Nodes, the contact lists): any case,
// with or without accents -- "zolw" finds "Żółw", "elka" finds "Ёлка".
//
// Standalone header (no MeshCore / display dependencies).

#include "KeyboardData.h"

namespace namesearch {

static const int TEXT_MAX = 23;   // bytes of a search, as typed

// A letter as it's compared: upper case, an accented one as its base (the
// keyboards' own long-press groups, KeyboardData.h).
static inline uint32_t fold(uint32_t cp) {
  const uint32_t up = kbd::toUpper(cp);
  if (cp < 0x80 || cp == 0xB7) return up;   // · is on L's key, but no letter
  for (int g = 0; g < kbd::LATIN_COUNT; g++)
    for (const uint8_t* v = (const uint8_t*)kbd::LATIN_VARIANTS[g]; *v; )
      if (kbd::toUpper(kbd::decode(v)) == up) return kbd::toUpper((uint8_t)kbd::LATIN_BASES[g]);
  auto in = [up](const kbd::Variant& group) -> uint32_t {
    for (const uint8_t* v = (const uint8_t*)group.variants; *v; )
      if (kbd::toUpper(kbd::decode(v)) == up) {
        const uint8_t* b = (const uint8_t*)group.base;
        return kbd::toUpper(kbd::decode(b));
      }
    return 0;
  };
  for (const kbd::Variant& g : kbd::CYRILLIC_VARIANTS) if (uint32_t b = in(g)) return b;
  for (const kbd::Variant& g : kbd::GREEK_VARIANTS)    if (uint32_t b = in(g)) return b;
  return up;
}

// Is `query` somewhere in `name`? An empty one (or nullptr) is in every name.
static inline bool matches(const char* name, const char* query) {
  if (!query || !query[0]) return true;
  uint32_t q[TEXT_MAX];
  int n = 0;
  for (const uint8_t* p = (const uint8_t*)query; *p && n < TEXT_MAX; ) q[n++] = fold(kbd::decode(p));
  for (const uint8_t* from = (const uint8_t*)name; *from; kbd::decode(from)) {
    const uint8_t* p = from;
    int i = 0;
    while (i < n && *p && fold(kbd::decode(p)) == q[i]) i++;
    if (i == n) return true;
  }
  return false;
}

// Where a name starts for its place in a list: past an emoji, a mark or a space
// before the first letter or digit; all of it when it has none.
static inline const uint8_t* sortStart(const char* name) {
  const uint8_t* p = (const uint8_t*)name;
  while (*p) {
    const uint8_t* at = p;
    const uint32_t cp = kbd::decode(p);
    const bool mark = cp < 0x80 ? !((cp >= '0' && cp <= '9') || ((cp | 0x20) >= 'a' && (cp | 0x20) <= 'z'))
                                : (cp >= 0x2000 && cp < 0x2E80) || (cp >= 0xFE00 && cp < 0xFE10) || cp >= 0x1F000;
    if (!mark) return at;
  }
  return (const uint8_t*)name;
}

// The order of names in a list, as strcmp(): any case, an accented letter by
// its base, and the marks a name starts with don't count.
static inline int compare(const char* a, const char* b) {
  const uint8_t *p = sortStart(a), *q = sortStart(b);
  while (*p && *q) {
    const uint32_t x = kbd::decode(p), y = kbd::decode(q);
    if (x == y) continue;
    const uint32_t u = fold(x), v = fold(y);
    if (u != v) return u < v ? -1 : 1;
  }
  if (*p || *q) return *p ? 1 : -1;
  return strcmp(a, b);
}

// `text` as a search: the spaces around it dropped (a phone-style keyboard
// ends a word with one).
static inline void clean(char* out, size_t n, const char* text) {
  while (*text == ' ') text++;
  strncpy(out, text, n - 1);
  out[n - 1] = '\0';
  for (size_t k = strlen(out); k && out[k - 1] == ' '; ) out[--k] = '\0';
}

}  // namespace namesearch
