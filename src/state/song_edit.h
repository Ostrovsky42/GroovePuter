#pragma once

#include <algorithm>

#include "../../scenes.h"

namespace GroovePuterUndo {
namespace SongEdit {

inline int trackIndex(SongTrack track) {
  switch (track) {
    case SongTrack::SynthA: return 0;
    case SongTrack::SynthB: return 1;
    case SongTrack::Drums: return 2;
    case SongTrack::Voice: return 3;
  }
  return -1;
}

inline int patternAt(const Song& song, int row, SongTrack track) {
  const int ti = trackIndex(track);
  if (row < 0 || row >= Song::kMaxPositions || ti < 0 ||
      ti >= SongPosition::kTrackCount) {
    return -1;
  }
  return song.positions[row].patterns[ti];
}

inline void setPattern(Song& song, int row, SongTrack track, int pattern) {
  const int ti = trackIndex(track);
  if (row < 0 || row >= Song::kMaxPositions || ti < 0 ||
      ti >= SongPosition::kTrackCount) {
    return;
  }
  if (pattern < 0) {
    song.positions[row].patterns[ti] = -1;
    if (ti < 2) song.setStepsOverride(ti, row, false);
    return;
  }
  const int16_t next = static_cast<int16_t>(clampSongPatternIndex(pattern));
  // A new slot in a cell starts following its own type again.
  if (ti < 2 && song.positions[row].patterns[ti] != next) {
    song.setStepsOverride(ti, row, false);
  }
  song.positions[row].patterns[ti] = next;
  if (row >= song.length) song.length = row + 1;
  if (song.length > Song::kMaxPositions) song.length = Song::kMaxPositions;
}

inline bool stepsOverrideAt(const Song& song, int row, SongTrack track) {
  const int ti = trackIndex(track);
  return ti >= 0 && ti < 2 && song.stepsOverrideAt(ti, row);
}

inline void setStepsOverride(Song& song, int row, SongTrack track, bool on) {
  const int ti = trackIndex(track);
  if (ti >= 0 && ti < 2) song.setStepsOverride(ti, row, on);
}

inline void clearPattern(Song& song, int row, SongTrack track) {
  setPattern(song, row, track, -1);
}

// The grid uses zero-based references and -1 for an empty cell. DX is a
// project-wide bank stored separately from the four legacy pattern tracks.
struct Lane {
  SongTrack track;
  bool dx;
};

inline int patternAt(const Song& song, int row, Lane lane) {
  if (!lane.dx) return patternAt(song, row, lane.track);
  if (row < 0 || row >= Song::kMaxPositions || row >= song.length) return -1;
  const int ref = song.positions[row].dx;
  return ref <= kPatternsPerPage ? ref - 1 : -1;
}

inline void setPattern(Song& song, int row, Lane lane, int pattern) {
  if (!lane.dx) return setPattern(song, row, lane.track, pattern);
  if (row < 0 || row >= Song::kMaxPositions) return;
  // Map a page-specific assignment or pasted address to the same bank/slot.
  song.positions[row].dx = pattern < 0 ? 0 : 1 + pattern % kPatternsPerPage;
  if (pattern >= 0 && row >= song.length) song.length = row + 1;
}

inline void clearPattern(Song& song, int row, Lane lane) {
  setPattern(song, row, lane, -1);
}

inline int flipBankReference(int pattern) {
  if (pattern < 0) return pattern;
  const int bank = songPatternBank(pattern);
  const int slot = songPatternIndexInBank(pattern);
  const int page = songPatternPage(pattern);
  if (bank < 0 || bank >= kBankCount || slot < 0 ||
      slot >= Bank<SynthPattern>::kPatterns || page < 0 || page >= kMaxPages) {
    return pattern;
  }
  return songPatternFromPageBankIndex(page, bank == 0 ? 1 : 0, slot);
}

inline void insertRow(Song& song, int position) {
  if (position < 0) position = 0;
  if (position >= Song::kMaxPositions) return;
  const int len = song.length < 1 ? 1 :
      (song.length > Song::kMaxPositions ? Song::kMaxPositions : song.length);
  const int lastRow = std::min(len, Song::kMaxPositions - 1);
  for (int row = lastRow; row > position; --row) {
    song.positions[row] = song.positions[row - 1];
  }
  song.positions[position] = SongPosition{};
  song.insertOverrideRow(position);
  if (len < Song::kMaxPositions) song.length = len + 1;
}

inline void deleteRow(Song& song, int position) {
  if (position < 0) return;
  const int len = song.length < 1 ? 1 :
      (song.length > Song::kMaxPositions ? Song::kMaxPositions : song.length);
  if (position >= len) return;
  for (int row = position; row < len - 1; ++row) {
    song.positions[row] = song.positions[row + 1];
  }
  const int last = len - 1;
  song.positions[last] = SongPosition{};
  song.deleteOverrideRow(position);
  if (len > 1) song.length = len - 1;
}

inline void reset(Song& song) {
  song = Song{};
}

}  // namespace SongEdit
}  // namespace GroovePuterUndo
