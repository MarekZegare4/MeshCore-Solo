#include "MeshPagerX2Board.h"
#include <helpers/Watchdog.h>
#include <helpers/esp32/FreeI2CBus.h>
#include <helpers/esp32/LightSleep.h>

// TCA6424A: three ports, registers in runs of three; bit 7 of the command
// steps from one to the next.
static const uint8_t TCA_INPUT  = 0x00;
static const uint8_t TCA_OUTPUT = 0x04;
static const uint8_t TCA_CONFIG = 0x0C;   // 1 = input
static const uint8_t TCA_STEP   = 0x80;

static const uint32_t INPUTS_MS     = 500;    // read this often even if the interrupt line says nothing
static const uint32_t BATT_REUSE_MS = 2000;   // the UI, diagnostics and the app all ask

bool MeshPagerX2Board::expReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(TCA6424_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

bool MeshPagerX2Board::expWrite(uint8_t pin, bool level) {
  const uint8_t port = pin >> 3, bit = 1 << (pin & 7);
  _out[port] = level ? _out[port] | bit : _out[port] & ~bit;
  if (!expReg(TCA_OUTPUT + port, _out[port])) return false;   // the level first: no glitch as it turns output
  if (!(_cfg[port] & bit)) return true;
  _cfg[port] &= ~bit;
  return expReg(TCA_CONFIG + port, _cfg[port]);
}

void MeshPagerX2Board::setGnssPower(bool on) {
  expWrite(EXP_PIN_GNSS_EN, on);
  if (_gnss_on && !on) _gnss_off_ms = millis();
  _gnss_on = on;
}

void MeshPagerX2Board::expRead() {
  if (!_expander_ok) return;
  if (_in_ms && digitalRead(PIN_EXP_INT) == HIGH && millis() - _in_ms < INPUTS_MS) return;
  Wire.beginTransmission(TCA6424_ADDR);
  Wire.write(TCA_INPUT | TCA_STEP);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom((int)TCA6424_ADDR, 3) != 3) return;   // as they were
  for (uint8_t& v : _in) v = Wire.read();
  _in_ms = (millis() - 1) | 1;   // never 0, never ahead
}

void MeshPagerX2Board::begin() {
  pinMode(PIN_POWER_BTN, INPUT);
  freeI2CBus(PIN_BOARD_SDA, PIN_BOARD_SCL);
  Wire.begin(PIN_BOARD_SDA, PIN_BOARD_SCL, 400000);
  // Before anything else: let go of the button and the board would be off.
  for (int i = 0; i < 5 && !_expander_ok; i++) {
    if (i) delay(5);
    // What a restart left driven stays as it was until set below.
    _expander_ok = expWrite(EXP_PIN_PWR_HOLD, true);
  }

  ESP32Board::begin();
  if (!_expander_ok) Serial.println("ERROR: TCA6424A IO expander not found - peripherals unpowered!");
  Wire1.begin(PIN_SENSOR_SDA, PIN_SENSOR_SCL, 400000);
  pinMode(PIN_EXP_INT, INPUT_PULLUP);
  pinMode(PIN_RETURN_KEY, INPUT_PULLUP);

  expWrite(EXP_PIN_PA_EN, false);
  expWrite(EXP_PIN_BAT_ADC_EN, false);   // the divider only draws while a reading is taken
  expWrite(EXP_PIN_SENSOR_EN, true);
  expWrite(EXP_PIN_TF_EN, true);
  expWrite(EXP_PIN_GNSS_VRTC, true);
  // The GPS driver's. GPIO 43 starts as the ROM's console, idling high: into the
  // module's RX it would keep it half alive with its power off, and one in a few
  // starts then came up silent.
  pinMode(PIN_GPS_RX, INPUT_PULLDOWN);
  setGnssPower(false);
  expWrite(EXP_PIN_LCD_EN, true);
  expWrite(EXP_PIN_LCD_RST, false);
  expWrite(EXP_PIN_LORA_RST, false);
  delay(10);
  expWrite(EXP_PIN_LCD_RST, true);
  expWrite(EXP_PIN_LORA_RST, true);
  delay(120);                            // the panel takes no commands sooner
}

// What may end the light sleep with the screen off: a packet and the side button
// (the keys do nothing then).
void MeshPagerX2Board::onBootComplete() {
  lightsleep::wakeOn(P_LORA_DIO_1, true);
  lightsleep::wakeLoopOn(PIN_POWER_BTN, true);
}

uint8_t MeshPagerX2Board::readKeys() {
  expRead();
  const uint8_t keys = ~_in[0] & 0x1F;   // the expander has them in the same order
  return digitalRead(PIN_RETURN_KEY) == LOW ? keys | 0x20 : keys;
}

bool MeshPagerX2Board::isExternalPowered() {
  expRead();
  return (_in[EXP_PIN_USB_IN >> 3] >> (EXP_PIN_USB_IN & 7)) & 1;
}

bool MeshPagerX2Board::isChargerActive() {
  return isExternalPowered() && !((_in[EXP_PIN_CHARGE_STAT >> 3] >> (EXP_PIN_CHARGE_STAT & 7)) & 1);
}

uint16_t MeshPagerX2Board::getBattMilliVolts() {
  if (_batt_mv && millis() - _batt_ms < BATT_REUSE_MS) return _batt_mv;
  if (!expWrite(EXP_PIN_BAT_ADC_EN, true)) return _batt_mv;
  delay(5);
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_BATT_ADC);
  expWrite(EXP_PIN_BAT_ADC_EN, false);
  if (mv) _batt_mv = mv * 2 / 16;   // behind a 2:1 divider
  _batt_ms = millis();
  return _batt_mv;
}

// Everything off, then the board's own power let go. On USB that stays, so
// the chip sleeps instead and the side button starts it; the cable pulled out
// meanwhile, it is off for real.
// Off is often reached with the button still held, which feeds the board and
// would wake it: waited for.
void MeshPagerX2Board::powerOff() {
  static const uint8_t RAILS[] = { EXP_PIN_PA_EN, EXP_PIN_BAT_ADC_EN, EXP_PIN_LCD_EN, EXP_PIN_LCD_RST, EXP_PIN_TF_EN,
                                   EXP_PIN_GNSS_EN, EXP_PIN_SENSOR_EN, EXP_PIN_PWR_HOLD };
  for (uint8_t pin : RAILS) expWrite(pin, false);
  {
    watchdog::Pause hold;
    while (readPowerButton()) delay(10);
    delay(200);   // it bounces, and the supply takes a moment to fall
  }
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_sleep_enable_ext1_wakeup(1ULL << PIN_POWER_BTN, ESP_EXT1_WAKEUP_ANY_HIGH);
  esp_deep_sleep_start();
}
