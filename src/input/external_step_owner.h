#pragma once
#include "performance_intent.h"

// Loop task only. Each MELODY voice auditions at most one key. A later Note Off
// must go to its original page, even if another tab now has focus.
namespace StepCapture {
struct Slot {
    void* page{};
    void (*stop)(void*, uint8_t){};
    PerformanceInputIdentity key{};
};
// A/B audition locally. DX captures the release for held-note editing only.
inline Slot slots[3]{};
inline const PerformanceInputIdentity* offered{};
inline void forget(void* page) {
    for (auto& slot : slots) if (slot.page == page) slot = {};
}
template<class Predicate>
inline bool releaseIf(Predicate matches) {
    bool consumed = false;
    for (auto& slot : slots) {
        if (!slot.page || !matches(slot.key)) continue;
        const Slot owner = slot;
        slot = {};
        owner.stop(owner.page, owner.key.inputNote);
        consumed = true;
    }
    return consumed;
}
} // namespace StepCapture

template<class Offer>
inline bool offerExternalStep(bool enabled, const PerformanceInputIdentity& key, Offer offer) {
    if (!enabled) return false;
    StepCapture::offered = &key;
    const bool used = offer();
    StepCapture::offered = nullptr;
    return used;
}

inline bool releaseExternalStep(const PerformanceInputIdentity& key) {
    return StepCapture::releaseIf([&](auto k){ return samePerformanceInput(k, key); });
}

inline void cancelExternalStep() {
    StepCapture::releaseIf([](auto){ return true; });
}
