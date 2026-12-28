#include <Arduino.h>
#include "target.h"

MeshPagerX2Board board;

static SPIClass spi(HSPI);   // SPI3: the screen has SPI2
RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, RADIOLIB_NC, P_LORA_BUSY, spi);   // its reset is on the expander

WRAPPER_CLASS radio_driver(radio, board);

ESP32RTCClock fallback_clock;
AutoDiscoverRTCClock rtc_clock(fallback_clock);
static X2GpsDriver gps_driver;
MicroNMEALocationProvider gps(gps_driver, &rtc_clock);
EnvironmentSensorManager sensors(gps);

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
  if (!radio.std_init(&spi)) return false;
  radio.setRfSwitchTable(RF_SWITCH_PINS, RF_SWITCH);
  return true;
}

mesh::LocalIdentity radio_new_identity() {
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);  // create new random identity
}
