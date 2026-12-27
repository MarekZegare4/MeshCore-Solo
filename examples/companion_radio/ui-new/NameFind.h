#pragma once
#include "../ui-core/NameSearch.h"
#include "../TextFit.h"

// Find on a list of names (Nodes, the contact lists): the text typed on the
// on-screen keyboard, kept until it's cleared. The list filters itself by
// `text` (namesearch::matches()). Included into UITask.cpp only.
struct NameFind {
  char text[namesearch::TEXT_MAX + 1] = "";
  bool typing = false;

  bool on() const { return text[0] != '\0'; }
  void clear() { text[0] = '\0'; typing = false; }

  // A letter or digit typed on a list (a physical keyboard): a search with it.
  static bool typed(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
  }

  void start(UITask* task, char first = 0) {
    KeyboardWidget& kb = task->keyboard();
    kb.begin(first ? "" : text, namesearch::TEXT_MAX);
    if (first) kb.insertTyped(first);   // in the keyboard's own script
    kb.clearPlaceholders();
    typing = true;
  }

  // While `typing`: true once it's done and `text` changed.
  bool input(UITask* task, char c) {
    KeyboardWidget& kb = task->keyboard();
    const KeyboardWidget::Result r = kb.handleInput(c);
    if (r == KeyboardWidget::NONE) return false;
    typing = false;
    if (r != KeyboardWidget::DONE) return false;
    char now[sizeof(text)];
    namesearch::clean(now, sizeof(now), kb.buf);
    if (!strcmp(now, text)) return false;
    memcpy(text, now, sizeof(text));
    return true;
  }

  void title(char* out, size_t n, int count) const { textfit::fmt(out, n, TR("Find \"%.10s\" (%d)"), text, count); }
};
