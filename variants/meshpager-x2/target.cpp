#include <Arduino.h>
#include "target.h"
#include "../../examples/companion_radio/ui-core/MagCal.h"

MeshPagerX2Board board;

static SPIClass spi(HSPI);   // SPI3: the screen has SPI2
RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, RADIOLIB_NC, P_LORA_BUSY, spi);   // its reset is on the expander

WRAPPER_CLASS radio_driver(radio, board);

ESP32RTCClock fallback_clock;
AutoDiscoverRTCClock rtc_clock(fallback_clock);
static X2GpsDriver gps_driver;
MicroNMEALocationProvider gps(gps_driver, &rtc_clock);
EnvironmentSensorManager sensors(gps);
Lsm6dsoBmm350Imu imu;

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
#endif

#ifdef BUZZER_I2S
void buzzerAmpPower(bool on) { board.setSpeakerAmp(on); }
#endif

void X2GpsDriver::begin() {
  if (isActive()) return;     // a power cycle would throw the acquisition away
  board.setGnssPower(true);
  if (!_uart_on) {
    Serial1.setRxBufferSize(4096);   // two bands at 115200, and the loop can stall on tile decodes
    Serial1.begin(GPS_BAUD_RATE, SERIAL_8N1, PIN_GPS_TX, PIN_GPS_RX);
    _uart_on = true;
  }
}

void X2GpsDriver::stop() {
  if (_uart_on) {
    // The UART's TX idling high would feed the unpowered module through its pin.
    Serial1.end();
    pinMode(PIN_GPS_RX, INPUT);   // PIN_GPS_RX: the module's RX, our TX
    _uart_on = false;
  }
  board.setGnssPower(false);
}

bool X2GpsDriver::isActive() const { return _uart_on && board.gnssPowered(); }

int X2GpsDriver::readChunk(uint8_t* buf, int max) {
  const int k = Serial1.available();
  return k > 0 ? (int)Serial1.read(buf, (size_t)(k < max ? k : max)) : 0;
}

// The module's antenna switch, sub-GHz half (the 2.4 GHz port isn't wired):
// DIO6 up turns it on, DIO5 picks the receiver.
static const uint32_t RF_SWITCH_PINS[Module::RFSWITCH_MAX_PINS] =
  { RADIOLIB_LR2021_DIO5, RADIOLIB_LR2021_DIO6, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC };
static const Module::RfSwitchMode_t RF_SWITCH[] = {
  { LR2021::MODE_STBY,  { LOW,  LOW } },
  { LR2021::MODE_RX,    { HIGH, HIGH } },
  { LR2021::MODE_TX,    { LOW,  HIGH } },
  { LR2021::MODE_RX_HF, { LOW,  HIGH } },
  { LR2021::MODE_TX_HF, { HIGH, HIGH } },
  END_OF_MODE_TABLE,
};

bool radio_init() {
  fallback_clock.begin();
  rtc_clock.begin(Wire);
  imu.begin(Wire1);
  if (!radio.std_init(&spi)) return false;
  radio.setRfSwitchTable(RF_SWITCH_PINS, RF_SWITCH);
  return true;
}

mesh::LocalIdentity radio_new_identity() {
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);  // create new random identity
}

// The compass's readings (ui-core/Compass.h) in the device's frame: x to the
// top of the screen, y to its right, z into it. Measured on a unit (flat, on
// each edge, then turned every way): the LSM6DSO has its x to the right, its y
// to the bottom and its z into the screen; the BMM350 is turned over about
// that y.
bool board_compass_read(magcal::Vec& acc, magcal::Vec& mag) {
  Lsm6dsoBmm350Imu::Raw r;
  if (!imu.read(r)) return false;
  acc = { -r.ay, r.ax, r.az };
  mag = { -r.my, -r.mx, -r.mz };
  return true;
}

void board_gyro_on(bool on) { imu.gyroOn(on); }
int board_gyro_read(magcal::Vec* rate, int max, float& dt) {   // the accelerometer's axes: one chip
  const int n = imu.gyroRead(rate, max, dt);
  for (int i = 0; i < n; i++) rate[i] = { -rate[i].y, rate[i].x, rate[i].z };
  return n;
}

bool board_cli(const char* cmd, char* reply, int n) {
  if (strcmp(cmd, "imu")) return false;
  Lsm6dsoBmm350Imu::Raw r;
  if (!imu.read(r)) snprintf(reply, n, "Error, no IMU (acc %02X, mag %02X)", imu.accAddr(), imu.magAddr());
  else snprintf(reply, n, "acc %.2f %.2f %.2f  mag %.1f %.1f %.1f  %.1f C", r.ax, r.ay, r.az, r.mx, r.my, r.mz, r.temp);
  return true;
}
