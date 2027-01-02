#include <Arduino.h>
#include <Wire.h>

#include "MuziBaseBoard.h"
#include <nrf_gpio.h>
#if HAS_COMPASS
  #include <helpers/sensors/Icm20948Imu.h>
  extern Icm20948Imu imu;   // target.cpp
#endif

void MuziBaseBoard::loadsOff() {
  digitalWrite(SCREEN_12V_ENABLE, LOW);
  digitalWrite(PIN_GPS_EN, LOW);
  digitalWrite(BUZZER_PIN, LOW);
#if HAS_COMPASS
  imu.sleep();
#endif
}

void MuziBaseBoard::shutdownPeripherals() {
  NRF52Board::shutdownPeripherals();
  loadsOff();
}

void MuziBaseBoard::powerOff() {
#ifdef PIN_USER_BTN
  // Pressed is low (the pin pulled up); a sense on it wakes SYSTEMOFF with a
  // reset. The UI's Hibernate waits for the button's release before this.
  nrf_gpio_cfg_sense_input(g_ADigitalPinMap[PIN_USER_BTN], NRF_GPIO_PIN_PULLUP, NRF_GPIO_PIN_SENSE_LOW);
#endif
  NRF52Board::powerOff();   // shutdownPeripherals() + SYSTEMOFF
}

#ifdef NRF52_POWER_MANAGEMENT
const PowerMgtConfig power_config = {
  .lpcomp_ain_channel = PWRMGT_LPCOMP_AIN,
  .lpcomp_refsel = PWRMGT_LPCOMP_REFSEL,
  .voltage_bootlock = PWRMGT_VOLTAGE_BOOTLOCK
};

void MuziBaseBoard::initiateShutdown(uint8_t reason) {
  // Disable LoRa module power before shutdown
  if (reason == SHUTDOWN_REASON_LOW_VOLTAGE ||
      reason == SHUTDOWN_REASON_BOOT_PROTECT) {
    configureVoltageWake(power_config.lpcomp_ain_channel, power_config.lpcomp_refsel);
  }

  loadsOff();
  enterSystemOff(reason);
}
#endif // NRF52_POWER_MANAGEMENT

#if defined(MUZI_BASE_SUPERIO) || (defined(HAS_COMPASS) && HAS_COMPASS)
// Recover Wire1 (RX8130CE RTC + ICM-20948 IMU) after a soft/watchdog reset
// caught mid-read (NRF52Board::begin() only clears Wire). Open-drain UM10204 3.1.16.
static void clearWire1() {
  digitalWrite(PIN_WIRE1_SCL, HIGH);   // preload OUT latch so OUTPUT_S0D1 cannot glitch SCL low
  pinMode(PIN_WIRE1_SCL, OUTPUT_S0D1);
  pinMode(PIN_WIRE1_SDA, INPUT_PULLUP);
  delayMicroseconds(10);
  for (int i = 0; i < 18 && digitalRead(PIN_WIRE1_SDA) == LOW; i++) {
    digitalWrite(PIN_WIRE1_SCL, LOW);
    delayMicroseconds(10);
    digitalWrite(PIN_WIRE1_SCL, HIGH);
    delayMicroseconds(10);
  }
  digitalWrite(PIN_WIRE1_SCL, LOW);
  delayMicroseconds(10);
  digitalWrite(PIN_WIRE1_SDA, LOW);    // preload OUT latch before open-drain STOP
  pinMode(PIN_WIRE1_SDA, OUTPUT_S0D1);
  delayMicroseconds(10);
  digitalWrite(PIN_WIRE1_SCL, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_WIRE1_SDA, HIGH);
  delayMicroseconds(10);
  pinMode(PIN_WIRE1_SDA, INPUT);
  pinMode(PIN_WIRE1_SCL, INPUT);
}
#endif

void MuziBaseBoard::begin() {
  NRF52BoardDCDC::begin();
  pinMode(PIN_VBAT_READ, INPUT);
  pinMode(PIN_BATTERY_CHARGING, INPUT);
  pinMode(PIN_CHARGER_FAULT, INPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  // output latches default to HIGH, so pull these low right after enabling
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  // gps power is driven by the sensor manager (mode switch). off to start.
  pinMode(PIN_GPS_EN, OUTPUT);
  digitalWrite(PIN_GPS_EN, LOW);
  // 12V rail is only needed for the superIO display
  pinMode(SCREEN_12V_ENABLE, OUTPUT);
#ifdef MUZI_BASE_SUPERIO
  digitalWrite(SCREEN_12V_ENABLE, HIGH); // Enable 12V power for SH1107 display
  delay(250);
#else
  digitalWrite(SCREEN_12V_ENABLE, LOW);
#endif
  Wire.begin();
#if defined(MUZI_BASE_SUPERIO) || (defined(HAS_COMPASS) && HAS_COMPASS)
  clearWire1();
  Wire1.begin();
#endif
  // delay(1000); // wait for display to initialize. otherwise it doesn't come up on boot.

#ifdef PIN_USER_BTN
  pinMode(PIN_USER_BTN, INPUT_PULLUP);
#endif
  pinMode(PIN_BUTTON1, INPUT_PULLUP);
  pinMode(PIN_BUTTON2, INPUT_PULLUP);
  pinMode(PIN_BUTTON3, INPUT_PULLUP);
  pinMode(PIN_BUTTON4, INPUT_PULLUP);
  pinMode(PIN_BUTTON5, INPUT_PULLUP);
  pinMode(PIN_BUTTON6, INPUT_PULLUP);

// #if defined(PIN_BOARD_SDA) && defined(PIN_BOARD_SCL)
//   Wire.setPins(PIN_BOARD_SDA, PIN_BOARD_SCL);
// #endif
#ifdef NRF52_POWER_MANAGEMENT
  checkBootVoltage(&power_config);
#endif
}
