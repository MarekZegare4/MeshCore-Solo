#if defined(ESP32) && HAS_WIDE_RX
#include "WideRx.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_ipc_isr.h>
#include <esp_phy_init.h>
#include <esp_private/phy.h>
#include <esp_private/periph_ctrl.h>
#include <esp_rom_regi2c.h>
#include <soc/sdmmc_reg.h>
#include <soc/spi_reg.h>
#include <soc/syscon_reg.h>

extern "C" void phy_track_pll_init(void);
extern "C" void phy_track_pll_deinit(void);

namespace sdr {
namespace {
#define REG(a) (*(volatile uint32_t*)(a))
const uint32_t DUMP = 0x60033D5C, DUMP_AT = 0x60033D60, DUMP_WHAT = 0x60033D90, DUMP_BANK = 0x600C101C;   // the last: SENSITIVE_INTERNAL_SRAM_USAGE_3
const uint32_t BB = 0x6002600C, AGC = 0x6001C01C, AGC_GAIN = 0x6001C02C, AGC_OFF = 0x6001C034, AGC_RX = 0x6001C080, WIDTH = 0x60006100;
const uint32_t PBUS = 0x60006104, PBUS_MODE = 0x6000610C, PBUS_STATE = 0x60006110, PBUS_BB = 0x60006118, PBUS_RF = 0x6000611C, PLL_OWNER = 0x6000E0C4;
const uint8_t RFPLL = 0x62, SDM = 0x63, CKGEN = 0x65, FILTER = 0x67;
const uint32_t KEPT[] = { DUMP, DUMP_WHAT, BB, AGC, AGC_GAIN, AGC_OFF, AGC_RX, WIDTH, PBUS_MODE, PBUS_STATE, PBUS, PLL_OWNER };
const uint8_t KEPT_A[][2] = { { FILTER, 6 }, { FILTER, 7 }, { SDM, 0 }, { SDM, 3 }, { SDM, 4 }, { SDM, 5 }, { RFPLL, 0 }, { RFPLL, 1 }, { RFPLL, 2 }, { RFPLL, 11 }, { CKGEN, 0 } };
uint32_t s_kept[sizeof(KEPT) / 4];
uint8_t s_kept_a[sizeof(KEPT_A) / 2];

uint8_t ard(uint8_t b, uint8_t r) { return esp_rom_regi2c_read(b, 1, r); }
void awr(uint8_t b, uint8_t r, uint8_t v) { esp_rom_regi2c_write(b, 1, r, v); }
void abits(uint8_t b, uint8_t r, uint8_t mask, uint8_t v) { awr(b, r, (ard(b, r) & ~mask) | (v & mask)); }

bool pbus(uint32_t block, uint32_t index, uint32_t v) {
  REG(PBUS) = (REG(PBUS) & 0xFFFE0001) | (((v & 511) << 6 | block << 2 | index << 15) & 0x1FFFC) | 2;
  const uint32_t from = micros();
  bool ok = true;
  while (REG(PBUS_STATE) >> 31) if (micros() - from > 100) { ok = false; break; }
  REG(PBUS) &= ~2u;
  return ok;
}
void park() {
  REG(DUMP) &= ~0x80000000u;
  REG(DUMP_BANK) &= ~15u;
  REG(AGC_RX) &= ~0xC1u;
  REG(PBUS_STATE) &= ~0xCF00u;
  REG(BB) &= ~2u;
}
bool s_owned = false;
uint32_t s_pbus, s_mode, s_clock;
void release() {
  park();
  if (!s_owned) return;
  pbus(0, 1, 0); pbus(1, 1, 0); pbus(1, 2, 0);
  REG(PBUS) = s_pbus;
  REG(PBUS_MODE) = s_mode;
  s_owned = false;
}
void capacitor(int c) { awr(RFPLL, 1, (uint8_t)c); abits(RFPLL, 2, 0x10, (uint8_t)(c >> 8 << 4)); }
}  // namespace

WideRx::Error WideRx::begin(int pairs) {
  if (phy_get_modem_flag()) return phy_get_modem_flag() & PHY_MODEM_WIFI ? WIFI_ON : BLE_ON;
  // The writer goes round 64 KB, in one of four banks. It is let write only while
  // it passes what is free there: any place will do that doesn't lie over a bank's end.
  const int all = pairs + 2 * EDGE;
  void* wrong[6] = {};
  for (int i = 0; i < 6 && !_buf; i++) {
    void* p = heap_caps_aligned_alloc(16, all * 4, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) break;
    const uint32_t a = (uint32_t)p;
    if (a >= 0x3FCB0000 && a + all * 4 <= 0x3FCF0000 && a >> 16 == (a + all * 4 - 1) >> 16) _buf = (uint32_t*)p; else wrong[i] = p;
  }
  for (void* p : wrong) heap_caps_free(p);
  if (!_buf) return NO_MEMORY;
  _pairs = pairs;
  esp_wifi_bt_power_domain_on();
  esp_phy_enable(PHY_MODEM_WIFI);
  phy_track_pll_deinit();                // it would move the capacitors
  wifi_bt_common_module_enable();
  wifi_module_enable();
  phy_module_enable();
  s_clock = REG(SYSCON_WIFI_CLK_EN_REG) & 1u << 6;
  REG(SYSCON_WIFI_CLK_EN_REG) |= 1u << 6;
  for (size_t i = 0; i < sizeof(KEPT) / 4; i++) s_kept[i] = REG(KEPT[i]);
  for (size_t i = 0; i < sizeof(KEPT_A) / 2; i++) s_kept_a[i] = ard(KEPT_A[i][0], KEPT_A[i][1]);
  _on = true;
  return OK;
}

void WideRx::end() {
  if (_on) {
    _on = false;
    release();
    for (size_t i = 0; i < sizeof(KEPT_A) / 2; i++) awr(KEPT_A[i][0], KEPT_A[i][1], s_kept_a[i]);
    for (size_t i = 0; i < sizeof(KEPT) / 4; i++) REG(KEPT[i]) = s_kept[i];
    if (!s_clock) REG(SYSCON_WIFI_CLK_EN_REG) &= ~(1u << 6);
    phy_track_pll_init();
    phy_module_disable();
    wifi_module_disable();
    wifi_bt_common_module_disable();
    esp_phy_disable(PHY_MODEM_WIFI);
    esp_wifi_bt_power_domain_off();
  }
  heap_caps_free(_buf);
  _buf = nullptr;
}

bool WideRx::tune(uint32_t hz) {
  if (!_on || hz < LO_MIN || hz > LO_MAX) return false;
  release();
  const uint32_t w = (uint32_t)(((uint64_t)hz * 65536 + 15000000) / 30000000) - 32 * 65536;
  abits(CKGEN, 0, 0x10, 0);
  REG(PLL_OWNER) |= 1u << 25;
  abits(RFPLL, 11, 0x40, 0);
  awr(SDM, 0, 0x07);
  awr(SDM, 3, w >> 16); awr(SDM, 4, w >> 8); awr(SDM, 5, w);
  awr(SDM, 0, 0x17);
  abits(RFPLL, 0, 0x40, 0x40);
  abits(RFPLL, 0, 0x20, 0);
  abits(RFPLL, 0, 0x20, 0x20);
  abits(RFPLL, 0, 0x40, 0);
  bool done = false;
  for (int i = 0; i < 100 && !done; i++) { delayMicroseconds(20); done = ard(RFPLL, 7) & 2; }
  if (!done) return false;
  delayMicroseconds(5);
  abits(RFPLL, 11, 0x40, 0x40);
  // The capacitors it locks with: the middle of the longest run of them. All
  // 512 are tried once at a place, and again when those no longer do.
  auto locked = [] { return !(ard(RFPLL, 12) >> 2 & 3); };
  Place* at = nullptr;
  for (Place& p : _places) if (p.hz == hz) at = &p;
  if (at) { capacitor(at->cap); delayMicroseconds(60); }
  if (!at || !locked()) {
    int from = 0, run = 0, best = 0;
    for (int c = 0; c < 512; c++) {
      capacitor(c);
      delayMicroseconds(20);
      if (!locked()) { run = 0; continue; }
      if (++run > best) { best = run; from = c - run + 1; }
    }
    if (!best) return false;
    if (!at) at = &_places[_place++ % (sizeof(_places) / sizeof(_places[0]))];
    *at = { hz, (int16_t)(from + (best - 1) / 2) };
    capacitor(at->cap);
  }

  // 40 MHz wide: taken over by the filters as the baseband comes on.
  auto wide = [] { REG(WIDTH) = (REG(WIDTH) & ~0x3F0000u) | 0x120000; REG(BB) = (REG(BB) & ~0xCu) | 4; };
  wide();
  REG(BB) |= 0x10000000;
  REG(BB) &= ~2u;
  delayMicroseconds(1);
  REG(BB) |= 2;
  REG(AGC) = (REG(AGC) & 0xFF00FFFF) | 0x7F0000;
  REG(AGC_OFF) |= 0x80;
  REG(AGC_RX) |= 1;
  REG(AGC_GAIN) = (REG(AGC_GAIN) & 0x7FFFFF) | (uint32_t)_gain << 24 | 0x800000;
  REG(PBUS_STATE) |= 0xC000;
  wide();
  awr(FILTER, 6, 0);
  awr(FILTER, 7, 0);
  delayMicroseconds(100);
  const uint32_t bb = REG(PBUS_BB) >> 9 & 511, rf = REG(PBUS_RF) >> 18 & 511;   // what that gain is made of
  s_pbus = REG(PBUS);
  s_mode = REG(PBUS_MODE);
  REG(PBUS_MODE) &= ~0x08000000u;
  REG(PBUS) |= 1;
  s_owned = true;
  REG(BB) &= ~2u;
  // Both transmitters off, the receiver held on.
  if (!(pbus(4, 1, 0) && pbus(5, 1, 0) && pbus(0, 1, 0x184) && pbus(1, 1, 0x189) && pbus(1, 2, rf) && pbus(0, 1, bb))) return false;
  REG(DUMP_WHAT) = 0x000C2040;
  delayMicroseconds(100);
  REG(DUMP) = 0x80024000;                // round and round, 16384 pairs; written nowhere yet
  return true;
}

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
// What another part of the chip reads or writes in the bank meanwhile would be
// lost as well: no transfer of the display's or the card's may be under way.
static inline bool IRAM_ATTR transfers() {
  if ((REG(SPI_CMD_REG(2)) | REG(SPI_CMD_REG(3))) & SPI_USR) return true;
  return (REG(SDMMC_IDSTS_REG) >> 13 & 15) > 1;   // its DMA neither idle nor at rest
}
const uint32_t* IRAM_ATTR WideRx::grab() {
  if (!_on) return nullptr;
  const uint32_t from = ((uint32_t)_buf & 0xFFFF) / 4, bank = 1u << (((uint32_t)_buf >> 16) - 0x3FCB);
  const uint32_t to = from + EDGE + _pairs + EDGE / 2;
  auto ahead = [&] { return (from + 16 - REG(DUMP_AT)) & 16383; };   // pairs till the writer is there
  bool in = false;
  const uint32_t t0 = micros();
  while (!in && !transfers() && micros() - t0 < 600) {   // three rounds
    if (ahead() > 1600) continue;
    // Both cores stand still from 20 us before till it has passed: the bank is
    // the writer's alone then, what the other core did there would be lost.
    portENTER_CRITICAL(&s_mux);
    esp_ipc_isr_stall_other_cpu();
    if (ahead() <= 1600) {
      while (ahead() - 1 < 1600) {}      // it's there, or just past
      const uint32_t at = REG(DUMP_AT) & 16383;
      if (at >= from + 16 && at < from + EDGE / 2 && !transfers()) {
        REG(DUMP_BANK) |= bank;
        for (uint32_t a = at; a < to && a >= from; a = REG(DUMP_AT) & 16383) {}
        REG(DUMP_BANK) &= ~15u;
        in = true;
      }
    }
    esp_ipc_isr_release_other_cpu();
    portEXIT_CRITICAL(&s_mux);
  }
  return in ? _buf + EDGE : nullptr;
}
}  // namespace sdr
#endif
