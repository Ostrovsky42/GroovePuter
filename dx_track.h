#pragma once
#ifndef GROOVEPUTER_DX_TRACK_H
#define GROOVEPUTER_DX_TRACK_H
#include <cstdint>
#include <memory>

// Project-wide DX bank. Zero is a rest, gate is measured in 96 PPQN ticks.
// SONG stores a one-based pattern number (zero disconnects that row).
struct DxStep {
  uint8_t note = 0;
  uint8_t velocity = 100;
  uint8_t gate = 18;
};
struct DxPattern {
  DxStep steps[16]{};
};
struct DxTrack {
  DxPattern patterns[16]{};
  uint8_t selected = 0;
  bool muted = false;
};
static_assert(sizeof(DxTrack) == 770, "DX bank must stay compact on Cardputer");

namespace PhraseRuntime { struct RuntimeSynthEventBuffer; }

// Keep the original STEPS bank and its file format. A slot only allocates a
// Melody on first use. Scene snapshots share unmodified buffers.
struct DxMelodyBank {
  using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
  std::shared_ptr<Buffer> slots[16];
  uint16_t enabled = 0;

  const Buffer* active(unsigned slot) const {
    return slot < 16 && (enabled & (1u << slot)) ? slots[slot].get() : nullptr;
  }
};

#endif  // GROOVEPUTER_DX_TRACK_H
