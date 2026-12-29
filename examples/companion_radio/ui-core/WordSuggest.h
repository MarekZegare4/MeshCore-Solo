#pragma once
// Words offered while one is being written (Settings > Keyboard > Suggestions):
// the common ones of a language (WordLists.gen.h) and one's own -- names, and
// words sent before. Plain letters find the accented too: "dzie" offers
// "dzień". An accent already typed is meant.
//
// The model only: a frontend passes the text before the cursor, shows up to
// three words, and puts the one picked in place of the last `cut` bytes. One's
// own are gathered when a field opens (OwnWords.h) and kept nowhere else.
//
// Standalone header (no MeshCore / display dependencies).

#ifndef WORDS_SMALL
  #define WORDS_SMALL 0    // 800 words a language instead of 4000
#endif

#include "NameSearch.h"
#include "WordLists.gen.h"

namespace suggest {

static const int WORD_MAX = 32;   // bytes, with the end
static const int OFFERED = 3;

enum Dict : uint8_t { NO_DICT, POLISH, ENGLISH };
// `setting`: NodePrefs::keyboard_words; `lang`: the interface's (i18n), which auto goes by.
static inline Dict dictFor(uint8_t setting, const char* lang) {
  if (setting == kbd::WORDS_ENGLISH) return ENGLISH;
  if (setting == kbd::WORDS_POLISH) return POLISH;
  if (setting != kbd::WORDS_AUTO) return NO_DICT;
  return !strcmp(lang, "pl") ? POLISH : !strcmp(lang, "en") ? ENGLISH : NO_DICT;
}

static inline bool isLetter(uint32_t cp) {
  return ((cp | 0x20) >= 'a' && (cp | 0x20) <= 'z') || (cp >= 0xC0 && cp < 0x250 && cp != 0xD7 && cp != 0xF7) || (cp >= 0x370 && cp < 0x530);
}

// One's own words, each once, the most used kept.
class Own {
public:
  struct Entry { char w[WORD_MAX - 4]; uint16_t hash; uint8_t n; };

  Own(Entry* store, int cap) : _e(store), _cap(cap) {}
  void clear() { _n = 0; }
  int size() const { return _n; }
  const Entry& at(int i) const { return _e[i]; }

  // The words of a name, or (`sent`) of a message: there one with a capital
  // because it begins a sentence is kept without it.
  // `spare`: of less weight (a contact never written to), and only while
  // there's room.
  void add(const char* text, bool sent, bool spare = false) {
    const uint8_t* p = (const uint8_t*)text;
    bool begins = sent;
    while (*p) {
      const uint8_t* from = p;
      uint32_t cp = kbd::decode(p);
      if (!isLetter(cp)) {
        if (cp == '.' || cp == '!' || cp == '?' || cp == '\n') begins = sent;
        if (cp == '{' || cp == '[' || cp == '/' || cp == '@') p = skip(p);   // {loc}, [WAY]..., a link, who it is to
        continue;
      }
      int n = 1, capitals = kbd::toUpper(cp) == cp;
      const uint8_t* end = p;
      while (*p) {
        cp = kbd::decode(p);
        if (!isLetter(cp) && cp != '\'') break;
        if (isLetter(cp)) capitals += kbd::toUpper(cp) == cp, n++;
        end = p;
      }
      const int len = (int)(end - from);
      p = end;
      if (n >= 3 && len < (int)sizeof(Entry::w) - 4) {   // (the case mapping wants the room)
        char w[sizeof(Entry::w)];
        memcpy(w, from, len);
        w[len] = '\0';
        if (sent && (begins || capitals > 1)) kbd::toLowerUtf8(w, w, sizeof(w));   // SHOUTED too
        put(w, spare);
      }
      begins = false;
    }
  }

private:
  Entry* _e;
  int _cap, _n = 0;

  static const uint8_t* skip(const uint8_t* p) {
    while (*p && *p != ' ' && *p != '}' && *p != ']' && *p != '\n') p++;
    return p;
  }
  void put(const char* w, bool spare) {
    uint16_t h = 5381;
    for (const char* c = w; *c; c++) h = (uint16_t)(h * 33 + (uint8_t)*c);
    int least = 0;
    for (int i = 0; i < _n; i++) {
      if (_e[i].hash == h && !strcmp(_e[i].w, w)) { if (!spare && _e[i].n < 255) _e[i].n++; return; }
      if (_e[i].n < _e[least].n) least = i;
    }
    if (_n == _cap && (spare || _e[least].n > 1)) return;   // full of words used more than once
    Entry& e = _e[_n < _cap ? _n++ : least];
    strcpy(e.w, w);
    e.hash = h;
    e.n = !spare;
  }
};

struct Offer {
  char w[OFFERED][WORD_MAX];
  int n = 0;
  int cut = 0;   // bytes of the word begun, which the one picked takes the place of
};

class Finder {
public:
  // Words that go on from the one the cursor stands at the end of.
  static void find(const char* before, Dict dict, const Own* own, Offer& out) {
    Finder f(out);
    out.n = out.cut = 0;
    if (!f.begun(before)) return;
    if (own) for (int i = 0; i < own->size(); i++) {
      const Own::Entry& e = own->at(i);
      f.consider(e.w, e.n ? 90 + (e.n < 10 ? e.n : 10) * 6 : 60);
    }
    if (dict != NO_DICT) f.list(dict == POLISH ? wordlists::PL : wordlists::EN, dict == POLISH ? wordlists::PL_AT : wordlists::EN_AT);
    f.dress();
  }

private:
  static const int TYPED_MAX = 20;
  Offer& _out;
  uint32_t _typed[TYPED_MAX];   // lower case
  uint32_t _fold[TYPED_MAX];
  int _n = 0, _capitals = 0;
  int _score[OFFERED];

  explicit Finder(Offer& o) : _out(o) {}

  // The word begun; false: none, or not one to go on with ({loc}, #channel, 12km).
  bool begun(const char* before) {
    const uint8_t* start = nullptr;
    uint32_t prev = ' ', was = ' ';
    for (const uint8_t* p = (const uint8_t*)before; *p; ) {
      const uint8_t* at = p;
      const uint32_t cp = kbd::decode(p);
      if (isLetter(cp) || (cp == '\'' && start)) {
        if (!start) { start = at; was = prev; }
      } else start = nullptr;
      prev = cp;
    }
    if (!start || (was >= '0' && was <= '9') || was == '{' || was == '#' || was == '[' || was == '@' || was == '/' || was == '_' || was == '\\') return false;
    for (const uint8_t* p = start; *p; ) {
      const uint32_t cp = kbd::decode(p);
      if (_n == TYPED_MAX) return false;
      _capitals += isLetter(cp) && kbd::toUpper(cp) == cp && kbd::toLower(cp) != cp;
      _typed[_n] = kbd::toLower(cp);
      _fold[_n++] = namesearch::fold(cp);
    }
    _out.cut = (int)strlen((const char*)start);
    return true;
  }

  // Goes on from what's typed? `more`: the presses it saves.
  bool fits(const char* w, int& more, bool& accent) const {
    const uint8_t* p = (const uint8_t*)w;
    accent = false;
    for (int i = 0; i < _n; i++) {
      if (!*p) return false;
      uint32_t cp = kbd::decode(p);
      if (cp == _typed[i] || (cp = kbd::toLower(cp)) == _typed[i]) continue;
      if (_typed[i] >= 0x80 || namesearch::fold(cp) != _fold[i]) return false;
      accent = true;
    }
    more = 0;
    while (*p) more += kbd::decode(p) < 0x80 ? 1 : 2;   // an accented one is held for, or looked for
    return true;
  }

  void consider(const char* w, int score) {
    int more;
    bool accent;
    if (!fits(w, more, accent) || (more < 2 && !accent)) return;   // a letter more is as quick to type
    if (accent && !more) score += 10;   // the word is there but for its accents
    int at = _out.n;
    for (int i = 0; i < _out.n; i++) {
      char a[WORD_MAX], b[WORD_MAX];
      kbd::toLowerUtf8(_out.w[i], a, sizeof(a));
      kbd::toLowerUtf8(w, b, sizeof(b));
      if (strcmp(a, b)) continue;
      if (_score[i] >= score) return;
      for (int k = i; k + 1 < _out.n; k++) { strcpy(_out.w[k], _out.w[k + 1]); _score[k] = _score[k + 1]; }
      at = --_out.n;
      break;
    }
    while (at > 0 && _score[at - 1] < score) at--;
    if (at == OFFERED) return;
    if (_out.n < OFFERED) _out.n++;
    for (int k = _out.n - 1; k > at; k--) { strcpy(_out.w[k], _out.w[k - 1]); _score[k] = _score[k - 1]; }
    strncpy(_out.w[at], w, WORD_MAX - 1);
    _out.w[at][WORD_MAX - 1] = '\0';
    _score[at] = score;
  }

  // Those of a list that begin with the same letter (tools/wordlist.py has the format).
  void list(const char* text, const uint16_t* at) {
    if (_fold[0] < 'A' || _fold[0] > 'Z') return;
    const uint8_t *p = (const uint8_t*)text + at[_fold[0] - 'A'], *end = (const uint8_t*)text + at[_fold[0] - 'A' + 1];
    char w[WORD_MAX];
    while (p < end) {
      int n = *p++;
      const int score = *p++;
      while (p < end && *p >= 0x20) { if (n < WORD_MAX - 1) w[n++] = (char)*p; p++; }
      w[n] = '\0';
      if (_out.n == OFFERED && score + 10 <= _score[OFFERED - 1]) continue;   // wouldn't get in
      consider(w, score);
    }
  }

  // Written as the word was begun: with a capital, or all of them.
  void dress() {
    if (!_capitals) return;
    for (int i = 0; i < _out.n; i++) {
      char in[WORD_MAX];
      strcpy(in, _out.w[i]);
      if (_capitals > 1 && _capitals == _n) { kbd::toUpperUtf8(in, _out.w[i], WORD_MAX); continue; }
      const uint8_t* p = (const uint8_t*)in;
      char c[5];
      const int k = kbd::encode(kbd::toUpper(kbd::decode(p)), c);
      const size_t rest = strlen((const char*)p);
      if (k + rest >= WORD_MAX) continue;
      memcpy(_out.w[i], c, k);
      memcpy(_out.w[i] + k, p, rest + 1);
    }
  }
};

}  // namespace suggest
