#pragma once
#ifndef GROOVEPUTER_SRC_STATE_ENERGY_CURVE_H
#define GROOVEPUTER_SRC_STATE_ENERGY_CURVE_H

#include <cstdint>

#include "song_edit.h"

// SONG -> FORM: an energy curve builds ordinary Song rows from material that
// already exists (docs/superpowers/plans/2026-10-08-0918-energy-curve.md).
//
// The curve is parameters for building rows, not a second player: once applied
// the sound is whatever the rows say, and later GRID edits are never redone by
// the curve. An empty Song cell silences that track for the bar, so voices
// entering and leaving need no new data model and no new slots.
//
// Source = a block of 1..8 existing rows (a TAKE); each section repeats it
// from its first row, so every section starts on the phrase start.
//
// Energy (first slice, all from the source rows only):
//   0  silence
//   1  drums only
//   2  drums + bass (Synth A)
//   3  drums + bass + lead (Synth B) with space: the lead rests on the third
//      bar of every four (A A' _ B, the call/response shape)
//   4  everything (lead every bar, plus the Voice and DX lanes)
//   5  A+B: bass and lead, no drums (H3)
//   6  DR+B: drums and lead, no bass (H3)
// The FORM view orders the seven levels by rank (energyRank): SILENCE, DR, DR+A,
// DR+B, A+B, +B SPACE, FULL. Codes 0..4 keep their meaning.
namespace EnergyCurve {

constexpr uint8_t kMaxSections = 8;
constexpr uint8_t kMaxEnergy = 6;
constexpr uint8_t kEnergyLevels = 7;
constexpr uint8_t kMaxSourceRows = 8;

// Rank of an energy code in the Up/Down order (0 = silence, 6 = full).
inline uint8_t energyRank(uint8_t energy) {
  static constexpr uint8_t kOrder[kEnergyLevels] = {0, 1, 2, 6, 5, 3, 4};
  for (uint8_t i = 0; i < kEnergyLevels; ++i) {
    if (kOrder[i] == energy) return i;
  }
  return 0;
}

inline uint8_t energyAtRank(uint8_t rank) {
  static constexpr uint8_t kOrder[kEnergyLevels] = {0, 1, 2, 6, 5, 3, 4};
  return rank < kEnergyLevels ? kOrder[rank] : 0;
}

struct Section {
  uint8_t bars = 4;    // 4 or 8
  uint8_t energy = 2;  // 0..kMaxEnergy
};

struct Curve {
  Section sections[kMaxSections]{};
  uint8_t count = 0;
};

inline bool validCurve(const Curve& curve) {
  if (curve.count > kMaxSections) return false;
  for (uint8_t i = 0; i < curve.count; ++i) {
    const Section& section = curve.sections[i];
    if ((section.bars != 4 && section.bars != 8) ||
        section.energy > kMaxEnergy) {
      return false;
    }
  }
  return true;
}

// Transient FORM starting points. These names describe musical functions;
// materialization still produces ordinary, unlabeled Song rows.
enum class Preset : uint8_t {
  Build = 0, Drop, Wave, Intro, Main, Development, Break, Outro, Count
};

inline const char* presetName(Preset preset) {
  switch (preset) {
    case Preset::Build: return "BUILD";
    case Preset::Drop: return "DROP";
    case Preset::Wave: return "WAVE";
    case Preset::Intro: return "INTRO";
    case Preset::Main: return "MAIN";
    case Preset::Development: return "DEVELOPMENT";
    case Preset::Break: return "BREAK";
    case Preset::Outro: return "OUTRO";
    case Preset::Count: break;
    default: return "?";
  }
  return "?";
}

inline Curve presetCurve(Preset preset) {
  static constexpr uint8_t kBuild[] = {1, 2, 3, 4, 4};
  static constexpr uint8_t kDrop[] = {2, 3, 4, 1, 4};
  static constexpr uint8_t kWave[] = {2, 4, 2, 4};
  static constexpr uint8_t kIntro[] = {1, 2, 3};
  static constexpr uint8_t kMain[] = {4, 4};
  static constexpr uint8_t kDevelopment[] = {2, 6, 5, 4};
  static constexpr uint8_t kBreak[] = {4, 5, 0, 2};
  static constexpr uint8_t kOutro[] = {4, 3, 2, 1};
  const uint8_t* levels = kWave;
  uint8_t count = sizeof(kWave);
  uint8_t bars = 4;
  switch (preset) {
    case Preset::Build: levels = kBuild; count = sizeof(kBuild); break;
    case Preset::Drop: levels = kDrop; count = sizeof(kDrop); break;
    case Preset::Wave: break;
    case Preset::Intro: levels = kIntro; count = sizeof(kIntro); break;
    case Preset::Main: levels = kMain; count = sizeof(kMain); bars = 8; break;
    case Preset::Development:
      levels = kDevelopment; count = sizeof(kDevelopment); break;
    case Preset::Break: levels = kBreak; count = sizeof(kBreak); break;
    case Preset::Outro: levels = kOutro; count = sizeof(kOutro); break;
    case Preset::Count: break;
  }
  Curve curve{};
  for (uint8_t i = 0; i < count; ++i) curve.sections[i] = Section{bars, levels[i]};
  curve.count = count;
  return curve;
}

// H5: the form of each genre, as (energy, bars) segments. Six forms of 32 bars.
// Other genres keep the WAVE preset (16 bars).
struct Segment {
  uint8_t energy;
  uint8_t bars;
};

inline Curve curveFromSegments(const Segment* segments, uint8_t count) {
  Curve curve{};
  for (uint8_t i = 0; i < count && i < kMaxSections; ++i) {
    curve.sections[i] = Section{segments[i].bars, segments[i].energy};
  }
  curve.count = count < kMaxSections ? count : kMaxSections;
  return curve;
}

// Generative modes: Acid 0, Reggae (Dub) 5, TripHop 6, House 9, Techno 10, UK garage 13.
inline Curve genreCurve(uint8_t mode) {
  static constexpr Segment kHouse[] = {{1, 4}, {2, 4}, {3, 4}, {4, 8}, {5, 4}, {4, 8}};
  static constexpr Segment kUkg[] = {{6, 4}, {3, 4}, {4, 8}, {5, 4}, {2, 4}, {4, 8}};
  static constexpr Segment kTechno[] = {{1, 4}, {6, 4}, {2, 4}, {4, 8}, {6, 4}, {4, 8}};
  static constexpr Segment kAcid[] = {{1, 4}, {2, 8}, {4, 8}, {5, 4}, {4, 8}};
  static constexpr Segment kDub[] = {{2, 8}, {6, 4}, {4, 8}, {1, 4}, {4, 8}};
  static constexpr Segment kTripHop[] = {{5, 4}, {2, 4}, {3, 8}, {4, 8}, {5, 4}, {3, 4}};
  switch (mode) {
    case 0: return curveFromSegments(kAcid, sizeof(kAcid) / sizeof(kAcid[0]));
    case 5: return curveFromSegments(kDub, sizeof(kDub) / sizeof(kDub[0]));
    case 6: return curveFromSegments(kTripHop, sizeof(kTripHop) / sizeof(kTripHop[0]));
    case 9: return curveFromSegments(kHouse, sizeof(kHouse) / sizeof(kHouse[0]));
    case 10: return curveFromSegments(kTechno, sizeof(kTechno) / sizeof(kTechno[0]));
    case 13: return curveFromSegments(kUkg, sizeof(kUkg) / sizeof(kUkg[0]));
    default: return presetCurve(Preset::Wave);
  }
}

inline uint16_t totalBars(const Curve& curve) {
  uint16_t bars = 0;
  for (uint8_t i = 0; i < curve.count && i < kMaxSections; ++i) bars += curve.sections[i].bars;
  return bars;
}

struct Voices {
  bool drums = false;
  bool bass = false;
  bool lead = false;
  bool voice = false;
};

inline Voices voicesFor(uint8_t energy, uint16_t barInSection) {
  Voices v{};
  switch (energy) {
    case 1: v.drums = true; break;
    case 2: v.drums = v.bass = true; break;
    case 3: v.drums = v.bass = true; v.lead = (barInSection % 4u) != 2u; break;  // A A' _ B
    case 4: v.drums = v.bass = v.lead = v.voice = true; break;
    case 5: v.bass = v.lead = true; break;  // A+B: no drums
    case 6: v.drums = v.lead = true; break;  // DR+B: no bass
    default: break;
  }
  return v;
}

enum class Status : uint8_t {
  Ok = 0,
  NoSections,
  NoSource,  // the source rows hold no material at all
  NoRoom,    // the Song cannot hold the extra rows
  BadRange,
};

inline const char* statusText(Status status) {
  switch (status) {
    case Status::Ok: return "OK";
    case Status::NoSections: return "ADD A SECTION";
    case Status::NoSource: return "PICK ROWS WITH MATERIAL";
    case Status::NoRoom: return "SONG FULL";
    case Status::BadRange:
    default: return "FORM FAILED";
  }
}

// FORM counts Song rows. The transport's cycle length determines the number
// of musical bars in each row; it does not change the pattern references.
inline Status insertionStatus(const Song& song, const Curve& curve, int sourceFirst,
                              int sourceCount, int insertAt) {
  if (curve.count == 0) return Status::NoSections;
  if (!validCurve(curve)) return Status::BadRange;
  const int length = song.length < 1 ? 1 : song.length;
  if (length > Song::kMaxPositions || sourceCount < 1 || sourceCount > kMaxSourceRows ||
      sourceFirst < 0 || sourceFirst > length - sourceCount ||
      insertAt < 0 || insertAt > length) {
    return Status::BadRange;
  }
  bool any = false;
  for (int i = 0; i < sourceCount && !any; ++i) {
    if (song.positions[sourceFirst + i].dx) any = true;
    for (int pattern : song.positions[sourceFirst + i].patterns)
      if (pattern >= 0) any = true;
  }
  if (!any) return Status::NoSource;
  return length + totalBars(curve) > Song::kMaxPositions ? Status::NoRoom : Status::Ok;
}

struct PlannedRow {
  SongPosition position;
  int sourceIndex;
};

// Both the display and G use this projection of one validated source row.
// A long TAKE continues across short sections. Shorter ones restart each time.
inline PlannedRow planRow(const Curve& curve, int sectionIndex, int rowInSection,
                          int offset, const SongPosition* source, int sourceCount) {
  using GroovePuterUndo::SongEdit::trackIndex;
  const Section& section = curve.sections[sectionIndex];
  const int index = (sourceCount > section.bars ? offset : rowInSection) % sourceCount;
  const SongPosition& from = source[index];
  Voices voices = voicesFor(section.energy, rowInSection);
  if (rowInSection + 1 == section.bars && sectionIndex + 1 < curve.count) {
    const auto next = curve.sections[sectionIndex + 1].energy;
    const int change = energyRank(next) - energyRank(section.energy);
    // Pick up an available lead into a rise, or let the bass rest before a drop.
    if (change > 0 && voicesFor(next, 0).lead) voices.lead = true;
    if (change < 0 && voices.drums) voices.bass = false;
  }
  PlannedRow result{{}, index};
  auto copy = [&](SongTrack track, bool enabled) {
    const int t = trackIndex(track);
    if (enabled) result.position.patterns[t] = clampSongPatternIndex(from.patterns[t]);
  };
  copy(SongTrack::Drums, voices.drums);
  copy(SongTrack::SynthA, voices.bass);
  copy(SongTrack::SynthB, voices.lead);
  copy(SongTrack::Voice, voices.voice);
  if (voices.voice) result.position.dx = from.dx;
  return result;
}

// Check before modifying the Song. Snapshot only the small source block as
// insertAt may fall inside or before it.
inline Status apply(Song& song, const Curve& curve, int sourceFirst, int sourceCount,
                    int insertAt) {
  using namespace GroovePuterUndo::SongEdit;
  const Status status = insertionStatus(song, curve, sourceFirst, sourceCount, insertAt);
  if (status != Status::Ok) return status;
  SongPosition source[kMaxSourceRows]{};
  bool sourceStepsOverride[kMaxSourceRows][2]{};
  for (int i = 0; i < sourceCount; ++i) {
    source[i] = song.positions[sourceFirst + i];
    for (int voice = 0; voice < 2; ++voice)
      sourceStepsOverride[i][voice] = song.stepsOverrideAt(voice, sourceFirst + i);
  }

  int offset = 0;
  for (int s = 0; s < curve.count; ++s) {
    for (int r = 0; r < curve.sections[s].bars; ++r, ++offset) {
      const auto planned = planRow(curve, s, r, offset, source, sourceCount);
      const int row = insertAt + offset;
      insertRow(song, row);
      song.positions[row] = planned.position;
      for (int voice = 0; voice < 2; ++voice) {
        if (planned.position.patterns[voice] >= 0)
          song.setStepsOverride(voice, row, sourceStepsOverride[planned.sourceIndex][voice]);
      }
    }
  }
  return Status::Ok;
}

}  // namespace EnergyCurve

#endif  // GROOVEPUTER_SRC_STATE_ENERGY_CURVE_H
