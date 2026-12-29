#include "LightSleep.h"

#if defined(ESP32) && CONFIG_PM_LIGHT_SLEEP_CALLBACKS
#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_pm.h>
#include <esp_sleep.h>
#include <hal/gpio_ll.h>
#include "../LoopNap.h"

namespace lightsleep {

struct Pin { uint8_t pin; bool level; uint8_t type, ena; };
static Pin s_pins[6];
static uint8_t s_count = 0;
static Stats s_stats = {};
static bool s_on = false;

static inline void clearStatus(uint8_t pin) {
  if (pin < 32) gpio_ll_clear_intr_status(&GPIO, 1UL << pin);
  else gpio_ll_clear_intr_status_high(&GPIO, 1UL << (pin - 32));
}

// Both run in the idle task with interrupts off, right around the sleep.
static esp_err_t enter(int64_t, void*) {
  for (uint8_t i = 0; i < s_count; i++) {
    Pin& p = s_pins[i];
    p.type = GPIO.pin[p.pin].int_type;
    p.ena = GPIO.pin[p.pin].int_ena;
    GPIO.pin[p.pin].int_ena = 0;
    gpio_ll_set_intr_type(&GPIO, p.pin, p.level ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
    gpio_ll_wakeup_enable(&GPIO, p.pin);
  }
  return ESP_OK;
}

static esp_err_t leave(int64_t slept_us, void*) {
  bool woken = false;
  for (uint8_t i = 0; i < s_count; i++) {
    Pin& p = s_pins[i];
    gpio_ll_set_intr_type(&GPIO, p.pin, (gpio_int_type_t)p.type);
    clearStatus(p.pin);
    GPIO.pin[p.pin].int_ena = p.ena;
    // From here an edge is seen again; one that came before has left the pin up.
    if (!p.ena || (gpio_ll_get_level(&GPIO, p.pin) != 0) != p.level) continue;
    if (p.pin < 32) GPIO.status_w1ts = 1UL << p.pin;
    else GPIO.status1_w1ts.intr_st = 1UL << (p.pin - 32);
    woken = true;
  }
  if (slept_us > 0) { s_stats.sleeps++; s_stats.slept_us += slept_us; s_stats.pin_wakes += woken; }
  return ESP_OK;
}

static bool begin() {
  if (s_on) return true;
  esp_pm_sleep_cbs_register_config_t cbs = {};
  cbs.enter_cb = enter;
  cbs.exit_cb = leave;
  s_on = esp_pm_light_sleep_register_cbs(&cbs) == ESP_OK;
  if (s_on) esp_sleep_enable_gpio_wakeup();
  return s_on;
}

bool wakeOn(uint8_t pin, bool level) {
  if (s_count >= sizeof(s_pins) / sizeof(s_pins[0]) || !begin()) return false;
  // The sleep's side of the pin, set up by the driver; its interrupt as it was after.
  const uint8_t ena = GPIO.pin[pin].int_ena, type = GPIO.pin[pin].int_type;
  gpio_intr_disable((gpio_num_t)pin);
  const bool ok = gpio_wakeup_enable((gpio_num_t)pin, level ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL) == ESP_OK;
  gpio_set_intr_type((gpio_num_t)pin, (gpio_int_type_t)type);
  clearStatus(pin);
  if (ena) gpio_intr_enable((gpio_num_t)pin);
  if (!ok) return false;
  s_pins[s_count] = { pin, level, type, ena };
  s_count = s_count + 1;
  return true;
}

bool wakeLoopOn(uint8_t pin, bool level) {
  attachInterrupt(digitalPinToInterrupt(pin), loopnap::wakeFromIsr, level ? RISING : FALLING);
  return wakeOn(pin, level);
}

bool ready() { return s_count > 0; }

static bool s_held = false;
bool held() { return s_held; }

void hold(bool on) {
  static esp_pm_lock_handle_t lock = nullptr;
  if (on == s_held) return;
  if (!lock && esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "solo", &lock) != ESP_OK) return;
  s_held = on;
  if (on) esp_pm_lock_acquire(lock);
  else esp_pm_lock_release(lock);
}

Stats stats() { return s_stats; }

}
#endif
