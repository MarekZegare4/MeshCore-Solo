#include <gtest/gtest.h>
#include <Arduino.h>
#include <string>

// The GPS provider the boards use, fed NMEA over a serial port that isn't there.
#ifndef HIGH
  #define HIGH 1
  #define LOW 0
#endif
#ifndef OUTPUT
  #define INPUT 0
  #define OUTPUT 1
#endif
static inline void gpsPinMode(int, int) { }
static inline void gpsDigitalWrite(int, int) { }
static inline int gpsDigitalRead(int) { return LOW; }
static inline void yield() { }
#define pinMode gpsPinMode
#define digitalWrite gpsDigitalWrite
#define digitalRead gpsDigitalRead

namespace {
struct FakeUart {
  std::string in;
  void setPins(int, int) { }
  void begin(uint32_t) { }
  void end() { }
  int available() { return (int)in.size(); }
  int read() { if (in.empty()) return -1; const char c = in[0]; in.erase(0, 1); return (uint8_t)c; }
  void print(const char*) { }
};
}
#define UART_TYPE FakeUart
#include <helpers/sensors/MicroNMEALocationProvider.h>
#include <MicroNMEA.cpp>   // the library itself, built here (platformio.ini)

namespace {

std::string nmea(const std::string& body) {
  uint8_t sum = 0;
  for (char c : body) sum ^= (uint8_t)c;
  char tail[8];
  snprintf(tail, sizeof(tail), "*%02X\r\n", sum);
  return "$" + body + tail;
}
std::string gga(bool fix, int sats) {
  char b[120];
  if (fix) snprintf(b, sizeof(b), "GNGGA,120000.000,5003.7000,N,01956.2000,E,1,%02d,1.2,220.0,M,40.0,M,,", sats);
  else     snprintf(b, sizeof(b), "GNGGA,120000.000,,,,,0,%02d,25.5,,,,,,", sats);
  return nmea(b);
}

struct Gps {
  FakeUart uart;
  NmeaGpsDriver driver{ uart };
  MicroNMEALocationProvider loc{ driver };
  void hear(const std::string& s) { uart.in += s; loc.loop(); }
};

}

// Home and the dashboards kept saying "No fix, 8 sats" for as long as the fix
// was lost: the count was the last fix's (#98).
TEST(GpsProvider, SatellitesAreTheReceiversNow) {
  Gps g;
  g.loc.setGpsOn(true);
  g.hear(gga(false, 3));
  EXPECT_FALSE(g.loc.isValid());
  EXPECT_EQ(g.loc.satellitesCount(), 3) << "before a first fix";

  g.hear(gga(true, 8));
  EXPECT_TRUE(g.loc.isValid());
  EXPECT_EQ(g.loc.satellitesCount(), 8);

  g.hear(gga(false, 2));
  EXPECT_FALSE(g.loc.isValid());
  EXPECT_EQ(g.loc.satellitesCount(), 2) << "the fix lost";
  EXPECT_EQ(g.loc.getLastFix().satellites, 8) << "the last fix keeps its own";
  EXPECT_NEAR(g.loc.getLatitude(), 50061666, 5) << "and the position";
}

// Asleep between two fixes (GPS power saving) or off there is no count but the last fix's.
TEST(GpsProvider, AsleepTheLastFixsSatellites) {
  Gps g;
  g.loc.setGpsOn(true);
  g.hear(gga(true, 7));
  g.loc.setGpsOn(false);
  EXPECT_FALSE(g.loc.isActive());
  EXPECT_EQ(g.loc.satellitesCount(), 7);
}

namespace {
// One second of the receiver's own: no fix, `tracked` satellites of 5 in view with a signal.
void searching(Gps& g, int tracked) {
  std::string first, second;
  for (int i = 0; i < 5; i++) {
    char b[32];
    snprintf(b, sizeof(b), ",%02d,45,120,", i + 1);
    (i < 4 ? first : second) += std::string(b) + (i < tracked ? "18" : "");
  }
  g.hear(gga(false, 0));
  g.hear(nmea("GPGSV,2,1,05" + first));
  g.hear(nmea("GPGSV,2,2,05" + second));
}
// Seconds the receiver stays on, woken by the power saving, with that many received; 0 past an hour.
int stopsAfter(Gps& g, int tracked) {
  g_mock_millis += 60000;
  g.loc.loop();
  EXPECT_TRUE(g.loc.isActive());
  for (int s = 1; s <= 3600; s++) {
    g_mock_millis += 1000;
    searching(g, tracked);
    if (!g.loc.isActive()) return s;
  }
  return 0;
}
// Asleep between fixes, one a minute, a first fix since the start had.
struct Saving : Gps {
  Saving() {
    loc.setGpsPeriod(60);
    loc.setGpsOn(true);
    for (int i = 0; i < 30 && loc.isActive(); i++) { g_mock_millis += 1000; hear(gga(true, 8)); }
    EXPECT_FALSE(loc.isActive());
  }
};
}

// A weak signal: enough satellites for a fix but not their orbits yet. Put to
// sleep after 5 minutes, and again after the next 5, it never got one (#98).
TEST(GpsProvider, AWeakSignalIsGivenMoreTime) {
  Saving g;
  EXPECT_NEAR(stopsAfter(g, 4), 1200, 2);
  EXPECT_NEAR(stopsAfter(g, 5), 1200, 2) << "the next search the same";
}

// Indoors, too few or none: no use searching on.
TEST(GpsProvider, NoSignalIsGivenUpInFiveMinutes) {
  Saving g;
  EXPECT_NEAR(stopsAfter(g, 0), 300, 2);
  EXPECT_NEAR(stopsAfter(g, 3), 300, 2) << "three are not enough";
}

// The signal gone after the 5 minutes: not searched for to the end.
TEST(GpsProvider, TheSignalLostEndsTheLongSearch) {
  Saving g;
  g_mock_millis += 60000;
  g.loc.loop();
  for (int s = 0; s < 400; s++) { g_mock_millis += 1000; searching(g, 5); }
  EXPECT_TRUE(g.loc.isActive());
  int s = 0;
  while (g.loc.isActive() && s < 100) { g_mock_millis += 1000; searching(g, 0); s++; }
  EXPECT_NEAR(s, 31, 2);
}

// The fix that came of it ends the search at once, as any does.
TEST(GpsProvider, TheLateFixPutsItToSleep) {
  Saving g;
  g_mock_millis += 60000;
  g.loc.loop();
  for (int s = 0; s < 600; s++) { g_mock_millis += 1000; searching(g, 5); }
  ASSERT_TRUE(g.loc.isActive());
  for (int s = 0; s < 15 && g.loc.isActive(); s++) { g_mock_millis += 1000; g.hear(gga(true, 6)); }
  EXPECT_FALSE(g.loc.isActive());
  EXPECT_EQ(g.loc.getFixStats().consecutiveMisses, 0u);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
