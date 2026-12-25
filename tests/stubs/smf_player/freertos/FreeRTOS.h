#pragma once
// Single-threaded stand-ins: the test runs the player task's commands itself.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>
using BaseType_t = int;
using UBaseType_t = unsigned;
using TickType_t = uint32_t;
using portMUX_TYPE = int;
using TaskHandle_t = void*;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) ((void)(mux))
#define portEXIT_CRITICAL(mux) ((void)(mux))
#define pdTRUE 1
#define pdPASS 1
#define pdFALSE 0
#define pdMS_TO_TICKS(ms) (ms)
struct StaticQueue_t {
    std::size_t depth{0}, itemSize{0};
    std::deque<std::vector<uint8_t>> items;
};
using QueueHandle_t = StaticQueue_t*;
inline QueueHandle_t xQueueCreateStatic(std::size_t depth, std::size_t size, uint8_t*, StaticQueue_t* q) {
    q->depth = depth;
    q->itemSize = size;
    return q;
}
inline BaseType_t xQueueSend(QueueHandle_t q, const void* item, TickType_t) {
    if (q->items.size() >= q->depth) return pdFALSE;
    const auto* bytes = static_cast<const uint8_t*>(item);
    q->items.emplace_back(bytes, bytes + q->itemSize);
    return pdTRUE;
}
inline BaseType_t xQueueReceive(QueueHandle_t q, void* item, TickType_t) {
    if (q->items.empty()) return pdFALSE;
    std::memcpy(item, q->items.front().data(), q->itemSize);
    q->items.pop_front();
    return pdTRUE;
}
inline void vTaskDelay(TickType_t) {}
inline BaseType_t xTaskCreatePinnedToCore(void (*)(void*), const char*, uint32_t, void*,
                                          UBaseType_t, TaskHandle_t* handle, BaseType_t) {
    static int task;
    *handle = &task;
    return pdPASS;
}
inline UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return 0; }
