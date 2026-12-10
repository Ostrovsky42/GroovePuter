// Genre-lab Chip recipe 39 ("Corpus+"): Corpus 33 drums, then bass and Synth B from the cell
// tables of genre_lab_recipe39_synths.h. Checks the table invariants (registers, the bass on the
// root of the chord on the downbeat and under every new chord root, every note a function of the
// step's chord, the bass cell allowed for the kick family of the bar), determinism, the drums of
// Corpus 33 for the same press, DRUMS: KEEP, the canonical P1 / CALM cells, reachability of every
// cell and that consecutive presses give different takes.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <utility>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace t = GenreIdiom::genre_lab::recipe39;
constexpr uint8_t kMode = 8;
constexpr uint8_t kCorpus = 33;
constexpr uint8_t kCorpusPlus = 39;
int failures = 0;

void check(bool ok, const char* what) {
  if (!ok && failures < 20) std::printf("FAIL: %s\n", what);
  if (!ok) ++failures;
}

GenreIdiom::Request request(uint8_t recipe, uint32_t press, uint32_t deckSeed, uint8_t bar,
                            uint8_t phraseBars, uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kMode;
  r.recipe = recipe;
  r.level = level;
  r.barOrdinal = bar;
  r.liveliness = liveliness;
  r.phraseBars = phraseBars;
  r.salt = deckSeed * 131u + press * 977u;
  r.press = press;
  r.deckSeed = deckSeed;
  return r;
}

uint16_t kickOf(const DrumPatternSet& d) { return GenreIdiom::genre_lab::cells::kickMaskOf(d); }
// A take as text: note, slide and accent of every step (two takes differ when any of it does).
std::string notesOf(const SynthPattern& p) {
  std::string out;
  for (const SynthStep& st : p.steps) {
    out += static_cast<char>(st.note);
    out += static_cast<char>(st.slide * 2 + st.accent);
  }
  return out;
}

uint16_t onsets(const SynthPattern& p) { return GenreIdiom::genre_lab::cells::onsetMask(p); }

bool sameSynth(const SynthPattern& a, const SynthPattern& b) {
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    const auto& x = a.steps[s];
    const auto& y = b.steps[s];
    if (x.note != y.note || x.velocity != y.velocity || x.slide != y.slide || x.accent != y.accent)
      return false;
  }
  return true;
}

bool sameDrums(const DrumPatternSet& a, const DrumPatternSet& b) {
  for (int v = 0; v < DrumPatternSet::kVoices; ++v)
    for (int s = 0; s < 16; ++s) {
      const DrumStep& x = a.voices[v].steps[s];
      const DrumStep& y = b.voices[v].steps[s];
      if (x.hit != y.hit || x.velocity != y.velocity || x.accent != y.accent) return false;
    }
  return true;
}

GenreIdiom::StepChord chord(uint8_t root, uint8_t third, uint8_t seventh) {
  GenreIdiom::StepChord c{};
  c.rootPc = root;
  c.thirdPc = static_cast<uint8_t>((root + third) % 12);
  c.fifthPc = static_cast<uint8_t>((root + 7) % 12);
  c.seventhPc = seventh == 0xFF ? GenreIdiom::kNoPc : static_cast<uint8_t>((root + seventh) % 12);
  c.fourthPc = static_cast<uint8_t>((root + 5) % 12);
  c.ninthPc = static_cast<uint8_t>((root + 2) % 12);
  c.chordPcs = static_cast<uint16_t>((1u << c.rootPc) | (1u << c.thirdPc) | (1u << c.fifthPc));
  return c;
}

// None (the key's tonic); A minor 7 throughout; C minor -> A flat major at UI 9; and a chord on
// every beat (C, E flat, F, G) to stress the root rule.
GenreIdiom::StepChords harmony(int which) {
  GenreIdiom::StepChords h{};
  h.valid = true;
  for (int s = 0; s < 16; ++s) {
    if (which == 1) h.steps[s] = chord(9, 3, 10);
    else if (which == 2) h.steps[s] = s >= 8 ? chord(8, 4, 0xFF) : chord(0, 3, 10);
    else {
      static constexpr uint8_t kRoots[4] = {0, 3, 5, 7};
      h.steps[s] = chord(kRoots[s / 4], s / 4 == 1 ? 4 : 3, 0xFF);
    }
  }
  return h;
}

bool functionOf(const GenreIdiom::StepChord& c, int pc) {
  for (uint8_t f : {c.rootPc, c.thirdPc, c.fourthPc, c.fifthPc, c.seventhPc, c.ninthPc})
    if (f != GenreIdiom::kNoPc && f == pc) return true;
  return false;
}

// The bass cells each kick family allows (onset shapes of the cells at bar 0).
bool bassAllowedFor(uint16_t bassOnsets, uint8_t family) {
  for (const auto& cell : t::kBassCells) {
    if (!(cell.familyMask >> family & 1u)) continue;
    uint16_t shape = 0;
    for (uint8_t k = 0; k < cell.counts[0]; ++k)
      shape = static_cast<uint16_t>(shape | (1u << cell.notes[0][k].step));
    if (shape == bassOnsets) return true;
  }
  return false;
}

constexpr uint32_t kSeeds[] = {0u, 1u, 7u, 0xFFFFu};
constexpr uint8_t kBars[] = {GenreIdiom::kNoBarOrdinal, 0, 1, 2, 3};

void invariantsOverTheMatrix() {
  long cases = 0;
  const GenreIdiom::StepChords harmonies[3] = {harmony(1), harmony(2), harmony(3)};
  for (uint32_t press = 0; press < 48; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t live = 0; live < 3; ++live)
          for (uint8_t level = 0; level < 3; ++level)
            for (int h = -1; h < 3; ++h) {
              auto r = request(kCorpusPlus, press, seed, bar, 4, live, level);
              if (h >= 0) r.chords = &harmonies[h];
              GenreIdiom::StepChords fallback{};
              fallback.valid = true;
              for (auto& s : fallback.steps) s = GenreIdiom::genre_lab::cells::tonicChord(r);
              const GenreIdiom::StepChords& used = h >= 0 ? harmonies[h] : fallback;
              SynthPattern bass{}, lead{}, bass2{}, lead2{};
              DrumPatternSet drums{}, drums2{};
              check(GenreIdiom::apply(r, bass, lead, nullptr, &drums), "recipe 39 writes synths");
              GenreIdiom::apply(r, bass2, lead2, nullptr, &drums2);
              check(sameSynth(bass, bass2) && sameSynth(lead, lead2) && sameDrums(drums, drums2),
                    "same request -> same take");
              auto corpus = r;
              corpus.recipe = kCorpus;
              DrumPatternSet corpusDrums{};
              SynthPattern cb{}, cl{};
              GenreIdiom::apply(corpus, cb, cl, nullptr, &corpusDrums);
              check(sameDrums(drums, corpusDrums), "drums equal Corpus 33 of the same press");

              const uint16_t b = onsets(bass);
              check((b & 1u) != 0 && bass.steps[0].note % 12 == used.steps[0].rootPc,
                    "the bass plays the chord root on the downbeat");
              int lastRoot = -1;
              for (int s = 0; s < 16; ++s) {
                const SynthStep& x = bass.steps[s];
                if (onsets(bass) >> s & 1u) {  // attacks; a held note keeps its pitch
                  check(x.note >= 36 && x.note <= 55, "bass register 36..55");
                  check(functionOf(used.steps[s], x.note % 12), "bass note is a chord function");
                  if (b >> s & 1u) {
                    if (used.steps[s].rootPc != lastRoot)
                      check(x.note % 12 == used.steps[s].rootPc, "root under every new chord root");
                    lastRoot = used.steps[s].rootPc;
                  }
                }
                const SynthStep& y = lead.steps[s];
                if (onsets(lead) >> s & 1u) {
                  check(y.note >= 60 && y.note <= 84, "Synth B register 60..84");
                  check(functionOf(used.steps[s], y.note % 12), "Synth B note is a chord function");
                }
              }
              check(onsets(lead) != 0, "Synth B plays");
              ++cases;
            }
  std::printf("matrix cases: %ld\n", cases);
}

void bassFollowsTheKickFamily() {
  // Without a chord change the first bass note of a cell stays the root, so the bar-0 onset shape
  // names the cell: it must be one the kick family of the bar allows.
  for (uint32_t press = 0; press < 64; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t live = 0; live < 3; ++live)
        for (uint8_t level = 0; level < 3; ++level) {
          SynthPattern bass{}, lead{};
          DrumPatternSet drums{};
          GenreIdiom::apply(request(kCorpusPlus, press, seed, 0, 4, live, level), bass, lead,
                            nullptr, &drums);
          check(bassAllowedFor(onsets(bass), t::familyOf(kickOf(drums))),
                "the bass cell is one the kick family allows");
        }
  check(t::familyOf(0x1111) == 1 && t::familyOf(0x0501) == 0 && t::familyOf(0x0401) == 2,
        "kick families: four on the floor, rock, half-time");
}

void keptKick() {
  for (uint16_t kick : {static_cast<uint16_t>(0x1111), static_cast<uint16_t>(0x0501),
                        static_cast<uint16_t>(0x0401)}) {
    for (uint32_t press = 0; press < 16; ++press) {
      auto r = request(kCorpusPlus, press, 3, 0, 4, 1, 1);
      r.keptKickMask = kick;
      SynthPattern bass{}, lead{};
      check(GenreIdiom::apply(r, bass, lead, nullptr, nullptr), "recipe 39 under DRUMS: KEEP");
      check(bassAllowedFor(onsets(bass), t::familyOf(kick)), "KEEP: bass of the kept kick family");
    }
  }
}

void canonicalCells() {
  // P1 NORMAL: C-B1 octave eighths (rock and four kicks) and C-S1 sixteenth arpeggio. CALM: C-B3
  // walking quarters and C-S5 octave ping.
  for (uint32_t press = 0; press < 8; ++press) {
    SynthPattern bass{}, lead{};
    auto r = request(kCorpusPlus, press, 5, 0, 4, 1, 0);
    r.keptKickMask = 0x0501;
    GenreIdiom::apply(r, bass, lead, nullptr, nullptr);
    check(onsets(bass) == 0x5555, "P1 NORMAL bass C-B1");
    check(onsets(lead) == 0xFFFF, "P1 NORMAL lead C-S1");
    r = request(kCorpusPlus, press, 5, 0, 4, 0, 2);
    r.keptKickMask = 0x0501;
    GenreIdiom::apply(r, bass, lead, nullptr, nullptr);
    check(onsets(bass) == 0x1111, "CALM bass C-B3");
    check(onsets(lead) == 0x4444, "CALM lead C-S5");
  }
}

void reachabilityAndVariety() {
  std::set<uint16_t> bassShapes, leadShapes;
  int worstDistinct = 99;
  // Windows of 8 presses from every start, consecutive and odd only (Song TAKE), under each kick
  // family. A rock or four kick allows three bass cells (3 x 5 pairs), half-time two (2 x 5).
  for (uint32_t start = 0; start < 64; ++start)
    for (uint32_t stride = 1; stride <= 2; ++stride)
      for (uint16_t kick : {static_cast<uint16_t>(0x1111), static_cast<uint16_t>(0x0501),
                            static_cast<uint16_t>(0x0401)}) {
        std::set<std::pair<std::string, std::string>> takes;
        for (uint32_t n = 0; n < 8; ++n) {
          const uint32_t press = stride == 1 ? start + n : 2 * (start + n) + 1;
          SynthPattern bass{}, lead{};
          auto r = request(kCorpusPlus, press, press, 0, 4, 1, 1);
          r.keptKickMask = kick;
          GenreIdiom::apply(r, bass, lead, nullptr, nullptr);
          bassShapes.insert(onsets(bass));
          leadShapes.insert(onsets(lead));
          takes.insert({notesOf(bass), notesOf(lead)});
        }
        if (static_cast<int>(takes.size()) < worstDistinct)
          worstDistinct = static_cast<int>(takes.size());
      }
  check(bassShapes.size() == 5, "every bass cell is reachable");
  // C-S1 and C-S2 share the sixteenth shape, C-S3 has one shape per bar role.
  check(leadShapes.size() >= 4, "every Synth B rhythm is reachable");
  std::printf("distinct (bass, lead) takes in 8 presses, worst window and kick: %d\n", worstDistinct);
  check(worstDistinct >= 7, "at least 7 of 8 presses differ (consecutive and odd)");
}

void otherRecipesUntouched() {
  check(GenreIdiom::variantFor(kMode, kCorpusPlus, 0, 0) == nullptr, "no idiom variant for 39");
  check(GenreIdiom::variantFor(kMode, kCorpus, 0, 0) != nullptr, "Corpus 33 keeps its idiom");
  auto other = request(kCorpusPlus, 1, 1, 0, 4, 1, 1);
  other.generativeMode = 13;
  SynthPattern bass{}, lead{};
  check(!GenreIdiom::apply(other, bass, lead, nullptr, nullptr), "recipe 39 only in mode 8");
  check(GenreIdiom::writesStepChordSynths(kMode, kCorpusPlus), "39 reads the step chords");
  check(!GenreIdiom::writesStepChordSynths(kMode, kCorpus), "33 does not");
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  bassFollowsTheKickFamily();
  keptKick();
  canonicalCells();
  reachabilityAndVariety();
  otherRecipesUntouched();
  if (failures != 0) {
    std::printf("genre-lab Chip Corpus+ synths: %d FAIL\n", failures);
    return 1;
  }
  std::printf("genre-lab Chip Corpus+ synths: PASS\n");
  return 0;
}
