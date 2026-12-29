#include "core_idle_probe.h"

#if defined(ESP32) || defined(ESP_PLATFORM)
#include <esp_attr.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_freertos_hooks.h>

namespace CoreIdleProbe {
#if CONFIG_FREERTOS_NUMBER_OF_CORES > 1 && !CONFIG_FREERTOS_PLACE_FUNCTIONS_INTO_FLASH
namespace {
DRAM_ATTR detail::Ticks ticks;
DRAM_ATTR std::atomic<TaskHandle_t> idleTask{nullptr};
std::atomic<bool> registered{false};

// IDF invokes this hook before the scheduler processes the tick. It samples
// the interrupted task, so this estimates idle share, not exact ISR time.
void IRAM_ATTR sampleCoreZero() {
  ticks.record(xTaskGetCurrentTaskHandle() == idleTask.load(std::memory_order_acquire));
}
}  // namespace

bool begin() {
  if (registered.load(std::memory_order_acquire)) return true;
  const TaskHandle_t task = xTaskGetIdleTaskHandleForCore(0);
  if (!task) return false;
  idleTask.store(task, std::memory_order_release);
  if (esp_register_freertos_tick_hook_for_cpu(sampleCoreZero, 0) != ESP_OK) return false;
  registered.store(true, std::memory_order_release);
  return true;
}

bool snapshot(uint32_t& idleTicks, uint32_t& totalTicks) {
  return registered.load(std::memory_order_acquire) && ticks.read(idleTicks, totalTicks);
}
#else
bool begin() { return false; }
bool snapshot(uint32_t&, uint32_t&) { return false; }
#endif
}  // namespace CoreIdleProbe
#endif
