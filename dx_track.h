#pragma once
#include <cstdint>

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
