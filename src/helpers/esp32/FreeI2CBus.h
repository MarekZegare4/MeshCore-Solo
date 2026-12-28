#pragma once
#include <Arduino.h>

// A restart in the middle of an I2C read (a button polled through an expander,
// 20 times a second) leaves the chip that was answering holding SDA low,
// waiting for the rest of its clocks: the first thing asked after the boot
// then gets no answer. On the L2 that was the expander, and the battery read
// 0 mV until the next restart. Clocked out before Wire starts: up to 9 pulses
// until SDA is let go, then a STOP.
inline void freeI2CBus(int sda, int scl) {
  static const uint32_t HALF_US = 5;   // 100 kHz
  digitalWrite(sda, HIGH);
  digitalWrite(scl, HIGH);
  pinMode(sda, OUTPUT_OPEN_DRAIN | INPUT_PULLUP);
  pinMode(scl, OUTPUT_OPEN_DRAIN | INPUT_PULLUP);
  delayMicroseconds(HALF_US);
  for (int i = 0; i < 9 && digitalRead(sda) == LOW; i++) {
    digitalWrite(scl, LOW);
    delayMicroseconds(HALF_US);
    digitalWrite(scl, HIGH);
    delayMicroseconds(HALF_US);
  }
  digitalWrite(scl, LOW);   // STOP: SDA up while SCL is high
  digitalWrite(sda, LOW);
  delayMicroseconds(HALF_US);
  digitalWrite(scl, HIGH);
  delayMicroseconds(HALF_US);
  digitalWrite(sda, HIGH);
  delayMicroseconds(HALF_US);
}
