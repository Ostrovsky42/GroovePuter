#pragma once
// The few FreeRTOS calls the MIDI player task uses, on host threads.
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

using BaseType_t = int;
using UBaseType_t = unsigned;
using TickType_t = uint32_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdMS_TO_TICKS(ms) static_cast<TickType_t>(ms)

struct portMUX_TYPE {
    std::recursive_mutex mutex;
};
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(mux) (mux)->mutex.lock()
#define portEXIT_CRITICAL(mux) (mux)->mutex.unlock()
