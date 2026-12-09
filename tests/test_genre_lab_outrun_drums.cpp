// Genre-lab Synthwave recipe 29: drums from genre tables (genre_lab_recipe29_drums.h).
// Every table entry is reachable, the hat kit changes on consecutive MATERIAL presses and Song
// TAKE (odd presses) reaches every kit, the tom run closes a 4-bar phrase, percussion never
// lands on a snare or fill step, the plain levels play the canonical pattern, and through
// GenreIdiom::apply bass/Synth B of recipe 29 equal Synthwave BASE while BASE keeps its drums.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace o = GenreIdiom::genre_lab::outrun;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kSynthwave = 1;
constexpr uint8_t kCorpus = 29;
int failures = 0;

void check(bool ok, const char* what) {
  if (!ok && failures < 20) std::printf("FAIL: %s\n", what);
  if (!ok) ++failures;
}

uint16_t maskOf(const DrumPatternSet& p, int voice) {
  uint16_t m = 0;
  for (int s = 0; s < 16; ++s)
    if (p.voices[voice].steps[s].hit) m = static_cast<uint16_t>(m | (1u << s));
  return m;
}

GenreIdiom::Request request(uint32_t press, uint32_t deckSeed, uint8_t bar, uint8_t phraseBars,
                            uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kSynthwave;
  r.recipe = kCorpus;
  r.level = level;
  r.barOrdinal = bar;
  r.liveliness = liveliness;
  r.phraseBars = phraseBars;
  r.salt = deckSeed * 131u + press * 977u;
  r.press = press;
  r.deckSeed = deckSeed;
  return r;
}

void render(const GenreIdiom::Request& r, DrumPatternSet& drums) {
  GenreIdiom::genre_lab::applyRecipe29Drums(r, drums);
}

bool renderApply(const GenreIdiom::Request& r, DrumPatternSet& drums, SynthPattern& bass,
                 SynthPattern& lead) {
  return GenreIdiom::apply(r, bass, lead, nullptr, &drums);
}

bool sameSynth(const SynthPattern& a, const SynthPattern& b) {
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    const SynthStep& x = a.steps[s];
    const SynthStep& y = b.steps[s];
    if (x.note != y.note || x.slide != y.slide || x.accent != y.accent || x.ghost != y.ghost ||
        x.velocity != y.velocity || x.timing != y.timing || x.fx != y.fx ||
        x.fxParam != y.fxParam || x.probability != y.probability)
      return false;
  }
  return true;
}

bool sameDrums(const DrumPatternSet& a, const DrumPatternSet& b) {
  for (int v = 0; v < DrumPatternSet::kVoices; ++v)
    for (int s = 0; s < 16; ++s) {
      const DrumStep& x = a.voices[v].steps[s];
      const DrumStep& y = b.voices[v].steps[s];
      if (x.hit != y.hit || x.velocity != y.velocity || x.accent != y.accent ||
          x.probability != y.probability || x.timing != y.timing)
        return false;
    }
  return true;
}

uint32_t kitOf(const DrumPatternSet& p) {
  return (static_cast<uint32_t>(maskOf(p, kClosedHat)) << 16) | maskOf(p, kOpenHat);
}

bool isSnareCell(uint16_t mask) {
  for (const auto& cell : o::kSnareCells)
    if (cell.mask == mask) return true;
  return false;
}

constexpr uint32_t kSeeds[] = {0u, 1u, 7u, 0xFFFFu};
constexpr uint8_t kBars[] = {GenreIdiom::kNoBarOrdinal, 0, 1, 2, 3};

void invariantsOverTheMatrix() {
  long cases = 0;
  for (uint32_t press = 0; press < 64; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t phrase : {static_cast<uint8_t>(2), static_cast<uint8_t>(4)})
          for (uint8_t live = 0; live < 3; ++live)
            for (uint8_t level = 0; level < 3; ++level) {
              const auto r = request(press, seed, bar, phrase, live, level);
              DrumPatternSet a{};
              DrumPatternSet b{};
              // Stale content must not survive: the recipe owns the whole kit.
              b.voices[kMidTom].steps[2].hit = 1;
              render(r, a);
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums, nothing stale");
              const uint16_t kick = maskOf(a, kKick);
              const uint16_t snare = static_cast<uint16_t>(maskOf(a, kSnare) | maskOf(a, kClap));
              const uint16_t toms = static_cast<uint16_t>(maskOf(a, kMidTom) | maskOf(a, kHighTom));
              const uint16_t hats = static_cast<uint16_t>(maskOf(a, kClosedHat) | maskOf(a, kOpenHat));
              check((kick & 0x0101) == 0x0101, "kick on 0 and 8 in every bar");
              check((snare & 0x1010) == 0x1010, "backbeat on 4 and 12 in every bar");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check((maskOf(a, kSnare) & ~0x1010 & maskOf(a, kClap)) == 0, "a ghost is one hit");
              const bool fillBar = bar == 3 && phrase == 4 && live != 0;
              if (fillBar) {
                check(maskOf(a, kHighTom) == 0x2800 && maskOf(a, kMidTom) == 0xC000,
                      "fill: high toms 11 and 13, mid toms 14 and 15");
                check((hats & 0xF800) == 0, "fill: hats rest on 11..15");
                check((snare & 0xE800) == 0, "fill: no snare ghost under the toms");
                check(isSnareCell(snare) || isSnareCell(static_cast<uint16_t>(snare | 0x8000)) ||
                          isSnareCell(static_cast<uint16_t>(snare | 0x2000)),
                      "fill: snare is a table cell minus the fill steps");
              } else {
                check(toms == 0, "toms only in the fill bar");
                check(isSnareCell(snare), "snare is a table cell");
              }
              check((maskOf(a, kRim) & (snare | toms)) == 0, "percussion never on snare or fill");
              for (int v = 0; v < DrumPatternSet::kVoices; ++v)
                for (int s = 0; s < 16; ++s) {
                  const DrumStep& st = a.voices[v].steps[s];
                  if (!st.hit) continue;
                  check(st.probability == 100 && st.timing == 0, "probability 100, timing 0");
                  check(st.velocity >= 1 && st.velocity <= 127, "note-on velocity");
                }
              ++cases;
            }
  std::printf("matrix cases: %ld\n", cases);
}

void everyTableEntryIsReachable() {
  std::set<uint16_t> kicks, snares, percs;
  std::set<uint32_t> kits;
  bool sawClapOnly = false, sawBoth = false, sawSnareOnly = false;
  for (uint32_t press = 0; press < 3000; ++press) {
    DrumPatternSet p{};
    render(request(press, press * 2654435761u, 0, 4, 1, 1), p);
    kicks.insert(maskOf(p, kKick));
    const uint16_t c = maskOf(p, kClap), s = maskOf(p, kSnare);
    snares.insert(static_cast<uint16_t>(c | s));
    percs.insert(maskOf(p, kRim));
    kits.insert(kitOf(p));
    const bool clapBeat = (c & 0x1010) == 0x1010, snareBeat = (s & 0x1010) == 0x1010;
    if (clapBeat && !snareBeat) sawClapOnly = true;
    if (clapBeat && snareBeat) sawBoth = true;
    if (!clapBeat && snareBeat) sawSnareOnly = true;
  }
  for (const auto& cell : o::kKickCells) check(kicks.count(cell.mask) == 1, "kick cell reachable");
  for (const auto& cell : o::kSnareCells) check(snares.count(cell.mask) == 1, "snare cell reachable");
  for (const auto& cell : o::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == o::kHatKitCount, "every hat kit reachable");
  check(sawClapOnly && sawBoth && sawSnareOnly, "all three backbeat voices reachable");
  // Percussion may lose a step to a snare ghost (7 or 13 or 15), so allow the trimmed cells.
  check(kicks.size() == 4 && snares.size() == 4, "nothing outside the kick and snare tables");
}

void consecutivePressesChangeTheKit() {
  uint32_t previous = 0xFFFFFFFFu;
  for (uint32_t press = 1; press < 200; ++press) {
    DrumPatternSet p{};
    render(request(press, press * 2654435761u, 0, 4, 1, 1), p);
    check(kitOf(p) != previous, "consecutive MATERIAL presses change the kit");
    previous = kitOf(p);
  }
  std::set<uint32_t> kits;
  for (uint32_t k = 0; k < 40; ++k) {
    DrumPatternSet p{};
    render(request(2 * k + 1, 0, 0, 4, 1, 1), p);
    kits.insert(kitOf(p));
  }
  check(kits.size() == o::kHatKitCount, "Song TAKE reaches every kit");
}

void plainLevels() {
  for (uint32_t press = 0; press < 64; ++press) {
    DrumPatternSet p1{};
    render(request(press, 3, 0, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x1111 && maskOf(p1, kSnare) == 0x1010 && maskOf(p1, kClap) == 0x1010,
          "P1 NORMAL: four kicks, layered snare + clap on 2 and 4");
    check(maskOf(p1, kClosedHat) == 0xFFFF && maskOf(p1, kOpenHat) == 0,
          "P1 NORMAL: sixteenth hats");
    check(p1.voices[kClosedHat].steps[0].velocity > p1.voices[kClosedHat].steps[1].velocity,
          "P1 NORMAL: eighths louder");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion");
    DrumPatternSet p1Fill{};
    render(request(press, 3, 3, 4, 1, 0), p1Fill);
    check(maskOf(p1Fill, kHighTom) == 0x2800, "P1 NORMAL keeps the tom run");
    DrumPatternSet calm{};
    render(request(press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x1111 && maskOf(calm, kRim) == 0, "CALM: plain kick, no percussion");
    check((maskOf(calm, kSnare) | maskOf(calm, kClap)) == 0x1010, "CALM: backbeat only");
    check(maskOf(calm, kMidTom) == 0 && maskOf(calm, kHighTom) == 0, "CALM: no fill");
    DrumPatternSet lively{};
    render(request(press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
  }
}

void throughApply() {
  long cases = 0;
  for (uint32_t press = 0; press < 64; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t live = 0; live < 3; ++live)
          for (uint8_t level = 0; level < 3; ++level) {
            GenreIdiom::Request corpus = request(press, seed, bar, 4, live, level);
            GenreIdiom::Request base = corpus;
            base.recipe = 0;
            DrumPatternSet viaApply{}, direct{}, baseDrums{};
            SynthPattern bassC{}, leadC{}, bassB{}, leadB{};
            check(renderApply(corpus, viaApply, bassC, leadC), "recipe 29 keeps the Synthwave idiom");
            check(renderApply(base, baseDrums, bassB, leadB), "Synthwave BASE has its idiom");
            check(sameSynth(bassC, bassB) && sameSynth(leadC, leadB),
                  "bass and Synth B equal Synthwave BASE");
            render(corpus, direct);
            check(sameDrums(viaApply, direct), "apply writes the recipe 29 drums");
            ++cases;
          }
  // Other recipes of the mode (BASE) and other genres' Corpus keep their own drums.
  DrumPatternSet p{};
  p.voices[kKick].steps[3].hit = 1;
  p.voices[kKick].steps[3].velocity = 33;
  const DrumPatternSet before = p;
  SynthPattern bass{}, lead{};
  renderApply(request(3, 7, 1, 4, 1, 1), p, bass, lead);  // recipe 29: overwritten
  check(!sameDrums(p, before), "recipe 29 writes its drums");
  p = before;
  GenreIdiom::Request base = request(3, 7, 1, 4, 1, 1);
  base.recipe = 0;
  renderApply(base, p, bass, lead);
  check(sameDrums(p, before), "Synthwave BASE: the idiom leaves the drums alone");
  p = before;
  GenreIdiom::Request dark = request(3, 7, 1, 4, 1, 1);
  dark.generativeMode = 2;
  dark.recipe = 28;
  DrumPatternSet darkDirect{};
  renderApply(dark, p, bass, lead);
  GenreIdiom::genre_lab::applyRecipe28Drums(dark, darkDirect);
  check(sameDrums(p, darkDirect), "Darksynth Corpus keeps its own drums");
  GenreIdiom::Request wrongMode = request(3, 7, 1, 4, 1, 1);
  wrongMode.generativeMode = 2;  // recipe 29 under another genre: no Synthwave drums
  p = before;
  renderApply(wrongMode, p, bass, lead);
  check(sameDrums(p, before), "recipe 29 drums only for the Synthwave mode");
  std::printf("apply cases: %ld\n", cases);
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  throughApply();
  if (failures) {
    std::printf("test_genre_lab_outrun_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_outrun_drums: PASS");
  return EXIT_SUCCESS;
}
