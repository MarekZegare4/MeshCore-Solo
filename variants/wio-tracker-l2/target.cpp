#include <Arduino.h>
#include "target.h"

WioTrackerL2Board board;

static SPIClass spi(FSPI);   // SPI2: the screen has SPI3, and is sent to from the other core
RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, P_LORA_RESET, P_LORA_BUSY, spi);

WRAPPER_CLASS radio_driver(radio, board);

ESP32RTCClock fallback_clock;
AutoDiscoverRTCClock rtc_clock(fallback_clock);
static L2GpsDriver gps_driver;
MicroNMEALocationProvider gps(gps_driver, &rtc_clock);
EnvironmentSensorManager sensors(gps);

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
  MomentaryButton user_btn(PIN_USER_BTN, 1000, true, true, false);   // no multi-click: back answers at once
#endif

#ifdef BUZZER_I2S
void buzzerAmpPower(bool on) { board.setSpeakerAmp(on); }
#endif

void L2GpsDriver::begin() {
  if (isActive()) return;     // already running
  board.setGnssPower(true);   // with the power-up reset
  if (!_uart_on) {
    Serial1.setRxBufferSize(1024);   // NMEA at ~500 B/s, the loop can stall on SD tile decodes
    Serial1.begin(GPS_BAUD_RATE, SERIAL_8N1, PIN_GPS_TX, PIN_GPS_RX);
    _uart_on = true;
  }
  _cfg_pending = true;
  _cfg_rx = 0;
}

void L2GpsDriver::stop() {
  if (_uart_on) {
    // The UART's TX idling high would feed the unpowered module through its pin.
    Serial1.end();
    pinMode(PIN_GPS_RX, INPUT);   // PIN_GPS_RX: the module's RX, our TX
    _uart_on = false;
  }
  _cfg_pending = false;
  board.setGnssPower(false);
}

bool L2GpsDriver::isActive() const { return _uart_on && board.gnssPowered(); }

// The L76K starts with GPS + BeiDou only; GLONASS as well gives it a third
// more satellites. Sent once it has booted (NMEA arriving), again after each
// power-up (not saved in the module).
int L2GpsDriver::readChunk(uint8_t* buf, int max) {
  const int k = Serial1.available();
  const int n = k > 0 ? (int)Serial1.read(buf, (size_t)(k < max ? k : max)) : 0;
  if (_cfg_pending && (_cfg_rx += n) > 200) {
    _cfg_pending = false;
    sendNmeaSentence("$PCAS04,7");   // GPS + BeiDou + GLONASS
  }
  return n;
}

bool radio_init() {
  MESH_DEBUG_PRINTLN("radio_init: rtc + sx1262 init");
  fallback_clock.begin();
  rtc_clock.begin(Wire);  // Wire already running on 47/48 from board.begin()

  bool ok = radio.std_init(&spi);
  MESH_DEBUG_PRINTLN("radio_init: SX1262 %s", ok ? "OK" : "FAILED");
  return ok;
}

mesh::LocalIdentity radio_new_identity() {
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);  // create new random identity
}
