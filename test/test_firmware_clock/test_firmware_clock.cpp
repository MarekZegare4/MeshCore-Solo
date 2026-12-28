#include "../firmware/Harness.h"
#include "MyMesh.h"
#include <filesystem>
#include <helpers/ClockRange.h>
#include <target.h>

// A clock far ahead (a contact dated 2069, a clock chip gone wrong) doesn't
// stay: a Heltec V4 came back to it after every restart, and the phone app was
// refused when it set the right time.

using namespace fw;

namespace {

const uint32_t IN_2069 = 3142132096u;
const uint8_t REFUSED = 1;

uint8_t appSetsTime(uint32_t t) {
  Frame f{ 6 };   // CMD_SET_DEVICE_TIME
  for (int i = 0; i < 4; i++) f.push_back((uint8_t)(t >> (8 * i)));
  const Frame r = ask(f);
  return r.empty() ? 0xFF : r[0];
}
uint32_t clockNow() {
  uint32_t t = 0;
  const Frame r = ask({ 5 });   // CMD_GET_DEVICE_TIME
  if (r.size() >= 5) memcpy(&t, &r[1], 4);
  return t;
}
// The contacts changed after `since`, as the app syncs them; `newest` is what it asks with next.
int synced(uint32_t since, uint32_t& newest) {
  Frame f{ CMD_GET_CONTACTS };
  for (int i = 0; i < 4; i++) f.push_back((uint8_t)(since >> (8 * i)));
  int n = 0;
  for (const Frame& r : roundTrip(f, [](const Frame& r) { return !r.empty() && r[0] == RESP_END_OF_CONTACTS; })) {
    if (r[0] == RESP_CONTACT) n++;
    if (r[0] == RESP_END_OF_CONTACTS && r.size() >= 5) memcpy(&newest, &r[1], 4);
  }
  return n;
}
#define NEAR_REAL(t) EXPECT_NEAR((double)(t), (double)deviceTime(), 30)

}  // namespace

TEST(Clock, AContactFromTheFutureDoesNotMoveIt) {
  std::filesystem::remove_all(DATA);
  device("the app sends it", [] {
    ASSERT_EQ(addContactFull(0x31, "Bob", ADV_CHAT, 0, 0, 0, IN_2069), RESP_OK);
    uint32_t newest = 0;
    EXPECT_EQ(synced(0, newest), 1);
    NEAR_REAL(newest);
    EXPECT_EQ(synced(IN_2069, newest), 1) << "an app that has the bad time still gets the changes";
    pass(20000);
  });
  device("after a restart", [] {
    NEAR_REAL(clockNow());
    EXPECT_EQ(appSetsTime(deviceTime()), RESP_OK);
  });
}

// Saved by a firmware that took it: the record's lastmod turned to 2069.
TEST(Clock, AContactSavedThatWayIsPutRight) {
  std::filesystem::remove_all(DATA);
  device("a contact", [] {
    ASSERT_EQ(addContactFull(0x31, "Bob", ADV_CHAT, 0, 0, 0, 1790000000u), RESP_OK);
    pass(20000);
  });
  int changed = 0;
  for (const auto& e : std::filesystem::recursive_directory_iterator(DATA)) {
    const std::string name = e.path().filename().string();
    if (name.rfind("contacts3", 0) != 0) continue;
    std::fstream f(e.path(), std::ios::in | std::ios::out | std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    const std::string b = s.str();
    const uint32_t was = 1790000000u;
    const size_t at = b.find(std::string((const char*)&was, 4));
    if (at == std::string::npos) continue;
    f.clear();
    f.seekp(at);
    f.write((const char*)&IN_2069, 4);
    changed++;
  }
  ASSERT_EQ(changed, 1);
  for (int i = 0; i < 2; i++) device("started on it", [] {
    NEAR_REAL(clockNow());
    uint32_t newest = 0;
    EXPECT_EQ(synced(0, newest), 1);
    EXPECT_FALSE(clockrange::tooLate(newest)) << newest;
    pass(20000);
  });
}

TEST(Clock, TheAppPutsAnImpossibleTimeRight) {
  std::filesystem::remove_all(DATA);
  device("a clock in 2069", [] {
    const uint32_t real = deviceTime();
    rtc_clock.setCurrentTime(IN_2069);
    EXPECT_EQ(appSetsTime(real), RESP_OK);
    EXPECT_NEAR((double)clockNow(), (double)real, 5);
    EXPECT_NEAR((double)rtc_clock.getCurrentTimeUnique(), (double)real, 5);
    EXPECT_EQ(appSetsTime(real - 7200), REFUSED) << "a possible time still goes back an hour at most";
    EXPECT_EQ(appSetsTime(IN_2069), REFUSED);
    EXPECT_TRUE(startsWith(cli("time " + std::to_string(IN_2069)), "Error")) << cli("clock");
    EXPECT_TRUE(startsWith(cli("time 2069-07-27 12:00"), "Error"));
    EXPECT_NEAR((double)clockNow(), (double)real, 5);
  });
}

TEST(Clock, AtTheStart) {
  const uint32_t built = clockrange::buildDay();
  EXPECT_LT(built, (uint32_t)time(nullptr) + 86400);
  EXPECT_GT(built, (uint32_t)time(nullptr) - 3 * 86400);
  EXPECT_EQ(clockrange::atStart(0, 0), built);
  EXPECT_EQ(clockrange::atStart(0, built - 5), built);
  EXPECT_EQ(clockrange::atStart(0, built + 5), built + 5);
  EXPECT_EQ(clockrange::atStart(built + 9, built + 5), built + 9) << "a clock chip knows better";
  EXPECT_EQ(clockrange::atStart(IN_2069, built + 5), built + 5) << "unless it can't be";
  EXPECT_EQ(clockrange::atStart(built + 9, IN_2069), built + 9);
  EXPECT_EQ(clockrange::atStart(IN_2069, IN_2069), built);
}

FIRMWARE_TEST_MAIN_NO_DEVICE()
