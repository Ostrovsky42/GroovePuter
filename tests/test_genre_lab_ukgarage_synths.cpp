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

#include "../src/generation/idiom/genre_idiom.h"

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
          for (uint8_t level = 0; level < 3; ++level)
            for (int h = -1; h < 3; ++h) {
              auto r = request(kCorpusPlus, press, seed, bar, 4, live, level);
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
  std::set<uint16_t> bassShapes, leadShapes;
  int worstDistinct = 99;
  // Windows of 8 presses from every start: consecutive presses (MATERIAL / steps G) and odd
  // presses alone (Song TAKE). The deck walks by press; deckSeed varies too, as it does on the
  // MATERIAL phrase path.
  for (uint32_t start = 0; start < 64; ++start)
    for (uint32_t stride = 1; stride <= 2; ++stride) {
      std::set<std::pair<std::string, std::string>> takes;
      for (uint32_t n = 0; n < 8; ++n) {
        const uint32_t press = stride == 1 ? start + n : 2 * (start + n) + 1;
        SynthPattern bass{}, lead{};
        auto r = request(kCorpusPlus, press, press, 0, 4, 1, 1);
        r.keptKickMask = 0x0401;  // one kick, so only the cells change
        GenreIdiom::apply(r, bass, lead, nullptr, nullptr);
        bassShapes.insert(onsets(bass));
        leadShapes.insert(onsets(lead));
        takes.insert({notesOf(bass), notesOf(lead)});
      }
      if (static_cast<int>(takes.size()) < worstDistinct)
        worstDistinct = static_cast<int>(takes.size());
    }
  // Five bass cells (U-B3 and U-B5 share no shape with the others) and four lead cells; U-S2 has
  // two bars, so bar 0 shows its A shape.
  check(bassShapes.size() >= 5, "every bass cell is reachable");
  check(leadShapes.size() >= 4, "every Synth B cell is reachable");
  std::printf("distinct (bass, lead) takes in 8 presses, worst window: %d\n", worstDistinct);
  check(worstDistinct >= 7, "at least 7 of 8 presses differ (consecutive and odd)");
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
  reachabilityAndVariety();
  otherRecipesUntouched();
  if (failures != 0) {
    std::printf("genre-lab UK garage Corpus+ synths: %d FAIL\n", failures);
    return 1;
  }
  std::printf("genre-lab UK garage Corpus+ synths: PASS\n");
  return 0;
}
