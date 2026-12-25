#include "../firmware/Harness.h"

#include <sys/wait.h>
#include <unistd.h>

#include "MyMesh.h"

// An update: this firmware started on the files a released one left, as that
// release wrote them itself (test/fixtures/releases/make.sh), and once more
// after. Nothing of the user's may be lost: the identity, contacts, channels,
// scopes, waypoints and, from 2.0 on, every setting.
//
// The firmware starts once in a process, so each start is a child of its own.

using namespace fw;
namespace fsys = std::filesystem;

extern MyMesh the_mesh;

static std::string hexOf(const Frame& f, size_t from, size_t n) {
  std::string s;
  char b[3];
  for (size_t i = from; i < from + n && i < f.size(); i++) { snprintf(b, sizeof(b), "%02x", f[i]); s += b; }
  return s;
}

// Runs in the child, on a started device. Its failures go to the output.
static void everythingIsThere(const std::string& tag, const std::string& identity, bool settings) {
  const Frame self = devicePub();
  ASSERT_EQ(self.size(), 32u);
  EXPECT_EQ(std::string(self.begin(), self.end()), identity.substr(0, 32)) << "another identity";

  int n = 0;
  auto got = roundTrip({ CMD_GET_CONTACTS }, [](const Frame& r) { return !r.empty() && r[0] == RESP_END_OF_CONTACTS; });
  for (const Frame& r : got) {
    if (r[0] != RESP_CONTACT) continue;
    ASSERT_GE(r.size(), 148u);
    const int i = r[1] - 0x30;
    ASSERT_TRUE(i >= 0 && i < 30) << hexOf(r, 1, 32);
    n++;
    auto u32 = [&](int at) { uint32_t v; memcpy(&v, &r[at], 4); return v; };
    EXPECT_EQ(hexOf(r, 2, 3), "414243");
    EXPECT_EQ(r[33], i % 3 == 0 ? ADV_REPEATER : ADV_CHAT) << i;
    EXPECT_EQ(r[34], i == 1 ? 1 : 0) << i;
    EXPECT_EQ(r[35], i == 2 ? 2 : 0xFF) << i;
    if (i == 2) EXPECT_EQ(hexOf(r, 36, 2), "1122");
    EXPECT_STREQ((const char*)&r[100], i ? ("Contact " + std::to_string(i)).c_str() : "Zażółć");
    EXPECT_EQ(u32(132), 1780000000u + i);
    EXPECT_EQ((int32_t)u32(136), 49250000 + i);
    EXPECT_EQ((int32_t)u32(140), -19950000 - i);
  }
  EXPECT_EQ(n, 30);

  const Frame ch = ask({ 31, 3 });   // CMD_GET_CHANNEL
  ASSERT_GE(ch.size(), 50u);
  EXPECT_STREQ((const char*)&ch[2], "#góry");
  EXPECT_EQ(hexOf(ch, 34, 16), "5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a");

  EXPECT_EQ(get("scopes"), "hills,city");
  EXPECT_EQ(get("scope.default"), "hills");
  EXPECT_TRUE(startsWith(get("wpt.1"), "50.061")) << get("wpt.1");
  EXPECT_NE(get("wpt.1").find("Camp"), std::string::npos) << get("wpt.1");

  EXPECT_EQ(get("name"), "Węzeł");
  const std::vector<std::string> radio = split(get("radio"), ',');
  ASSERT_EQ(radio.size(), 4u) << get("radio");
  EXPECT_NEAR(std::stod(radio[0]), 869.618, 0.0005);
  EXPECT_EQ(radio[1] + "," + radio[2] + "," + radio[3], "62.5,8,8");
  EXPECT_EQ(get("tx"), "14");
  EXPECT_EQ(get("pin"), "654321");
  if (settings) {
    EXPECT_EQ(get("tz.offset"), "-3");
    EXPECT_EQ(get("display.brightness"), "Low");
    EXPECT_EQ(get("bot.dm"), "on");
    EXPECT_EQ(get("bot.dm.trigger"), "hej");
    EXPECT_EQ(get("msg.3"), "Wracam o {time}");
    EXPECT_EQ(get("scope.ch.3"), "city");
  }
  if (fsys::exists("test/fixtures/releases/" + tag + "/adv_blobs_0")) {
    uint8_t key[32], blob[256];
    memset(key, 0x77, sizeof(key));
    ASSERT_EQ(the_mesh.getDataStore()->getBlobByKey(key, sizeof(key), blob), 120);
    for (int i = 0; i < 120; i++) ASSERT_EQ(blob[i], (uint8_t)(i * 3));
  }
  for (const char* old : { "/new_prefs", "/contacts3", "/contacts3.tmp", "/prefs.tmp", "/channels3.tmp" })
    EXPECT_FALSE(fsys::exists(std::string(DATA) + old)) << old << " left behind";
}

class Update : public ::testing::TestWithParam<const char*> {};

TEST_P(Update, LosesNothing) {
  const std::string tag = GetParam(), from = "test/fixtures/releases/" + tag;
  fsys::remove_all(DATA);
  fsys::create_directories(".pio");
  fsys::copy(from, DATA, fsys::copy_options::recursive);
  std::ifstream id(from + "/identity/_main.id", std::ios::binary);
  const std::string identity((std::istreambuf_iterator<char>(id)), {});
  ASSERT_GE(identity.size(), 96u);
  for (int start = 0; start < 2; start++) {   // the update, then an ordinary start
    std::cout.flush();
    fflush(stdout);
    const pid_t child = fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
      setup();
      for (int i = 0; i < 20; i++) loop();
      everythingIsThere(tag, identity, tag != "v1.28");   // before 2.0 only the name, radio and PIN go over
      if (HasFailure()) std::cout << "  ^ " << tag << ", start " << start + 1 << std::endl;
      fflush(stdout);
      _exit(HasFailure() ? 1 : 0);
    }
    int status = 0;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << tag << ", start " << start + 1 << ": see above";
  }
}
INSTANTIATE_TEST_SUITE_P(From, Update, ::testing::Values("v1.28", "v2.0.2", "v2.4.1", "v2.5.2"),
                         [](const auto& i) {
                           std::string s = i.param;
                           for (char& c : s) if (c == '.') c = '_';
                           return s;
                         });

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
