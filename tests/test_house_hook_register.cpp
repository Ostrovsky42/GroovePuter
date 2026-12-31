#include "arduino_compat.h"
#include "src/dsp/miniacid_engine.h"
#include "src/generation/idiom/genre_idiom.h"
#include "src/generation/idiom/paired_groove_register.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GenreIdiom;
using paired_register::Result;
using paired_register::voice;
namespace cells = GenreIdiom::genre_lab::cells;

SynthPattern line(std::initializer_list<int> pitches) {
  SynthPattern p{};
  unsigned step = 0;
  for (int pitch : pitches) {
    GenreIdiom::detail::place(p, step, pitch, 2, 80 + step, step == 0);
    step += 4;
  }
  return p;
}

void checkSameEvents(const SynthPattern& before, const SynthPattern& after) {
  auto restored = after;
  for (int s = 0; s < 16; ++s) {
    const int pitch = after.steps[s].note;
    if (pitch >= 0) {
      assert(before.steps[s].note >= 0 && (pitch - before.steps[s].note) % 12 == 0);
      assert(pitch >= 53 && pitch <= 79);
      if (after.steps[s].slide) assert(s && pitch == after.steps[s - 1].note);
      restored.steps[s].note = before.steps[s].note;
    }
  }
  assert(!std::memcmp(&restored, &before, sizeof before));
}

void checkBoundaries() {
  static_assert(MiniAcid::legacyLeadRegisterNote(71) == 71 && MiniAcid::legacyLeadRegisterNote(72) == 60);
  auto piano = line({67, 72, 71});
  const auto source = piano;
  assert(voice(piano) == Result::Revoiced);
  assert(piano.steps[0].note == 55 && piano.steps[4].note == 60 && piano.steps[8].note == 59);
  checkSameEvents(source, piano);
  assert(voice(piano) == Result::Unchanged);

  auto boundary = line({71, 72});
  assert(voice(boundary) == Result::Revoiced);
  assert(boundary.steps[0].note == 59 && boundary.steps[4].note == 60);
  auto noEdge = line({68, 71});
  assert(voice(noEdge) == Result::Unchanged);
  assert(voice(noEdge, 0) == Result::Revoiced);
  assert(noEdge.steps[0].note == 56 && noEdge.steps[4].note == 59);
  auto high = line({77, 78, 79});
  assert(voice(high) == Result::Revoiced);
  assert(high.steps[0].note == 65 && high.steps[4].note == 66 && high.steps[8].note == 67);
  auto repeated = line({72, 72, 72});
  assert(voice(repeated) == Result::Revoiced);
  assert(repeated.steps[0].note == 60 && repeated.steps[4].note == 60);
  auto octave = line({60, 72, 60});
  const auto old = octave;
  assert(voice(octave) == Result::Fallback);
  assert(!std::memcmp(&octave, &old, sizeof old));
  auto folded = line({60, 74, 73});
  assert(voice(folded) == Result::Revoiced);
  assert(folded.steps[0].note == 60 && folded.steps[4].note == 62 && folded.steps[8].note == 61);
  auto blocked = line({64, 72, 69});
  const auto copy = blocked;
  assert(voice(blocked) == Result::Fallback);
  assert(!std::memcmp(&blocked, &copy, sizeof copy));
  auto pair = line({67, 71});
  assert(voice(pair, kNoPc, false, 72) == Result::Revoiced);
  assert(pair.steps[0].note == piano.steps[0].note && pair.steps[4].note == piano.steps[8].note);
  auto blockedPair = line({64, 69});
  assert(voice(blockedPair, kNoPc, false, 72) == Result::Fallback);
  assert(blockedPair.steps[0].note == 64 && blockedPair.steps[4].note == 69);
  auto empty = line({});
  assert(voice(empty) == Result::Unchanged);
}

void checkWide() {
  // A Club Groove phrase from the audit. Only the middle octave may turn.
  auto club = line({65, 67, 62});
  const auto source = club;
  assert(voice(club) == Result::Unchanged);
  assert(voice(club, kNoPc, true) == Result::Wide);
  checkSameEvents(source, club);
  assert(club.steps[0].note == 65 && club.steps[4].note == 55 && club.steps[8].note == 62);
  for (auto p : {line({65, 67}), line({65, 67, 71}), line({65, 67, 62, 66})}) {
    const auto old = p;
    assert(voice(p, kNoPc, true) == Result::Unchanged);
    assert(!std::memcmp(&p, &old, sizeof p));
  }
}

void allKeys() {
  using namespace GroovePuterRhythm;
  int total = 0, changed = 0, fallbacks = 0, before = 0, after = 0, wide = 0;
  for (int key = 0; key < 12; ++key) for (auto scale : {kScaleMajor, kScaleMinor, kScaleDorian})
  for (int recipe : {0, 22}) for (int depth : {1, 2}) for (int harmony : {0, 1, 2}) {
    Request r{};
    r.generativeMode = 9;
    r.recipe = recipe;
    r.rootPitchClass = key;
    r.scale = scale;
    r.realizationDepth = depth;
    StepChords chords{};
    chords.valid = true;
    for (int s = 0; s < 16; ++s) {
      auto local = r;
      if (harmony && s >= 8) local.rootPitchClass = (key + 7) % 12;
      auto& c = chords.steps[s];
      c = cells::tonicChord(local);
      if (harmony == 2) c.chordPcs = 1u << c.rootPc;
    }
    r.chords = &chords;
    for (r.press = 0; r.press < 26; ++r.press) {
      const auto idea = chooseGrooveIdea(r);
      const auto bar = grooveBar(idea, kNoBarOrdinal, 1, depth, r.liveliness);
      SynthPattern raw{};
      groove_detail::writeHook(r, idea, bar, bar.answer, 0, 0, raw);
      auto result = raw;
      const auto status = voice(result, key);
      auto again = raw;
      assert(voice(again, key) == status && !std::memcmp(&result, &again, sizeof again));
      assert(status != Result::Wide);
      checkSameEvents(raw, result);
      ++total;
      changed += status == Result::Revoiced;
      fallbacks += status == Result::Fallback;
      if (status == Result::Fallback) assert(!std::memcmp(&result, &raw, sizeof raw));
      int last = -1;
      for (int i = 0; i < 16; ++i) {
        const int n = result.steps[i].note;
        if (n < 0) continue;
        assert(chords.steps[i].chordPcs & (1u << (n % 12)));
        if (last >= 0) {
          const auto mismatch = [&](const SynthPattern& p) {
            const int a = p.steps[i].note, b = p.steps[last].note;
            return a - b != MiniAcid::legacyLeadRegisterNote(a) - MiniAcid::legacyLeadRegisterNote(b);
          };
          before += mismatch(raw);
          after += mismatch(result);
          if (status != Result::Fallback) {
            const int original = raw.steps[i].note - raw.steps[last].note;
            const int interval = n - result.steps[last].note;
            assert((original > 0) == (interval > 0) && (original < 0) == (interval < 0));
            assert(std::abs(interval) <= 9 && !mismatch(result));
          }
        }
        last = i;
      }
      if (depth == 2) {
        auto trial = raw;
        if (voice(trial, key, true) == Result::Wide) {
          checkSameEvents(raw, trial);
          ++wide;
        }
      }
    }
  }
  assert(changed && fallbacks && after < before && wide);
  std::printf("House register: %d lines, %d revoiced, %d fallback, %d -> %d folded intervals, %d optional wide\n",
              total, changed, fallbacks, before, after, wide);
}
}  // namespace

int main() {
  checkBoundaries();
  checkWide();
  allKeys();
}
