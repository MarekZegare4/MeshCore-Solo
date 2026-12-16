#pragma once
#include <stdint.h>

// A long step that keeps the device from answering (a first start's move of
// the contacts into their files, ...): how far it is, for whoever shows it.
// main.cpp sets the hook for setup(), before the UI runs, and draws "Please
// wait" with a bar (see bootWait() there); it's cleared before the UI starts,
// so a step run later reports to no one. A step calls progress(0, total) as it
// starts, then progress(done, total) as it goes: a bar from it. total 0: no
// count known, the words alone.
namespace longtask {

using Fn = void (*)(uint32_t done, uint32_t total);

inline Fn& hook() { static Fn f = nullptr; return f; }
inline void progress(uint32_t done, uint32_t total) { if (hook()) hook()(done, total); }

}  // namespace longtask
