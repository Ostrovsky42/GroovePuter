#pragma once
#include <cstdint>
namespace GroovePuterMidi { class MidiInputQueue; class MidiIoState; }

namespace CardputerBle {
enum class Point : uint8_t {
    BeforeDisplay, Display, I2s, AudioTask, Delay, Sd,
    UsbMidi, Engine, Ui, Ready, BeforeBle, Nimble, Count
};
struct HeapSample {
    uint32_t freeBytes{UINT32_MAX}, largest{};
    bool available() const { return freeBytes != UINT32_MAX; }  // zero is a valid measurement
};
struct Diagnostics {
    const char* stage = nullptr;
    uint32_t freeBytes{}, largest{}, minimum{}, required{}, code{};
    bool reboot{};
};
#if defined(ARDUINO_ARCH_ESP32) && !defined(GROOVEPUTER_BLE_PROBE)
void capture(Point);
HeapSample memory(Point);
Diagnostics diagnostics();
void service();
void toggle();
const char* status();
uint32_t session();
void drain(GroovePuterMidi::MidiIoState&, GroovePuterMidi::MidiInputQueue&);
#else
inline void capture(Point) {}
inline HeapSample memory(Point) { return {}; }
inline Diagnostics diagnostics() { return {}; }
inline void service() {}
inline void toggle() {}
inline const char* status() { return "N/A"; }
inline uint32_t session() { return 0; }
inline void drain(GroovePuterMidi::MidiIoState&, GroovePuterMidi::MidiInputQueue&) {}
#endif
}
