#include <gtest/gtest.h>

#include <cstring>
#include <string>

// The timing and matching of an SOS (ui-core/SosEngine.h): no radio, the test
// plays the caller's part and says when a round went out.
#include "../../examples/companion_radio/NodePrefs.h"
#include "../../examples/companion_radio/ui-core/SosEngine.h"
#include "../../examples/companion_radio/GeoUtils.h"
#include "../../examples/companion_radio/LiveTrack.h"

namespace {

class Sos : public ::testing::Test {
protected:
  NodePrefs prefs;
  SosEngine sos;
  uint32_t  now = 1000;

  void SetUp() override {
    prefs.sos_countdown_idx = 1;   // 10 s
    prefs.sos_repeat_idx = 3;      // 5 min
    prefs.sos_advert = NodePrefs::SOS_ADVERT_ZERO_HOP;
    strcpy(prefs.sos_ack, "ACK");
    sos.begin(&prefs);
  }
  // Past the countdown, with the first round out.
  void activate(bool fix = true, bool ok = true) {
    sos.start(now);
    now += 10000;
    ASSERT_TRUE(sos.loop(now, fix));
    sos.markSent(now, fix, ok);
  }
};

TEST_F(Sos, CountsDownWholeSecondsThenSends) {
  sos.start(now);
  EXPECT_TRUE(sos.counting());
  EXPECT_EQ(sos.secsLeft(now), 10);
  EXPECT_EQ(sos.secsLeft(now + 1), 10);
  EXPECT_EQ(sos.secsLeft(now + 9001), 1);
  EXPECT_FALSE(sos.loop(now + 9999, true));
  EXPECT_TRUE(sos.loop(now + 10000, true));
  EXPECT_FALSE(sos.counting());
}

TEST_F(Sos, CancelledCountdownSendsNothing) {
  sos.start(now);
  sos.stop();
  EXPECT_TRUE(sos.idle());
  EXPECT_FALSE(sos.loop(now + 20000, true));
}

TEST_F(Sos, RepeatsAtTheIntervalUpToTheLimit) {
  activate();
  EXPECT_FALSE(sos.loop(now + 299999, true));
  EXPECT_EQ(sos.nextSecs(now), 300);
  int rounds = 1;
  for (int i = 0; i < 40; i++) {
    now += 300000;
    if (sos.loop(now, true)) { sos.markSent(now, true, true); rounds++; }
  }
  EXPECT_EQ(rounds, (int)SosEngine::MAX_SENDS);
  EXPECT_EQ(sos.nextSecs(now), -1);
}

TEST_F(Sos, RepeatOffSendsOnce) {
  prefs.sos_repeat_idx = 0;
  activate();
  EXPECT_FALSE(sos.loop(now + 3600000UL, true));
  EXPECT_EQ(sos.nextSecs(now), -1);
}

TEST_F(Sos, FirstFixSendsOnceMoreEvenWithRepeatOff) {
  prefs.sos_repeat_idx = 0;
  activate(false);
  EXPECT_FALSE(sos.loop(now + 60000, false));
  now += 60000;
  EXPECT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_FALSE(sos.loop(now + 1, true));
}

TEST_F(Sos, NothingWentOutRetriesSoonWithoutSpinning) {
  activate(true, false);
  EXPECT_EQ(sos.sent(), 0);
  EXPECT_FALSE(sos.loop(now + 1, true));
  EXPECT_TRUE(sos.loop(now + (uint32_t)SosEngine::RETRY_MS, true));
}

TEST_F(Sos, FailedRoundAfterAGoodOneDoesNotSpinOnTheFix) {
  activate(false);
  now += 300000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, false);   // had a fix, but nothing went out
  EXPECT_FALSE(sos.loop(now + 1, true));
  EXPECT_TRUE(sos.loop(now + (uint32_t)SosEngine::RETRY_MS, true));
}

TEST_F(Sos, AckStopsRepeatsAndNamesWhoAnswered) {
  activate();
  EXPECT_FALSE(sos.onReply("Ann", "on my way"));
  EXPECT_TRUE(sos.onReply("Bob", "ack, on my way"));
  EXPECT_TRUE(sos.onReply("Cid", "ACK"));   // a second one counts too, the latest first
  EXPECT_STREQ(sos.responder(0).name, "Cid");
  EXPECT_STREQ(sos.responder(1).name, "Bob");
  EXPECT_FALSE(sos.loop(now + 600000, true));
  EXPECT_EQ(sos.nextSecs(now), -1);
}

TEST_F(Sos, NoAckBeforeAnythingWentOut) {
  sos.start(now);
  EXPECT_FALSE(sos.onReply("Ann", "ACK"));
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, false);
  EXPECT_FALSE(sos.onReply("Ann", "ACK"));
}

TEST_F(Sos, StopClearsTheNextOne) {
  activate();
  ASSERT_TRUE(sos.onReply("Ann", "ACK"));
  sos.stop();
  EXPECT_FALSE(sos.acked());
  EXPECT_EQ(sos.responders(), 0);
  EXPECT_EQ(sos.sent(), 0);
}

TEST(SosText, WordOnItsOwn) {
  EXPECT_TRUE(SosEngine::hasWord("ACK", "ACK"));
  EXPECT_TRUE(SosEngine::hasWord("ok, Ack!", "ACK"));
  EXPECT_FALSE(SosEngine::hasWord("back", "ACK"));
  EXPECT_FALSE(SosEngine::hasWord("acknowledged", "ACK"));
  EXPECT_FALSE(SosEngine::hasWord("ack\xC4\x85", "ACK"));
  EXPECT_FALSE(SosEngine::hasWord("ACK", ""));
  EXPECT_TRUE(SosEngine::hasWord("copied now", "copied"));
  EXPECT_TRUE(SosEngine::hasWord("aack ack", "ACK"));
}

TEST(SosText, Compose) {
  char t[128];
  int16_t alt = 212;
  const char* def = "{loc} {alt} {time}";
  SosEngine::compose(t, sizeof(t), def, SosEngine::FIX, 50061430, 19936580, &alt, -1, "14:32", -1);
  EXPECT_STREQ(t, "MECP/0/B01 P05 50.06143,19.93658 212m @1432");
  SosEngine::compose(t, sizeof(t), def, SosEngine::FIX, -33868800, 151209300, nullptr, -1, "", -1);
  EXPECT_STREQ(t, "MECP/0/B01 P05 -33.86880,151.20930");   // what has nothing to give takes its space
  SosEngine::compose(t, sizeof(t), def, SosEngine::LAST_KNOWN, 50061430, 19936580, &alt, 12, "14:32", -1);
  EXPECT_STREQ(t, "MECP/0/B01 P05 50.06143,19.93658 last fix 12min ago @1432");
  SosEngine::compose(t, sizeof(t), def, SosEngine::LAST_KNOWN, 50061430, 19936580, nullptr, -1, "14:32", -1);
  EXPECT_STREQ(t, "MECP/0/B01 P05 50.06143,19.93658 last fix @1432");
  SosEngine::compose(t, sizeof(t), def, SosEngine::NOWHERE, 0, 0, nullptr, -1, "14:32", -1);
  EXPECT_STREQ(t, "MECP/0/B01 no GPS @1432");
  SosEngine::compose(t, sizeof(t), "Help! {loc}, batt {batt} {x}", SosEngine::FIX, 50061430, 19936580, &alt, -1, "", 18);
  EXPECT_STREQ(t, "MECP/0/B01 P05 50.06143,19.93658 Help!, batt 18% {x}");   // {loc} in the header: no " ," left
}

// Taking {loc} out doesn't take the position out.
TEST(SosText, PositionAlwaysGoes) {
  char t[128];
  SosEngine::compose(t, sizeof(t), "broken leg", SosEngine::FIX, 50061430, 19936580, nullptr, -1, "", -1);
  EXPECT_STREQ(t, "MECP/0/B01 P05 50.06143,19.93658 broken leg");
  SosEngine::compose(t, sizeof(t), "", SosEngine::NOWHERE, 0, 0, nullptr, -1, "14:32", -1);
  EXPECT_STREQ(t, "MECP/0/B01 no GPS");
}

// What a receiver's Navigate reads out of it, on a channel with the sender in front.
TEST(SosText, PositionCanBeReadBack) {
  char t[128], msg[160];
  int16_t alt = 212;
  SosEngine::compose(t, sizeof(t), "{loc} {alt} {time}", SosEngine::FIX, 50061430, -19936580, &alt, -1, "14:32", -1);
  snprintf(msg, sizeof(msg), "Hiker: %s", t);
  int32_t lat = 0, lon = 0;
  ASSERT_TRUE(geo::parseLatLon(msg, lat, lon));
  EXPECT_EQ(lat, 50061430);
  EXPECT_EQ(lon, -19936580);
}

// What goes out is what a receiver takes for an SOS, at that position.
TEST(SosText, ComposedIsReadBackAsAnSos) {
  char t[128];
  int16_t alt = 212;
  int32_t lat = 0, lon = 0;
  SosEngine::compose(t, sizeof(t), "{loc} {alt} {time}", SosEngine::FIX, 50061430, -19936580, &alt, -1, "14:32", -1);
  ASSERT_TRUE(geo::parseSos(t, lat, lon));
  EXPECT_EQ(lat, 50061430);
  EXPECT_EQ(lon, -19936580);
  SosEngine::compose(t, sizeof(t), "{loc}", SosEngine::LAST_KNOWN, 50061430, 19936580, nullptr, 3, "", -1);
  ASSERT_TRUE(geo::parseSos(t, lat, lon));   // a last fix is still where to look
  EXPECT_EQ(lon, 19936580);
}

// Stopping one says so: MECP's cancel beacon, which ends it at the receiver's.
TEST(SosText, TheEndIsAnMecpCancel) {
  char t[16];
  SosEngine::endText(t, sizeof(t));
  EXPECT_STREQ(t, "MECP/3/B03");
  EXPECT_EQ(geo::mecpBeacon(t), mecp::Beacon::Cancel);
  EXPECT_FALSE(geo::isSos(t));
  EXPECT_EQ(geo::mecpBeacon("MECP/2/B02 on our way"), mecp::Beacon::Ack);
  EXPECT_EQ(geo::mecpBeacon("B03"), mecp::Beacon::None);
}

TEST(SosText, OnlyAnSosWithAPositionIsTakenForOne) {
  int32_t lat = 0, lon = 0;
  EXPECT_TRUE(geo::parseSos("[SOS] 50.06143,19.93658 212m", lat, lon));
  EXPECT_EQ(lat, 50061430);
  EXPECT_TRUE(geo::parseSos("[SOS] last -33.86880,151.20930 12min ago", lat, lon));
  EXPECT_EQ(lat, -33868800);
  EXPECT_TRUE(geo::parseSos("[SOS] Help! 50.06143,19.93658 14:32", lat, lon));
  EXPECT_FALSE(geo::parseSos("[SOS] no GPS 14:32", lat, lon));
  EXPECT_FALSE(geo::parseSos("I got your [SOS] 50.06143,19.93658", lat, lon));
  EXPECT_FALSE(geo::parseSos("SOS 50.06143,19.93658", lat, lon));
}

// The [LOC] share every sender builds, and what the receiver reads back.
TEST(GeoText, LocationShareRoundTrips) {
  char t[64];
  geo::fmtLocShare(t, sizeof(t), 50061430, -19936580);
  EXPECT_STREQ(t, "[LOC]50.06143,-19.93658");
  geo::fmtLocShare(t, sizeof(t), 50061430, -19936580, "Hiker");
  EXPECT_STREQ(t, "[LOC]50.06143,-19.93658 Hiker");
  int32_t lat = 0, lon = 0;
  ASSERT_TRUE(geo::parseLocShare(t, lat, lon));
  EXPECT_EQ(lat, 50061430);
  EXPECT_EQ(lon, -19936580);
  geo::fmtLatLon(t, sizeof(t), 50061430, 19936580, true);
  EXPECT_STREQ(t, "50.06143, 19.93658");
  ASSERT_TRUE(geo::parseLatLon(t, lat, lon));   // an edited value reads back
  EXPECT_EQ(lon, 19936580);
}

// A waypoint goes as MECP's Rendezvous at (C08); its label comes back, as from [WAY].
TEST(GeoText, AWaypointGoesAsMecpC08) {
  char t[80], label[24];
  int32_t lat = 0, lon = 0;
  geo::fmtWaypointShare(t, sizeof(t), 50061430, -19936580, "Hut 2");
  EXPECT_STREQ(t, "MECP/3/C08 50.06143,-19.93658 Hut 2");
  char msg[100];
  snprintf(msg, sizeof(msg), "Ann: %s", t);   // on a channel
  ASSERT_TRUE(geo::parseLatLon(msg, lat, lon, label, sizeof(label)));
  EXPECT_EQ(lat, 50061430);
  EXPECT_EQ(lon, -19936580);
  EXPECT_STREQ(label, "Hut 2");
  ASSERT_TRUE(geo::parseLatLon("[WAY]50.06143,19.93658 Old hut", lat, lon, label, sizeof(label)));
  EXPECT_STREQ(label, "Old hut");
  ASSERT_TRUE(geo::parseLatLon("MECP/3/P05 50.06143,19.93658 me", lat, lon, label, sizeof(label)));
  EXPECT_STREQ(label, "");   // a position, not a waypoint
  EXPECT_FALSE(geo::parseLocShare(t, lat, lon));
}

TEST(GeoText, AWaypointShareDoesNotEndInASpace) {
  char t[64], label[16];
  int32_t la, lo;
  geo::fmtWaypointShare(t, sizeof(t), 50061430, -19936580, "Hut 2 ");
  EXPECT_STREQ(t, "MECP/3/C08 50.06143,-19.93658 Hut 2");
  ASSERT_TRUE(geo::parseLatLon(t, la, lo, label, sizeof(label)));
  EXPECT_STREQ(label, "Hut 2");
  geo::fmtWaypointShare(t, sizeof(t), 50061430, -19936580, "  ");
  EXPECT_STREQ(t, "MECP/3/C08 50.06143,-19.93658");
}

TEST(GeoText, AWaypointShareDoesNotEndInATab) {
  char t[64];
  geo::fmtWaypointShare(t, sizeof(t), 50061430, -19936580, "Hut 2\t");
  EXPECT_STREQ(t, "MECP/3/C08 50.06143,-19.93658 Hut 2");
  geo::fmtWaypointShare(t, sizeof(t), 50061430, -19936580, "Hut 2 \t ");
  EXPECT_STREQ(t, "MECP/3/C08 50.06143,-19.93658 Hut 2");
}

// Your position once goes as MECP's At GPS coordinates (P05): a share to the receiver.
TEST(GeoText, APositionOnceGoesAsMecpP05) {
  char t[40];
  int32_t lat = 0, lon = 0;
  geo::fmtPositionOnce(t, sizeof(t), 50061430, -19936580);
  EXPECT_STREQ(t, "MECP/3/P05 50.06143,-19.93658");
  ASSERT_TRUE(geo::parseLocShare(t, lat, lon));
  EXPECT_EQ(lon, -19936580);
  EXPECT_FALSE(geo::isSos(t));
}

TEST(GeoText, TurnIsTheShortWayRound) {
  EXPECT_EQ(geo::turnDeg(90, 0), 90);
  EXPECT_EQ(geo::turnDeg(0, 90), -90);
  EXPECT_EQ(geo::turnDeg(10, 350), 20);
  EXPECT_EQ(geo::turnDeg(350, 10), -20);
  EXPECT_EQ(geo::turnDeg(180, 0), -180);
  EXPECT_TRUE(geo::isAhead(geo::turnDeg(5, 355)));
  EXPECT_FALSE(geo::isAhead(geo::turnDeg(20, 0)));
}

TEST(SosText, NoGpsIsRecognisedOnItsOwn) {
  char t[64];
  int32_t lat = 0, lon = 0;
  SosEngine::compose(t, sizeof(t), "{loc} {time}", SosEngine::NOWHERE, 0, 0, nullptr, -1, "14:32", -1);
  EXPECT_TRUE(geo::isSos(t));
  EXPECT_FALSE(geo::parseSos(t, lat, lon));
  EXPECT_FALSE(geo::isSos("no [SOS]"));
  EXPECT_FALSE(geo::isSos("SOS no GPS"));
}

// A beacon moves an SOS that's on the table, and nothing else.
TEST(SosText, AnMecpSos) {
  int32_t lat, lon;
  // A beacon, or a MAYDAY: an SOS, the position from the freetext.
  ASSERT_TRUE(geo::parseSos("MECP/0/B01 M01 P05 48.65200,20.13050 @1430", lat, lon));
  EXPECT_EQ(48652000, lat);
  EXPECT_EQ(20130500, lon);
  EXPECT_TRUE(geo::parseSos("MECP/0/M01 M07 P05 2pax 48.6520,20.1305", lat, lon));
  EXPECT_TRUE(geo::parseSos("MECP/1/B01 -41.2865,174.7762", lat, lon));
  EXPECT_TRUE(geo::isSos("MECP/0/M02"));                     // no position
  EXPECT_FALSE(geo::parseSos("MECP/0/M02", lat, lon));
  // Not one: a drill, a test, a lower severity without a beacon, an ack, a cancel.
  EXPECT_FALSE(geo::isSos("MECP/0/D01 M01 P05 48.65,20.13"));
  EXPECT_FALSE(geo::isSos("MECP/0/D02"));
  EXPECT_FALSE(geo::isSos("MECP/1/M01 48.65,20.13"));
  EXPECT_FALSE(geo::isSos("MECP/2/B02 R01"));
  EXPECT_FALSE(geo::isSos("MECP/2/B03"));
  EXPECT_FALSE(geo::isSos("see MECP/0/B01"));
}

// Typed by hand: a space after the last word, or a line break. MECP says such a
// text isn't one of its messages; an SOS is not to be missed for it.
TEST(SosText, AnMecpSosTypedByHand) {
  int32_t lat, lon;
  EXPECT_TRUE(geo::isSos("MECP/0/B01 "));
  EXPECT_TRUE(geo::isSos("MECP/0/B01 help \t"));
  EXPECT_TRUE(geo::isSos("MECP/0/B01 help \n"));
  EXPECT_TRUE(geo::isSos("MECP/0/B01 help\r\nleg broken"));
  EXPECT_TRUE(geo::isSos("MECP/0/B01\nhelp"));
  ASSERT_TRUE(geo::parseSos("MECP/0/B01\n50.06143,19.93658 ", lat, lon));
  EXPECT_EQ(50061430, lat);
  EXPECT_EQ(19936580, lon);
  EXPECT_EQ(geo::mecpBeacon("MECP/2/B03 all well "), mecp::Beacon::Cancel);
  EXPECT_EQ(geo::mecpBeacon("MECP/2/B02 "), mecp::Beacon::Ack);
  EXPECT_TRUE(geo::parseLocShare("Alice: MECP/3/P05 49.17950,20.08810 ", lat, lon));
  char label[16];
  ASSERT_TRUE(geo::parseLatLon("MECP/3/C08 49.17950,20.08810 hut ", lat, lon, label, sizeof(label)));
  EXPECT_STREQ("hut", label);
  // Still not one.
  EXPECT_FALSE(geo::isSos("MECP/0/B0 "));
  EXPECT_FALSE(geo::isSos("MECP/0/D01 "));
  EXPECT_FALSE(geo::isSos("   "));
}

TEST(GeoText, AnMecpPositionIsAShare) {
  int32_t lat, lon;
  ASSERT_TRUE(geo::parseLocShare("MECP/3/P05 50.06143,19.93658", lat, lon));
  EXPECT_EQ(50061430, lat);
  EXPECT_TRUE(geo::parseLocShare("Alice: MECP/3/L04 P05 49.17950,20.08810", lat, lon));   // a channel's
  EXPECT_EQ(49179500, lat);
  EXPECT_FALSE(geo::parseLocShare("MECP/3/L04 49.17950,20.08810", lat, lon));   // no P05
  EXPECT_FALSE(geo::parseLocShare("MECP/0/B01 P05 48.65,20.13", lat, lon));     // an SOS: parseSos's
  EXPECT_FALSE(geo::parseLocShare("MECP/3/P05", lat, lon));                     // no position
  // The decoder's GPS convention: not after a letter; out of range skipped.
  EXPECT_FALSE(geo::parseLocShare("MECP/3/P05 x48.65,20.13", lat, lon));
  ASSERT_TRUE(geo::parseLocShare("MECP/3/P05 95.0,200.0 47.3,8.5", lat, lon));
  EXPECT_EQ(47300000, lat);
  EXPECT_EQ(8500000, lon);
}

TEST(LiveTrack, AnAdvertMovesOnlyAnSos) {
  LiveTrackStore t;
  const uint8_t ann[6] = { 1, 2, 3, 4, 5, 6 }, bob[6] = { 9, 9, 9, 9, 9, 9 };
  t.update(ann, "SOS Ann", 1, 2, 1000, true, true);     // a DM's
  t.update(nullptr, "SOS Cy", 1, 2, 1000, false, true);  // a channel's
  t.update(bob, "Bob", 1, 2, 1000, true);                // a live share
  EXPECT_TRUE(t.followSos(ann, "Ann", 30, 40, 2000));
  EXPECT_EQ(t.slotAt(0).lat_1e6, 30);
  EXPECT_EQ(t.slotAt(0).ts, 2000u);
  EXPECT_TRUE(t.followSos(nullptr, "Cy", 50, 60, 2000));
  EXPECT_EQ(t.slotAt(1).lon_1e6, 60);
  EXPECT_FALSE(t.followSos(bob, "Bob", 70, 80, 2000));
  EXPECT_EQ(t.slotAt(2).lat_1e6, 1);
  EXPECT_FALSE(t.followSos(bob, "Ann", 70, 80, 2000));   // a DM's SOS goes by key, not name
}

// An SOS called off (B03) by whoever sent it: theirs goes, nothing else.
TEST(LiveTrack, AnSosEndsOnlyForItsSender) {
  LiveTrackStore t;
  const uint8_t ann[6] = { 1, 2, 3, 4, 5, 6 }, bob[6] = { 9, 9, 9, 9, 9, 9 };
  t.update(ann, "SOS Ann", 1, 2, 1000, true, true);     // a DM's
  t.update(nullptr, "SOS Cy", 1, 2, 1000, false, true);  // a channel's
  t.update(bob, "Bob", 1, 2, 1000, true);                // a live share
  EXPECT_FALSE(t.endSos(bob, "Bob"));                    // not an SOS
  EXPECT_FALSE(t.endSos(nullptr, "Ann"));                // a DM's goes by key
  EXPECT_TRUE(t.endSos(ann, "Ann"));
  EXPECT_FALSE(t.slotAt(0).used);
  EXPECT_FALSE(t.endSos(bob, "Cy"));                     // a channel's not by a DM of that name
  EXPECT_TRUE(t.slotAt(1).used);
  EXPECT_TRUE(t.endSos(nullptr, "Cy"));
  EXPECT_FALSE(t.slotAt(1).used);
  EXPECT_TRUE(t.slotAt(2).used);
}

TEST(SosMecp, AnAckOrCallOffAtMaydayIsNoSos) {
  int32_t lat, lon;
  EXPECT_FALSE(geo::isSos("MECP/0/B03 50.06,19.93"));
  EXPECT_FALSE(geo::parseSos("MECP/0/B03 50.06,19.93", lat, lon));
  EXPECT_FALSE(geo::isSos("MECP/0/B02"));
  EXPECT_EQ(geo::mecpBeacon("MECP/0/B03 50.06,19.93"), mecp::Beacon::Cancel);
  EXPECT_TRUE(geo::isSos("MECP/0/B01 50.06,19.93"));
  EXPECT_TRUE(geo::isSos("MECP/0/M01"));
}

TEST(LiveTrack, SosOutlivesAShareAndIsEvictedLast) {
  LiveTrackStore t;
  t.update(nullptr, "SOS Ann", 1, 2, 1000, false, true);
  uint32_t later = 1000 + LiveTrackStore::EXPIRY_SECS + 60;
  EXPECT_TRUE(t.isActive(0, later));
  EXPECT_FALSE(t.isActive(0, 1000 + LiveTrackStore::SOS_EXPIRY_SECS + 1));
  t.update(nullptr, "SOS Ann", 1, 2, 2000, false);   // a later update doesn't undo it
  EXPECT_TRUE(t.slotAt(0).sos);
  for (int i = 0; i < LiveTrackStore::CAPACITY + 3; i++) {
    char n[8];
    snprintf(n, sizeof(n), "n%d", i);
    t.update(nullptr, n, 1, 2, 3000 + i, false);
  }
  EXPECT_TRUE(t.slotAt(0).used && t.slotAt(0).sos);
}

TEST(SosText, ComposeNeverOverruns) {
  char t[12];
  SosEngine::compose(t, sizeof(t), "a long note {time}", SosEngine::NOWHERE, 0, 0, nullptr, -1, "14:32", -1);
  EXPECT_LT(strlen(t), sizeof(t));
}

TEST(SosText, ComposeCutsOnACharacter) {
  char t[23];   // "MECP/0/B01 no GPS " + "zżż" cut inside the second "ż"
  SosEngine::compose(t, sizeof(t), "z\xC5\xBC\xC5\xBC", SosEngine::NOWHERE, 0, 0, nullptr, -1, "", -1);
  EXPECT_STREQ(t, "MECP/0/B01 no GPS z\xC5\xBC");
}

TEST(SosTargets, ChannelsAndContacts) {
  NodePrefs p;
  EXPECT_FALSE(SosEngine::hasTargets(&p));
  p.sos_ch_mask = 1ULL << 39;
  EXPECT_TRUE(SosEngine::hasTargets(&p));
  p.sos_ch_mask = 0;
  p.sos_dm[2][5] = 1;
  EXPECT_TRUE(SosEngine::hasTargets(&p));
  EXPECT_FALSE(SosEngine::hasDm(&p, 0));
}

TEST_F(Sos, BeepOffByDefault) {
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, false));
  now += 60000;
  EXPECT_FALSE(sos.beepDue(now));
}

TEST_F(Sos, BeepKeepsGoingPastAnAck) {
  prefs.sos_beep_idx = 1;   // 30 s
  sos.start(now);
  EXPECT_FALSE(sos.beepDue(now));   // not in the countdown
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_FALSE(sos.beepDue(now));
  now += SosEngine::BEEP_FIRST_MS;
  EXPECT_TRUE(sos.beepDue(now));
  EXPECT_FALSE(sos.beepDue(now + 1000));
  sos.onReply("Bob", "ack");
  EXPECT_TRUE(sos.acked());
  EXPECT_TRUE(sos.beepDue(now + 30000));
  sos.stop();
  EXPECT_FALSE(sos.beepDue(now + 90000));
}

TEST_F(Sos, FirstFixPastTheLastSendStillGoesOut) {
  prefs.sos_repeat_idx = 1;   // 1 min
  sos.start(now);
  now += 10000;
  for (int i = 0; i < SosEngine::MAX_SENDS; i++) {
    ASSERT_TRUE(sos.loop(now, false)) << i;
    sos.markSent(now, false, true);
    now += 60000;
  }
  EXPECT_FALSE(sos.loop(now, false));
  EXPECT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_FALSE(sos.loop(now + 60000, true));
}

// An MECP app answers with B02, not the ACK word.
TEST_F(Sos, AnMecpAckIsAnAnswer) {
  activate();
  EXPECT_TRUE(sos.onReply("Ann", "MECP/2/B02 on our way", now));
  EXPECT_TRUE(sos.acked());
  EXPECT_STREQ(sos.responder(0).text, "MECP/2/B02 on our way");
  EXPECT_FALSE(sos.onReply("Bob", "MECP/3/P05 50.1,19.9", now));   // not an answer
}

TEST_F(Sos, AnswerKeepsWhoAndWhat) {
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_FALSE(sos.onReply("Bob", "hello there", now));   // no word, not yet someone who answered
  EXPECT_EQ(sos.responders(), 0);
  EXPECT_TRUE(sos.onReply("Bob", "ack, 20 min away", now));
  EXPECT_STREQ(sos.responder(0).name, "Bob");
  EXPECT_STREQ(sos.responder(0).text, "ack, 20 min away");
  EXPECT_EQ(sos.responder(0).at, now);
}

TEST_F(Sos, TheWordAloneHasNoText) {
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_TRUE(sos.onReply("Bob", "ack", now));
  EXPECT_STREQ(sos.responder(0).text, "");
}

TEST_F(Sos, TheBareWordKeepsWhatTheySaidBefore) {
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_TRUE(sos.onReply("Bob", "ack, 20 min away", now));
  EXPECT_TRUE(sos.onReply("Bob", "ACK", now + 1000));
  EXPECT_STREQ(sos.responder(0).text, "ack, 20 min away");
  EXPECT_EQ(sos.responder(0).at, now + 1000);
}

TEST_F(Sos, ThoseWhoAnsweredAreFollowedWithoutTheWord) {
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_TRUE(sos.onReply("Bob", "ack", now));
  EXPECT_TRUE(sos.onReply("Ann", "ACK coming too", now + 1000));
  EXPECT_EQ(sos.responders(), 2);
  EXPECT_STREQ(sos.responder(0).name, "Ann");
  EXPECT_TRUE(sos.onReply("Bob", "5 minutes", now + 2000));
  EXPECT_EQ(sos.responders(), 2);
  EXPECT_STREQ(sos.responder(0).name, "Bob");
  EXPECT_STREQ(sos.responder(0).text, "5 minutes");
  EXPECT_FALSE(sos.onReply("Eve", "hi", now + 3000));
  EXPECT_EQ(sos.responders(), 2);
}

TEST_F(Sos, TheQuietestResponderMakesRoom) {
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  for (const char* n : { "A", "B", "C", "D" }) EXPECT_TRUE(sos.onReply(n, "ack", now));
  EXPECT_EQ(sos.responders(), (int)SosEngine::RESPONDERS_MAX);
  EXPECT_STREQ(sos.responder(0).name, "D");
  EXPECT_STREQ(sos.responder(2).name, "B");
}

TEST_F(Sos, ALongAnswerIsCutOnACharacter) {
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  std::string msg = "ack ";
  while (msg.size() < 80) msg += "\xC5\x82";   // l-stroke: 2 bytes
  ASSERT_TRUE(sos.onReply("Bob", msg.c_str(), now));
  const char* t = sos.responder(0).text;
  EXPECT_EQ((strlen(t) - 4 - 3) % 2, 0u);   // "ack ", whole letters, "..."
  EXPECT_STREQ(t + strlen(t) - 3, "...") << "cut, and says so";
}

// The messages stop at an answer, the beacon goes on at the Repeat gap.
TEST_F(Sos, TheBeaconOutlivesTheMessages) {
  prefs.sos_repeat_idx = 1;   // 1 min
  sos.start(now);
  EXPECT_FALSE(sos.beaconDue(now + 600000));   // not in the countdown
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  sos.markBeacon(now);
  EXPECT_FALSE(sos.beaconDue(now + 59000));
  EXPECT_TRUE(sos.onReply("Bob", "ACK", now));
  now += 60000;
  EXPECT_FALSE(sos.loop(now, true));
  EXPECT_TRUE(sos.beaconDue(now));
  sos.markBeacon(now);
  EXPECT_FALSE(sos.beaconDue(now + 1000));
  sos.stop();
  EXPECT_FALSE(sos.beaconDue(now + 600000));
}

TEST_F(Sos, TheBeaconWithRepeatOffEveryFiveMinutes) {
  prefs.sos_repeat_idx = 0;   // once
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  sos.markBeacon(now);
  EXPECT_FALSE(sos.beaconDue(now + SosEngine::BEACON_MS - 1000));
  EXPECT_TRUE(sos.beaconDue(now + SosEngine::BEACON_MS));
  char b[32];
  sos.nextLine(b, sizeof(b), now);
  EXPECT_STREQ(b, "Advert every 5 min");
}

// Settings changed while one runs count at once, from the last send / beep /
// advert: not only from the next one, and Repeat off -> on starts it again.
TEST_F(Sos, ASettingChangedWhileItRunsCountsAtOnce) {
  activate();
  const uint32_t sent = now;
  prefs.sos_repeat_idx = 1;   // 5 min -> 1 min
  EXPECT_FALSE(sos.loop(sent + 59000, true));
  EXPECT_TRUE(sos.loop(sent + 60000, true));
  sos.markSent(sent + 60000, true, true);
  prefs.sos_repeat_idx = 0;   // off: no more messages
  EXPECT_FALSE(sos.loop(sent + 10UL * 60000UL, true));
  EXPECT_EQ(sos.nextSecs(sent + 10UL * 60000UL), -1);
  prefs.sos_repeat_idx = 2;   // on again, 2 min: overdue, so now
  EXPECT_TRUE(sos.loop(sent + 10UL * 60000UL, true));

  sos.markBeacon(sent);
  prefs.sos_repeat_idx = 4;   // 10 min: the advert follows it
  EXPECT_FALSE(sos.beaconDue(sent + 9UL * 60000UL));
  prefs.sos_repeat_idx = 1;
  EXPECT_TRUE(sos.beaconDue(sent + 60000));

  prefs.sos_beep_idx = 3;     // 5 min
  EXPECT_TRUE(sos.beepDue(sent + SosEngine::BEEP_FIRST_MS));
  EXPECT_FALSE(sos.beepDue(sent + SosEngine::BEEP_FIRST_MS + 30000));
  prefs.sos_beep_idx = 1;     // 30 s
  EXPECT_TRUE(sos.beepDue(sent + SosEngine::BEEP_FIRST_MS + 30000));
}

TEST_F(Sos, AdvertOffSendsNoBeacon) {
  prefs.sos_advert = NodePrefs::SOS_ADVERT_OFF;
  prefs.sos_repeat_idx = 0;
  activate();
  sos.markBeacon(now);
  EXPECT_FALSE(sos.beaconDue(now + SosEngine::BEACON_MS));
  char b[32];
  sos.nextLine(b, sizeof(b), now);
  EXPECT_STREQ(b, "No more sends");
  prefs.sos_advert = NodePrefs::SOS_ADVERT_FLOOD;   // on again: due, by the same gap
  EXPECT_TRUE(sos.beaconDue(now + SosEngine::BEACON_MS));
}

TEST(SosPrefs, CountdownGoesTo30s) {
  EXPECT_EQ(NodePrefs::sosCountdownSecs(3), 30);
  EXPECT_EQ(NodePrefs::sosCountdownSecs(9), 30);   // out of range: the longest, the safe one
  EXPECT_STREQ(NodePrefs::sosAdvertLabel(NodePrefs::SOS_ADVERT_FLOOD), "Flood");
}

TEST_F(Sos, TheStatusLines) {
  char b[32];
  sos.start(now);
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.sentLine(b, sizeof(b));
  EXPECT_STREQ(b, "Not sent");
  sos.markSent(now, true, true);
  sos.sentLine(b, sizeof(b));
  EXPECT_STREQ(b, "Sent 1 x");
  sos.nextLine(b, sizeof(b), now);
  EXPECT_STREQ(b, "Next in 5 min");
  sos.nextLine(b, sizeof(b), now + 5UL * 60000UL - 30000UL);
  EXPECT_STREQ(b, "Next in 30 s");
  sos.nextLine(b, sizeof(b), now + 5UL * 60000UL - 30000UL, true);
  EXPECT_STREQ(b, "Next in <1 min");
  sos.nextLine(b, sizeof(b), now, true);
  EXPECT_STREQ(b, "Next in 5 min");
  prefs.sos_repeat_idx = 0;
  sos.markSent(now, true, true);
  sos.nextLine(b, sizeof(b), now);
  EXPECT_STREQ(b, "Advert every 5 min");
}

TEST_F(Sos, TheGpsIsWantedUntilTheEnd) {
  EXPECT_FALSE(sos.gpsWanted());
  sos.start(now);
  EXPECT_TRUE(sos.gpsWanted());      // the countdown already: a fix for the first send
  now += 10000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_TRUE(sos.gpsWanted());
  EXPECT_TRUE(sos.onReply("Ann", "ACK", now));
  EXPECT_TRUE(sos.gpsWanted());      // answered: the beacon still gives the position
  sos.stop();
  EXPECT_FALSE(sos.gpsWanted());
}

TEST_F(Sos, TheScreenGoesOffSoonerOnlyWhileOneRuns) {
  EXPECT_EQ(sos.screenMs(0), 0u);
  EXPECT_EQ(sos.screenMs(120000), 120000u);
  sos.start(now);
  EXPECT_EQ(sos.screenMs(0), (uint32_t)SosEngine::SCREEN_MS);
  EXPECT_EQ(sos.screenMs(120000), (uint32_t)SosEngine::SCREEN_MS);
  EXPECT_EQ(sos.screenMs(5000), 5000u);
}

// A trial: the same way out, once, alarming nobody, and over by itself.
TEST_F(Sos, ATrialGoesOnceWithoutBeaconOrBeep) {
  prefs.sos_countdown_idx = 3;   // 30 s: for a real one
  prefs.sos_beep_idx = 1;
  sos.start(now, true);
  EXPECT_TRUE(sos.trial());
  EXPECT_EQ(sos.secsLeft(now), 5);
  now += 5000;
  ASSERT_TRUE(sos.loop(now, false));
  sos.markSent(now, false, true);
  char b[32];
  sos.nextLine(b, sizeof(b), now);
  EXPECT_STREQ(b, "Waiting for answer");
  now += 60000;
  ASSERT_TRUE(sos.loop(now, true)) << "the first fix";
  sos.markSent(now, true, true);
  for (int i = 0; i < 8 * 60; i++) {
    now += 1000;
    ASSERT_FALSE(sos.loop(now, true));
    ASSERT_FALSE(sos.beaconDue(now));
    ASSERT_FALSE(sos.beepDue(now));
  }
  EXPECT_FALSE(sos.trialOver(now));
  EXPECT_TRUE(sos.onReply("Ann", "ack", now));
  now += 60000;
  EXPECT_TRUE(sos.trialOver(now));
  sos.stop();
  EXPECT_FALSE(sos.trial());
  sos.start(now);
  EXPECT_EQ(sos.secsLeft(now), 30);
  now += 30000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, true);
  EXPECT_FALSE(sos.trialOver(now + 3600000UL)) << "a real one never ends by itself";
}

TEST_F(Sos, ATrialThatDidNotGoOutIsTriedAgain) {
  sos.start(now, true);
  now += 5000;
  ASSERT_TRUE(sos.loop(now, true));
  sos.markSent(now, true, false);
  EXPECT_FALSE(sos.loop(now + 1, true));
  EXPECT_TRUE(sos.loop(now + (uint32_t)SosEngine::RETRY_MS, true));
}

TEST(SosText, ATrialIsNoSosButKeepsItsPosition) {
  char t[128];
  int16_t alt = 212;
  SosEngine::compose(t, sizeof(t), "Leg broken {alt} {time}", SosEngine::FIX, 50061430, 19936580, &alt, -1, "14:32", -1, true);
  EXPECT_STREQ(t, "MECP/3/D02 P05 50.06143,19.93658 SOS test Leg broken 212m @1432");
  int32_t lat = 0, lon = 0;
  EXPECT_FALSE(geo::isSos(t));
  EXPECT_FALSE(geo::parseSos(t, lat, lon));
  EXPECT_EQ(geo::mecpBeacon(t), mecp::Beacon::None);
  ASSERT_TRUE(geo::parseLocShare(t, lat, lon));
  EXPECT_EQ(lat, 50061430);
  SosEngine::compose(t, sizeof(t), "{time}", SosEngine::NOWHERE, 0, 0, nullptr, -1, "14:32", -1, true);
  EXPECT_STREQ(t, "MECP/3/D02 SOS test no GPS @1432");
  EXPECT_FALSE(geo::isSos(t));
}

TEST(SosTargets, Counts) {
  NodePrefs p;
  EXPECT_FALSE(SosEngine::hasTargets(&p));
  p.sos_ch_mask = (1ULL << 0) | (1ULL << 7) | (1ULL << 63);
  EXPECT_EQ(SosEngine::channels(&p), 3);
  EXPECT_TRUE(SosEngine::hasTargets(&p));
  p.sos_ch_mask = 0;
  p.sos_dm[1][3] = 0x42;
  EXPECT_EQ(SosEngine::contacts(&p), 1);
  EXPECT_TRUE(SosEngine::hasTargets(&p));
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
