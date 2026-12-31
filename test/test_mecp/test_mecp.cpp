#include <ArduinoJson.h>
#include <gtest/gtest.h>

#include <fstream>
#include <initializer_list>
#include <string>
#include <vector>

#include <mecp.h>
#include <mecp_text.h>

using mecp::Beacon;
using mecp::Code;
using mecp::Message;
using mecp::Severity;

static bool decode(const char* s, Message& m) { return Message::decode(s, m); }

// ---------- Code (compile time) ----------

static_assert(Code() == Code('\0', 0), "default is no code");
static_assert(Code('B', 1) != Code('B', 2), "");
static_assert(Code("B01") == Code('B', 1), "");
static_assert(Code("A00") == Code('A', 0), "");
static_assert(Code("Z99 tail") == Code('Z', 99), "a space ends a code");
static_assert(Code("B01x") == Code(), "anything else after a code is not one");
static_assert(Code("b01") == Code(), "category must be uppercase");
static_assert(Code("BB1") == Code(), "number must be digits");
static_assert(Code("B1") == Code(), "too short");
static_assert(Code("B") == Code(), "too short");
static_assert(Code("") == Code(), "empty");

TEST(MecpDecode, SeverityAndCodes) {
  Message m;
  ASSERT_TRUE(decode("MECP/1/B01 M01 hello world", m));
  EXPECT_EQ(Severity::Urgent, m.severity);
  ASSERT_EQ(2u, m.code_count);
  EXPECT_EQ(Code('B', 1), m.codes[0]);
  EXPECT_EQ(Code('M', 1), m.codes[1]);
}

TEST(MecpDecode, BeaconKinds) {
  Message m;
  ASSERT_TRUE(decode("MECP/0/B01 M01 P05 48.65,20.13 @1430", m));
  EXPECT_EQ(Beacon::Active, m.beacon());
  EXPECT_EQ(Severity::Mayday, m.severity);

  ASSERT_TRUE(decode("MECP/2/B02 R01", m));
  EXPECT_EQ(Beacon::Ack, m.beacon());

  ASSERT_TRUE(decode("MECP/2/B03", m));
  EXPECT_EQ(Beacon::Cancel, m.beacon());

  ASSERT_TRUE(decode("MECP/0/M01 M07 P05 2pax", m));
  EXPECT_EQ(Beacon::None, m.beacon());

  EXPECT_TRUE(m.hasCode({ 'M', 7 }));
  EXPECT_FALSE(m.hasCode({ 'B', 1 }));
}

TEST(MecpDecode, CodesEndAtFirstTokenThatIsNotACode) {
  Message m;
  ASSERT_TRUE(decode("MECP/0/B01 B02x", m));  // "B02x" is freetext
  EXPECT_EQ(1u, m.code_count);
  ASSERT_TRUE(decode("MECP/0/B01 hello B02", m));
  EXPECT_EQ(1u, m.code_count);
  ASSERT_TRUE(decode("MECP/0/B01 M0", m));
  EXPECT_EQ(1u, m.code_count);
}

TEST(MecpDecode, Rejects) {
  Message m;
  EXPECT_FALSE(decode(nullptr, m));
  EXPECT_FALSE(decode("", m));
  EXPECT_FALSE(decode("MECP/", m));
  EXPECT_FALSE(decode("hello B01", m));
  EXPECT_FALSE(decode("[LOC]48.65,20.13", m));
  EXPECT_FALSE(decode("MECP/9/B01", m));      // bad severity
  EXPECT_FALSE(decode("MECP/0/", m));         // no codes
  EXPECT_FALSE(decode("MECP/0/ B01", m));     // no codes
  EXPECT_FALSE(decode("MECP/0/B01M01", m));   // missing delimiter
  EXPECT_FALSE(decode("MECP/0/b01", m));      // malformed code
  EXPECT_FALSE(decode("Alice: MECP/0/B01", m));  // channel prefix not stripped
}

TEST(MecpDecode, IgnoresOneTrailingLineEnding) {
  Message m;
  for (const char* s : { "MECP/1/T05 T05 damaged\n", "MECP/1/T05 T05 damaged\r\n", "MECP/1/T05 T05 damaged\r",
                         "MECP/1/T05 T05\n", "MECP/1/T05 T05\r\n", "MECP/1/T05 T05\r" }) {
    SCOPED_TRACE(s);
    ASSERT_TRUE(decode(s, m));
    EXPECT_EQ(2u, m.code_count);
  }
  ASSERT_TRUE(decode("MECP/3/P05 48.6520,20.1305\r\n", m));
  ASSERT_TRUE(m.hasGPS());
  EXPECT_NEAR(48.6520, m.gps.lat, 1e-6);
  EXPECT_NEAR(20.1305, m.gps.lon, 1e-6);
  EXPECT_FALSE(decode("MECP/1/T05 damaged\n\n", m));
  EXPECT_FALSE(decode("MECP/1/T05 damaged\n\r", m));
}

TEST(MecpDecode, RejectsLineBreaks) {
  Message m;
  EXPECT_FALSE(decode("MECP/1/T05 foo\nbar", m));
  EXPECT_FALSE(decode("MECP/1/T05 foo\rbar", m));
  EXPECT_FALSE(decode("MECP/1/T05 foo\fbar", m));
  EXPECT_FALSE(decode("MECP/1/T05 foo\xC2\x85" "bar", m));      // U+0085
  EXPECT_FALSE(decode("MECP/1/T05 foo\xE2\x80\xA8" "bar", m));  // U+2028
  EXPECT_FALSE(decode("MECP/1/T05 foo\xE2\x80\xA9" "bar", m));  // U+2029
}

TEST(MecpDecode, TrimsTrailingWhitespace) {
  Message m;
  EXPECT_TRUE(decode("MECP/1/T05 ", m));
  EXPECT_TRUE(decode("MECP/1/T05 damaged ", m));
  EXPECT_TRUE(decode("MECP/1/T05 damaged\t", m));
  EXPECT_TRUE(decode("MECP/1/T05 damaged \n", m));
}

TEST(MecpDecode, ResetsCodesFromAPreviousDecode) {
  Message m;
  ASSERT_TRUE(decode("MECP/0/B01 M01 P05", m));
  ASSERT_TRUE(decode("MECP/3/L04", m));
  EXPECT_EQ(Severity::Routine, m.severity);
  EXPECT_EQ(1u, m.code_count);
  EXPECT_FALSE(m.hasCode({ 'M', 1 }));
}

TEST(MecpDecode, AtMostMaxCodes) {
  std::string s = "MECP/2/B01";
  for (size_t i = 1; i < mecp::kMaxCodes; i++) s += " M01";
  ASSERT_EQ(158u, s.size());  // fits MeshCore's 160-byte MAX_TEXT_LEN
  Message m;
  ASSERT_TRUE(decode(s.c_str(), m));
  EXPECT_EQ(mecp::kMaxCodes, m.code_count);
  EXPECT_TRUE(decode((s + " freetext").c_str(), m));
  ASSERT_TRUE(decode((s + " B03").c_str(), m));  // codes past kMaxCodes are dropped
  EXPECT_EQ(mecp::kMaxCodes, m.code_count);
  EXPECT_FALSE(m.hasCode({ 'B', 3 }));
}

TEST(MecpText, Readable) {
  char o[200];
  EXPECT_GT(mecp::readable("MECP/0/M01 M07 P05 2pax 48.65,20.13", o, sizeof(o)), 0u);
  EXPECT_STREQ("MAYDAY: Injury, Fracture / immobile, At GPS coordinates - 2pax 48.65,20.13", o);
  mecp::readable("MECP/3/L01 L06", o, sizeof(o));
  EXPECT_STREQ("ROUTINE: Beer / drinks, Running late", o);
  mecp::readable("MECP/2/B03", o, sizeof(o));
  EXPECT_STREQ("SAFETY: Cancel beacon, I am OK", o);
  mecp::readable("MECP/1/Q42 hello", o, sizeof(o));   // unknown code: as sent
  EXPECT_STREQ("URGENT: Q42 - hello", o);
  EXPECT_EQ(0u, mecp::readable("hello", o, sizeof(o)));
  EXPECT_STREQ("", o);
  char small[12];
  mecp::readable("MECP/0/M01", small, sizeof(small));   // cut to fit
  EXPECT_STREQ("MAYDAY: Inj", small);
}

TEST(MecpText, Shown) {
  const char* plain = "just text";
  EXPECT_EQ(plain, mecp::shown(plain));
  const char* a = mecp::shown("MECP/3/L02");
  const char* b = mecp::shown("MECP/3/L03");
  EXPECT_STREQ("ROUTINE: Coffee", a);   // still there after the next one
  EXPECT_STREQ("ROUTINE: Food ready", b);
  EXPECT_STREQ("MECP/", mecp::shown("MECP/"));   // not one: as it is
  // Typed by hand: a space at the end, a line break.
  EXPECT_STREQ("MAYDAY: Injury - help", mecp::shown("MECP/0/M01 help "));
  EXPECT_STREQ("MAYDAY: Injury", mecp::shown("MECP/0/M01 "));
  EXPECT_STREQ("MAYDAY: Injury - help", mecp::shown("MECP/0/M01\nhelp"));
  mecp::Message m;
  EXPECT_FALSE(mecp::Message::decode("MECP/0/M01\nhelp", m));   // the decoder itself stays strict
  EXPECT_TRUE(mecp::decodeTyped("MECP/0/M01\nhelp", m));
  EXPECT_FALSE(mecp::decodeTyped(nullptr, m));
  EXPECT_FALSE(mecp::decodeTyped("", m));
}

TEST(MecpText, CodeTextAndFreeText) {
  EXPECT_STREQ("Injury", mecp::codeText({ 'M', 1 }));
  EXPECT_STREQ("Rendezvous at", mecp::codeText({ 'C', 8 }));
  EXPECT_STREQ("Medical evacuation needed", mecp::codeText({ 'M', 20 }));
  EXPECT_STREQ("End of test", mecp::codeText({ 'D', 5 }));
  EXPECT_EQ(nullptr, mecp::codeText({ 'Q', 1 }));
  EXPECT_STREQ("hi", mecp::freeText("MECP/0/B01 M01 hi", [] { mecp::Message m; mecp::Message::decode("MECP/0/B01 M01 hi", m); return m; }()));
}

TEST(MecpText, FreeTextAfterAWhitespaceRun) {
  for (const char* s : { "MECP/1/M01 \xC2\xA0T05 x", "MECP/1/M01\tT05\tx", "MECP/1/M01\xE3\x80\x80T05  x" }) {
    SCOPED_TRACE(s);
    Message m;
    ASSERT_TRUE(decode(s, m));
    EXPECT_STREQ("x", mecp::freeText(s, m));
  }
  Message m;
  ASSERT_TRUE(decode("MECP/1/T05 \t", m));
  EXPECT_STREQ("", mecp::freeText("MECP/1/T05 \t", m));
  EXPECT_STREQ("MAYDAY: Injury - help", mecp::shown("MECP/0/M01\xC2\xA0help"));
}

// ---------- GPS coordinates convention ----------

static_assert(!Message().hasGPS(), "a new Message has no position");

struct GpsCase {
  const char* id;  // from MECP-polyglot's conformance/vectors/decode-1.4.0.json, or "solo.*"
  const char* input;
  bool has_gps;
  double lat, lon;
};

static const GpsCase kGpsCases[] = {
  { "env.readme", "MECP/0/M01 M07 2pax P05 48.6520,20.1305", true, 48.652, 20.1305 },
  { "b.arabic-comma", "MECP/0/M01 48.65,20.13\xD8\x8C", true, 48.65, 20.13 },
  { "gps.canonical", "MECP/0/M04 P05 -41.2865,174.7762", true, -41.2865, 174.7762 },
  { "gps.plus-and-space", "MECP/0/M04 +48.8566, 2.3522", true, 48.8566, 2.3522 },
  { "gps.high-precision", "MECP/0/M04 48.85661234,2.35221234", true, 48.85661234, 2.35221234 },
  { "gps.limits", "MECP/0/M04 90.0,180.0", true, 90.0, 180.0 },
  { "gps.neg-limits", "MECP/0/M04 -90.0,-180.0", true, -90.0, -180.0 },
  { "gps.lat-out-of-range", "MECP/0/M04 90.0001,0.0", false, 0, 0 },
  { "gps.resume-after-invalid", "MECP/3/L06 95.0,200.0 47.3,8.5", true, 47.3, 8.5 },
  { "gps.integers", "MECP/0/M04 48,20", false, 0, 0 },
  { "gps.zero-zero", "MECP/0/M04 0,0", false, 0, 0 },
  { "gps.decimal-comma", "MECP/3/L02 2,5 km", false, 0, 0 },
  { "gps.colon-left", "MECP/0/M01 at:48.65,20.13", true, 48.65, 20.13 },
  { "gps.trailing-period", "MECP/0/M01 48.65,20.13.", true, 48.65, 20.13 },
  { "gps.letter-left", "MECP/0/M01 x48.65,20.13", false, 0, 0 },
  { "gps.space-before-comma", "MECP/0/M01 48.65 ,20.13", false, 0, 0 },
  { "gps.altitude-suffix", "MECP/0/M01 48.65,20.13,1200", true, 48.65, 20.13 },
  { "gps.two-spaces-after-comma", "MECP/0/M01 48.65,  20.13", false, 0, 0 },
  { "gps.after-codes-later", "MECP/0/M01 M07 2pax P05 48.65,20.13 @1430", true, 48.65, 20.13 },
  { "dur.with-codes-before", "MECP/2/C01 R03 P05 47.3769,12.1048 45min", true, 47.3769, 12.1048 },
  { "dur.bare-latitude", "MECP/2/R03 47.3769,12.1048", true, 47.3769, 12.1048 },
  { "mix.everything", "MECP/0/M01 M07 R03 3pax 48.8566,2.3522 @1430 @en ~OK1ABC #base 20min", true, 48.8566,
    2.3522 },
  { "mix.beacon", "MECP/0/B01 M01 P05 48.65,20.13 @1430", true, 48.65, 20.13 },
  { "mix.drill", "MECP/0/D01 M01 M07 2pax P05 48.65,20.13", true, 48.65, 20.13 },
  { "env.codes-only", "MECP/2/B03", false, 0, 0 },
  // Boundaries that take more than one byte of UTF-8.
  { "solo.nbsp-left", "MECP/0/M01 at\xC2\xA0" "48.65,20.13", true, 48.65, 20.13 },
  { "solo.corner-brackets", "MECP/0/M01 \xE3\x80\x8C" "48.65,20.13\xE3\x80\x8D", true, 48.65, 20.13 },
  { "solo.cjk-letter-left", "MECP/0/M01 \xE5\xB1\xB1" "48.65,20.13", false, 0, 0 },
  { "solo.cjk-letter-right", "MECP/0/M01 48.65,20.13\xE5\xB1\xB1", false, 0, 0 },
  { "solo.truncated-utf8-left", "MECP/0/M01 \xE3\x80" "48.65,20.13", false, 0, 0 },
};

TEST(MecpGps, ConformanceVectors) {
  for (const GpsCase& c : kGpsCases) {
    SCOPED_TRACE(c.id);
    Message m;
    ASSERT_TRUE(decode(c.input, m));
    ASSERT_EQ(c.has_gps, m.hasGPS());
    if (!c.has_gps) continue;
    EXPECT_DOUBLE_EQ(c.lat, m.gps.lat);
    EXPECT_DOUBLE_EQ(c.lon, m.gps.lon);
  }
}

// mecp-org/MECP v1.6.1 freetext/tests.json, unchanged. Only the fields this decoder reads are compared:
// validity, severity, codes and GPS.
TEST(MecpConformance, TestsJson) {
  std::ifstream file("test/test_mecp/tests.json");
  ASSERT_TRUE(file.is_open());
  JsonDocument cases;
  ASSERT_EQ(DeserializationError::Ok, deserializeJson(cases, file));
  ASSERT_GT(cases.size(), 0u);
  for (JsonObjectConst c : cases.as<JsonArrayConst>()) {
    const char* input = c["input"];
    SCOPED_TRACE(c["title"].as<const char*>());
    Message m;
    const bool decoded = decode(input, m);
    JsonObjectConst message = c["message"];
    if (message.isNull()) {
      EXPECT_FALSE(decoded);
      continue;
    }
    EXPECT_TRUE(decoded);
    if (!decoded) continue;
    EXPECT_EQ(message["severity"].as<int>(), static_cast<int>(m.severity));
    std::vector<std::string> expected_codes, codes;
    for (const char* code : message["codes"].as<JsonArrayConst>())
      expected_codes.push_back(code);
    // MeshCore can't carry more than kMaxCodes; MECP v1.6.1 §6.1: an oversize decode SHOULD parse.
    if (expected_codes.size() > mecp::kMaxCodes) expected_codes.resize(mecp::kMaxCodes);
    for (size_t i = 0; i < m.code_count; i++)
      codes.push_back(std::string(1, m.codes[i].category) + (m.codes[i].number < 10 ? "0" : "") +
                      std::to_string(m.codes[i].number));
    EXPECT_EQ(expected_codes, codes);
    JsonObjectConst gps = c["expect"]["gps"];
    EXPECT_EQ(!gps.isNull(), m.hasGPS());
    if (gps.isNull() || !m.hasGPS()) continue;
    // ArduinoJson keeps a decimal as short as 48.652 as a float, so positions match to float precision.
    EXPECT_FLOAT_EQ(gps["lat"].as<float>(), static_cast<float>(m.gps.lat));
    EXPECT_FLOAT_EQ(gps["lon"].as<float>(), static_cast<float>(m.gps.lon));
  }
}

TEST(MecpGps, ResetsFromAPreviousDecode) {
  Message m;
  ASSERT_TRUE(decode("MECP/0/M01 P05 48.65,20.13", m));
  ASSERT_TRUE(m.hasGPS());
  ASSERT_TRUE(decode("MECP/0/M01", m));
  EXPECT_FALSE(m.hasGPS());
  EXPECT_TRUE(isnan(m.gps.lat));
  EXPECT_TRUE(isnan(m.gps.lon));
}

// ---------- Encode ----------

static Message msg(Severity severity, std::initializer_list<Code> codes) {
  Message m;
  m.severity = severity;
  for (Code c : codes)
    m.codes[m.code_count++] = c;
  return m;
}

TEST(MecpEncode, SeverityAndCodes) {
  char o[mecp::kMaxTextLen + 1];
  EXPECT_EQ(10u, msg(Severity::Safety, { { 'B', 3 } }).encode(o, sizeof(o)));
  EXPECT_STREQ("MECP/2/B03", o);
  msg(Severity::Mayday, { { 'B', 1 }, { 'M', 1 }, { 'P', 5 } }).encode(o, sizeof(o));
  EXPECT_STREQ("MECP/0/B01 M01 P05", o);
}

TEST(MecpEncode, Gps) {
  char o[mecp::kMaxTextLen + 1];
  Message m = msg(Severity::Routine, { { 'P', 5 } });
  m.gps = { -41.2865, 174.7762 };
  m.encode(o, sizeof(o));
  EXPECT_STREQ("MECP/3/P05 -41.28650,174.77620", o);
  m.gps = { 0.000001, -0.000001 };
  m.encode(o, sizeof(o));
  EXPECT_STREQ("MECP/3/P05 0.00000,-0.00000", o);
}

TEST(MecpEncode, RoundTrip) {
  char o[mecp::kMaxTextLen + 1];
  Message m = msg(Severity::Mayday, { { 'B', 1 }, { 'M', 1 } });
  m.gps = { 50.06143, 19.93658 };
  ASSERT_GT(m.encode(o, sizeof(o)), 0u);
  Message d;
  ASSERT_TRUE(decode(o, d));
  EXPECT_EQ(Severity::Mayday, d.severity);
  ASSERT_EQ(2u, d.code_count);
  EXPECT_EQ(Code('B', 1), d.codes[0]);
  EXPECT_EQ(Code('M', 1), d.codes[1]);
  EXPECT_DOUBLE_EQ(50.06143, d.gps.lat);
  EXPECT_DOUBLE_EQ(19.93658, d.gps.lon);
}

TEST(MecpEncode, Rejects) {
  char o[mecp::kMaxTextLen + 1];
  EXPECT_EQ(0u, Message().encode(o, sizeof(o))); // no codes
  EXPECT_STREQ("", o);
  Message m = msg(Severity::Mayday, { { 'b', 1 } });
  EXPECT_EQ(0u, m.encode(o, sizeof(o)));
  m = msg(Severity::Mayday, { { 'B', 100 } });
  EXPECT_EQ(0u, m.encode(o, sizeof(o)));
  m = msg(static_cast<Severity>(4), { { 'B', 1 } });
  EXPECT_EQ(0u, m.encode(o, sizeof(o)));
  m = msg(Severity::Mayday, { { 'B', 1 } });
  m.gps = { 90.0001, 0.0 };
  EXPECT_EQ(0u, m.encode(o, sizeof(o)));
  EXPECT_STREQ("", o);
}

TEST(MecpEncode, MustFit) {
  Message m = msg(Severity::Safety, { { 'B', 3 } });
  char o[11];
  EXPECT_EQ(10u, m.encode(o, sizeof(o)));
  EXPECT_EQ(0u, m.encode(o, 10)); // no room for the NUL
  EXPECT_STREQ("", o);
  EXPECT_EQ(0u, m.encode(o, 0));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
