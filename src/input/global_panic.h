#pragma once
#include <atomic>
#include "src/midi/midi_input_dispatcher.h"

// The UI must not mutate MIDI ownership or write USB from the wrong task.
namespace GlobalPanic {
inline std::atomic<uint32_t> requested{0}, released{0};
inline void request(){requested.fetch_add(1,std::memory_order_release);}
inline bool current(uint32_t epoch){return epoch==requested.load(std::memory_order_acquire);}
inline bool drain(GroovePuterMidi::MidiInputQueue& queue, GroovePuterMidi::MidiInputDispatcher& d){
    uint32_t target=requested.load(std::memory_order_acquire);
    if(target==released.load(std::memory_order_relaxed))return false;
    GroovePuterMidi::MidiInputEvent stale{};
    for(unsigned i=0;i<GroovePuterMidi::MidiInputQueue::kCapacity && queue.tryPop(stale);++i) {}
    d.panic();
    released.store(target,std::memory_order_release);
    return true;
}
}
