#include "arduino_compat.h"
#include <cassert>
#include <cstring>
#include <set>
#include "src/generation/migration/tonal_vocabulary.h"

namespace {
using namespace GroovePuterRhythm;
namespace cells = GenreIdiom::genre_lab::cells;

SynthPattern develop(const SynthPattern& original, uint8_t mode, int press,
                     const GenreIdiom::StepChords* chords = nullptr,
                     StepMask harmony = stepBit(0), int role = 0) {
  GenreIdiom::Request r{};
  r.genreVocabulary = true;
  r.generativeMode = mode;
  r.press = press;
  r.chords = chords;
  r.barOrdinal = role;
  r.realizationDepth = 1 + (press >= 16);
  SynthPattern lead = original;
  tonal_vocabulary::apply(r, harmony, 0, 0, SynthPattern{}, DrumPatternSet{}, lead);
  assert(cells::onsetMask(lead) == cells::onsetMask(original));
  auto unchanged = [&](const GenreIdiom::Request& request) {
    auto spare = original;
    tonal_vocabulary::apply(request, harmony, 0, 0, SynthPattern{}, DrumPatternSet{}, spare);
    assert(std::memcmp(&spare, &original, sizeof spare) == 0);
  };
  auto other = r;
  other.genreVocabulary = false;
  unchanged(other);
  other = r;
  other.barFunction = BarFunction::Break;
  unchanged(other);
  other = r;
  other.takeReply = true;
  other.press = 1;
  unchanged(other);
  other = r;
  other.takeReply = other.draftReroll = true;
  other.barOrdinal = 1;
  unchanged(other);
  int previous = -1;
  for (int i = 0; i < 16; ++i) {
    if (lead.steps[i].note >= 0) {
      if (previous >= 0) assert(std::abs(lead.steps[i].note - previous) <= 12);
      previous = lead.steps[i].note;
    }
    if (lead.steps[i].slide) {
      assert(i && lead.steps[i-1].note == lead.steps[i].note);
    }
    if (mode != 15) assert(lead.steps[i].slide == original.steps[i].slide);
  }
  return lead;
}

void contour() {
  SynthPattern line{};
  for (int i : {0, 4, 6, 8, 12, 14})
    GenreIdiom::detail::place(line, i, i < 6 ? 65 : i < 12 ? 72 : 67, 2, 84, false);
  bool up = false, down = false;
  for (int draw = 0; draw < 32; ++draw) {
    auto out = develop(line, 1, draw);
    assert(out.steps[0].note == 65 && out.steps[14].note == 67);
    // A new harmony inside the gate protects the whole held note.
    auto split = develop(line, 1, draw, nullptr, stepBit(0) | stepBit(5));
    assert(split.steps[4].note == line.steps[4].note);
    for (int i : {4, 6, 8, 12}) {
      up |= out.steps[i].note > line.steps[i].note;
      down |= out.steps[i].note < line.steps[i].note;
    }
  }
  assert(up && down);
}

void riff() {
  SynthPattern line{};
  for (int i : {0, 3, 6, 8, 11, 14})
    GenreIdiom::detail::place(line, i, i == 8 ? 61 : i == 3 ? 63 : 60, 2, 90, false);
  std::set<int> reply;
  for (int draw = 0; draw < 32; ++draw) {
    auto out = develop(line, 2, draw);
    assert(out.steps[8].note == 61 && out.steps[0].note == 60);
    reply.insert(out.steps[11].note);
  }
  assert(reply.size() >= 3);
}

void stabs() {
  GenreIdiom::StepChords chords{};
  chords.valid = true;
  SynthPattern line{};
  for (int i = 0; i < 16; ++i) {
    auto& c = chords.steps[i];
    c.rootPc = i < 8 ? 0 : 5;
    c.thirdPc = i < 8 ? 3 : 9;
    c.fifthPc = i < 8 ? 7 : 0;
    c.chordPcs = (1u << c.rootPc) | (1u << c.thirdPc) | (1u << c.fifthPc);
    if (i % 4 == 0)
      GenreIdiom::detail::place(line, i, 60 + c.rootPc, 2, 84, false);
  }
  bool third = false, fifth = false;
  for (int draw = 0; draw < 32; ++draw) {
    auto out = develop(line, 4, draw, &chords, stepBit(0) | stepBit(8));
    for (int s : {0, 4, 8, 12}) {
      auto& c = chords.steps[s];
      const int pc = out.steps[s].note % 12;
      assert(c.chordPcs & (1u << pc));
      third |= pc == c.thirdPc;
      fifth |= pc == c.fifthPc;
    }
  }
  assert(third && fifth);
}

void arp() {
  SynthPattern line{};
  constexpr int notes[] = {60, 63, 67, 72};
  for (int i = 0; i < 16; ++i) line.steps[i].note = notes[i%4];
  std::set<unsigned> shapes;
  for (int draw = 0; draw < 32; ++draw) {
    auto out = develop(line, 8, draw, nullptr, stepBit(0) | stepBit(6));
    unsigned shape = 0;
    for (int i = 0; i < 16; i += 4) {
      std::set<int> tones;
      for (int j = i; j < i + 4; ++j) {
        tones.insert(out.steps[j].note);
        if (j > i && out.steps[j].note < out.steps[j-1].note) shape |= 1u << j;
        if (i == 4) assert(out.steps[j].note == line.steps[j].note);
      }
      assert(tones == std::set<int>({60, 63, 67, 72}));
    }
    shapes.insert(shape);
  }
  assert(shapes.size() >= 3);
  // An octave turn just before a lower chord may expose a wide leap.
  line.steps[6].note = 72;
  line.steps[7].note = 67;
  for (int i = 8; i < 16; ++i) line.steps[i].note -= 5;
  for (int draw = 0; draw < 32; ++draw) develop(line, 8, draw);
}

void releases() {
  SynthPattern line{};
  for (int s : {0, 5, 10}) GenreIdiom::detail::place(line, s, 65, 4, 72, false);
  std::set<int> endings;
  for (int draw = 0; draw < 32; ++draw) {
    auto out = develop(line, 15, draw);
    int ringing = 0;
    for (int i = 0; i < 16; ++i)
      if (out.steps[i].note >= 0) {
        assert(out.steps[i].note == line.steps[i].note);
        ringing |= 1u << i;
      }
    endings.insert(ringing);
  }
  assert(endings.size() >= 4);
}

}  // namespace

int main() {
  contour();
  riff();
  stabs();
  arp();
  releases();
  for (auto mode : {1, 2, 4, 8, 15}) {
    SynthPattern silence{};
    develop(silence, mode, 5);
    SynthPattern cadence{};
    for (int i : {0, 4, 8, 12}) GenreIdiom::detail::place(cadence, i, 67, 3, 88, false);
    auto end = develop(cadence, mode, 5, nullptr, stepBit(0), 3);
    assert(std::memcmp(&end, &cadence, sizeof end) == 0);
  }
}
