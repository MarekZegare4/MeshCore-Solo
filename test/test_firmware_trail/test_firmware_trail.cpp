#include "../firmware/Harness.h"
#include "../firmware/Routes.h"

#include "MyMesh.h"
#include "SavedTrails.h"
#include "UITask.h"
#include "ui-core/UiCore.h"
#include "ui-core/TrailProfile.h"
#include "ui-core/BackupFile.h"

#include <cmath>

// The GPS trail read out over the companion protocol (MyMeshTrail.h: the
// configurator, tools/solo/trail.py), the two saved trails (SavedTrails.h),
// and a saved one put back from a backup.

using namespace fw;

extern MyMesh the_mesh;
extern UITask ui_task;

namespace {

const uint8_t CMD_TRAIL = 0x7B;
enum : uint8_t { T_INFO, T_GET, T_READ, T_BEGIN, T_DATA, T_END, T_ABORT };
const uint8_t NOT_FOUND = 2, TABLE_FULL = 3, BAD_STATE = 4, ILLEGAL = 6;
const uint8_t START = 1;   // flags: a new segment

uint32_t u32(const Frame& f, size_t at) { uint32_t v = 0; if (f.size() >= at + 4) memcpy(&v, &f[at], 4); return v; }
void add32(Frame& f, uint32_t v) { for (int i = 0; i < 4; i++) f.push_back((uint8_t)(v >> (8 * i))); }

struct Pt {
  int32_t lat = 0, lon = 0; uint32_t ts = 0; int16_t alt = 0; uint8_t flags = 0;
  bool operator==(const Pt& o) const { return lat == o.lat && lon == o.lon && ts == o.ts && alt == o.alt && flags == o.flags; }
};
std::ostream& operator<<(std::ostream& o, const Pt& p) { return o << p.lat << "," << p.lon << "@" << p.ts << " " << p.alt << "/" << (int)p.flags; }
using Pts = std::vector<Pt>;

struct Head { bool there = false; uint8_t gen = 0, flags = 0; uint32_t first = 0, count = 0, secs = 0, t0 = 0, t1 = 0, meters = 0; };
Head head(uint8_t id) {
  const Frame f = ask({ CMD_TRAIL, T_GET, id });
  Head h;
  if (f.size() == 2) { EXPECT_EQ(f, (Frame{ RESP_ERR, NOT_FOUND })); return h; }
  EXPECT_EQ(f.size(), 29u);
  EXPECT_EQ(f[2], id);
  h.there = true; h.gen = f[3]; h.flags = f[4];
  h.first = u32(f, 5); h.count = u32(f, 9); h.secs = u32(f, 13); h.t0 = u32(f, 17); h.t1 = u32(f, 21); h.meters = u32(f, 25);
  return h;
}
Frame readAt(uint8_t id, uint32_t at) { Frame q{ CMD_TRAIL, T_READ, id }; add32(q, at); return ask(q); }
Pts pointsIn(const Frame& f) {
  Pts v;
  if (f.size() < 9 || f[0] != CMD_TRAIL) { ADD_FAILURE() << "no points"; return v; }
  EXPECT_EQ(f.size(), 9u + f[8] * 15u);
  for (int k = 0; k < f[8]; k++) {
    const uint8_t* p = &f[9 + 15 * k];
    Pt t;
    memcpy(&t.lat, p, 4); memcpy(&t.lon, p + 4, 4); memcpy(&t.ts, p + 8, 4); memcpy(&t.alt, p + 12, 2);
    t.flags = p[14];
    v.push_back(t);
  }
  return v;
}
Pts read(uint8_t id) {
  Pts all;
  const Head h = head(id);
  for (uint32_t at = h.first; h.there;) {
    const Pts some = pointsIn(readAt(id, at));
    if (some.empty()) break;
    all.insert(all.end(), some.begin(), some.end());
    at += some.size();
  }
  return all;
}
Frame upload(const Pts& pts, uint32_t secs, uint32_t say = 0) {
  Frame b{ CMD_TRAIL, T_BEGIN };
  add32(b, say ? say : (uint32_t)pts.size());
  add32(b, secs);
  Frame r = ask(b);
  if (r[0] != CMD_TRAIL) return r;
  for (size_t i = 0; i < pts.size(); i += 11) {
    const size_t n = std::min<size_t>(11, pts.size() - i);
    Frame d{ CMD_TRAIL, T_DATA };
    add32(d, (uint32_t)i);
    d.push_back((uint8_t)n);
    for (size_t k = i; k < i + n; k++) {
      add32(d, (uint32_t)pts[k].lat); add32(d, (uint32_t)pts[k].lon); add32(d, pts[k].ts);
      d.push_back((uint8_t)pts[k].alt); d.push_back((uint8_t)((uint16_t)pts[k].alt >> 8));
      d.push_back(pts[k].flags);
    }
    r = ask(d);
    if (r[0] != RESP_OK) return r;
  }
  return ask({ CMD_TRAIL, T_END });
}

void clearAll() {
  hook("trail clear");
  while (SavedTrails::exists(0)) SavedTrails::remove(0);
}
// n bends, 60 m each, from `north` metres on; the recording goes on or starts.
void walk(int n, double north) {
  cli("trail on");
  for (int i = 0; i < n; i++) { gpsAt(north + i * 60, i % 2 * 60); pass(1100); }
}

class Trails : public ::testing::Test {
protected:
  void SetUp() override { clearAll(); }
  void TearDown() override { clearAll(); cli("fakegps off"); }
};

}  // namespace

TEST_F(Trails, NothingThereAndWhatTheCommandTakes) {
  const Frame i = ask({ CMD_TRAIL, T_INFO });
  ASSERT_EQ(i.size(), 9u);
  EXPECT_EQ(i[2], 1);                       // the protocol's version
  EXPECT_EQ(i[3], 2);                       // saved ones
  EXPECT_EQ(u32(i, 4), (uint32_t)TrailStore::CAPACITY);
  EXPECT_EQ(i[8], 11);                      // points a frame
  for (uint8_t id : { 0, 1, 2, 3, 255 }) EXPECT_FALSE(head(id).there) << (int)id;
  EXPECT_EQ(ask({ CMD_TRAIL }), (Frame{ RESP_ERR, ILLEGAL }));
  EXPECT_EQ(ask({ CMD_TRAIL, T_GET }), (Frame{ RESP_ERR, ILLEGAL }));
  EXPECT_EQ(ask({ CMD_TRAIL, T_READ, 0, 0 }), (Frame{ RESP_ERR, ILLEGAL }));
  EXPECT_EQ(ask({ CMD_TRAIL, T_DATA, 0, 0, 0, 0, 1 }), (Frame{ RESP_ERR, BAD_STATE }));
  EXPECT_EQ(ask({ CMD_TRAIL, T_END }), (Frame{ RESP_ERR, BAD_STATE }));
  EXPECT_EQ(ask({ CMD_TRAIL, 99 })[0], RESP_ERR);
}

// The one being recorded: every point, the last fix too, then more of it.
TEST_F(Trails, TheLiveOneReadWhileItGrows) {
  walk(25, 0);
  Head h = head(0);
  ASSERT_TRUE(h.there);
  EXPECT_EQ(h.flags, 1) << "recording";
  EXPECT_EQ(h.count, 25u);
  EXPECT_NEAR(h.meters, 24 * 85, 40);
  Pts p = read(0);
  ASSERT_EQ(p.size(), 25u);
  EXPECT_EQ(p[0].flags & START, START);
  EXPECT_EQ(p[1].flags & START, 0);
  EXPECT_EQ(p[0].ts, h.t0);
  EXPECT_EQ(p[24].ts, h.t1);
  double la, lo;
  offset(24 * 60, 0, la, lo);
  EXPECT_NEAR(p[24].lat, la * 1e6, 1) << "where it is now, not only the last bend";
  walk(3, 25 * 60);
  const Pts more = read(0);
  EXPECT_EQ(more.size(), 28u);
  EXPECT_TRUE(std::equal(p.begin(), p.end() - 1, more.begin()));
  EXPECT_EQ(head(0).gen, h.gen);
  EXPECT_TRUE(pointsIn(readAt(0, 28)).empty()) << "past its end";
  hook("trail clear");
  EXPECT_FALSE(head(0).there);
  walk(3, 0);
  EXPECT_NE(head(0).gen, h.gen) << "another trail";
}

// A full ring lets its oldest go: the places stay the same points'.
TEST_F(Trails, TheOldestDroppedWhileRead) {
  walk(TrailStore::CAPACITY + 1, 0);        // one point held back as the candidate
  const Pts early = pointsIn(readAt(0, 100));
  walk(20, (TrailStore::CAPACITY + 1) * 60);
  const Head h = head(0);
  EXPECT_GT(h.first, 0u);
  EXPECT_EQ(pointsIn(readAt(0, 100)), early);
  const Frame gone = readAt(0, 0);
  EXPECT_EQ(u32(gone, 4), h.first) << "answered from the oldest there is";
  EXPECT_EQ(read(0).size(), h.count);
}

TEST_F(Trails, TwoSavedAndTheSameOneAgainInItsPlace) {
  walk(5, 0);
  ASSERT_EQ(hook("trail save"), "0");
  EXPECT_EQ(head(1).count, 5u);
  EXPECT_FALSE(head(2).there);
  walk(3, 5 * 60);                          // gone on, saved again: still one
  ASSERT_EQ(hook("trail save"), "0");
  const Pts first = read(1);
  EXPECT_EQ(first.size(), 8u);
  EXPECT_FALSE(head(2).there);
  EXPECT_EQ(read(0), first);

  hook("trail clear");                      // a second recording
  walk(4, 9000);
  ASSERT_EQ(hook("trail save"), "0");
  EXPECT_EQ(head(1).count, 4u);
  EXPECT_EQ(read(2), first);
  hook("trail clear");                      // a third: the oldest goes
  walk(6, 19000);
  ASSERT_EQ(hook("trail save"), "0");
  EXPECT_EQ(head(1).count, 6u);
  EXPECT_EQ(head(2).count, 4u);

  // The older one loaded and carried on: the newest again, the other kept.
  const Pts newest = read(1);
  ASSERT_EQ(hook("trail load 1"), "0");
  EXPECT_EQ(hook("trail"), "0,4");
  walk(2, 9000 + 5 * 60);
  ASSERT_EQ(hook("trail save"), "0");
  EXPECT_EQ(head(1).count, 6u);
  EXPECT_NE(read(1), newest);
  EXPECT_EQ(read(2), newest);

  EXPECT_TRUE(SavedTrails::remove(0));      // the older one moves up
  EXPECT_EQ(read(1), newest);
  EXPECT_FALSE(head(2).there);
}

// No room for a new one even in the older one's place: refused, both kept.
TEST_F(Trails, ASaveRefusedForRoomCostsNothing) {
  walk(4, 0);
  ASSERT_EQ(hook("trail save"), "0");
  const Pts older = read(1);
  hook("trail clear");
  walk(5, 9000);
  ASSERT_EQ(hook("trail save"), "0");
  const Pts newer = read(1);
  hook("trail clear");
  walk(6, 19000);
  DataStore* ds = the_mesh.getDataStore();
  FILESYSTEM* fs = SavedTrails::fs();
  const uint32_t was = SimFS::capacity();
  SimFS::capacity() = fs->usedBytes() + 4096;
  ds->bulkFreed(fs);
  const std::string got = hook("trail save");
  SimFS::capacity() = was;
  ds->bulkFreed(fs);
  EXPECT_EQ(got, std::to_string(SavedTrails::NO_ROOM));
  EXPECT_EQ(read(1), newer);
  EXPECT_EQ(read(2), older);
  EXPECT_EQ(hook("trail save"), "0") << "with room again";
}

// Power lost between the two renames: the new one is alone in its temp file.
TEST_F(Trails, ASaveCutShortBetweenItsRenames) {
  walk(4, 0);
  hook("trail save");
  const Pts was = read(1);
  hook("trail clear");
  walk(5, 9000);
  hook("trail save");
  const Pts now = read(1);
  FILESYSTEM* fs = SavedTrails::fs();
  ASSERT_TRUE(fs->rename("/trail", "/trail.tmp"));
  EXPECT_EQ(read(1), now);
  EXPECT_EQ(read(2), was);
}

TEST_F(Trails, PutBackPointByPoint) {
  Pts a, b;
  for (int i = 0; i < 40; i++) a.push_back({ 49000000 + i * 500, 20000000 - i * 300, 1790000000u + i * 10, (int16_t)(i % 7 ? 900 + i : -32768), (uint8_t)(i % 20 == 0) });
  for (int i = 0; i < 3; i++) b.push_back({ -1000 * i, -179000000, 1780000000u + i, 5, 0 });
  EXPECT_EQ(upload(a, 3600), (Frame{ CMD_TRAIL, T_END, 1 }));
  EXPECT_EQ(upload(b, 60), (Frame{ CMD_TRAIL, T_END, 2 }));
  EXPECT_EQ(read(1), a);
  EXPECT_EQ(read(2), b);
  const Head h = head(1);
  EXPECT_EQ(h.secs, 3600u);
  EXPECT_EQ(h.t0, 1790000000u);
  EXPECT_EQ(upload(b, 60), (Frame{ RESP_ERR, TABLE_FULL })) << "what's saved stays";
  EXPECT_EQ(hook("trail load"), "0");
  EXPECT_EQ(read(0), a);

  SavedTrails::remove(0);
  SavedTrails::remove(0);
  EXPECT_EQ(upload(a, 1, TrailStore::CAPACITY + 1), (Frame{ RESP_ERR, ILLEGAL })) << "more than it could load";
  Pts bad = a;
  bad[20].lat = 95000000;
  EXPECT_EQ(upload(bad, 1)[0], RESP_ERR);
  EXPECT_EQ(upload(a, 1, 41)[0], RESP_ERR) << "a point short";
  EXPECT_FALSE(head(1).there);
  EXPECT_FALSE(SavedTrails::fs()->exists("/trail.tmp"));

  // One begun, and the device saves its own meanwhile.
  Frame begin{ CMD_TRAIL, T_BEGIN };
  add32(begin, 40); add32(begin, 1);
  EXPECT_EQ(ask(begin), (Frame{ CMD_TRAIL, T_BEGIN, 1 }));
  EXPECT_FALSE(head(1).there) << "half of one isn't there yet";
  ASSERT_EQ(hook("trail save"), "0");
  EXPECT_EQ(ask({ CMD_TRAIL, T_END }), (Frame{ RESP_ERR, BAD_STATE }));
  EXPECT_EQ(read(1), a);
}

// ReadAhead.h keeps a block of the file between the frames: read whole across
// its ends, from anywhere, and never a point of the trail that was in its
// place before.
TEST_F(Trails, ReadBackNeverTheOneBefore) {
  Pts a, b;
  for (int i = 0; i < 500; i++) {
    a.push_back({ 49000000 + i * 500, 20000000, 1790000000u + i * 10, (int16_t)i, 0 });
    b.push_back({ -1000 * i, -179000000, 1780000000u + i, 5, 0 });
  }
  ASSERT_EQ(upload(a, 3600), (Frame{ CMD_TRAIL, T_END, 1 }));
  EXPECT_EQ(read(1), a);
  EXPECT_EQ(pointsIn(readAt(1, 495)), Pts(a.begin() + 495, a.end()));
  EXPECT_TRUE(pointsIn(readAt(1, 500)).empty());
  ASSERT_EQ(upload(b, 60), (Frame{ CMD_TRAIL, T_END, 2 }));

  EXPECT_EQ(pointsIn(readAt(1, 0))[0], a[0]);
  EXPECT_EQ(pointsIn(readAt(2, 0))[0], b[0]) << "the two in turns";
  EXPECT_EQ(pointsIn(readAt(1, 11))[0], a[11]);
  SavedTrails::remove(0);                       // half read: the other moves into its place or it's gone
  const Head h = head(1);
  if (h.there) EXPECT_EQ(read(1), b);
  else EXPECT_EQ(readAt(1, 22)[0], RESP_ERR);
}

// Both in the device's own backup, put back on it once, not twice.
TEST_F(Trails, InTheBackup) {
  Pts a, b;
  for (int i = 0; i < 30; i++) a.push_back({ 49000000 + i * 500, 20000000, 1790000000u + i, 700, (uint8_t)(i == 0) });
  for (int i = 0; i < 12; i++) b.push_back({ 48000000 + i * 500, 21000000, 1780000000u + i, -32768, (uint8_t)(i == 0) });
  upload(a, 300);
  upload(b, 120);
  bkfile::Buf inner;
  jsonw::Writer w(bkfile::Buf::put, &inner);
  bkfile::Report rep;
  ASSERT_TRUE(the_mesh.backupWrite(w, false, rep));
  auto restore = [&] {
    bkfile::Report r;
    the_mesh.backupRestore(jsonr::parse(inner.p, inner.n), bkfile::partBit(bkfile::P_TRAILS), r);
    return r;
  };
  EXPECT_EQ(restore().bad, 0);
  EXPECT_EQ(head(2).count, 12u);
  clearAll();
  const bkfile::Report r = restore();
  EXPECT_EQ(r.bad, 0);
  EXPECT_EQ(r.ok, 2);
  EXPECT_EQ(read(1), a);
  EXPECT_EQ(read(2), b);
  EXPECT_EQ(head(1).secs, 300u);
}

// ── What a trail comes to (ui-core/TrailProfile.h's Totals) ──

static trailprofile::Totals totals() { return trailprofile::totals(ui_task.core().trail.store()); }
// `n` steps of 6 m, 4 s each, a straight way north from `from` metres on.
static void stroll(int n, double from) {
  for (int i = 1; i <= n; i++) { gpsAt(from + i * 6, 0); pass(4000); }
}
// A flood a repeater passed on: the bars in the status bar light up.
static void repeaterHeard() {
  Frame f{ 0x15, 1, 0xAA };   // GRP_TXT, flooded, one hop
  for (int i = 0; i < 24; i++) f.push_back((uint8_t)(i * 7));
  hear(f);
}

// A rest in the middle of a straight way isn't time in motion, and costs the
// trail two points, not one a step.
TEST_F(Trails, ARestIsNotTimeInMotion) {
  gpsAt(0, 0);
  cli("trail on");
  stroll(40, 0);
  pass(300000, 1000);
  stroll(40, 240);
  cli("trail off");
  const trailprofile::Totals t = totals();
  EXPECT_NEAR(t.total, 480, 12);
  EXPECT_NEAR(t.moving, 320, 25);
  EXPECT_NEAR(ui_task.core().trail.store().elapsedSeconds(), 620, 10);
  EXPECT_NEAR(t.speed(), 5.4, 0.4);
  EXPECT_LE(ui_task.core().trail.store().count(), 6);
}

// A clock set while walking (the GPS's first time) isn't hours in motion.
TEST_F(Trails, AClockSetOnTheWay) {
  TrailStore t;
  uint32_t ts = 1000;
  for (int i = 0; i < 20; i++) { if (i == 10) ts = 1790000000u; t.addPoint(49000000 + i * 60, 20000000 + i % 2 * 60, ts += 5, 5); }
  t.settle();
  EXPECT_LE(trailprofile::totals(t).moving, 130);
}

// With signal: the way on which a repeater had been heard in the last ten
// minutes, the stretches cut where it came and went; kept in a saved one and
// in a backup.
TEST_F(Trails, TheWayWithSignal) {
  pass(11 * 60000, 1000);   // whatever was heard before is old
  gpsAt(0, 0);
  cli("trail on");
  stroll(50, 0);
  EXPECT_EQ(totals().signal, 0);
  EXPECT_NEAR(totals().looked, 300, 12);
  repeaterHeard();
  stroll(300, 300);         // 20 min: heard for the first ten
  cli("trail off");
  const trailprofile::Totals t = totals();
  EXPECT_NEAR(t.total, 2100, 12);
  EXPECT_NEAR(t.signal, 900, 20);
  EXPECT_NEAR(t.looked, 2100, 12);
  EXPECT_EQ(t.signalPct(), 43);
  EXPECT_LE(ui_task.core().trail.store().count(), 6);

  ASSERT_EQ(hook("trail save"), "0");
  const Pts saved = read(1);
  bkfile::Buf inner;
  jsonw::Writer w(bkfile::Buf::put, &inner);
  bkfile::Report rep;
  ASSERT_TRUE(the_mesh.backupWrite(w, false, rep));
  clearAll();
  EXPECT_EQ(totals().total, 0);
  the_mesh.backupRestore(jsonr::parse(inner.p, inner.n), bkfile::partBit(bkfile::P_TRAILS), rep);
  EXPECT_EQ(read(1), saved);
  ASSERT_EQ(hook("trail load"), "0");
  EXPECT_NEAR(totals().signal, 900, 20);
  EXPECT_NEAR(totals().moving, t.moving, 1);
}

// One from before the signal was noted: not "none", but not known.
TEST_F(Trails, AnOlderOneSaysNothingOfTheSignal) {
  Pts a;
  for (int i = 0; i < 10; i++) a.push_back({ 49000000 + i * 500, 20000000, 1790000000u + i * 40, 700, (uint8_t)(i == 0) });
  upload(a, 400);
  ASSERT_EQ(hook("trail load"), "0");
  EXPECT_GT(totals().total, 0);
  EXPECT_EQ(totals().looked, 0);
}

FIRMWARE_TEST_MAIN()
