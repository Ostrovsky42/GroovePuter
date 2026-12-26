// Host-only checks for the GENRE upper part. Measure the music, not a
// particular order of draws or an exact sequence of sixteenth-note masks.
#include "arduino_compat.h"
#include "src/generation/migration/backbeat_vocabulary.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <set>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterRhythm;
namespace cells = GenreIdiom::genre_lab::cells;

void check(int mode, int recipe, int depth) {
  GenreIdiom::Request r{};
  r.genreVocabulary = true;
  r.generativeMode = mode;
  r.recipe = recipe;
  r.realizationDepth = depth;
  GenreIdiom::StepChords chords{};
  chords.valid = true;
  for (int s = 0; s < 16; ++s) {
    GenreIdiom::Request key{};
    key.rootPitchClass = s < 8 ? 2 : 7;
    chords.steps[s] = cells::tonicChord(key);
  }
  r.chords = &chords;

  SynthPattern a{}, source{};
  GenreIdiom::detail::place(a, 0, 38, 2, 99, true);
  GenreIdiom::detail::place(a, 8, 43, 2, 87, false);
  DrumPatternSet kit{};
  kit.voices[0].steps[12].hit = true;
  for (int s : {2, 7, 14})
    GenreIdiom::detail::place(source, s, s < 8 ? 62 : 67, 1, s == 7 ? 60 : 90, false);
  const auto original = cells::onsetMask(source);
  constexpr uint16_t rest = 1u << 11;
  auto render = [&](SynthPattern line) {
    backbeat_vocabulary::apply(r, stepBit(0) | stepBit(8), rest,
                               r.takeReply ? 0x0303u : cells::onsetMask(a), a, kit, line);
    return line;
  };
  auto unchanged = [&](const SynthPattern& line) {
    auto result = render(line);
    assert(!std::memcmp(&line, &result, sizeof line));
  };
  std::set<uint16_t> rhythms;
  std::set<int> intervals;
  int shorter = 0, sustained = 0, echoes = 0, pairs = 0, replies = 0;
  for (unsigned i = 0; i < 32; ++i) {
    r.press = i;
    const auto line = render(source);
    const auto repeat = render(source);
    assert(!std::memcmp(&line, &repeat, sizeof line));
    const auto hits = cells::onsetMask(line);
    assert(hits);
    rhythms.insert(hits);
    shorter += __builtin_popcount(hits) < __builtin_popcount(original);
    pairs += (hits & (hits >> 1)) != 0;
    int previous = -1;
    for (int s = 0; s < 16; ++s) {
      const auto& note = line.steps[s];
      if (note.note < 0) continue;
      assert(!((rest | 0x0303u | 0x1000u) & (1u << s)));
      assert(chords.steps[s].chordPcs & (1u << (note.note % 12)));
      if (note.slide) {
        assert(s && s != 8 && line.steps[s-1].note == note.note && !note.accent);
        ++sustained;
      } else {
        if (previous >= 0) intervals.insert(note.note - previous);
        if (!(original & (1u << s)) && note.velocity < 90) ++echoes;
        previous = note.note;
      }
    }
    if (mode == 5) assert(hits & original & 0x4444u);
    unchanged(SynthPattern{});
    r.genreVocabulary = false;
    unchanged(source);
    r.genreVocabulary = true;
    r.realizationDepth = 0;
    unchanged(source);
    r.realizationDepth = depth;
    for (auto density : {0, 2}) {
      r.liveliness = density;
      unchanged(source);
    }
    r.liveliness = 1;
    r.barFunction = BarFunction::Break;
    unchanged(source);
    r.barFunction = BarFunction::Statement;
    r.takeReply = true;
    r.barOrdinal = 3;
    unchanged(source);
    r.barOrdinal = 0;
    if (mode != 10 || depth == 2 || i == 1) unchanged(source);
    r.draftReroll = true;
    const auto reply = render(source);
    replies += std::memcmp(&reply, &source, sizeof source) != 0;
    for (int s : {0, 1, 8, 9, 12}) assert(reply.steps[s].note < 0);
    r.draftReroll = false;
    r.barOrdinal = GenreIdiom::kNoBarOrdinal;
    r.takeReply = false;
    if (mode != 10) {
      auto held = source;
      held.steps[3] = held.steps[2];
      held.steps[3].slide = true;
      unchanged(held);
    }
  }
  assert(rhythms.size() >= 3 && intervals.size() >= 3 && sustained);
  assert((replies > 0) == (mode == 10));
  if (mode == 5) assert(shorter && echoes);
  if (mode == 6) assert(pairs && shorter);
}
}  // namespace

int main() {
  for (int depth : {1, 2}) {
    for (int recipe : {0, 5, 10, 11, 30}) check(5, recipe, depth);
    for (int recipe : {0, 31}) check(6, recipe, depth);
    for (int recipe : {0, 23}) check(10, recipe, depth);
  }
  std::puts("GENRE skank, cut and ostinato vocabulary passed");
}
