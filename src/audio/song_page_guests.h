#pragma once

#include "../phrase/runtime_pattern_event_bank.h"
#include "../state/material_slot.h"
#include "../../scenes.h"
#include <atomic>
#include <cstdint>

// One Pattern of a page that is not the open one.
//
// The Scene holds a single page: the one open for editing. A Song row may name
// Patterns of any page, so a track whose cell lives elsewhere plays from here
// and the open page stays where the user left it.
//
// Each track has two halves. The control side fills the idle half from SD while
// the other one sounds; the DSP only flips the index at the row boundary, so it
// never waits for storage and never copies a page.
struct SongGuestSlot {
  std::atomic<int16_t> slot{-1};  // global Pattern; -1: nothing usable here
  uint32_t epoch = 0;             // page storage epoch the bytes were read at
  bool failed = false;            // unreadable page: plays as silence, retried
};

struct SongSynthGuest : SongGuestSlot {
  GroovePuterMaterial::MaterialSlotDescriptor material{};
  float gate = 0.0f;
  uint8_t swing = 0;
  bool swingOn = false;
  SynthPattern pattern{};
  PhraseRuntime::RuntimePatternEventBuffer events{};
};

struct SongDrumGuest : SongGuestSlot {
  DrumPatternSet set{};
};

// What SONG shows about cells of closed pages. Filled by the control side.
struct SongPageDirectory {
  uint32_t epoch[kMaxPages]{};
  uint16_t melody[2][kMaxPages]{};  // bit per slot: Synth A/B hold a Melody
  uint16_t known = 0;               // bit per page
  uint16_t stored = 0;              // bit per page: a file exists
};

struct SongPageGuests {
  static constexpr int kTracks = 3;  // Synth A, Synth B, Drums
  SongSynthGuest synth[2][2];
  SongDrumGuest drums[2];
  std::atomic<uint8_t> live[kTracks]{};

  SongGuestSlot& half(int track, int index) {
    return track < 2 ? static_cast<SongGuestSlot&>(synth[track][index])
                     : static_cast<SongGuestSlot&>(drums[index]);
  }
  const SongGuestSlot& half(int track, int index) const {
    return const_cast<SongPageGuests*>(this)->half(track, index);
  }
  int liveIndex(int track) const {
    return live[track].load(std::memory_order_acquire) & 1;
  }
  int idleIndex(int track) const { return liveIndex(track) ^ 1; }
  bool sounding(int track, int slot) const {
    return half(track, liveIndex(track)).slot.load(std::memory_order_acquire) == slot;
  }
  bool ready(int track, int slot) const {
    return slot >= 0 &&
           (sounding(track, slot) ||
            half(track, idleIndex(track)).slot.load(std::memory_order_acquire) == slot);
  }
  // Row boundary (DSP) or control side under the audio guard.
  bool activate(int track, int slot) {
    if (sounding(track, slot)) return true;
    if (!ready(track, slot)) return false;
    live[track].store(static_cast<uint8_t>(idleIndex(track)), std::memory_order_release);
    return true;
  }
  void clear() {
    for (int track = 0; track < kTracks; ++track)
      for (int index = 0; index < 2; ++index)
        half(track, index).slot.store(-1, std::memory_order_release);
  }
};
