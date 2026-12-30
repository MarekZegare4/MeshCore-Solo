// Entry point for the sim build: platform=native has no Arduino core to provide
// main(). Two separate branches below: a native process owns its loop and has a
// real stdin tty; a wasm module hands control back to the browser between ticks
// and has no stdin.
#include <Arduino.h>
#include <cstdio>
#include <cstdlib>

// Defined by examples/companion_radio/main.cpp (Arduino sketch convention:
// no header declares these, every board's own entry point just forward-
// declares and calls them).
void setup();
void loop();

#ifdef __EMSCRIPTEN__
// ---------------------------------------------------------------------
// Emscripten/browser entry point.
#include <emscripten.h>
#include "SimFS.h"   // sim_fs_mount_idbfs()

// One tick of the real app's cooperative loop -- identical body to
// examples/companion_radio/main.cpp's own loop() (the_mesh.loop();
// sensors.loop(); ui_task.loop(); rtc_clock.tick(); ...), so this wrapper
// adds nothing of its own; it exists only because emscripten_set_main_loop
// wants a void(void) function pointer, and passing `loop` directly would
// also work here, but naming it makes the call below self-documenting.
static void sim_main_loop_tick() {
  loop();
}

// Called back from JS (see SimFS.h's sim_fs_mount_idbfs()) once the async
// IndexedDB -> MEMFS pull finishes. This is where the app's boot sequence
// actually starts -- deliberately NOT in main() itself, since main() must
// return (or hand off via emscripten_exit_with_live_runtime()) long before
// this callback ever fires.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_idbfs_ready() {
  setup();
  // fps=0, simulate_infinite_loop=1: let the browser's own
  // requestAnimationFrame cadence drive ticks (Emscripten's documented
  // recommendation for anything drawing to a <canvas>) rather than a fixed
  // interval -- ties the sim's tick rate to the actual display refresh, and
  // it's throttled/paused for free by the browser when the tab is hidden or
  // backgrounded, which a manual setInterval(..., fixed_ms) wouldn't get.
  emscripten_set_main_loop(sim_main_loop_tick, 0, 1);
}

// The app-level SimFS root to mount IDBFS at -- must match whatever
// relative "./sim_data..." path that app's own main.cpp constructs its
// SimFS with (see the long comment on sim_fs_mount_idbfs() in SimFS.h for
// why those are the same filesystem node). build_wasm_repeater.sh overrides
// this via -DSIM_FS_ROOT, so a repeater's identity lands under a root of its own
// ("./sim_data_repeater" in examples/simple_repeater/main.cpp).
#ifndef SIM_FS_ROOT
#define SIM_FS_ROOT "/sim_data"
#endif

int main() {
  printf("MeshCore sim (wasm) starting -- mounting IDBFS at " SIM_FS_ROOT "...\n");
  sim_fs_mount_idbfs(SIM_FS_ROOT);
  // Keep the runtime alive after main() returns instead of tearing it down
  // (the default for a `main()` that returns under Emscripten) -- the real
  // boot sequence hasn't happened yet, it's waiting on sim_idbfs_ready()
  // above, an async JS callback that fires well after main() itself is done.
  emscripten_exit_with_live_runtime();
  return 0;
}

#elif defined(SIM_SERIAL)
// ---------------------------------------------------------------------
// A device on a serial line (env:sim_device): stdin and stdout are its USB
// port, spoken to by the same framing code as a board's
// (ArduinoSerialInterface). What it prints as a program goes to stderr. Its
// files are in ./sim_data. test/tools/ and the site's tests start it.
//
// SIM_WALK=lat,lon,altitude,radius in its environment (tools/solo/sim.py): its
// GPS has a fix, a walk round that point, that many metres from it, over and
// over. Without it, no fix. SIM_BOARD=x2: a MeshPager X2, laid out for its keys
// and with its receiver (the L2's program only).
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <cmath>
#include <helpers/ArduinoSerialInterface.h>
#include "target.h"

static void walk() {
  static double lat, lon, alt, r;
  static const char* const from = getenv("SIM_WALK");
  static const bool on = from && sscanf(from, "%lf,%lf,%lf,%lf", &lat, &lon, &alt, &r) == 4 && r > 0;
  static uint32_t last = 0;
  const uint32_t t = millis();
  if (!on || (last && t - last < 1000)) return;
  last = t;
  const double a = t / 1000.0 * 1.3 / r;   // 1.3 m/s; the ground up and down 6 m on the way
  sim_location_apply(lat + r * cos(a) / 111195.0, lon + r * sin(a) / (111195.0 * cos(lat * M_PI / 180)), alt + 6 * sin(2 * a));
}

#if HAS_SDR
extern "C" void sim_sdr(int on);
extern "C" void sim_keys_ui(int on);
#endif
extern "C" int sim_frame_send(const uint8_t* f, int len);
extern "C" int sim_frame_recv(uint8_t* out, int cap);

int main() {
  signal(SIGPIPE, SIG_IGN);
  Serial.wire(dup(STDIN_FILENO), dup(STDOUT_FILENO));
  dup2(open("/dev/null", O_RDONLY), STDIN_FILENO);   // UITask reads keys there
  dup2(STDERR_FILENO, STDOUT_FILENO);
  static ArduinoSerialInterface usb;
  usb.begin(Serial);
  usb.enable();

#if HAS_SDR
  const char* const as = getenv("SIM_BOARD");
  if (as && !strcmp(as, "x2")) { sim_sdr(1); sim_keys_ui(1); }
#endif
  setup();
  for (;;) {
    static uint8_t in[MAX_FRAME_SIZE], out[65536];
    const size_t len = usb.checkRecvFrame(in);
    if (len) sim_frame_send(in, (int)len);
    walk();
    loop();
    const int n = sim_frame_recv(out, sizeof(out));
    for (int at = 0; at + 2 <= n;) {
      const int k = out[at] | out[at + 1] << 8;
      usb.writeFrame(out + at + 2, k);
      at += 2 + k;
    }
    if (!len && !n) usleep(500);
  }
}

#else
// ---------------------------------------------------------------------
// Native (host process) entry point. Puts the terminal into raw/
// non-canonical mode so UITask.cpp's SIM_PLATFORM stdin-poll branch (see
// UITask::loop()) receives individual keystrokes immediately instead of
// once per Enter-terminated line.
#include <unistd.h>
#include <termios.h>

static struct termios g_orig_termios;
static bool g_termios_saved = false;

static void restoreTerminal() {
  if (g_termios_saved) tcsetattr(STDIN_FILENO, TCSANOW, &g_orig_termios);
}

static void setupTerminal() {
  if (!isatty(STDIN_FILENO)) return;   // piped/redirected stdin -- leave alone
  if (tcgetattr(STDIN_FILENO, &g_orig_termios) != 0) return;
  g_termios_saved = true;
  atexit(restoreTerminal);

  struct termios raw = g_orig_termios;
  raw.c_lflag &= ~(ICANON | ECHO);   // no line buffering, no local echo
  raw.c_cc[VMIN] = 0;
  raw.c_cc[VTIME] = 0;
  tcsetattr(STDIN_FILENO, TCSANOW, &raw);
}

int main() {
  setupTerminal();
  printf("MeshCore sim (native) -- Ctrl-C to quit.\n");
  printf("Keys: arrows/WASD move, Enter/Space select, Esc/Backspace cancel, n/p next/prev.\n\n");

  setup();
  for (;;) {
    loop();
    // Real boards spin their loop() as fast as the hardware allows too;
    // this just keeps a native process from pegging a CPU core at 100%
    // for no benefit -- 1ms is well under any UI timing this app cares
    // about (refresh/animation intervals are tens-to-hundreds of ms).
    usleep(1000);
  }
  return 0;
}
#endif // __EMSCRIPTEN__
