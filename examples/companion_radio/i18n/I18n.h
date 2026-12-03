#pragma once
// UI translations (docs/solo/developer/i18n.md).
//
// The English text is the key, as in gettext: TR("Melody 1 saved") returns the
// active language's text for it, or the English itself when the language has
// none (or English is active). The key is the FNV-1a hash of the English, and
// a lookup is one binary search in the active language's sorted hash table --
// English needs no table at all. The hash is worked out at run time, and only
// with a language active: a call costs a few bytes of flash where it is made
// (thousands of them), and nothing more in English.
//
//   TR("text")          translate a literal where it is shown
//   TRC("ctx", "text")  the same with a context, for one English word that
//                       needs different translations (gender, noun vs verb)
//   TRN("text")         only mark a literal for tools/i18n.py: it stays
//                       English (a table entry, a value the CLI also prints);
//                       translate it with tr() where it is drawn
//   TRP("%d hop", "%d hops", n)
//                       the form for the number n (Polish has three: 1 przeskok,
//                       2 przeskoki, 5 przeskoków); English picks by n == 1
//   tr(ptr)             translate a string known only at run time -- one that
//                       was marked with TRN/TRCN somewhere
//
// Text the CLI, the configurator, files or the mesh see stays English: only
// what is drawn on the screen is translated. Code that formats labels for both
// (SettingsSchema's option labellers) runs the CLI's calls inside an
// i18n::English scope.
//
// A language comes as a pack (i18n/LangPack.h): `python3 tools/i18n.py pack`
// makes one from i18n/po/<code>.po, the configurator puts it on the device,
// and it is read where it lies in flash -- no RAM, and its texts stay valid
// for as long as anything shows them. The firmware itself is English only.
// A test build may still have a language built in (-D SOLO_LANG_PL: the
// tables in i18n/I18nTables.gen.h, from `python3 tools/i18n.py compile`).

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace i18n {

// Plural rules: which msgstr[k] goes with a number (gettext's Plural-Forms).
enum PluralRule : uint8_t {
  PL_ONE,     // 2 forms, n == 1 singular: en de nl sv da no it es ...
  PL_ONE01,   // 2 forms, 0 and 1 singular: fr pt-BR
  PL_SLAVIC,  // 3 forms: pl
  PL_EAST,    // 3 forms: ru uk be hr sr
  PL_CZECH,   // 3 forms: cs sk
  PL_NONE,    // 1 form: ja zh ko
};
inline int pluralForm(uint8_t rule, unsigned long n) {
  const unsigned long d = n % 10, h = n % 100;
  const bool few = d >= 2 && d <= 4 && (h < 10 || h >= 20);
  switch (rule) {
    case PL_ONE01:  return n <= 1 ? 0 : 1;
    case PL_SLAVIC: return n == 1 ? 0 : few ? 1 : 2;
    case PL_EAST:   return d == 1 && h != 11 ? 0 : few ? 1 : 2;
    case PL_CZECH:  return n == 1 ? 0 : (n >= 2 && n <= 4) ? 1 : 2;
    case PL_NONE:   return 0;
    default:        return n == 1 ? 0 : 1;
  }
}

struct Lang {
  uint8_t         id;      // NodePrefs::ui_lang (i18n/languages.txt: fixed for good)
  const char*     code;    // "pl"
  const char*     name;    // in the language itself: "Polski"
  uint32_t        count;
  const uint32_t* hashes;  // sorted
  const uint32_t* offsets; // into text
  const char*     text;    // a plural's forms follow one another, each ending in \0
  uint8_t         plural;  // PluralRule
};

// FNV-1a, 32-bit. C++11 constexpr (L1 builds with gnu++11): one return.
constexpr uint32_t fnv1a(const char* s, uint32_t h = 2166136261u) {
  return *s ? fnv1a(s + 1, (h ^ (uint8_t)*s) * 16777619u) : h;
}
static_assert(fnv1a("abc") == 0x1A47E90Bu, "FNV-1a must match tools/i18n.py");
inline uint32_t fnv1aRt(const char* s, uint32_t h = 2166136261u) {
  while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
  return h;
}
// Context and text are hashed as "ctx\x04text" (gettext's separator).
constexpr uint32_t fnv1aCtx(const char* ctx, const char* s) { return fnv1a(s, fnv1a("\x04", fnv1a(ctx))); }

inline const Lang*& activeRef() { static const Lang* a = nullptr; return a; }
inline int& englishDepth() { static int d = 0; return d; }

// The CLI's side of shared code: inside this scope TR() is English.
struct English {
  English() { englishDepth()++; }
  ~English() { englishDepth()--; }
  English(const English&) = delete;
  English& operator=(const English&) = delete;
};

inline const char* find(uint32_t h) {
  const Lang* L = activeRef();
  if (!L || englishDepth() > 0) return nullptr;
  int lo = 0, hi = (int)L->count - 1;
  while (lo <= hi) {
    int mid = (lo + hi) >> 1;
    uint32_t m = L->hashes[mid];
    if (m == h) return L->text + L->offsets[mid];
    if (m < h) lo = mid + 1; else hi = mid - 1;
  }
  return nullptr;
}
inline const char* lookup(uint32_t h, const char* en) {
  const char* t = find(h);
  return t ? t : en;
}
inline const char* plural(uint32_t h, const char* one, const char* many, unsigned long n) {
  const char* t = find(h);
  if (!t) return n == 1 ? one : many;
  for (int k = pluralForm(activeRef()->plural, n); k > 0; k--) t += strlen(t) + 1;
  return t;
}

// A symbol (or any fixed prefix) and a translated text in one buffer, alive to
// the end of the full expression -- for widgets that copy their text:
//   headerButton(hdr, i18n::Join(LV_SYMBOL_PLAY "  ", TR("Play")), ...)
struct Join {
  char b[64];
  Join(const char* prefix, const char* text) { snprintf(b, sizeof(b), "%s%s", prefix, text); }
  operator const char*() const { return b; }
};

// Not inlined: one call, the same few bytes, at each of the thousands of places.
__attribute__((noinline)) inline const char* tr(const char* en) {
  if (!activeRef() || !en || !*en) return en;
  return lookup(fnv1aRt(en), en);
}
__attribute__((noinline)) inline const char* trc(const char* ctx, const char* en) {
  if (!activeRef() || !en || !*en) return en;
  return lookup(fnv1aRt(en, fnv1aRt("\x04", fnv1aRt(ctx))), en);
}
__attribute__((noinline)) inline const char* trp(const char* one, const char* many, unsigned long n) {
  if (!activeRef()) return n == 1 ? one : many;
  return plural(fnv1aRt(one), one, many, n);
}

}  // namespace i18n

// The arguments must be string literals: tools/i18n.py reads them from the source.
#define TR(s)       ::i18n::tr(s)
#define TRC(c, s)   ::i18n::trc(c, s)
#define TRP(s, p, n) ::i18n::trp(s, p, (unsigned long)(n))
#define TRN(s)      s
#define TRCN(c, s)  s

#include "I18nTables.gen.h"

namespace i18n {

// The pack on the device (LangPack.h), or nullptr. A new pack is set up in a
// Lang of its own and then put here in one store, so a lookup running beside
// the switch sees one pack whole, never a mix of two.
inline const Lang*& packRef() { static const Lang* P = nullptr; return P; }

// The languages there are: English first (no table: id 0, count 0), any built
// in (a test build), then the pack -- in place of a built-in one of its id.
inline const Lang* const* languages(int* n) {
  static const Lang EN = { 0, "en", "English", 0, nullptr, nullptr, "", PL_ONE };
  static const Lang* const BUILT[] = { &EN I18N_GEN_LANGS };
  static const Lang* L[sizeof(BUILT) / sizeof(BUILT[0]) + 1];
  const Lang* P = packRef();
  int k = 0;
  for (const Lang* b : BUILT) if (!(P && b->id == P->id)) L[k++] = b;
  if (P) L[k++] = P;
  if (n) *n = k;
  return L;
}
inline const Lang* byId(uint8_t id) {
  int n; const Lang* const* L = languages(&n);
  for (int i = 0; i < n; i++) if (L[i]->id == id) return L[i];
  return nullptr;
}
// From NodePrefs::ui_lang. A language not on the device falls back to English
// (ui_lang keeps it: put its pack back, and it is the language again).
inline void setLanguage(uint8_t id) {
  const Lang* L = byId(id);
  activeRef() = (L && L->count) ? L : nullptr;
}
inline uint8_t activeId() { return activeRef() ? activeRef()->id : 0; }

}  // namespace i18n
