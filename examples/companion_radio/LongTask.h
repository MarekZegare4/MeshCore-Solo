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

inline void progress(uint32_t done, uint32_t total) {
  State& s = state();
  if (!hook() || !s.depth) return;
  if (s.part) {
    if (done > total) done = total;
    done = s.from + (total ? (uint32_t)((uint64_t)(s.to - s.from) * done / total) : 0);
    total = s.of;
  }
  hook()(STEP, done, total);
}

struct Job {
  explicit Job(uint32_t total = 0) { if (state().depth++ == 0 && hook()) hook()(START, 0, total); }
  ~Job() { if (--state().depth == 0 && hook()) hook()(END, 0, 0); }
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
