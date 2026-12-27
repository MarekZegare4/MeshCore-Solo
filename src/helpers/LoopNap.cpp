#include "LoopNap.h"

#if defined(ESP32) || defined(NRF52_PLATFORM)
#include <Arduino.h>

#if defined(ESP32)
  #define ISR_CODE IRAM_ATTR
#else
  #define ISR_CODE
#endif

namespace loopnap {

static TaskHandle_t volatile s_loop = nullptr;

void nap(uint32_t ms) {
  s_loop = xTaskGetCurrentTaskHandle();
  TickType_t ticks = pdMS_TO_TICKS(ms);
  ulTaskNotifyTake(pdTRUE, ticks ? ticks : 1);
}

void wake() {
  if (TaskHandle_t t = s_loop) xTaskNotifyGive(t);
}

void ISR_CODE wakeFromIsr() {
  TaskHandle_t t = s_loop;
  if (!t) return;
  BaseType_t higher = pdFALSE;
  vTaskNotifyGiveFromISR(t, &higher);
#if defined(ESP32)
  if (higher) portYIELD_FROM_ISR();
#else
  portYIELD_FROM_ISR(higher);
#endif
}

}

#endif
