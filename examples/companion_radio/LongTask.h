#pragma once
#include <stdint.h>

// A long job that keeps the device from answering (a first start's move of the
// contacts into their files, a save of most of them after a prune, a factory
// reset's erase): how far it is, for whoever shows it -- "Please wait" and a bar.
// main.cpp sets the hook for setup() (ui-core/PleaseWait.h), the UI its own once
// it runs (ui-new: the same drawing; ui-lvgl: a popup).
//
//   longtask::Job job(total);    in scope around the job: the hook told it
//                                started, and that it ended however it ends.
//                                total 0: no count known, the words at once.
//   longtask::progress(d, t);    d of t done, inside a job (outside: no one told)
//   longtask::Part part(a, b, n) inside a job of n steps: what runs in its scope
//                                (a job of its own, nested) fills a..b of the bar
//   longtask::say(TRN("Contacts")) what it does now, under "Please wait" (the
//                                hook translates it): a string that outlives the
//                                job, kept till the next say() or the job's end
//
// A job nested in another is part of that one: it tells no start or end of its own.
namespace longtask {

enum Event : uint8_t { START, STEP, END };
using Fn = void (*)(Event e, uint32_t done, uint32_t total);

inline Fn& hook() { static Fn f = nullptr; return f; }

struct State {
  uint8_t depth = 0;
  bool part = false;
  uint32_t from = 0, to = 0, of = 0;
};
inline State& state() { static State s; return s; }

// The whole job's, past any Part: the words, and the bar as last told.
struct Shown {
  const char* what = nullptr;
  uint32_t done = 0, total = 0;
};
inline Shown& shown() { static Shown s; return s; }
inline const char* what() { return shown().what; }

inline void progress(uint32_t done, uint32_t total) {
  State& s = state();
  if (!hook() || !s.depth) return;
  if (s.part) {
    if (done > total) done = total;
    done = s.from + (total ? (uint32_t)((uint64_t)(s.to - s.from) * done / total) : 0);
    total = s.of;
  }
  shown().done = done;
  shown().total = total;
  hook()(STEP, done, total);
}

inline void say(const char* text) {
  if (!state().depth) return;
  Shown& w = shown();
  if (w.what == text) return;
  w.what = text;
  if (hook()) hook()(STEP, w.done, w.total);
}

struct Job {
  explicit Job(uint32_t total = 0) {
    if (state().depth++ != 0) return;
    Shown& w = shown();
    w.what = nullptr; w.done = 0; w.total = total;
    if (hook()) hook()(START, 0, total);
  }
  ~Job() {
    if (--state().depth != 0) return;
    if (hook()) hook()(END, 0, 0);
    Shown& w = shown();
    w.what = nullptr; w.done = w.total = 0;
  }
  Job(const Job&) = delete;
  Job& operator=(const Job&) = delete;
};

struct Part {
  Part(uint32_t from, uint32_t to, uint32_t of) : _was(state()) {
    State& s = state();
    s.part = true; s.from = from; s.to = to; s.of = of;
  }
  ~Part() { const uint8_t d = state().depth; state() = _was; state().depth = d; }
  Part(const Part&) = delete;
  Part& operator=(const Part&) = delete;
private:
  State _was;
};

}  // namespace longtask
