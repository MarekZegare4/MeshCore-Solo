#pragma once
// Two tasks writing whole frames to the USB port: the main loop's replies
// (ArduinoSerialInterface) and the receiver's samples (sdr/IqUsb.h), one at a
// time. Only boards with that receiver have the second; elsewhere it's nothing.
#if defined(ESP32) && HAS_SDR
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

class SerialGate {
public:
  SerialGate() { s_waiting = s_waiting + 1; xSemaphoreTake(lock(), portMAX_DELAY); s_waiting = s_waiting - 1; }
  ~SerialGate() { xSemaphoreGive(lock()); }
  // The samples' side: lets the loop's frame go first, which would else hardly get in.
  static void giveWay() { for (int i = 0; i < 20 && s_waiting; i++) vTaskDelay(1); }
private:
  static SemaphoreHandle_t lock() {
    static StaticSemaphore_t mem;
    static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&mem);
    return m;
  }
  static inline volatile int s_waiting = 0;
};
#else
struct SerialGate { SerialGate() {} ~SerialGate() {} static void giveWay() {} };
#endif
