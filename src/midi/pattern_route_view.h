#pragma once

#include <cstdint>
#if defined(ESP32) || defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#else
#include <mutex>
#endif

namespace GroovePuterMidi {

// PatternPlayer destinations in local track order (A, B, then MidiDrumVoice).
// A disconnected USB cable does not change the binding. -1 means unassigned.
struct PatternRouteView {
    int8_t channel[10]{-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
    int8_t dxChannel{-1};  // MIDI only, independent of the ten local voices.
};

namespace pattern_routes {
inline PatternRouteView bound;
inline bool published = false;
#if defined(ESP32) || defined(ESP_PLATFORM)
inline portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
struct Guard {
    Guard() { portENTER_CRITICAL(&mux); }
    ~Guard() { portEXIT_CRITICAL(&mux); }
};
#else
inline std::mutex mux;
struct Guard { std::lock_guard<std::mutex> lock{mux}; };
#endif
}  // namespace pattern_routes

inline void publishPatternRouteView(const PatternRouteView& value) {
    pattern_routes::Guard guard;
    pattern_routes::bound = value;
    pattern_routes::published = true;
}

inline bool readPatternRouteView(PatternRouteView& value) {
    pattern_routes::Guard guard;
    value = pattern_routes::bound;
    return pattern_routes::published;
}

}  // namespace GroovePuterMidi
