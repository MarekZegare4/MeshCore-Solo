#include <Arduino.h>
#include "target.h"
#include "../../examples/companion_radio/ui-core/MagCal.h"
#include <helpers/sensors/Spa06.h>
#include <helpers/esp32/LightSleep.h>
#if HAS_SDR
#include <helpers/sdr/SdrReceiver.h>
#endif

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
  if (_on) return;            // a power cycle would throw the acquisition away
  _on = true;
  lightsleep::hold(true);     // asleep the UART hears nothing
  powerUp();
}

// Tried again with every read until the module has been off long enough.
void X2GpsDriver::powerUp() {
  if (!_on || _uart_on || !board.gnssRested()) return;
  board.setGnssPower(true);
  Serial1.setRxBufferSize(4096);   // two bands at 115200, and the loop can stall on tile decodes
  Serial1.begin(GPS_BAUD_RATE, SERIAL_8N1, PIN_GPS_TX, PIN_GPS_RX);
  _asked = _acks = _ack_at = 0;
  _uart_on = true;
}

bool X2GpsDriver::detect(uint32_t timeout_ms) {
  while (_on && !_uart_on) { delay(5); powerUp(); }
  return NmeaGpsDriver::detect(timeout_ms);
}

void X2GpsDriver::stop() {
  _on = false;
  if (_uart_on) {
    // The UART's TX idling high would feed the unpowered module through its pin.
    Serial1.end();
    pinMode(PIN_GPS_RX, INPUT);   // PIN_GPS_RX: the module's RX, our TX
    _uart_on = false;
  }
  board.setGnssPower(false);
  lightsleep::hold(false);
}

// The module starts with GGA and RMC alone, at every power-up: the satellites in
// view (GSV) and used, with the precision (GSA), have to be asked for. It takes
// commands once it talks, and answers each.
void X2GpsDriver::askSentences(const uint8_t* buf, int n) {
  static const char ACK[] = "$PAIR001,062,0";   // "command 062: done"
  if (_acks >= 2 || _asked >= ASKS) return;
  for (int i = 0; i < n && _acks < 2; i++) {
    _ack_at = buf[i] == (uint8_t)ACK[_ack_at] ? _ack_at + 1 : buf[i] == '$';
    if (_ack_at == sizeof(ACK) - 1) { _ack_at = 0; _acks++; }
  }
  if (_acks >= 2 || (_asked && millis() - _ask_ms < 1000)) return;
  _acks = 0;
  _asked++;
  _ask_ms = millis();
  sendNmeaSentence("$PAIR062,2,1");   // GSA with every fix
  sendNmeaSentence("$PAIR062,3,1");   // GSV
}

int X2GpsDriver::readChunk(uint8_t* buf, int max) {
  powerUp();
  const int k = Serial1.available();
  const int n = k > 0 ? (int)Serial1.read(buf, (size_t)(k < max ? k : max)) : 0;
  if (n > 0) askSentences(buf, n);
  return n;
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

#if HAS_SDR
bool sdr_chip_take(sdr::Chip& chip) {
  if (!radio_driver.lend()) return false;
  spi.end();
  chip.host = SPI3_HOST;
  chip.sck = P_LORA_SCLK; chip.mosi = P_LORA_MOSI; chip.miso = P_LORA_MISO; chip.cs = P_LORA_NSS; chip.busy = P_LORA_BUSY;
  chip.reset = [](bool on) { board.holdRadioReset(on); };
  chip.setup = {};
  chip.setup.tcxo = 1;
  chip.setup.tcxo_voltage = 6;        // 3.0 V, LR2021_TCXO_VOLTAGE
  chip.setup.tcxo_ticks = 160000;     // 5 ms
  chip.setup.rfsw_count = 2;          // the table above, a bit a mode
  chip.setup.rfsw[0] = { 5, 0x12, 2 };
  chip.setup.rfsw[1] = { 6, 0x1E, 3 };
  return true;
}

bool air_chip_take() { return radio_driver.lend(); }
static air::Gate air_gate;   // kept: the noise is much the same next time
static bool air_pulses = false;
int air_chip_hear(air::Proto p) {
  air_pulses = p == air::ADSB;
  if (air_pulses) { air_gate.begin(millis()); return radio.hearPulses(1090.0f, air_gate.dbm(), air::Adsb::BYTES); }
  return p == air::ADSL ? radio.hearFsk(868.2f, 100000, 50000, air::Adsl::sync(), 5, air::Adsl::HALVES) : radio.hearLora(868.2f, 250, 7, 0xF1);
}
int air_chip_read(uint8_t* b, int max, float& rssi) {
  if (air_pulses) {
    const int n = max >= air::Adsb::BYTES && (radio.pulsesLeft() || digitalRead(P_LORA_DIO_1)) ? radio.readPulses(b, rssi) : 0;
    if (air_gate.tick(n > 0, millis())) radio.pulseGate(air_gate.dbm());
    return n;
  }
  if (!digitalRead(P_LORA_DIO_1)) return 0;
  const int n = (int)radio.getPacketLength();
  rssi = radio.getRSSI();
  const int e = radio.readData(b, n < max ? n : max);
  return e ? 0 : n < max ? n : max;    // damaged: not looked at
}

void sdr_chip_reset() {
  board.holdRadioReset(true);
  delay(5);
  board.holdRadioReset(false);
}

bool sdr_chip_start() {
  if (!radio.std_init(&spi)) return false;
  radio.setRfSwitchTable(RF_SWITCH_PINS, RF_SWITCH);
  return true;
}

void sdr_chip_back() { radio_driver.takeBack(); }
#endif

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

bool board_pressure(float& hpa) {   // ui-core/BaroAltitude.h
  float celsius;
  return spa06.read(hpa, celsius);
}

bool board_cli(const char* cmd, char* reply, int n) {
  if (!strcmp(cmd, "baro")) {
    float hpa, celsius;
    if (!spa06.read(hpa, celsius)) snprintf(reply, n, "Error, no barometer");
    else snprintf(reply, n, "%.3f hPa  %.2f C", hpa, celsius);
    return true;
  }
  if (strcmp(cmd, "imu")) return false;
  Lsm6dsoBmm350Imu::Raw r;
  if (!imu.read(r)) snprintf(reply, n, "Error, no IMU (acc %02X, mag %02X)", imu.accAddr(), imu.magAddr());
  else snprintf(reply, n, "acc %.2f %.2f %.2f  mag %.1f %.1f %.1f  %.1f C", r.ax, r.ay, r.az, r.mx, r.my, r.mz, r.temp);
  return true;
}
