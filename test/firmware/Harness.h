#pragma once
// The native tests on the whole firmware (env:native_firmware,
// variants/sim/platformio.ini): examples/companion_radio/main.cpp on the sim
// board with the ui-new frontend and the test hooks (-D SOLO_TEST_HOOKS, as
// tools/hwtest.py --flash builds), spoken to with companion frames as the app,
// the configurator and hwtest speak to it. One device per test program: the
// tests in it share it, so each puts back what it changed.
//
// A test program's main() is FIRMWARE_TEST_MAIN(): a first boot each run (its
// files in .pio/sim_test_data wiped), then the tests.

#include <execinfo.h>
#include <gtest/gtest.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

void setup();
void loop();
extern "C" int sim_frame_send(const uint8_t* f, int len);
extern "C" int sim_frame_recv(uint8_t* out, int cap);
extern "C" void sim_skip_ms(uint32_t ms);
extern "C" uint32_t sim_time();
extern "C" void sim_hold_clock(uint32_t from);
extern "C" int sim_radio_poll_tx(uint8_t* out, int max_len);
extern "C" void sim_radio_inject_rx(const uint8_t* data, int len);
extern "C" void sim_radio_set_snr(float snr);
#ifdef COVERAGE
extern "C" void __gcov_dump(void);
#endif

namespace fw {

static const uint8_t CMD_APP_START = 1, CMD_GET_CONTACTS = 4, CMD_ADD_UPDATE_CONTACT = 9, CMD_REMOVE_CONTACT = 15, CMD_RUN_CLI = 66;
static const uint8_t RESP_OK = 0, RESP_ERR = 1, RESP_CONTACT = 3, RESP_END_OF_CONTACTS = 4, RESP_CLI_REPLY = 29;
static const uint8_t ADV_CHAT = 1, ADV_REPEATER = 2, ADV_ROOM = 3;
static const char* DATA = SIM_FS_DIR;   // .pio/sim_test_data
static const int MAX_FRAME = 176;                 // MAX_FRAME_SIZE

using Frame = std::vector<uint8_t>;

// One frame to the firmware; every frame it writes until `done` says the
// last has come (or 50 loops have gone by).
template <typename Done>
inline std::vector<Frame> roundTrip(const Frame& f, Done done) {
  std::vector<Frame> got;
  if (!sim_frame_send(f.data(), (int)f.size())) return got;
  for (int i = 0; i < 50; i++) {
    loop();
    static uint8_t out[65536];   // SimSerialInterface's
    const int n = sim_frame_recv(out, sizeof(out));
    for (int at = 0; at + 2 <= n;) {
      const int len = out[at] | out[at + 1] << 8;
      got.emplace_back(out + at + 2, out + at + 2 + len);
      at += 2 + len;
      if (done(got.back())) return got;
    }
  }
  return got;
}
// The first frame back.
inline Frame ask(const Frame& f) {
  auto got = roundTrip(f, [](const Frame&) { return true; });
  return got.empty() ? Frame{} : got[0];
}

inline Frame cliFrame(const std::string& cmd) {
  Frame f{ CMD_RUN_CLI };
  f.insert(f.end(), cmd.begin(), cmd.end());
  return f;
}
inline std::string text(const Frame& f) { return std::string(f.begin() + 1, f.end()); }

// A console command; its reply, or "(none)".
inline std::string cli(const std::string& cmd) {
  if (1 + (int)cmd.size() > MAX_FRAME) return "(longer than a frame)";
  auto got = roundTrip(cliFrame(cmd), [](const Frame& r) { return !r.empty() && r[0] == RESP_CLI_REPLY; });
  return !got.empty() && got.back()[0] == RESP_CLI_REPLY ? text(got.back()) : "(none)";
}
// "get <key>" without its "> ".
inline std::string get(const std::string& key) {
  const std::string r = cli("get " + key);
  return r.compare(0, 2, "> ") ? "(" + r + ")" : r.substr(2);
}
// A hook's "> a,b,..." answer without its "> ".
inline std::string hook(const std::string& cmd) {
  const std::string r = cli(cmd);
  return r.compare(0, 2, "> ") ? "(" + r + ")" : r.substr(2);
}
inline bool startsWith(const std::string& s, const std::string& p) { return !s.compare(0, p.size(), p); }

inline std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> v;
  std::string part;
  std::istringstream in(s);
  while (std::getline(in, part, sep)) v.push_back(part);
  if (!s.empty() && s.back() == sep) v.push_back("");
  return v;
}

// The clock on by ms, the firmware's loop running through it as it would.
inline void pass(uint32_t ms, uint32_t step = 100) {
  for (uint32_t t = 0; t < ms; t += step) {
    sim_skip_ms(step);
    loop();
  }
}
// The device's clock (the sim's RTC: the host's, plus what was skipped),
// unless a test set it.
inline uint32_t deviceTime() { return sim_time(); }

// A test contact's key: key0, then 0x41, 0x42 ...
inline Frame testKey(uint8_t key0) {
  Frame k;
  for (int i = 0; i < 32; i++) k.push_back(i ? (uint8_t)(0x40 + i) : key0);
  return k;
}

// A contact (ADV_CHAT, ADV_REPEATER, ADV_ROOM) added as the app adds one, its
// key key0 then 0x41, 0x42 ... (so "dm <key0>414243" names it), with a stored
// route (out_path_len and its bytes) or none (0xFF); the frame's code back.
inline uint8_t addContact(uint8_t key0, const char* name, uint8_t type = ADV_CHAT, uint8_t path_len = 0xFF,
                          const Frame& path = {}) {
  Frame f{ CMD_ADD_UPDATE_CONTACT };
  const Frame key = testKey(key0);
  f.insert(f.end(), key.begin(), key.end());
  f.push_back(type);
  f.push_back(0);      // flags
  f.push_back(path_len);
  Frame p = path;
  p.resize(64, 0);
  f.insert(f.end(), p.begin(), p.end());
  char nm[32] = {};
  snprintf(nm, sizeof(nm), "%s", name);
  f.insert(f.end(), nm, nm + 32);
  f.insert(f.end(), 4, 0);   // last advert
  const Frame r = ask(f);
  return r.empty() ? 0xFF : r[0];
}

// A contact as the app reads it back (CMD_GET_CONTACTS).
struct Contact {
  bool found = false;
  uint8_t type = 0, flags = 0, path_len = 0xFF;
  Frame path;   // the stored route's bytes
};
// A contact by its whole key (a FakeNode's), as the app reads it.
inline Contact contact(const uint8_t* key) {
  Contact c;
  auto got = roundTrip({ CMD_GET_CONTACTS }, [](const Frame& r) { return !r.empty() && r[0] == RESP_END_OF_CONTACTS; });
  for (const Frame& r : got) {
    if (r.size() < 1 + 32 + 3 + 64 || r[0] != RESP_CONTACT || memcmp(&r[1], key, 32) != 0) continue;
    c.found = true;
    c.type = r[33];
    c.flags = r[34];
    c.path_len = r[35];
    const int bytes = c.path_len == 0xFF ? 0 : (c.path_len & 63) * ((c.path_len >> 6) + 1);
    c.path.assign(r.begin() + 36, r.begin() + 36 + bytes);
  }
  return c;
}
inline Contact contact(uint8_t key0) { return contact(testKey(key0).data()); }

// Everything the radio sent since the last ask, each a whole packet.
inline std::vector<Frame> sent() {
  std::vector<Frame> v;
  uint8_t b[256];
  for (int n; (n = sim_radio_poll_tx(b, sizeof(b))) > 0;) v.emplace_back(b, b + n);
  return v;
}
// A packet heard, at this SNR, handled by the next loops.
inline void hear(const Frame& p, float snr = 8) {
  sim_radio_set_snr(snr);
  sim_radio_inject_rx(p.data(), (int)p.size());
  for (int i = 0; i < 5; i++) loop();
}

// A contact with all an app sends: flags (bit 0 favourite), a position
// (1e-6 degrees, 0,0 none) and when it was last changed.
inline uint8_t addContactFull(uint8_t key0, const char* name, uint8_t type, uint8_t flags, int32_t lat_e6,
                              int32_t lon_e6, uint32_t lastmod) {
  Frame f{ CMD_ADD_UPDATE_CONTACT };
  const Frame key = testKey(key0);
  f.insert(f.end(), key.begin(), key.end());
  f.push_back(type);
  f.push_back(flags);
  f.push_back(0xFF);
  f.insert(f.end(), 64, 0);
  char nm[32] = {};
  snprintf(nm, sizeof(nm), "%s", name);
  f.insert(f.end(), nm, nm + 32);
  f.insert(f.end(), 4, 0);   // last advert
  for (uint32_t v : { (uint32_t)lat_e6, (uint32_t)lon_e6, lastmod })
    for (int b = 0; b < 4; b++) f.push_back((uint8_t)(v >> (8 * b)));
  const Frame r = ask(f);
  return r.empty() ? 0xFF : r[0];
}

// The device's public key (CMD_APP_START's answer).
inline Frame devicePub() {
  Frame f{ CMD_APP_START, 0, 0, 0, 0, 0, 0, 0, 't', 'e', 's', 't' };
  const Frame r = ask(f);
  return r.size() >= 4 + 32 && r[0] == 5 ? Frame(r.begin() + 4, r.begin() + 36) : Frame{};
}

inline void removeContact(uint8_t key0) {
  Frame f{ CMD_REMOVE_CONTACT };
  const Frame key = testKey(key0);
  f.insert(f.end(), key.begin(), key.end());
  ask(f);
}

inline std::string readFile(const std::string& path) {
  std::ifstream in(std::string(DATA) + path);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

inline int run(int argc, char** argv) {
  std::filesystem::remove_all(DATA);   // a first boot each run
  setup();
  for (int i = 0; i < 20; i++) loop();
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

// For a test about restarts: a device started on the files as they are, in a
// process of its own (the firmware starts once in one), and `use` run on it.
// Its failures are printed there and fail the test here. For it the program's
// main() is FIRMWARE_TEST_MAIN_NO_DEVICE().
// One that hangs is ended after DEVICE_SECS (FIRMWARE_DEVICE_SECS), saying where it was.
inline void deviceHangs(int) {
  void* at[64];
  static const char WHAT[] = "the device hangs, here:\n";
  if (write(2, WHAT, sizeof(WHAT) - 1) > 0) backtrace_symbols_fd(at, backtrace(at, 64), 2);
  _exit(1);
}
template <typename Use>
inline void device(const char* what, Use use) {
  std::cout.flush();
  fflush(stdout);
  const pid_t child = fork();
  ASSERT_GE(child, 0);
  if (child == 0) {
    const char* secs = getenv("FIRMWARE_DEVICE_SECS");
    signal(SIGALRM, deviceHangs);
    alarm(secs ? atoi(secs) : 300);
    setup();
    for (int i = 0; i < 20; i++) loop();
    use();
    const bool failed = ::testing::Test::HasFailure();
    std::cout.flush();
    fflush(stdout);
#ifdef COVERAGE   // tools/coverage.py: what ran is written at exit(), which this isn't
    __gcov_dump();
#endif
    _exit(failed ? 1 : 0);
  }
  int status = 0;
  ASSERT_EQ(waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << what << ": see above";
}

}  // namespace fw

#define FIRMWARE_TEST_MAIN_NO_DEVICE() \
  int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }

#define FIRMWARE_TEST_MAIN() \
  int main(int argc, char** argv) { return fw::run(argc, argv); }
