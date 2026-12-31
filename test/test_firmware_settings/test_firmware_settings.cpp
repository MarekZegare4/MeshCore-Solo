#include "../firmware/Harness.h"

#include <map>

#include "MyMesh.h"
#include "ui-core/BackupFile.h"

// Every setting the console knows changed at once, then: still so after a
// restart, and on an empty device after a restore of this one's backup.
// (test_firmware_cli takes one key at a time through each of its choices.)

using namespace fw;
namespace fsys = std::filesystem;

extern MyMesh the_mesh;

namespace {

using Values = std::map<std::string, std::string>;

// What isn't in "keys": the configurator reads and writes these by name.
const char* const MORE[] = { "name", "pin", "tz.offset", "radio", "tx", "scopes", "scope.default", "scope.ch.0", "scope.ch.1",
                             "msg.1", "msg.10", "melody.1", "melody.2", "wpt.1", "batt.curve", "batt.curve.src" };

std::vector<std::string> keys() {
  std::vector<std::string> v;
  for (int at = 0;; at++) {
    const std::string r = cli("optsat " + std::to_string(at));
    if (r == "No more keys") return v;
    if (r[0] == '@') v.push_back(r.substr(1, r.find(' ') - 1));
  }
}

Values allValues() {
  Values v;
  for (const std::string& k : keys()) v[k] = get(k);
  for (const char* k : MORE) v[k] = get(k);
  v["pages"] = hook("pages");
  return v;
}

void expectSame(const Values& now, const Values& want, const char* when) {
  EXPECT_EQ(now.size(), want.size());
  for (const auto& [k, v] : want) {
    const auto it = now.find(k);
    ASSERT_NE(it, now.end()) << k << " is gone";
    EXPECT_EQ(it->second, v) << k << " " << when;
  }
}

bool endsWith(const std::string& s, const std::string& e) { return s.size() >= e.size() && !s.compare(s.size() - e.size(), e.size(), e); }

// Another value for a key than it has.
std::string other(const std::string& key, const std::vector<std::string>& f) {
  if (f[2][0] != '#') {   // the choice after it
    for (size_t c = 3; c < f.size(); c++)
      if (f[c] == f[2]) return f[c + 1 < f.size() ? c + 1 : 3];
    return "(" + f[2] + " is none of its choices)";
  }
  if (startsWith(key, "alarm") && endsWith(key, ".days")) return "tue,sat";
  if (startsWith(key, "alarm") && endsWith(key, ".time")) return "07:35";
  if (key == "alert.target") return "50.061000,-19.937000 Żółw";
  if (key == "repeater.scopes") return "city";
  if (key == "repeater.radio") return "868.1,125,9,6";
  if (key == "share.scope") return "hills";
  if (key == "share.to") return "Doe, Jane";
  if (key == "bot.room.room") return "Room";
  if (key == "lock.pin") return "4321";
  if (key == "lock.kid") return "on";
  if (key == "sound") return "Auto";
  if (key == "sos.ack") return "TAK";
  if (endsWith(key, ".allowed")) return "ping,batt";
  if (endsWith(key, ".channel")) return "#góry";
  if (startsWith(key, "radio.preset")) return "Net" + key.substr(12) + ",869.4625,62.5,8,8";
  if (startsWith(key, "home.fav")) return "Fav " + key.substr(8);   // one can't be in two places
  if (endsWith(key, "s.always") || endsWith(key, "s.melody2")) return key[1] == 'h' ? "#two" : "Fav 1";   // nor muted too
  if (endsWith(key, "s.untilread")) return key[1] == 'h' ? "Public" : "Fav 2";
  if (startsWith(key, "sos.contact")) return "Doe, Jane";
  if (startsWith(key, "channels.") || key == "sos.channels") return "#góry";
  if (startsWith(key, "contacts.")) return "Doe\\, Jane";   // a list
  if (startsWith(f[2], "#text:")) return ("Zażółć | " + key).substr(0, std::stoi(f[2].substr(6)));
  return "(no value for " + f[2] + ")";
}

// A device with everything on it, and every key set to something else.
void changeEverything() {
  ASSERT_EQ(addContact(0x51, "Doe, Jane"), RESP_OK);
  ASSERT_EQ(addContact(0x52, "Room", ADV_ROOM), RESP_OK);
  for (int i = 1; i <= 6; i++) ASSERT_EQ(addContact(0x60 + i, ("Fav " + std::to_string(i)).c_str()), RESP_OK);
  int slot = 1;
  for (const std::string name : { "#góry", "#two" }) {
    Frame ch{ 32, (uint8_t)slot };   // CMD_SET_CHANNEL
    ch.insert(ch.end(), name.begin(), name.end());
    ch.resize(2 + 32, 0);
    ch.insert(ch.end(), 16, (uint8_t)(0x5A + slot++));
    ASSERT_EQ(ask(ch), Frame{ RESP_OK });
  }
  for (const char* c : { "set name Węzeł, 2", "set pin 654321", "set tz.offset -3:30", "set radio 868.5,125,9,6", "set tx 10",
                         "set scopes hills,city", "set scope.default hills", "set scope.ch.0 *", "set scope.ch.1 city",
                         "set msg.1 Wracam, {time}", "set msg.10 a|b", "set melody.1 90 293100", "set melody.2 180 4a",
                         "set wpt.1 50.061000,19.937000 Rynek", "set batt.curve 3000,3300,3500,3600,3680,3740,3800,3870,3950,4060,4180",
                         "set pages Status, Clock, Tools, Messages, Settings" })
  {
    const std::string r = cli(c);
    ASSERT_TRUE(startsWith(r, "OK") || startsWith(r, "> ")) << c << ": " << r;
  }
  for (const std::string& k : keys()) {
    const std::string was = get(k), to = other(k, split(cli("opts " + k), '|'));
    EXPECT_EQ(cli("set " + k + " " + to), "OK") << k << " " << to;
    if (k != "lock.pin") EXPECT_EQ(get(k), to) << k;   // only its hash is kept
  }
  pass(30000);   // the contacts too: they wait till the keys are left alone
}

std::string backup() {
  bkfile::Buf inner;
  jsonw::Writer w(bkfile::Buf::put, &inner);
  bkfile::Report rep;
  EXPECT_TRUE(the_mesh.backupWrite(w, false, rep));
  std::string file;
  bkfile::Outer o;
  EXPECT_TRUE(bkfile::seal(inner, nullptr, o, [](void* c, const char* s, size_t n) { ((std::string*)c)->append(s, n); },
                           &file, [](uint8_t* p, size_t n) { memset(p, 7, n); }));
  return file;
}

void restore(std::string file) {
  char* inner = nullptr;
  size_t len = 0;
  bkfile::Report rep;
  ASSERT_EQ(bkfile::open(&file[0], file.size(), nullptr, inner, len), bkfile::OK);
  the_mesh.backupRestore(jsonr::parse(inner, len), bkfile::DEFAULT_PARTS | bkfile::partBit(bkfile::P_IDENTITY), rep);
  for (int i = 0; i < rep.n_notes; i++) ADD_FAILURE() << rep.notes[i];
  EXPECT_EQ(rep.bad, 0);
}

// From one device's process to the next one's.
const char* const PASSED_ON = ".pio/sim_test_settings";
void keep(const Values& v) {
  std::ofstream f(PASSED_ON, std::ios::binary);
  for (const auto& [k, x] : v) f << k << '\t' << x << '\n';
}
Values kept() {
  Values v;
  std::ifstream f(PASSED_ON, std::ios::binary);
  for (std::string l; std::getline(f, l);) v[l.substr(0, l.find('\t'))] = l.substr(l.find('\t') + 1);
  return v;
}

}  // namespace

TEST(Settings, EveryOneOutlastsARestartAndGoesWithABackup) {
  const std::string file = std::string(PASSED_ON) + "_backup";
  fsys::create_directories(".pio");
  fsys::remove_all(DATA);
  device("changed", [&] {
    const Values was = allValues();
    changeEverything();
    if (::testing::Test::HasFailure()) return;
    const Values now = allValues();
    EXPECT_GT(now.size(), 150u);
    for (const auto& [k, v] : was) if (k != "lock.pin") EXPECT_NE(now.at(k), v) << k << " is as it was: not tested";
    keep(now);
    std::ofstream(file, std::ios::binary) << backup();
  });
  if (HasFatalFailure()) return;
  device("restarted", [&] { expectSame(allValues(), kept(), "after a restart"); });

  fsys::remove_all(DATA);
  Values restored_want = kept();
  if (restored_want.count("lock.kid")) restored_want["lock.kid"] = "off";   // omitted from backups (WRITE_ONLY)
  device("restored", [&] {
    std::ifstream f(file, std::ios::binary);
    restore(std::string((std::istreambuf_iterator<char>(f)), {}));
    expectSame(allValues(), restored_want, "from the backup");
    pass(10000);
  });
  device("restored and restarted", [&] { expectSame(allValues(), restored_want, "from the backup, after a restart"); });
}

FIRMWARE_TEST_MAIN_NO_DEVICE()
