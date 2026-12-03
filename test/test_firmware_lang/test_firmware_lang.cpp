#include "../firmware/LangPacks.h"

#include <cstring>

// Language packs on the whole firmware (test/firmware/Harness.h): a pack put
// on as the configurator puts one (CMD_LANG), the screen's texts from it, the
// console still English, a bad pack refused, the pack taken off. The sim keeps
// the "lang" partition in RAM (i18n/LangPack.h).

using namespace fw;

static std::string prefsFile() { return readFile("/prefs.json"); }

namespace {
struct Info {
  int state = -1, id = -1;
  uint32_t max_size = 0, count = 0, size = 0;
  std::string code, name;
};
Info info() {
  const Frame f = ask({ CMD_LANG, L_INFO });
  Info i;
  if (f.size() < 29 || f[0] != CMD_LANG) return i;
  i.state = f[3];
  memcpy(&i.max_size, &f[4], 4);
  i.id = f[9];
  memcpy(&i.count, &f[10], 4);
  memcpy(&i.size, &f[14], 4);
  i.code = std::string((const char*)&f[22]);
  i.name = std::string(f.begin() + 30, f.end());
  return i;
}
// Each test starts with no pack and leaves none.
struct NoPack {
  NoPack() { cli("lang delete"); cli("set display.language English"); }
  ~NoPack() { cli("lang delete"); }
};
}

TEST(LangPack, NoneAtFirst) {
  NoPack clean;
  EXPECT_EQ(cli("lang"), "> No language pack: English");
  const Info i = info();
  EXPECT_EQ(i.state, 0);
  EXPECT_EQ(i.id, 0);
  EXPECT_EQ(i.max_size, 128u * 1024);
  EXPECT_EQ(cli("get display.language"), "Error, not on this device");   // nothing to pick
  EXPECT_EQ(cli("lang delete"), "Error, no language pack");
}

// Put on, it is the screen's language at once; the console stays English.
TEST(LangPack, PutOnIsShown) {
  NoPack clean;
  const Frame end = sendPack(polish());
  ASSERT_EQ(end.size(), 3u);
  EXPECT_EQ(end[0], CMD_LANG);
  EXPECT_EQ(end[2], 1);
  EXPECT_EQ(i18n::activeId(), 1);
  EXPECT_STREQ(TR("Sound"), "D\xC5\xBAwi\xC4\x99k");
  EXPECT_STREQ(TRP("%ld hop", "%ld hops", 5), "%ld przeskok\xC3\xB3w");
  EXPECT_STREQ(TR("not in the pack"), "not in the pack");
  EXPECT_NE(prefsFile().find(",lang:1,"), std::string::npos) << prefsFile();
  const Info i = info();
  EXPECT_EQ(i.id, 1);
  EXPECT_EQ(i.count, 3u);
  EXPECT_EQ(i.code, "pl");
  EXPECT_EQ(i.name, "Polski");
  EXPECT_EQ(cli("lang"), "> Polski (pl), 3 texts, " + std::to_string(i.size) + " bytes, made 2025-12-03");
  // the console and the configurator read English labels
  EXPECT_EQ(get("display.language"), "Polski");
  EXPECT_EQ(cli("opts display.language").substr(cli("opts display.language").find('|') + 1),
            "Language|Polski|English|Polski");
  EXPECT_EQ(cli("set display.off 0"), "OK");
  EXPECT_EQ(get("display.off"), "Never");
  EXPECT_EQ(cli("set display.language English"), "OK");
  EXPECT_EQ(i18n::activeId(), 0);
  EXPECT_STREQ(TR("Sound"), "Sound");
  EXPECT_EQ(cli("set display.language pl"), "OK");   // by its code too
  EXPECT_EQ(i18n::activeId(), 1);
  EXPECT_EQ(cli("set display.language 0"), "OK");    // and by its place, as any list
  EXPECT_EQ(i18n::activeId(), 0);
  EXPECT_EQ(cli("set display.language 1"), "OK");
  EXPECT_EQ(i18n::activeId(), 1);
  EXPECT_NE(cli("set display.language 2"), "OK");
}

// A second pack replaces the first: the new texts, and the old pack's texts
// still readable (it is only marked old), for a widget built before the switch.
TEST(LangPack, ReplacedKeepsTheOldReadable) {
  NoPack clean;
  ASSERT_EQ(sendPack(polish()).size(), 3u);
  const char* old = TR("Sound");
  const Frame again = makePack(1, "pl", "Polski", i18n::PL_SLAVIC, { { "Sound", "Dzwiek v2" } });
  ASSERT_EQ(sendPack(again).size(), 3u);
  EXPECT_STREQ(TR("Sound"), "Dzwiek v2");
  EXPECT_STREQ(old, "D\xC5\xBAwi\xC4\x99k");
  EXPECT_EQ(info().count, 1u);
}

TEST(LangPack, BadPackRefused) {
  NoPack clean;
  ASSERT_EQ(sendPack(polish()).size(), 3u);
  Frame bad = makePack(2, "de", "Deutsch", i18n::PL_ONE, { { "Sound", "Ton" } });
  bad[bad.size() - 2] ^= 1;   // the crc no longer matches
  const Frame r = sendPack(bad);
  ASSERT_FALSE(r.empty());
  EXPECT_EQ(r[0], RESP_ERR);
  EXPECT_EQ(info().id, 1);   // the pack before it stays
  EXPECT_STREQ(TR("Sound"), "D\xC5\xBAwi\xC4\x99k");
  // too big for a slot, and bytes out of order
  EXPECT_EQ(ask(u32frame(L_BEGIN, 200 * 1024))[0], RESP_ERR);
  ASSERT_EQ(ask(u32frame(L_BEGIN, 1000))[0], CMD_LANG);
  Frame d = u32frame(L_DATA, 8);
  d.push_back(0);
  EXPECT_EQ(ask(d)[0], RESP_ERR);
  EXPECT_EQ(ask({ CMD_LANG, L_END })[0], RESP_ERR);   // the upload ended there
  EXPECT_EQ(info().id, 1);
}

// Taken off: English, the row gone; the prefs keep the language, so the pack
// put back is shown at once.
TEST(LangPack, TakenOff) {
  NoPack clean;
  ASSERT_EQ(sendPack(polish()).size(), 3u);
  EXPECT_EQ(cli("lang delete"), "OK");
  EXPECT_EQ(i18n::activeId(), 0);
  EXPECT_EQ(cli("lang"), "> No language pack: English");
  EXPECT_EQ(cli("get display.language"), "Error, not on this device");
  EXPECT_NE(prefsFile().find(",lang:1,"), std::string::npos) << prefsFile();
  ASSERT_EQ(sendPack(polish()).size(), 3u);
  EXPECT_EQ(i18n::activeId(), 1);
  EXPECT_EQ(ask({ CMD_LANG, L_DELETE })[0], RESP_OK);
  EXPECT_EQ(ask({ CMD_LANG, L_DELETE })[0], RESP_ERR);
}

FIRMWARE_TEST_MAIN()
