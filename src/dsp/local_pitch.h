#pragma once

// Limits apply at the oscillator only. Keep the original key as the NoteOff
// identity, even when two keys hit the same limit.
namespace LocalPitch {
constexpr int kLow = 12;  // C0
constexpr int kHigh = 96; // C7

constexpr int oscillator(int note) {
  return note < kLow ? kLow : (note > kHigh ? kHigh : note);
}

// AY runs out of divider bits at ~27 Hz. SN76489 raises a low root by
// octaves until it reaches its first representable tone (see chip_tuning.h).
constexpr int nearestNote(int note, bool ay, bool sn) {
  int sound = oscillator(note);
  if (ay && sound < 21) return 21;
  while (sn && sound < 45) sound += 12;
  return sound;
}
} // namespace LocalPitch
