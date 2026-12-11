#include "arduino_compat.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <set>
#include <string>

#include "src/generation/idiom/genre_idiom.h"
#include "src/generation/migration/step_chord_builder.h"

SerialMock Serial;
SDMock SD;

namespace {
bool rendering = false;
}

void* operator new(std::size_t size) {
  if (rendering) std::abort();
  if (void* memory = std::malloc(size)) return memory;
  throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

namespace cells = GenreIdiom::genre_lab::cells;
namespace R = GroovePuterRhythm;

namespace motif = GenreIdiom::genre_lab::motif;
using GenreIdiom::Request;
using DrumWriter = void (*)(const Request&, DrumPatternSet&);

struct Case {
  uint8_t recipe;
  uint8_t mode;
  const motif::Style& style;
  DrumWriter corpusDrums;
};
const Case kCases[] = {
    {40, 15, GenreIdiom::genre_lab::recipe40::kStyle, GenreIdiom::genre_lab::applyRecipe37Drums},
    {41, 6, GenreIdiom::genre_lab::recipe41::kStyle, GenreIdiom::genre_lab::applyRecipe31Drums},
    {42, 11, GenreIdiom::genre_lab::recipe42::kStyle, GenreIdiom::genre_lab::applyRecipe34Drums},
    {43, 1, GenreIdiom::genre_lab::recipe43::kStyle, GenreIdiom::genre_lab::applyRecipe29Drums},
};

Request request(const Case& c) {
  Request r{};
  r.recipe = c.recipe;
  r.generativeMode = c.mode;
  r.phraseBars = 4;
  r.level = 0;
  return r;
}

void generate(const GenreIdiom::Request& r, SynthPattern& bass, SynthPattern& lead,
              DrumPatternSet* drums = nullptr) {
  rendering = true;
  const bool written = GenreIdiom::apply(r, bass, lead, nullptr, drums);
  rendering = false;
  assert(written);
}

void sameDrums(const DrumPatternSet& got, const DrumPatternSet& expected) {
  for (int voice = 0; voice < DrumPatternSet::kVoices; ++voice)
    for (int step = 0; step < 16; ++step) {
      const auto& a = got.voices[voice].steps[step];
      const auto& b = expected.voices[voice].steps[step];
      assert(a.hit == b.hit && a.accent == b.accent && a.velocity == b.velocity);
    }
}

// Onsets and end step of each note, without pitch.
struct Line {
  int count = 0;
  int step[16]{};
  int end[16]{};
  int note[16]{};
};

Line lineOf(const SynthPattern& p) {
  Line line;
  const auto onset = cells::onsetMask(p);
  for (int s = 0; s < 16; ++s) {
    if (p.steps[s].note < 0) continue;
    if (onset >> s & 1u) {
      line.step[line.count] = s;
      line.note[line.count] = p.steps[s].note;
      ++line.count;
    }
    if (line.count) line.end[line.count - 1] = s + 1;
  }
  return line;
}

uint8_t breathOf(const Case& c, const Request& r) {
  return r.liveliness == 0 ? static_cast<uint8_t>(motif::kNoBreath)
      : motif::breathFor(r.liveliness == 2 ? c.style.breathLively : c.style.breath, r.press);
}

int checkLead(const Case& c, const Request& r, const SynthPattern& lead, uint16_t bassMask) {
  const Line line = lineOf(lead);
  assert(line.count > 0);  // a breath never empties a bar
  if (!c.style.leadOverBass) assert(!(bassMask >> line.step[0] & 1u));
  const auto tonic = cells::tonicChord(r);
  const bool guideOnly = r.liveliness == 0;
  int nonChord = 0;
  for (int i = 0; i < line.count; ++i) {
    const int pitch = line.note[i];
    assert(pitch >= c.style.leadRegister.low && pitch <= c.style.leadRegister.high);
    if (i > 0) assert(std::abs(pitch - line.note[i - 1]) <= motif::kMaxLeap);
    const auto& chord = cells::chordAt(r, tonic, line.step[i]);
    if (guideOnly)
      assert(pitch % 12 == (i == 1 ? cells::tonePc(chord, cells::kSeventh, false) : chord.thirdPc));
    if (!(chord.chordPcs >> (pitch % 12) & 1u)) {
      ++nonChord;
      const uint16_t scale = chord.scalePcs ? chord.scalePcs : cells::scaleMask(r);
      assert(scale >> (pitch % 12) & 1u);
    }
    if (r.barOrdinal % 4 == 3 && !guideOnly && i + 1 == line.count)
      assert(pitch % 12 == chord.rootPc || pitch % 12 == chord.thirdPc);
  }
  if (guideOnly) assert(line.count == 2);
  assert(nonChord <= (r.level == 0 || guideOnly ? 0 : 1));
  return nonChord;
}

void phrases(const Case& c) {
  int passing = 0;
  bool breathSeen[4] = {};
  for (uint8_t bars : {4, 8})
    for (uint8_t root = 0; root < 12; ++root)
      for (uint8_t level = 0; level <= 1; ++level)
        for (uint8_t lively = 0; lively <= 2; ++lively)
            for (uint32_t press = 0; press < 72; ++press) {
              auto r = request(c);
              r.rootPitchClass = root;
              r.level = level;
              r.liveliness = lively;
              r.phraseBars = bars;
              r.press = press;
              const uint8_t breath = breathOf(c, r);
              const bool melody = lively == 2;
              const bool loop = c.style.form == motif::Form::Loop;
              breathSeen[breath] = true;
              Line first;
              for (r.barOrdinal = 0; r.barOrdinal < bars; ++r.barOrdinal) {
                SynthPattern bass{}, lead{};
                generate(r, bass, lead);
                const auto bassMask = cells::onsetMask(bass);
                assert(bassMask & 1u);
                assert(!(bassMask & c.style.bassForbidden));
                for (const auto& step : bass.steps)
                  if (step.note >= 0)
                    assert(step.note >= c.style.bassRegister.low &&
                           step.note <= c.style.bassRegister.high && !step.accent);
                passing += checkLead(c, r, lead, bassMask);
                const Line line = lineOf(lead);
                const int bar = r.barOrdinal;
                if (bar == 0) first = line;
                // The phrase comes back in its own rhythm; a short return lacks the last note.
                const bool returns = bar % 4 == 2 || bar == 4 || (loop && bar == 1);
                if (lively != 0 && returns && !(lively == 1 && bar == 1)) {
                  const bool shortened = breath == motif::kShortReturn && bar % 4 == 2;
                  assert(line.count == first.count - (shortened ? 1 : 0));
                  for (int i = 0; i < line.count; ++i) assert(line.step[i] == first.step[i]);
                  if (!loop && level == 0 && bar == 2)
                    assert(line.note[line.count - 1] != first.note[line.count - 1]);
                  if (loop && level == 0 && bar < 4)
                    for (int i = 0; i < line.count; ++i) assert(line.note[i] == first.note[i]);
                }
                if (breath == motif::kShortAnswer && bar == 1 && !loop)
                  assert(line.count == 1 || (!melody && line.count == 2));
                if (breath == motif::kEarlyCadence && bar % 4 == 3)
                  assert(line.end[line.count - 1] <= motif::kCadenceEnd);
                // MIX never squeezes the guide note in front of a phrase.
                if (lively == 1 && line.count > 1 && bar % 4 == 3 &&
                    line.step[0] == c.style.mixedGuide.step)
                  assert(line.step[1] - line.step[0] >= motif::kMinGuideLength ||
                         c.style.cadences[press % c.style.cadenceCount].hits[0].step ==
                             line.step[0]);
                if (lively == 0) {
                  uint16_t expected = 0;
                  for (int i = 0; i < c.style.bass[0].count; ++i)
                    expected |= 1u << c.style.bass[0].notes[i].step;
                  assert(bassMask == expected);
                }
              }
            }
  assert(passing > 0);
  // Eight bars: bar 5 turns the phrase upside down, bar 6 takes another answer.
  int turned = 0, otherAnswer = 0, compared = 0;
  for (uint32_t press = 0; press < 72; ++press) {
    auto r = request(c);
    r.phraseBars = 8;
    r.press = press;
    if (breathOf(c, r) == motif::kShortAnswer) continue;
    Line bars[8];
    for (r.barOrdinal = 0; r.barOrdinal < 8; ++r.barOrdinal) {
      SynthPattern bass{}, lead{};
      generate(r, bass, lead);
      bars[r.barOrdinal] = lineOf(lead);
    }
    const auto same = [](const Line& a, const Line& b, const int (Line::*field)[16]) {
      return a.count == b.count && std::equal(a.*field, a.*field + a.count, b.*field);
    };
    ++compared;
    turned += !same(bars[0], bars[4], &Line::note);
    otherAnswer += !same(bars[1], bars[5], &Line::step);
  }
  assert(turned * 10 >= compared * 9 && otherAnswer == compared);
  for (const uint8_t* deck : {c.style.breath, c.style.breathLively})
    for (int i = 0; i < 4; ++i)
      assert(deck[i] == motif::kAnyBreath ? breathSeen[1] && breathSeen[2] && breathSeen[3]
                                          : breathSeen[deck[i]]);
  std::printf("Recipe %u phrase invariants: PASS (%d passing notes)\n", c.recipe, passing);
}

void variety(const Case& c) {
  auto r = request(c);
  r.barOrdinal = 0;
  unsigned minimum[2] = {8, 8};
  for (r.liveliness = 1; r.liveliness <= 2; ++r.liveliness)
    for (r.rootPitchClass = 0; r.rootPitchClass < 12; ++r.rootPitchClass)
      for (unsigned start = 0; start < 180; ++start) {
        std::set<uint64_t> prints;
        for (r.press = start; r.press < start + 8; ++r.press) {
          SynthPattern bass{}, lead{};
          generate(r, bass, lead);
          const Line line = lineOf(lead);
          uint64_t print = 1;
          for (int i = 0; i < line.count; ++i)
            print = print << 11 | line.step[i] << 7 | line.note[i];
          prints.insert(print);
        }
        assert(prints.size() >= 7);
        minimum[r.liveliness - 1] =
            std::min(minimum[r.liveliness - 1], static_cast<unsigned>(prints.size()));
      }
  // Odd press numbers alone still reach every bass figure and every line of bar 1.
  r = request(c);
  r.barOrdinal = 0;
  std::set<std::string> bassAll, bassOdd, leadAll, leadOdd;
  for (r.press = 0; r.press < 720; ++r.press) {
    SynthPattern bass{}, lead{};
    generate(r, bass, lead);
    const auto text = [](const SynthPattern& pattern) {
      const Line line = lineOf(pattern);
      std::string s;
      for (int i = 0; i < line.count; ++i)
        s += std::to_string(line.step[i]) + ":" + std::to_string(line.note[i]) + " ";
      return s;
    };
    bassAll.insert(text(bass));
    leadAll.insert(text(lead));
    if (r.press % 2 == 0) continue;
    bassOdd.insert(text(bass));
    leadOdd.insert(text(lead));
  }
  assert(bassAll.size() == c.style.bassCount && bassOdd == bassAll && leadOdd == leadAll);
  std::printf("Recipe %u Synth B variety: NORMAL %u/8, LIVELY %u/8 minimum\n", c.recipe,
              minimum[0], minimum[1]);
}

void harmonyAndKeep(const Case& c) {
  GenreIdiom::StepChords chords{};
  chords.valid = true;
  for (int step = 0; step < 16; ++step) {
    R::HarmonicEvent event{};
    event.degree = step / 4;
    event.quality = step < 8 ? R::ChordQuality::Minor7 : R::ChordQuality::Triad;
    chords.steps[step] = R::step_chords::stepChordFromEvent(event, 0, R::kScaleMinor);
  }
  auto r = request(c);
  r.chords = &chords;
  r.hasKeptBass = true;
  r.keptBassMask = 1u << 1;
  bool approach = false;
  for (r.liveliness = 0; r.liveliness <= 2; ++r.liveliness)
    for (r.press = 0; r.press < 60; ++r.press)
      for (r.barOrdinal = 0; r.barOrdinal < 4; ++r.barOrdinal) {
        r.level = r.press % 2;
        SynthPattern bass{}, led{}, lead{};
        DrumPatternSet drums{}, corpus{};
        r.nextRootPc = GenreIdiom::kNoPc;
        generate(r, bass, lead);
        r.nextRootPc = 6;
        r.kickFromKept = r.press % 2;
        generate(r, led, lead, &drums);
        c.corpusDrums(r, corpus);
        sameDrums(drums, corpus);
        checkLead(c, r, lead, r.keptBassMask);
        // Only the approach note knows the next root: F leads into F#; without it, the fifth.
        for (int s = 0; s < 16; ++s) {
          if (bass.steps[s].note == led.steps[s].note) continue;
          approach = true;
          assert(s >= motif::kApproachStep);
          assert(led.steps[s].note % 12 == 5);
          assert(bass.steps[s].note % 12 == chords.steps[14].fifthPc);
        }
      }
  assert(approach);
}

}  // namespace

int main() {
  static_assert(motif::roleFor(0) == motif::Role::Guide && motif::roleFor(1) == motif::Role::Mix &&
                motif::roleFor(2) == motif::Role::Melody, "LIVELY decides what Synth B plays");
  for (const Case& c : kCases) {
    assert(GenreIdiom::writesStepChordSynths(c.mode, c.recipe));
    assert(GenreIdiom::writesMotifSynths(c.mode, c.recipe));
    assert(!GenreIdiom::writesMotifSynths(8, c.recipe));
    phrases(c);
    variety(c);
    harmonyAndKeep(c);
  }
  assert(!GenreIdiom::writesMotifSynths(13, 38) && !GenreIdiom::writesMotifSynths(8, 39));
  std::puts("Genre-lab motif recipes 40..43: PASS");
}
