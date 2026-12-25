#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))

#include "cardputer_wdt_diagnostics.h"

#include <Arduino.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <esp_attr.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {

constexpr uint32_t kTaskWdtRecordMagic = 0x47505744u;  // "GPWD"

RTC_NOINIT_ATTR uint32_t g_taskWdtRecordMagic;
RTC_NOINIT_ATTR uint32_t g_taskWdtCore;

}  // namespace

// The handler runs in the context the watchdog interrupted, so the task name it
// could read here is not the stalled task (often the idle task). Only the core
// is recorded. The stalled task is the UI loop task, which the breadcrumb names.
extern "C" void IRAM_ATTR esp_task_wdt_isr_user_handler(void) {
    g_taskWdtCore = static_cast<uint32_t>(xPortGetCoreID());
    asm volatile("memw" ::: "memory");
    // Publish the magic last so a partially written ISR record is ignored.
    g_taskWdtRecordMagic = kTaskWdtRecordMagic;
}

void printAndClearCardputerWdtDiagnostic() {
    if (g_taskWdtRecordMagic != kTaskWdtRecordMagic) return;

    Serial.printf("[WDT-DIAG] task watchdog fired on core=%u (subscribed task: UI loop)\n",
                  static_cast<unsigned>(g_taskWdtCore));
    g_taskWdtRecordMagic = 0;
}

#else

#include "cardputer_wdt_diagnostics.h"

void printAndClearCardputerWdtDiagnostic() {}

#endif
