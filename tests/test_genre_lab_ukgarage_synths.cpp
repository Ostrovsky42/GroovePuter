// Genre-lab UK garage recipe 38 ("Corpus+"): Corpus 36 drums, then bass and Synth B from the
// cell tables of genre_lab_recipe38_synths.h. Checks the table invariants (registers, no bass on
// UI 5 / 13, a bass note on every kick, Synth B never on a bass step, every note a function of
// the step's chord), determinism, the drums of Corpus 36 for the same press, the kick of the kept
// pattern under DRUMS: KEEP, the canonical P1 / CALM cells, reachability of every cell and that
// consecutive presses give different takes.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../src/generation/idiom/genre_idiom.h"
#include "genre_lab_synths_test_util.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace t = GenreIdiom::genre_lab::recipe38;
constexpr uint8_t kMode = 13;
constexpr uint8_t kCorpus = 36;
constexpr uint8_t kCorpusPlus = 38;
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
  r.scale = GroovePuterRhythm::kScaleDorian;
  r.level = level;
  r.barOrdinal = bar;
  r.liveliness = liveliness;
  r.phraseBars = phraseBars;
  r.salt = deckSeed * 131u + press * 977u;
  r.press = press;
  r.deckSeed = deckSeed;
  return r;
}

uint16_t kickOf(const DrumPatternSet& d) {
  uint16_t m = 0;
  for (int s = 0; s < 16; ++s)
    if (d.voices[0].steps[s].hit) m = static_cast<uint16_t>(m | (1u << s));
  return m;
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

// Harmonies the writer must follow: none (the key's tonic), a static minor seventh on A, and a
// half-bar change C minor 7 -> F major 7 (a chord change inside the bar).
GenreIdiom::StepChord chord(uint8_t root, std::initializer_list<int> intervals, uint8_t third,
                            uint8_t fifth, uint8_t seventh) {
  GenreIdiom::StepChord c{};
  c.rootPc = root;
  c.thirdPc = static_cast<uint8_t>((root + third) % 12);
  c.fifthPc = static_cast<uint8_t>((root + fifth) % 12);
  c.seventhPc = seventh == 0xFF ? GenreIdiom::kNoPc : static_cast<uint8_t>((root + seventh) % 12);
  c.fourthPc = static_cast<uint8_t>((root + 5) % 12);
  c.ninthPc = static_cast<uint8_t>((root + 2) % 12);
  for (int i : intervals) c.chordPcs = static_cast<uint16_t>(c.chordPcs | (1u << ((root + i) % 12)));
  return c;
}

GenreIdiom::StepChords harmony(int which) {
  GenreIdiom::StepChords h{};
  h.valid = true;
  for (int s = 0; s < 16; ++s) {
    if (which == 1) h.steps[s] = chord(9, {0, 3, 7, 10}, 3, 7, 10);
    else if (which == 2 && s >= 8) h.steps[s] = chord(5, {0, 4, 7}, 4, 7, 0xFF);
    else h.steps[s] = chord(0, {0, 3, 7, 10}, 3, 7, 10);
  }
  return h;
}

bool functionOf(const GenreIdiom::StepChord& c, int pc) {
  for (uint8_t f : {c.rootPc, c.thirdPc, c.fourthPc, c.fifthPc, c.seventhPc, c.ninthPc})
    if (f != GenreIdiom::kNoPc && f == pc) return true;
  return false;
}

constexpr uint32_t kSeeds[] = {0u, 1u, 7u, 0xFFFFu};
constexpr uint8_t kBars[] = {GenreIdiom::kNoBarOrdinal, 0, 1, 2, 3};

void invariantsOverTheMatrix() {
  long cases = 0;
  const GenreIdiom::StepChords harmonies[3] = {harmony(0), harmony(1), harmony(2)};
  for (uint32_t press = 0; press < 48; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t live = 0; live < 3; ++live)
          for (uint8_t depth = 0; depth < 3; ++depth)
            for (int h = -1; h < 3; ++h) {
              auto r = request(kCorpusPlus, press, seed, bar, 4, live,
                               live == 0 ? 2 : live == 2 || depth ? 1 : 0);
              r.realizationDepth = depth;
              if (h >= 0) r.chords = &harmonies[h];
              const GenreIdiom::StepChords fallback = [&] {
                GenreIdiom::StepChords f{};
                f.valid = true;
                for (auto& s : f.steps) s = GenreIdiom::genre_lab::cells::tonicChord(r);
                return f;
              }();
              const GenreIdiom::StepChords& used = h >= 0 ? harmonies[h] : fallback;
              SynthPattern bass{}, lead{}, bass2{}, lead2{};
              DrumPatternSet drums{}, drums2{};
              check(GenreIdiom::apply(r, bass, lead, nullptr, &drums), "recipe 38 writes synths");
              GenreIdiom::apply(r, bass2, lead2, nullptr, &drums2);
              check(sameSynth(bass, bass2) && sameSynth(lead, lead2) && sameDrums(drums, drums2),
                    "same request -> same take");
              // The drums are those of Corpus 36 for the same press.
              auto corpus = r;
              corpus.recipe = kCorpus;
              DrumPatternSet corpusDrums{};
              SynthPattern cb{}, cl{};
              GenreIdiom::apply(corpus, cb, cl, nullptr, &corpusDrums);
              check(sameDrums(drums, corpusDrums), "drums equal Corpus 36 of the same press");

              const uint16_t kick = kickOf(drums);
              const uint16_t b = onsets(bass);
              const uint16_t l = onsets(lead);
              check((b & 0x1010) == 0, "no bass on UI 5 or 13");
              check((kick & ~0x1010u & b) == (kick & ~0x1010u), "a bass note on every kick");
              check((b & l) == 0, "Synth B never on a bass step");
              check(b != 0 && l != 0, "both parts play");
              for (int s = 0; s < 16; ++s) {
                const SynthStep& x = bass.steps[s];
                if (onsets(bass) >> s & 1u) {  // attacks; a held note keeps its pitch
                  check(x.note >= 33 && x.note <= 48, "bass register 33..48");
                  check(functionOf(used.steps[s], x.note % 12), "bass note is a chord function");
                }
                const SynthStep& y = lead.steps[s];
                if (onsets(lead) >> s & 1u) {
                  check(y.note >= 60 && y.note <= 79, "Synth B register 60..79");
                  check(functionOf(used.steps[s], y.note % 12), "Synth B note is a chord function");
                }
              }
              ++cases;
            }
  std::printf("matrix cases: %ld\n", cases);
}

void keptKick() {
  // DRUMS: KEEP: no drums are written, the bass locks to the kick of the kept pattern.
  for (uint16_t kick : {static_cast<uint16_t>(0x0401), static_cast<uint16_t>(0x0429),
                        static_cast<uint16_t>(0x1111), static_cast<uint16_t>(0x2201)}) {
    for (uint32_t press = 0; press < 16; ++press) {
      auto r = request(kCorpusPlus, press, 3, 0, 4, 1, 1);
      r.keptKickMask = kick;
      SynthPattern bass{}, lead{};
      check(GenreIdiom::apply(r, bass, lead, nullptr, nullptr), "recipe 38 under DRUMS: KEEP");
      const uint16_t want = static_cast<uint16_t>(kick & ~0x1010u);
      check((onsets(bass) & want) == want, "KEEP: a bass note on every kept kick");
      check((onsets(bass) & 0x1010) == 0, "KEEP: still no bass on UI 5 or 13");
    }
  }
}

void slideNeverEatsAnAttack() {
  // U-B2 slides from the root on UI 11 to the octave on UI 12. With the root on E the octave is
  // above the bass register (48) and folds back onto the root: a slide would tie the two notes
  // and the kick on UI 12 would lose its bass attack.
  GenreIdiom::StepChords e{};
  e.valid = true;
  for (auto& st : e.steps) st = chord(4, {0, 3, 7, 10}, 3, 7, 10);
  const uint16_t kick = (1u << 0) | (1u << 11);
  int seen = 0;
  for (uint32_t press = 0; press < 64; ++press) {
    auto r = request(kCorpusPlus, press, 0, 0, 4, 1, 1);
    r.chords = &e;
    r.keptKickMask = kick;
    SynthPattern bass{}, lead{};
    GenreIdiom::apply(r, bass, lead, nullptr, nullptr);
    if ((onsets(bass) & 0x0C45) != 0x0C45) continue;  // U-B2: UI 1 3 7 11 12
    ++seen;
    check(bass.steps[10].note == bass.steps[11].note, "E: the octave on UI 12 folds onto the root");
    check(!bass.steps[11].slide, "no slide into the same pitch");
    check((onsets(bass) >> 11 & 1u) != 0, "the kick on UI 12 keeps its bass attack");
  }
  check(seen > 0, "U-B2 is dealt");
}

void leadRespectsKeptBass() {
  // Synth B alone over a bass the user keeps: around its attacks, but a bass on every step leaves
  // no room. Faithful keeps its legacy figure, P2 and P3 leave a rest.
  for (uint32_t press = 0; press < 32; ++press) {
    auto r = request(kCorpusPlus, press, 0, 0, 4, 1, 1);
    r.keptKickMask = 0x0401;
    r.hasKeptBass = true;
    r.keptBassMask = 0x1249;
    SynthPattern bass{}, lead{};
    GenreIdiom::apply(r, bass, lead, nullptr, nullptr);
    check(onsets(lead) != 0 && (onsets(lead) & 0x1249) == 0, "Synth B goes around the kept bass");
    r.keptBassMask = 0xFFFF;
    for (uint8_t depth : {0, 1, 2}) {
      r.realizationDepth = depth;
      r.level = depth ? 1 : 0;
      GenreIdiom::apply(r, bass, lead, nullptr, nullptr);
      check((onsets(lead) != 0) == (depth == 0), "a full bass leaves a rest except in P1");
    }
  }
}

void canonicalCells() {
  // P1 NORMAL: U-B1 (1, 8, 11, 15) over the 2-step kick (1, 11) and U-S1 (3, 6, 10, 14) moved off
  // the bass. CALM: U-B4 (1, 11) and U-S3 (pad on 1 -> moved to 2, and 9).
  for (uint32_t press = 0; press < 8; ++press) {
    SynthPattern bass{}, lead{};
    DrumPatternSet drums{};
    GenreIdiom::apply(request(kCorpusPlus, press, 5, 0, 4, 1, 0), bass, lead, nullptr, &drums);
    check(onsets(bass) == ((1u << 0) | (1u << 7) | (1u << 10) | (1u << 14)), "P1 NORMAL bass U-B1");
    check(onsets(lead) == ((1u << 2) | (1u << 5) | (1u << 9) | (1u << 13)), "P1 NORMAL lead U-S1");
    GenreIdiom::apply(request(kCorpusPlus, press, 5, 0, 4, 0, 2), bass, lead, nullptr, &drums);
    check(onsets(bass) == ((1u << 0) | (1u << 10)), "CALM bass U-B4");
    check(onsets(lead) == ((1u << 1) | (1u << 8)), "CALM lead U-S3");
  }
}

void reachabilityAndVariety() {
  // Every liveliness at P1 (level 0) and P3 (level 1) over 384 presses in a row: that is how G on
  // MATERIAL, GENRE and PHRASE (TAKE) numbers them. First with the drums each press really
  // writes (kick 0 below), then over one kept kick (DRUMS: KEEP). Dealt cells: at least 7
  // different takes in every 8 presses, no press repeats the take before it, and no hidden A/B
  // alternation: PI = sim(2) - sim(1) < 0.10 for bass, Synth B and both. Fixed cells (P1 NORMAL,
  // CALM) are the canon of the recipe and do not vary here: one take per kick.
  namespace u = corpus_plus_test;
  std::set<uint16_t> bassShapes, leadShapes;
  double worstPi = -1;
  for (uint8_t live = 0; live < 3; ++live)
    for (uint8_t level = 0; level < 2; ++level)
      for (uint16_t kick : {static_cast<uint16_t>(0), static_cast<uint16_t>(0x0401), static_cast<uint16_t>(0x4401)}) {
        const bool fixedCells = live == 0 || (live == 1 && level == 0);
        std::vector<u::Take> takes(384);
        for (uint32_t press = 0; press < takes.size(); ++press) {
          auto r = request(kCorpusPlus, press, press, 0, 4, live, level);
          r.keptKickMask = kick;
          DrumPatternSet drums{};
          GenreIdiom::apply(r, takes[press].bass, takes[press].lead, nullptr,
                            kick == 0 ? &drums : nullptr);
          bassShapes.insert(onsets(takes[press].bass));
          leadShapes.insert(onsets(takes[press].lead));
        }
        const u::Variety v = u::varietyOf(takes);
        if (fixedCells) {
          if (kick != 0) check(v.worst == 1, "P1 NORMAL and CALM: the same cells on every press");
        } else {
          check(v.worst >= 7, "at least 7 different takes in every 8 presses");
          check(v.repeats == 0, "no press repeats the take before it");
        }
        for (double pi : {v.pi.bass, v.pi.lead, v.pi.all}) {
          if (pi > worstPi) worstPi = pi;
          check(pi < 0.10, "parity index PI = sim(2) - sim(1) < 0.10");
        }
        std::printf("live %u level %u kick %04x: worst distinct %d, repeats %d, PI bass %.3f lead %.3f "
                    "all %.3f\n",
                    live, level, kick, v.worst, v.repeats, v.pi.bass, v.pi.lead, v.pi.all);
      }
  // Five bass cells (U-B3 and U-B5 share no shape with the others) and four lead cells.
  check(bassShapes.size() >= 5, "every bass cell is reachable");
  check(leadShapes.size() >= 4, "every Synth B cell is reachable");
  std::printf("worst parity index: %.3f\n", worstPi);
}

void otherRecipesUntouched() {
  // BASE and Corpus 36 keep the UK garage idioms; recipe 38 is not a UK garage idiom variant and
  // writes nothing in another mode.
  check(GenreIdiom::variantFor(kMode, kCorpusPlus, 0, 0) == nullptr, "no idiom variant for 38");
  check(GenreIdiom::variantFor(kMode, kCorpus, 0, 0) != nullptr, "Corpus 36 keeps its idiom");
  auto other = request(kCorpusPlus, 1, 1, 0, 4, 1, 1);
  other.generativeMode = 9;
  SynthPattern bass{}, lead{};
  check(!GenreIdiom::apply(other, bass, lead, nullptr, nullptr), "recipe 38 only in mode 13");
  check(GenreIdiom::writesStepChordSynths(kMode, kCorpusPlus), "38 reads the step chords");
  check(!GenreIdiom::writesStepChordSynths(kMode, kCorpus), "36 does not");
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  keptKick();
  canonicalCells();
  leadRespectsKeptBass();
  slideNeverEatsAnAttack();
  reachabilityAndVariety();
  otherRecipesUntouched();
  if (failures != 0) {
    std::printf("genre-lab UK garage Corpus+ synths: %d FAIL\n", failures);
    return 1;
  }
  std::printf("genre-lab UK garage Corpus+ synths: PASS\n");
  return 0;
}
