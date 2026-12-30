#pragma once
#include "FreeRTOS.h"

struct StaticQueue_t {
    std::mutex mutex;
    std::deque<std::vector<uint8_t>> items;
    UBaseType_t depth{0};
    UBaseType_t itemSize{0};
};
using QueueHandle_t = StaticQueue_t*;

inline QueueHandle_t xQueueCreateStatic(UBaseType_t depth, UBaseType_t itemSize,
                                        uint8_t*, StaticQueue_t* queue) {
    queue->depth = depth;
    queue->itemSize = itemSize;
    return queue;
}
inline BaseType_t xQueueSend(QueueHandle_t queue, const void* item, TickType_t) {
    std::lock_guard<std::mutex> lock(queue->mutex);
    if (queue->items.size() >= queue->depth) return pdFALSE;
    const auto* bytes = static_cast<const uint8_t*>(item);
    queue->items.emplace_back(bytes, bytes + queue->itemSize);
    return pdTRUE;
}
inline BaseType_t xQueueReceive(QueueHandle_t queue, void* item, TickType_t) {
    std::lock_guard<std::mutex> lock(queue->mutex);
    if (queue->items.empty()) return pdFALSE;
    std::memcpy(item, queue->items.front().data(), queue->itemSize);
    queue->items.pop_front();
    return pdTRUE;
}
