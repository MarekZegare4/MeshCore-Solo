#include "../firmware/Harness.h"

#include <csignal>
#include <sys/resource.h>

#include "MyMesh.h"
extern MyMesh the_mesh;
#include "ui-core/CoverageRecorder.h"

// The coverage files on a card that stops taking them (full): a file that
// wasn't written whole is never offered for upload, and is put right once the
// card takes writes again.

using namespace fw;
namespace fsys = std::filesystem;

static const char* DIR_COV = ".pio/sim_test_cov";
static const uint32_t T0 = 1780000000;
static const CoverageRecorder::Fix AT = { 49250000, 19950000, 5, 0 };

static bool cardThere() { return true; }

// No file may grow past `bytes`: a write past it comes back short, as on a full card.
static void fileLimit(rlim_t bytes) {
  signal(SIGXFSZ, SIG_IGN);
  rlimit l;
  getrlimit(RLIMIT_FSIZE, &l);
  l.rlim_cur = bytes ? bytes : l.rlim_max;
  ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &l), 0);
}

static std::string slurp(const fsys::path& p) {
  std::ifstream in(p);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
static std::vector<fsys::path> csvs() {
  std::vector<fsys::path> v;
  for (auto& e : fsys::directory_iterator(DIR_COV)) if (e.path().extension() == ".csv") v.push_back(e.path());
  std::sort(v.begin(), v.end());
  return v;
}
// Every line of a finished file whole: the header, rows of 13 fields, #END.
static void expectWhole(const std::string& s) {
  const std::vector<std::string> l = split(s, '\n');
  ASSERT_GE(l.size(), 4u) << s;
  EXPECT_EQ(l[0].rfind("#MMCOV1,", 0), 0u) << s;
  EXPECT_EQ(l[l.size() - 2], "#END") << s;
  EXPECT_EQ(l.back(), "");
  for (size_t i = 1; i + 2 < l.size(); i++) EXPECT_EQ(split(l[i], ',').size(), 13u) << l[i];
}

class Coverage : public ::testing::Test {
protected:
  void SetUp() override {
    fsys::remove_all(DIR_COV);
    fsys::create_directories(DIR_COV);
    prefs.reset(new NodePrefs());
    prefs->cov_on = 1;
    const uint8_t mac[6] = { 1, 2, 3, 4, 5, 6 };
    rec.reset(new CoverageRecorder());
    rec->begin(prefs.get(), DIR_COV, cardThere, "sim", "test", mac);
    rec->tick(true, AT, T0);
  }
  void TearDown() override { fileLimit(0); fsys::remove_all(DIR_COV); }
  // A quiet row each: 31 s of clock on, 16 s of millis() (past the flush).
  void rows(int n) {
    for (int i = 0; i < n; i++) { t += 31; sim_skip_ms(16000); rec->tick(true, AT, t); rec->tick(true, AT, t); }
  }
  void stop() { prefs->cov_on = 0; rec->apply(); }
  int waiting() { char nm[4][CoverageRecorder::NAME_LEN + 4]; return rec->pending(nm, 4); }
  std::unique_ptr<NodePrefs> prefs;
  std::unique_ptr<CoverageRecorder> rec;
  uint32_t t = T0;
};

TEST_F(Coverage, AFinishedFileIsWhole) {
  rows(5);
  EXPECT_EQ(waiting(), 0) << "still being written";
  stop();
  ASSERT_EQ(csvs().size(), 1u);
  expectWhole(slurp(csvs()[0]));
  EXPECT_EQ(waiting(), 1);
}

// The device restarted while recording (a hang, the battery out): the newest
// file goes on, one left before it is finished.
TEST_F(Coverage, ARestartGoesOnWithTheFile) {
  rows(5);
  ASSERT_EQ(csvs().size(), 1u);
  fsys::copy_file(csvs()[0], std::string(DIR_COV) + "/20200101-000000.csv");
  std::unique_ptr<CoverageRecorder> gone(std::move(rec));   // never told
  rec.reset(new CoverageRecorder());
  const uint8_t mac[6] = { 1, 2, 3, 4, 5, 6 };
  rec->begin(prefs.get(), DIR_COV, cardThere, "sim", "test", mac);
  rec->tick(true, AT, t);
  EXPECT_TRUE(rec->recording());
  EXPECT_EQ(waiting(), 1);
  rows(2);
  stop();
  ASSERT_EQ(csvs().size(), 2u);
  for (const auto& p : csvs()) expectWhole(slurp(p));
}

TEST_F(Coverage, AFullCardLeavesNoHalfFile) {
  rows(5);
  ASSERT_EQ(csvs().size(), 1u);
  fileLimit(fsys::file_size(csvs()[0]) + 20);   // room for a part of the next row
  rows(3);
  EXPECT_FALSE(rec->recording());
  EXPECT_EQ(waiting(), 0) << "no #END: not to be sent";
  EXPECT_EQ(csvs().size(), 1u);

  fileLimit(0);
  sim_skip_ms(CoverageRecorder::RETRY_MS);
  rows(3);
  EXPECT_TRUE(rec->recording()) << "on with the same file";
  stop();
  ASSERT_EQ(csvs().size(), 1u);
  expectWhole(slurp(csvs()[0]));
  EXPECT_EQ(waiting(), 1);
}

TEST_F(Coverage, AFinishCutShortIsDoneAgain) {
  rows(5);
  ASSERT_EQ(csvs().size(), 1u);
  fileLimit(fsys::file_size(csvs()[0]) + 2);   // "#E"
  stop();
  EXPECT_EQ(waiting(), 0);
  fileLimit(0);
  sim_skip_ms(CoverageRecorder::RETRY_MS);
  rec->tick(true, AT, t);
  EXPECT_EQ(waiting(), 1);
  expectWhole(slurp(csvs()[0]));
}

// ── The home zone ───────────────────────────────────────────────────────────
// No row from inside it may leave the device, nor stay on the card.

static const CoverageRecorder::Fix AWAY = { 49300000, 19950000, 5, 0 };   // 5.5 km north of AT

class HomeZone : public Coverage {
protected:
  void home(const CoverageRecorder::Fix& at) {   // a radius of 250 m
    prefs->cov_home_lat = at.lat;
    prefs->cov_home_lon = at.lon;
    prefs->cov_home_r = 1;
    ASSERT_GT(NodePrefs::covHomeRadiusM(prefs->cov_home_r), 0u);
    ASSERT_LT(NodePrefs::covHomeRadiusM(prefs->cov_home_r), 5000u);
  }
  void rowsAt(const CoverageRecorder::Fix& at, int n) {
    for (int i = 0; i < n; i++) { t += 31; sim_skip_ms(16000); rec->tick(true, at, t); rec->tick(true, at, t); }
  }
  static int count(const std::string& s, const char* what) {
    int n = 0;
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at++) n++;
    return n;
  }
  static constexpr const char* IN = ",49.25000,19.95000,";
  static constexpr const char* OUT = ",49.30000,19.95000,";
};

TEST_F(HomeZone, NothingIsWrittenInsideIt) {
  rowsAt(AWAY, 3);
  ASSERT_EQ(csvs().size(), 1u);
  home(AT);
  rowsAt(AT, 5);
  EXPECT_FALSE(rec->recording()) << "back home: the file is finished";
  EXPECT_TRUE(rec->status().home);
  ASSERT_EQ(csvs().size(), 1u);
  expectWhole(slurp(csvs()[0]));
  EXPECT_EQ(count(slurp(csvs()[0]), IN), 1) << "SetUp's own row, before there was a zone";
  rowsAt(AWAY, 1);
  EXPECT_TRUE(rec->recording()) << "on in a new file once away";
  EXPECT_FALSE(rec->status().home);
  // Its edge: just inside, just outside.
  const int32_t r = (int32_t)(NodePrefs::covHomeRadiusM(prefs->cov_home_r) / 0.1112f);   // m to 1e-6 degrees
  rowsAt({ AT.lat + r * 95 / 100, AT.lon, 5, 0 }, 1);
  EXPECT_FALSE(rec->recording());
  rowsAt({ AT.lat + r * 105 / 100, AT.lon, 5, 0 }, 1);
  EXPECT_TRUE(rec->recording());
}

TEST_F(HomeZone, SetLaterTakesTheRowsAlreadyThereOut) {
  rowsAt(AT, 4);
  rowsAt(AWAY, 3);
  prefs->cov_on = 0; rec->apply();             // a finished file with both
  prefs->cov_on = 1;
  t += 100;
  rowsAt(AT, 2);
  prefs->cov_on = 0; rec->apply();             // one with only home rows
  prefs->cov_on = 1;
  t += 100;
  rowsAt(AWAY, 2);
  rowsAt(AT, 2);                               // the one being written, both
  sim_skip_ms(16000); rec->tick(true, AT, t);   // to the card
  ASSERT_EQ(csvs().size(), 3u);
  int in = 0, out = 0;
  for (const auto& p : csvs()) { in += count(slurp(p), IN); out += count(slurp(p), OUT); }
  ASSERT_GE(in, 8);
  EXPECT_EQ(rec->scrubHome(), 0) << "no zone set";

  home(AT);
  EXPECT_EQ(rec->scrubHome(), in);
  ASSERT_EQ(csvs().size(), 2u) << "the one of home rows only is gone";
  int left = 0;
  for (const auto& p : csvs()) { EXPECT_EQ(count(slurp(p), IN), 0) << p; left += count(slurp(p), OUT); }
  EXPECT_EQ(left, out) << "none of the others lost";
  expectWhole(slurp(csvs()[0]));
  EXPECT_TRUE(rec->recording()) << "on with the same file";
  rowsAt(AWAY, 2);
  stop();
  ASSERT_EQ(csvs().size(), 2u);
  expectWhole(slurp(csvs()[1]));
  EXPECT_EQ(rec->scrubHome(), 0) << "nothing left to take out";
}

TEST_F(HomeZone, BeforeAnUploadItsRowsGo) {
  rowsAt(AT, 3);
  rowsAt(AWAY, 3);
  prefs->cov_on = 0; rec->apply();
  const std::string name = csvs()[0].filename().string();
  home(AT);
  EXPECT_GT(rec->scrubForUpload(name.c_str()), 0);
  const std::string sent = slurp(csvs()[0]);
  EXPECT_EQ(count(sent, IN), 0);
  EXPECT_EQ(count(sent, OUT), 3);
  expectWhole(sent);
  // Begun: a resumed upload needs the same bytes, wherever home is moved.
  home(AWAY);
  EXPECT_EQ(rec->scrubForUpload(name.c_str()), 0);
  EXPECT_EQ(rec->scrubHome(), 0);
  EXPECT_EQ(slurp(csvs()[0]), sent);
  rec->moveDone(name.c_str(), true);
  EXPECT_TRUE(csvs().empty());
  EXPECT_EQ(slurp(std::string(DIR_COV) + "/sent/" + name), sent);
}

// A card with no room for the copy: the file isn't sent as it is.
TEST_F(HomeZone, NotSentWhenItsRowsCantBeTakenOut) {
  rowsAt(AT, 3);
  rowsAt(AWAY, 3);
  prefs->cov_on = 0; rec->apply();
  const std::string name = csvs()[0].filename().string(), was = slurp(csvs()[0]);
  home(AT);
  fileLimit(60);
  EXPECT_EQ(rec->scrubForUpload(name.c_str()), -1);
  EXPECT_FALSE(fsys::exists(std::string(DIR_COV) + "/" + name.substr(0, 15) + ".up")) << "not begun";
  fileLimit(0);
  EXPECT_EQ(slurp(csvs()[0]), was) << "nothing lost either";
  EXPECT_GT(rec->scrubForUpload(name.c_str()), 0);
  EXPECT_EQ(count(slurp(csvs()[0]), IN), 0);
}

TEST_F(HomeZone, EverythingDeleted) {
  rowsAt(AWAY, 2);
  prefs->cov_on = 0; rec->apply();
  rec->moveDone(csvs()[0].filename().string().c_str(), true);
  prefs->cov_on = 1;
  t += 100;
  rowsAt(AWAY, 2);
  prefs->cov_on = 0; rec->apply();
  rec->moveDone(csvs()[0].filename().string().c_str(), false);
  for (int i = 10; i < 50; i++)   // more than one batch
    std::ofstream(std::string(DIR_COV) + "/20200101-0000" + std::to_string(i) + ".csv") << "#MMCOV1\n#END\n";
  std::ofstream(std::string(DIR_COV) + "/notes.txt") << "mine";
  prefs->cov_on = 1;
  t += 100;
  rowsAt(AWAY, 2);
  EXPECT_TRUE(rec->clearAll());
  std::vector<std::string> left;
  for (const auto& e : fsys::recursive_directory_iterator(DIR_COV)) if (e.is_regular_file()) left.push_back(e.path().filename());
  EXPECT_EQ(left, std::vector<std::string>{ "notes.txt" });
  EXPECT_EQ(waiting(), 0);
  rowsAt(AWAY, 1);
  EXPECT_TRUE(rec->recording()) << "recording goes on in a new file";
}

FIRMWARE_TEST_MAIN()
