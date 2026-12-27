#pragma once
// Names in one line of the settings console, commas between ("Ala,Basia"):
// a list's value (contacts.*, channels.*, scopes), and the network's name in
// "name,password". A comma that belongs to a name is "\,"; a backslash before
// a comma, before another one or at the end is "\\". Any other backslash is
// itself, so a name without a comma mostly reads as it is. The same rules in
// tools/solo/config.py (split_names) and the configurator.
#include <ctype.h>
#include <string.h>

namespace namelist {

static inline bool escapedPair(const char* p) { return p[0] == '\\' && (p[1] == ',' || p[1] == '\\'); }

// `name` as it stands in a line, into out (cut on a whole character pair when
// it doesn't fit: MAX_ESCAPED holds any). Its length.
static const size_t MAX_ESCAPED = 2 * 40 + 1;
static inline int escape(char* out, size_t cap, const char* name) {
  size_t o = 0;
  for (const char* p = name; *p; p++) {
    const bool mark = *p == ',' || (*p == '\\' && (!p[1] || p[1] == ',' || p[1] == '\\'));
    if (o + (mark ? 2 : 1) >= cap) break;
    if (mark) out[o++] = '\\';
    out[o++] = *p;
  }
  out[o] = '\0';
  return (int)o;
}

// Where the name starting at p ends: at its comma, or the end of the line.
static inline const char* end(const char* p) {
  while (*p && *p != ',') p += escapedPair(p) ? 2 : 1;
  return p;
}

// The next name of "a, b,c" at `at` (moved past it): where it starts and its
// length as written, spaces round it left out; 0 when only commas were left.
static inline int next(const char*& at, const char*& name) {
  while (*at == ' ' || *at == ',') at++;
  name = at;
  at = end(at);
  const char* t = at;
  while (t > name && t[-1] == ' ') t--;
  return (int)(t - name);
}

// A name as written (next's), the marks taken out, into out; its length, -1
// when it doesn't fit.
static inline int plain(char* out, size_t cap, const char* name, int len) {
  size_t o = 0;
  for (int i = 0; i < len; i++) {
    if (i + 1 < len && escapedPair(name + i)) i++;
    if (o + 1 >= cap) return -1;
    out[o++] = name[i];
  }
  out[o] = '\0';
  return (int)o;
}

// `s` is the name written as name[0..len) (case and spaces round it ignored).
static inline bool same(const char* s, const char* name, int len) {
  while (*s == ' ') s++;
  for (int i = 0; i < len; i++, s++) {
    if (i + 1 < len && escapedPair(name + i)) i++;
    if (!*s || tolower((unsigned char)*s) != tolower((unsigned char)name[i])) return false;
  }
  while (*s == ' ') s++;
  return !*s;
}

}  // namespace namelist
