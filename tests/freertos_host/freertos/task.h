#pragma once
#include <chrono>
#include <thread>
#include "FreeRTOS.h"

using TaskHandle_t = void*;
inline BaseType_t xTaskCreatePinnedToCore(void (*entry)(void*), const char*, uint32_t,
                                          void* context, UBaseType_t, TaskHandle_t* handle,
                                          BaseType_t) {
    if (handle) *handle = context;
    std::thread(entry, context).detach();  // like the firmware, the task never ends
    return pdPASS;
}
inline void vTaskDelay(TickType_t ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}
inline UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 0; }
