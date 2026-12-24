#include "../firmware/Harness.h"

#include <cstring>

// GPX import (ui-core/GpxImport.h, the L2's import off its card) on the whole
// firmware (test/firmware/Harness.h): a file written to disk, imported with
// the test hooks' "gpx" into a route slot, and the slot read back -- its
// header as the site reads it (CMD_ROUTE GET), its points from the file.

using namespace fw;

static const uint8_t CMD_ROUTE = 0x7D;
enum { R_INFO, R_GET, R_BEGIN, R_DATA, R_END, R_DELETE, R_ABORT };
enum { OK, NO_FILE, NO_POINTS, NO_MEMORY, NO_SLOT, WRITE_FAILED };   // gpximport::Result
static const int16_t ELE_NONE = -32768;
static const char* GPX_DIR = ".pio/sim_test_gpx";

struct Import { int result = -1, slot = -1, points = -1, ele = -1, dev_dm = -1; std::string name; };
static std::ostream& operator<<(std::ostream& o, const Import& i) {
  return o << "result " << i.result << ", slot " << i.slot << ", " << i.points << " points, ele " << i.ele
           << ", stray " << i.dev_dm << " dm, \"" << i.name << "\"";
}

struct Point { int32_t lat, lon; uint32_t cum_m; int16_t ele; };

// A GPX file's text written as `file` in the test's folder; its path.
static std::string writeGpx(const std::string& file, const std::string& text) {
  std::filesystem::create_directories(GPX_DIR);
  const std::string path = std::string(GPX_DIR) + "/" + file;
  std::ofstream(path, std::ios::binary) << text;
  return path;
}
static std::string gpx(const std::string& body) {
  return "<?xml version=\"1.0\"?>\n<gpx version=\"1.1\" creator=\"test\">\n" + body + "</gpx>\n";
}
static Import import(const std::string& path, int max_points = 0) {
  Import i;
  const std::string r = hook("gpx " + path + (max_points ? " " + std::to_string(max_points) : ""));
  char name[64] = {};
  if (sscanf(r.c_str(), "%d,%d,%d,%d,%d,%63[^\n]", &i.result, &i.slot, &i.points, &i.ele, &i.dev_dm, name) >= 5) i.name = name;
  return i;
}
static void deleteSlot(int slot) {
  if (slot >= 0) ask({ CMD_ROUTE, R_DELETE, (uint8_t)slot });
}

// An import whose slot is deleted at the end of the test.
struct Imported {
  Import i;
  explicit Imported(const Import& r) : i(r) {}
  ~Imported() { deleteSlot(i.slot); }
};

// The slot's points, from its file (RoutePoint: lat, lon, cum_m, ele, pad).
static std::vector<Point> points(int slot) {
  const std::string f = readFile("/rt" + std::to_string(slot));
  std::vector<Point> v;
  const size_t trailer = 52;
  if (f.size() < trailer || (f.size() - trailer) % 16) return v;
  for (size_t at = 0; at + 16 <= f.size() - trailer; at += 16) {
    Point p;
    memcpy(&p.lat, &f[at], 4);
    memcpy(&p.lon, &f[at + 4], 4);
    memcpy(&p.cum_m, &f[at + 8], 4);
    memcpy(&p.ele, &f[at + 12], 2);
    v.push_back(p);
  }
  return v;
}

// The site's view of a slot: count, length, flags, name.
struct Header { int count = -1; uint32_t length_m = 0; int flags = -1; std::string name; };
static Header header(int slot) {
  const Frame f = ask({ CMD_ROUTE, R_GET, (uint8_t)slot });
  Header h;
  if (f.size() < 10 || f[0] != CMD_ROUTE) return h;
  h.count = f[3] | f[4] << 8;
  memcpy(&h.length_m, &f[5], 4);
  h.flags = f[9];
  h.name.assign(f.begin() + 10, f.end());
  while (!h.name.empty() && h.name.back() == '\0') h.name.pop_back();
  return h;
}

static std::string trkpt(double lat, double lon, const char* inner = nullptr) {
  char b[160];
  if (inner) snprintf(b, sizeof(b), "<trkpt lat=\"%.6f\" lon=\"%.6f\">%s</trkpt>\n", lat, lon, inner);
  else snprintf(b, sizeof(b), "<trkpt lat=\"%.6f\" lon=\"%.6f\"/>\n", lat, lon);
  return b;
}

TEST(Gpx, TrackWithNameAndHeights) {
  const std::string path = writeGpx("hike.gpx", gpx(
    "<trk><name>  Morskie Oko\n</name><trkseg>\n"
    "<trkpt lat=\"49.201000\" lon=\"20.070000\"><ele>1395.4</ele><time>2026-01-01T10:00:00Z</time></trkpt>\n"
    "<trkpt lat=\"49.202000\" lon=\"20.071000\"><ele>\n  1400.6 </ele></trkpt>\n"
    "<trkpt lat=\"49.203000\" lon=\"20.070000\"><ele>1412</ele></trkpt>\n"
    "</trkseg></trk>\n"));
  Imported r(import(path));
  ASSERT_EQ(r.i.result, OK) << r.i;
  EXPECT_EQ(r.i.points, 3);
  EXPECT_EQ(r.i.ele, 1);
  EXPECT_EQ(r.i.name, "Morskie Oko") << "the track's name, trimmed";

  const Header h = header(r.i.slot);
  EXPECT_EQ(h.count, 3);
  EXPECT_EQ(h.flags & 1, 1) << "FLAG_ELE";
  EXPECT_EQ(h.name, "Morskie Oko");
  const std::vector<Point> p = points(r.i.slot);
  ASSERT_EQ(p.size(), 3u);
  EXPECT_EQ(p[0].lat, 49201000);
  EXPECT_EQ(p[0].lon, 20070000);
  EXPECT_EQ(p[0].ele, 1395);
  EXPECT_EQ(p[1].ele, 1401) << "rounded";
  EXPECT_EQ(p[2].ele, 1412);
  EXPECT_EQ(p[0].cum_m, 0u);
  EXPECT_NEAR((double)p[1].cum_m, 135, 3) << "111 m north, 73 m east";
  EXPECT_GT(p[2].cum_m, p[1].cum_m);
  EXPECT_EQ(h.length_m, p[2].cum_m);
}

TEST(Gpx, NoNameTakesTheFilesNoHeights) {
  const std::string path = writeGpx("Dolina.Chocholowska.gpx", gpx(
    "<trk><trkseg>" + trkpt(49.25, 19.80) + trkpt(49.26, 19.81) + "</trkseg></trk>"));
  Imported r(import(path));
  ASSERT_EQ(r.i.result, OK) << r.i;
  EXPECT_EQ(r.i.name, "Dolina.Chocholowska") << "the file's name, its extension dropped";
  EXPECT_EQ(r.i.ele, 0);
  EXPECT_EQ(header(r.i.slot).flags & 1, 0);
  const std::vector<Point> p = points(r.i.slot);
  ASSERT_EQ(p.size(), 2u);
  EXPECT_EQ(p[0].ele, ELE_NONE);
}

// What other writers put out: a namespace prefix, single quotes, lon first,
// tabs and line breaks in a tag.
TEST(Gpx, OtherWritersShapes) {
  const std::string path = writeGpx("odd.gpx",
    "<?xml version='1.0'?><gpx:gpx xmlns:gpx='http://www.topografix.com/GPX/1/1'>"
    "<gpx:trk><gpx:name>Odd</gpx:name><gpx:trkseg>"
    "<gpx:trkpt lon='19.5' lat='50.1'><gpx:ele>210</gpx:ele></gpx:trkpt>"
    "<gpx:trkpt\tlat=\"50.2\"\n lon=\"19.6\"/>"
    "<gpx:trkpt lat = \"50.3\" lon = \"19.7\" ></gpx:trkpt>"
    "</gpx:trkseg></gpx:trk></gpx:gpx>");
  Imported r(import(path));
  ASSERT_EQ(r.i.result, OK) << r.i;
  EXPECT_EQ(r.i.name, "Odd");
  const std::vector<Point> p = points(r.i.slot);
  ASSERT_EQ(p.size(), 3u);
  EXPECT_EQ(p[0].lat, 50100000);
  EXPECT_EQ(p[0].lon, 19500000);
  EXPECT_EQ(p[0].ele, 210);
  EXPECT_EQ(p[1].lat, 50200000);
  EXPECT_EQ(p[2].lon, 19700000);
  EXPECT_EQ(p[2].ele, ELE_NONE) << "a height only where the point has one";
}

// Segments and tracks joined in order; a point repeated in a row once; a
// point off the globe left out; an attribute that only ends in "lat" isn't it.
TEST(Gpx, SegmentsJoinedRepeatsAndBadPointsDropped) {
  const std::string path = writeGpx("joined.gpx", gpx(
    "<trk><name>First</name><trkseg>" + trkpt(50.0, 19.0) + trkpt(50.0, 19.0) + trkpt(50.001, 19.0) + "</trkseg>"
    "<trkseg>" + trkpt(50.001, 19.0) + trkpt(50.002, 19.0) +
    "<trkpt lat=\"95\" lon=\"19\"/>\n<trkpt lat=\"50.0025\" lon=\"181\"/>\n"
    "<trkpt mylat=\"1\" lat=\"50.003\" lon=\"19.0\"/>\n</trkseg></trk>"
    "<trk><name>Second</name><trkseg>" + trkpt(50.004, 19.0) + "</trkseg></trk>"));
  Imported r(import(path));
  ASSERT_EQ(r.i.result, OK) << r.i;
  EXPECT_EQ(r.i.name, "First") << "the first track's name";
  const std::vector<Point> p = points(r.i.slot);
  ASSERT_EQ(p.size(), 5u) << r.i;
  const int32_t want[] = { 50000000, 50001000, 50002000, 50003000, 50004000 };
  for (int k = 0; k < 5; k++) EXPECT_EQ(p[k].lat, want[k]) << "point " << k;
}

// A route's points only when there's no track: a track wins.
TEST(Gpx, RouteOnlyWithoutATrack) {
  const std::string rte =
    "<rte><name>Planned</name><rtept lat=\"49.0\" lon=\"20.0\"/><rtept lat=\"49.1\" lon=\"20.1\"/>"
    "<rtept lat=\"49.2\" lon=\"20.0\"/></rte>\n";
  {
    Imported r(import(writeGpx("rte.gpx", gpx(rte))));
    ASSERT_EQ(r.i.result, OK) << r.i;
    EXPECT_EQ(r.i.points, 3);
    EXPECT_EQ(r.i.name, "Planned");
  }
  {
    Imported r(import(writeGpx("both.gpx", gpx(rte + "<trk><trkseg>" + trkpt(48.0, 21.0) + trkpt(48.1, 21.0) + "</trkseg></trk>"))));
    ASSERT_EQ(r.i.result, OK) << r.i;
    EXPECT_EQ(r.i.points, 2);
    const std::vector<Point> p = points(r.i.slot);
    ASSERT_EQ(p.size(), 2u);
    EXPECT_EQ(p[0].lat, 48000000);
  }
}

TEST(Gpx, NothingToImport) {
  EXPECT_EQ(Imported(import(std::string(GPX_DIR) + "/missing.gpx")).i.result, NO_FILE);
  EXPECT_EQ(Imported(import(writeGpx("empty.gpx", gpx("<wpt lat=\"49\" lon=\"20\"/>")))).i.result, NO_POINTS)
      << "waypoints aren't a route";
  EXPECT_EQ(Imported(import(writeGpx("one.gpx", gpx("<trk><trkseg>" + trkpt(49, 20) + trkpt(49, 20) + "</trkseg></trk>")))).i.result,
            NO_POINTS) << "one point, twice";
  EXPECT_EQ(Imported(import(writeGpx("junk.gpx", "not a gpx at all < > <<"))).i.result, NO_POINTS);
}

// More points than asked for: the bends stay, the straight stretches go.
TEST(Gpx, SimplifiedToTheBends) {
  // North 1 km in 100 points, then east 1 km in 100: one bend.
  std::string seg;
  for (int k = 0; k <= 100; k++) seg += trkpt(49.0 + k * 0.0001, 20.0);
  for (int k = 1; k <= 100; k++) seg += trkpt(49.01, 20.0 + k * 0.00014);
  Imported r(import(writeGpx("ell.gpx", gpx("<trk><trkseg>" + seg + "</trkseg></trk>")), 3));
  ASSERT_EQ(r.i.result, OK) << r.i;
  EXPECT_EQ(r.i.points, 3);
  EXPECT_LT(r.i.dev_dm, 5) << "the rest lie on the two legs";
  const std::vector<Point> p = points(r.i.slot);
  ASSERT_EQ(p.size(), 3u);
  EXPECT_EQ(p[0].lat, 49000000);
  EXPECT_EQ(p[1].lat, 49010000) << "the bend";
  EXPECT_EQ(p[1].lon, 20000000);
  EXPECT_EQ(p[2].lon, 20014000);
}

// A straight line north with one spike 80 m east: kept to 3 points, its tip;
// to 5, the corners at its foot too (Douglas-Peucker measures from the chord,
// and the foot is far from the chord to the tip).
TEST(Gpx, SimplifiedToTheSpike) {
  std::string seg;
  for (int k = 0; k <= 30; k++) seg += trkpt(49.0 + k * 0.0003, 20.0 + (k == 15 ? 80 / 73033.0 : 0));
  const std::string path = writeGpx("spike.gpx", gpx("<trk><trkseg>" + seg + "</trkseg></trk>"));
  {
    Imported r(import(path, 3));
    ASSERT_EQ(r.i.result, OK) << r.i;
    const std::vector<Point> p = points(r.i.slot);
    ASSERT_EQ(p.size(), 3u);
    EXPECT_EQ(p[1].lat, 49004500) << "the tip";
    EXPECT_NEAR(r.i.dev_dm, 738, 20) << "the foot is left 74 m off the line";
  }
  {
    Imported r(import(path, 5));
    ASSERT_EQ(r.i.result, OK) << r.i;
    const std::vector<Point> p = points(r.i.slot);
    ASSERT_EQ(p.size(), 5u);
    EXPECT_EQ(p[1].lat, 49004200);
    EXPECT_EQ(p[2].lat, 49004500);
    EXPECT_EQ(p[3].lat, 49004800);
    EXPECT_LT(r.i.dev_dm, 5) << "the rest lie on the line";
  }
}

// A child farther from its span's chord than its parent from the whole
// line ranks as its parent (capped): kept after it, not instead. East along a
// line, P 60 m north at 500 m splits it; Q, 50 m south at 250 m, is 79 m off
// A-P but only 50 m off A-B. Three points: A, P, B -- Q without P would leave
// the line 93 m from P.
TEST(Gpx, TieGoesToTheParent) {
  auto at = [](double north, double east) { return trkpt(49.0 + north / 110574.0, 20.0 + east / 73032.0); };
  Imported r(import(writeGpx("tie.gpx", gpx("<trk><trkseg>" + at(0, 0) + at(-50, 250) + at(60, 500) + at(0, 1000) +
                                               "</trkseg></trk>")), 3));
  ASSERT_EQ(r.i.result, OK) << r.i;
  const std::vector<Point> p = points(r.i.slot);
  ASSERT_EQ(p.size(), 3u);
  EXPECT_NEAR(p[1].lon, 20006846, 2) << "P, the parent";
  EXPECT_NEAR(r.i.dev_dm, 600, 10) << "Q, capped at P's 60 m";
}

// A file far bigger than the 4 KB the reader takes at a time: tags and values
// split across reads, every point kept.
TEST(Gpx, ReadInBlocks) {
  std::string seg;
  const int N = 1500;
  for (int k = 0; k < N; k++) {
    char ele[48];
    snprintf(ele, sizeof(ele), "<ele>%d.%d</ele>%*s", 1000 + k, k % 10, k % 37, "");   // shifting the splits
    seg += trkpt(49.0 + k * 0.0001, 20.0 + (k % 7) * 0.0001, ele);
  }
  const std::string text = gpx("<trk><name>Long</name><trkseg>\n" + seg + "</trkseg></trk>");
  ASSERT_GT(text.size(), 30 * 4096u);
  Imported r(import(writeGpx("long.gpx", text)));
  ASSERT_EQ(r.i.result, OK) << r.i;
  ASSERT_EQ(r.i.points, N);
  const std::vector<Point> p = points(r.i.slot);
  ASSERT_EQ((int)p.size(), N);
  for (int k = 0; k < N; k++) {
    ASSERT_EQ(p[k].lat, 49000000 + k * 100) << "point " << k;
    ASSERT_EQ(p[k].lon, 20000000 + (k % 7) * 100) << "point " << k;
    ASSERT_EQ(p[k].ele, (int)lround(1000 + k + (k % 10) / 10.0)) << "point " << k;
  }
}

TEST(Gpx, LongNameCutOnACharacter) {
  // 22 bytes of ASCII then "ł" (2 bytes): 24 with the NUL doesn't fit.
  Imported r(import(writeGpx("name.gpx", gpx("<trk><name>Szlak przez Rysy i dalł</name><trkseg>" + trkpt(49.1, 20.0) +
                                                trkpt(49.2, 20.0) + "</trkseg></trk>"))));
  ASSERT_EQ(r.i.result, OK) << r.i;
  EXPECT_EQ(r.i.name, "Szlak przez Rysy i dal") << "not half a character";
}

TEST(Gpx, NameWithXmlEntities) {
  auto name = [](const std::string& xml) {
    Imported r(import(writeGpx("ent.gpx", gpx("<trk><name>" + xml + "</name><trkseg>" + trkpt(49.1, 20.0) + trkpt(49.2, 20.0) + "</trkseg></trk>"))));
    return r.i.name;
  };
  EXPECT_EQ(name("Tom &amp; Jerry"), "Tom & Jerry");
  EXPECT_EQ(name("&#321;&#xF3;d&#x17a;"), "Łódź");
  EXPECT_EQ(name("a &lt;b&gt; &quot;c&quot;"), "a <b> \"c\"");
  EXPECT_EQ(name("R&D &foo; x"), "R&D &foo; x") << "no entity: as it is";
  EXPECT_EQ(name("<![CDATA[Rysy & <Mnich>]]>"), "Rysy & <Mnich>");
}

TEST(Gpx, SlotsFull) {
  const Frame info = ask({ CMD_ROUTE, R_INFO });
  ASSERT_GE(info.size(), 4u);
  const int slots = info[3];
  const std::string path = writeGpx("fill.gpx", gpx("<trk><trkseg>" + trkpt(49.1, 20.0) + trkpt(49.2, 20.0) + "</trkseg></trk>"));
  std::vector<Import> taken;
  for (int k = 0; k < slots; k++) {
    taken.push_back(import(path));
    ASSERT_EQ(taken.back().result, OK) << "slot " << k;
    EXPECT_EQ(taken.back().slot, k) << "the first free";
  }
  EXPECT_EQ(import(path).result, NO_SLOT);
  for (const Import& i : taken) deleteSlot(i.slot);
  EXPECT_EQ(import(path).result, OK);
  deleteSlot(0);
}

FIRMWARE_TEST_MAIN()
