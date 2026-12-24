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

FIRMWARE_TEST_MAIN()
