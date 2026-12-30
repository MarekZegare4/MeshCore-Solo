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

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
