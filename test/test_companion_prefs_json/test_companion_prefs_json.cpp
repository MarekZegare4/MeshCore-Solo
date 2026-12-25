#include <gtest/gtest.h>

#include <cstring>
#include <string>

// NodePrefs saved as /prefs.json (NodePrefs::structure()) and read back: every
// field comes back as it was, and none is without a key: the bytes reading
// leaves alone are the padding between the fields, no more (packed_size.cpp
// knows how much of it there is).
#include "../../examples/companion_radio/NodePrefs.h"

extern const size_t NODE_PREFS_PACKED_SIZE;

namespace {

class StringOut : public Stream {
public:
  std::string text;
  size_t write(uint8_t b) override { text += (char)b; return 1; }
  size_t print(unsigned char v, int) override { return out(std::to_string(v)); }
  size_t print(int v, int) override { return out(std::to_string(v)); }
  size_t print(unsigned int v, int) override { return out(std::to_string(v)); }
  size_t print(long v, int) override { return out(std::to_string(v)); }
  size_t print(unsigned long v, int) override { return out(std::to_string(v)); }
  size_t print(long long v, int) override { return out(std::to_string(v)); }
  size_t print(unsigned long long v, int) override { return out(std::to_string(v)); }
  size_t print(double v, int p) override {
    char t[48];
    snprintf(t, sizeof(t), "%.*f", p, v);
    return out(t);
  }
private:
  size_t out(const std::string& s) { text += s; return s.size(); }
};

class StringIn : public Stream {
  const std::string& _s;
  size_t _at = 0;
public:
  explicit StringIn(const std::string& s) : _s(s) { }
  int available() override { return (int)(_s.size() - _at); }
  int read() override { return _at < _s.size() ? (uint8_t)_s[_at++] : -1; }
  int peek() override { return _at < _s.size() ? (uint8_t)_s[_at] : -1; }
};

// Every byte of the fields a different value; texts printable (quotes and
// backslashes among them) and terminated; floats ones the file's four
// decimals keep exactly.
void fill(NodePrefs& p) {
  uint8_t* b = (uint8_t*)static_cast<NodePrefsFields*>(&p);
  for (size_t i = 0; i < sizeof(NodePrefsFields); i++) b[i] = (uint8_t)(33 + (i * 7) % 90);
  auto text = [](char* s, size_t n) { s[n - 1] = 0; };
  text(p.node_name, sizeof(p.node_name));
  text(p.default_scope_name, sizeof(p.default_scope_name));
  text(p.bot_trigger, sizeof(p.bot_trigger));
  text(p.bot_reply_dm, sizeof(p.bot_reply_dm));
  text(p.bot_reply_ch, sizeof(p.bot_reply_ch));
  text(p.bot_trigger_ch, sizeof(p.bot_trigger_ch));
  text(p.bot_reply_ch2, sizeof(p.bot_reply_ch2));
  text(p.bot_trigger_ch2, sizeof(p.bot_trigger_ch2));
  text(p.bot_trigger_room, sizeof(p.bot_trigger_room));
  text(p.bot_reply_room, sizeof(p.bot_reply_room));
  text(p.locator_label, sizeof(p.locator_label));
  text(p.sos_ack, sizeof(p.sos_ack));
  text(p.sos_msg, sizeof(p.sos_msg));
  text(p.ble_name, sizeof(p.ble_name));
  for (auto& m : p.custom_msgs) text(m, sizeof(m));
  for (int i = 0; i < NodePrefs::USER_RADIO_PRESET_MAX; i++) {
    auto& r = p.user_radio_presets[i];
    text(r.name, sizeof(r.name));
    r.freq = 869.525f + i; r.bw = 62.5f; 
  }
  p.airtime_factor = 1.5f; p.freq = 869.618f; p.bw = 62.5f; p.rx_delay_base = 2.25f;
  p.tx_delay_factor = 0.75f; p.direct_tx_delay_factor = 0.125f;
  p.repeater_freq = 433.875f; p.repeater_bw = 125.0f; p.adc_multiplier = 1.875f;
  p.client_repeat = 1;   // a flag in the file (as upstream's "disable")
}

}  // namespace

TEST(NodePrefsJson, EveryFieldRoundTrips) {
  NodePrefs a;
  fill(a);
  a.node_lat = 50.061234; a.node_lon = 19.937654;
  StringOut out;
  ASSERT_TRUE(a.saveSerial(out));

  // Read twice, over zeroes and over ones: a byte that differs wasn't read.
  NodePrefs b, c;
  memset((void*)static_cast<NodePrefsFields*>(&b), 0x00, sizeof(NodePrefsFields));
  memset((void*)static_cast<NodePrefsFields*>(&c), 0xFF, sizeof(NodePrefsFields));
  for (NodePrefs* p : { &b, &c }) {
    StringIn in(out.text);
    ASSERT_TRUE(p->loadSerial(in)) << out.text;
  }
  const uint8_t* pa = (const uint8_t*)static_cast<NodePrefsFields*>(&a);
  const uint8_t* pb = (const uint8_t*)static_cast<NodePrefsFields*>(&b);
  const uint8_t* pc = (const uint8_t*)static_cast<NodePrefsFields*>(&c);
  size_t not_read = 0;
  std::string where;
  for (size_t i = 0; i < sizeof(NodePrefsFields); i++) {
    if (pb[i] != pc[i]) { not_read++; where += " " + std::to_string(i); continue; }
    ASSERT_EQ(pa[i], pb[i]) << "first difference at byte " << i << " of NodePrefsFields";
  }
  EXPECT_EQ(not_read, sizeof(NodePrefsFields) - NODE_PREFS_PACKED_SIZE) << "a field without a key among bytes" << where;
  EXPECT_DOUBLE_EQ(a.node_lat, b.node_lat);
  EXPECT_DOUBLE_EQ(a.node_lon, b.node_lon);
}

TEST(NodePrefsJson, UpstreamKeysWhereUpstreamHasThem) {
  NodePrefs a;
  strcpy(a.node_name, "Kraków 1");
  a.freq = 869.618f; a.sf = 8; a.tx_power_dbm = 22; a.client_repeat = 1; a.tz_offset_min = 120;
  StringOut out;
  ASSERT_TRUE(a.saveSerial(out));
  const std::string& t = out.text;
  EXPECT_NE(std::string::npos, t.find("name:\"Kraków 1\""));
  EXPECT_NE(std::string::npos, t.find("radio:{freq:869.6180"));
  EXPECT_NE(std::string::npos, t.find("sf:8"));
  EXPECT_NE(std::string::npos, t.find("tx:22"));
  EXPECT_NE(std::string::npos, t.find("repeat:{disable:0}"));
  EXPECT_NE(std::string::npos, t.find("tz_offset:2.0000"));   // hours, a float, as upstream's
}

// The time zone is minutes on the device, hours in the file: a file from
// before quarter hours (whole hours) or from upstream (a float) reads as written.
TEST(NodePrefsJson, TimeZoneHoursInTheFile) {
  struct { const char* file; int16_t min; } cases[] = {
    { "{comp:{tz_offset:2}}", 120 }, { "{comp:{tz_offset:-5}}", -300 }, { "{comp:{tz_offset:5.5}}", 330 },
    { "{comp:{tz_offset:5.75}}", 345 }, { "{comp:{tz_offset:-3.5}}", -210 }, { "{comp:{tz_offset:-9.5000}}", -570 },
    { "{comp:{tz_offset:20}}", 840 },   // out of range: the nearest
  };
  for (const auto& c : cases) {
    NodePrefs p;
    p.tz_offset_min = 60;
    const std::string text(c.file);   // StringIn keeps a reference
    StringIn in(text);
    ASSERT_TRUE(p.loadSerial(in)) << c.file;
    EXPECT_EQ(c.min, p.tz_offset_min) << c.file;
  }
  for (int16_t m : { (int16_t)345, (int16_t)-570, (int16_t)765, (int16_t)0 }) {
    NodePrefs a, b;
    a.tz_offset_min = m;
    StringOut out;
    ASSERT_TRUE(a.saveSerial(out));
    StringIn in(out.text);
    ASSERT_TRUE(b.loadSerial(in));
    EXPECT_EQ(m, b.tz_offset_min) << out.text;
  }
}

TEST(TimeZone, ParseHoursOrClock) {
  int16_t m = 0;
  struct { const char* in; int16_t min; } ok[] = {
    { "2", 120 }, { "+2", 120 }, { "-5", -300 }, { "0", 0 }, { "5.5", 330 }, { "5.75", 345 }, { "5.50", 330 },
    { "-3.5", -210 }, { "+5:30", 330 }, { "5:45", 345 }, { "-9:30", -570 }, { "14", 840 }, { "-12", -720 },
    { " 8.75 ", 525 }, { "-0.5", -30 },
  };
  for (const auto& c : ok) { EXPECT_TRUE(tzParse(c.in, m)) << c.in; EXPECT_EQ(c.min, m) << c.in; }
  for (const char* bad : { "", "x", "5.3", "5:20", "5:5", "5:60", "15", "-13", "14.25", "2h", "5.", "+", "1e1" })
    EXPECT_FALSE(tzParse(bad, m)) << bad;
}

TEST(TimeZone, AsHoursAndAsALabel) {
  char b[16];
  struct { int16_t min; const char* hours; const char* label; } c[] = {
    { 0, "0", "UTC" }, { 120, "2", "UTC+2" }, { -300, "-5", "UTC-5" }, { 330, "5.5", "UTC+5:30" },
    { 345, "5.75", "UTC+5:45" }, { -210, "-3.5", "UTC-3:30" }, { -30, "-0.5", "UTC-0:30" }, { 765, "12.75", "UTC+12:45" },
  };
  for (const auto& x : c) {
    tzHoursText(x.min, b, sizeof(b)); EXPECT_STREQ(x.hours, b);
    tzLabel(x.min, b, sizeof(b));     EXPECT_STREQ(x.label, b);
  }
}

// A half-hour zone moves the local time by its minutes, summer time included:
// Newfoundland, UTC-3:30, summer time as in North America.
TEST(TimeZone, HalfHourLocalTimeAndSummerTime) {
  NodePrefs p;
  p.tz_offset_min = -210;
  p.dst_rule = NodePrefs::DST_US;
  struct tm t;
  const uint32_t jan = 1767268800;   // 2026-01-01 12:00 UTC
  EXPECT_EQ(-210, tzMinAt(p, jan));
  ASSERT_TRUE(localTm(jan, tzMinAt(p, jan), t));
  EXPECT_EQ(8, t.tm_hour); EXPECT_EQ(30, t.tm_min);
  const uint32_t jul = 1782907200;   // 2026-07-01 12:00 UTC
  EXPECT_EQ(-150, tzMinAt(p, jul));
  ASSERT_TRUE(localTm(jul, tzMinAt(p, jul), t));
  EXPECT_EQ(9, t.tm_hour); EXPECT_EQ(30, t.tm_min);
  EXPECT_EQ(jul, utcFromLocal(p, 2026, 7, 1, 9, 30, 0));
  EXPECT_EQ(jan, utcFromLocal(p, 2026, 1, 1, 8, 30, 0));
  int h;
  p.tz_offset_min = 345;   // Nepal: 12:00 UTC is 17:45
  p.dst_rule = NodePrefs::DST_OFF;
  ASSERT_TRUE(localHour(jan, tzMinAt(p, jan), h));
  EXPECT_EQ(17, h);
}

TEST(NodePrefsJson, AMissingKeyKeepsItsDefault) {
  NodePrefs b;
  b.sf = 9; b.buzzer_volume = 3;
  const std::string text("{radio:{sf:11}}");   // StringIn keeps a reference
  StringIn in(text);
  ASSERT_TRUE(b.loadSerial(in));
  EXPECT_EQ(11, b.sf);
  EXPECT_EQ(3, b.buzzer_volume);
}

TEST(NodePrefsJson, BoardSettingsGoToTheFemFields) {
  NodePrefs p;
  KeyValueStore* kv = p.getCustom();
  ASSERT_TRUE(kv->setByKey("fem_rxgain", "1"));
  EXPECT_EQ(1, p.radio_fem_rxgain);
  EXPECT_TRUE(p.isDirty());
  char v[8];
  ASSERT_TRUE(kv->getByKey("fem_rxgain", v, sizeof(v) - 1));
  EXPECT_STREQ("1", v);
  ASSERT_TRUE(kv->setByKey("fan", "2"));   // a key with no field: kept in "custom"
  StringOut out;
  ASSERT_TRUE(p.saveSerial(out));
  EXPECT_NE(std::string::npos, out.text.find("custom:{fan:\"2\"}"));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
