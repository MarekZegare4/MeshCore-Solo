#pragma once
// What the walks (test_firmware_walk, test_lvgl_walk) share: the device full
// of long names, the Polish texts, and what is said to it meanwhile.
#include <algorithm>
#include <cstdlib>
#include <functional>
#include <vector>

#include "FakeNode.h"
#include "LangPacks.h"
#include "Routes.h"

namespace fw {

inline uint32_t env(const char* name, uint32_t otherwise) { const char* v = getenv(name); return v ? (uint32_t)atol(v) : otherwise; }

inline const uint32_t HELD_FROM = 1790000000;   // where a walk's clock starts (sim_hold_clock)

// What a repeater tells of its neighbours (simple_repeater's
// REQ_TYPE_GET_NEIGHBOURS), for FakeNode::asked: those, and others nobody
// knows up to `total`, in the order asked for, as many as one answer holds.
struct Heard { const uint8_t* key; uint32_t secs; int8_t snr_x4; };
inline std::function<std::vector<uint8_t>(const std::vector<uint8_t>&)> neighbourhood(std::vector<Heard> of, int total) {
  struct One { std::vector<uint8_t> key; uint32_t secs; int8_t snr; };
  std::vector<One> all;
  for (const Heard& h : of) all.push_back({ { h.key, h.key + 32 }, h.secs, h.snr_x4 });
  for (int i = (int)all.size(); i < total; i++)
    all.push_back({ std::vector<uint8_t>(32, (uint8_t)(0xC0 + i)), (uint32_t)(i * i * 700), (int8_t)(44 - 3 * i) });
  return [all](const std::vector<uint8_t>& d) {
    std::vector<uint8_t> r;
    if (d.size() < 11 || d[0] != 6 || d[1] != 0) return r;
    std::vector<One> v = all;
    if (d[5] == 2) std::stable_sort(v.begin(), v.end(), [](const One& a, const One& b) { return a.snr > b.snr; });
    else           std::stable_sort(v.begin(), v.end(), [](const One& a, const One& b) { return a.secs < b.secs; });
    const size_t from = d[3] | d[4] << 8, prefix = d[6];
    uint16_t n = 0;
    for (size_t i = from; i < v.size() && n < d[2] && (n + 1) * (prefix + 5) <= 130; i++, n++) {
      r.insert(r.end(), v[i].key.begin(), v[i].key.begin() + prefix);
      for (int k = 0; k < 4; k++) r.push_back((uint8_t)(v[i].secs >> 8 * k));
      r.push_back((uint8_t)v[i].snr);
    }
    const uint16_t have = (uint16_t)v.size();
    r.insert(r.begin(), { (uint8_t)have, (uint8_t)(have >> 8), (uint8_t)n, (uint8_t)(n >> 8) });
    return r;
  };
}

// The Polish texts as the configurator would put them on (tools/i18n.py).
inline void inPolish(bool on) {
  const std::string DIR = std::string(DATA) + "_lang";
  if (!on) { cli("lang delete"); return; }
  ASSERT_EQ(system(("python3 tools/i18n.py pack -o " + DIR + " pl > /dev/null").c_str()), 0);
  std::ifstream in(DIR + "/lang-pl.bin", std::ios::binary);
  const std::string b((std::istreambuf_iterator<char>(in)), {});
  ASSERT_EQ(sendPack(Frame(b.begin(), b.end())).size(), 3u);
}

inline void fill() {
  cli("fakegps 50.061430,19.936580,219");
  cli("set name Zażółć gęślą jaźń bardzo");
  static const char* const NAMES[] = { "Łódź Śródmieście 🚀", "Wzgórze św. Bronisławy", "Ann", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", "Pokój Rynek Główny" };
  const uint8_t types[] = { ADV_CHAT, ADV_REPEATER, ADV_CHAT, ADV_REPEATER, ADV_ROOM };
  for (int i = 0; i < 5; i++) {
    addContactFull((uint8_t)(0x21 + i), NAMES[i], types[i], i < 3, 50061430 + i * 9000, 19936580 - i * 12000, deviceTime() - i * 4000);
  }
  cli("chadd 1 #żółć-kanał-testowy-dł");
  cli("chadd 2 #bots");
  cli("histfill 1 0 12");
  cli("histfill 2 0 12 Me");
  cli("dmadd Grzegorz Brzęczyszczykiewicz");
  sendRoute({ { 0, 0 }, { 500, 300 }, { 900, 1200 }, { 1500, 1300 } }, "Szlak na Połoninę Wetlińską");
}

// A loop in the hills recorded: 19 km in three hours, with a rest at the top
// and a repeater heard on two parts of it.
inline void hike() {
  Frame flood{ 0x15, 1, 0xAA };   // passed on by a repeater: signal for ten minutes
  flood.resize(27, 0x5A);
  cli("trail on");
  const int N = 300;
  for (int i = 0; i <= N; i++) {
    const double a = i * 2 * M_PI / N, r = 1500 + 500 * sin(3 * a) + 160 * sin(11 * a);
    char cmd[80];
    double la, lo;
    offset(r * sin(a), 1.4 * r * (1 - cos(a)), la, lo);
    snprintf(cmd, sizeof(cmd), "fakegps %.6f,%.6f,%.0f", la, lo, 900 + 420 * sin(a / 2) + 60 * sin(5 * a));
    cli(cmd);
    if (i < 90 || (i > 170 && i < 230)) hear(flood);
    pass(i == N / 2 ? 2400000 : 30000, 1000);
  }
}

inline const std::string SAY[8] = {
    "Cześć!", std::string(150, 'W'), "długa wiadomość żółtą łódką po Śniardwach, a potem jeszcze kawałek dalej", "[SOS] help 50.1,19.9",
    "[LOC] 50.10000,19.90000", "@[Zażółć gęślą jaźń bardzo] hej", "[WAY] Schronisko Śnieżka 50.7,15.7", "🚀🚀🚀" };

}  // namespace fw
