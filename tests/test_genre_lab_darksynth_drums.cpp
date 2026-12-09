// Genre-lab Darksynth recipe 28: drums from genre tables (genre_lab_darksynth_drums.h).
// Every table entry is reachable, the hat kit changes on consecutive MATERIAL presses and Song
// TAKE (odd presses) reaches every kit, the tom fill closes a 4-bar phrase, and bass/Synth B of
// recipe 28 equal Darksynth BASE (the same idiom writes them).
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace d = GenreIdiom::genre_lab::darksynth;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kDarksynth = 2;
constexpr uint8_t kCorpus = 28;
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

GenreIdiom::Request request(uint8_t recipe, uint32_t press, uint32_t deckSeed, uint8_t bar,
                            uint8_t phraseBars, uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kDarksynth;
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

bool render(const GenreIdiom::Request& r, DrumPatternSet& drums, SynthPattern* bassOut = nullptr,
            SynthPattern* leadOut = nullptr) {
  SynthPattern bass{};
  SynthPattern lead{};
  const bool ok = GenreIdiom::apply(r, bass, lead, nullptr, &drums);
  if (bassOut) *bassOut = bass;
  if (leadOut) *leadOut = lead;
  return ok;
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

uint32_t kitOf(const DrumPatternSet& p) {
  return (static_cast<uint32_t>(maskOf(p, kClosedHat)) << 16) | maskOf(p, kOpenHat);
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
              const auto r = request(kCorpus, press, seed, bar, phrase, live, level);
              DrumPatternSet a{};
              DrumPatternSet b{};
              SynthPattern bassA{}, leadA{}, bassB{}, leadB{};
              check(render(r, a, &bassA, &leadA), "recipe 28 keeps the Darksynth idiom");
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              DrumPatternSet base{};
              render(request(0, press, seed, bar, phrase, live, level), base, &bassB, &leadB);
              check(sameSynth(bassA, bassB) && sameSynth(leadA, leadB),
                    "bass and Synth B equal Darksynth BASE");
              const uint16_t kick = maskOf(a, kKick);
              const uint16_t snare = static_cast<uint16_t>(maskOf(a, kSnare) | maskOf(a, kClap));
              check((kick & 1u) != 0, "kick on step 0 in every bar");
              check(snare == 0x1010 || snare == 0x0100, "gated backbeat or half-time snare");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              const bool fillBar = bar == 3 && phrase == 4 && live != 0;
              const uint16_t toms = static_cast<uint16_t>(maskOf(a, kMidTom) | maskOf(a, kHighTom));
              if (fillBar) {
                check(toms == (0xF000 & ~snare), "fill: toms on 12..15 around the snare");
                check(((maskOf(a, kClosedHat) | maskOf(a, kOpenHat)) & 0xF000) == 0,
                      "fill: hats rest under the toms");
              } else {
                check(toms == 0, "toms only in the fill bar");
              }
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
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), p);
    kicks.insert(maskOf(p, kKick));
    const uint16_t c = maskOf(p, kClap), s = maskOf(p, kSnare);
    snares.insert(static_cast<uint16_t>(c | s));
    percs.insert(maskOf(p, kRim));
    kits.insert(kitOf(p));
    if (c && !s) sawClapOnly = true;
    if (c && s) sawBoth = true;
    if (!c && s) sawSnareOnly = true;
  }
  unsigned kickCells = 0;
  for (const auto& family : d::kFamilies)
    for (unsigned i = 0; i < family.kickCount; ++i, ++kickCells)
      check(kicks.count(family.kicks[i].mask) == 1, "kick cell reachable");
  for (const auto& cell : d::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(snares.count(0x1010) == 1 && snares.count(0x0100) == 1, "backbeat and half-time reachable");
  check(kits.size() == d::kHatKitCount, "every hat kit reachable");
  check(sawClapOnly && sawBoth && sawSnareOnly, "all three snare voices reachable");
  check(kicks.size() == kickCells && snares.size() == 2 && percs.size() == 4,
        "nothing outside the tables");
}

void consecutivePressesChangeTheKit() {
  uint32_t previous = 0xFFFFFFFFu;
  for (uint32_t press = 1; press < 200; ++press) {
    DrumPatternSet p{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), p);
    check(kitOf(p) != previous, "consecutive MATERIAL presses change the kit");
    previous = kitOf(p);
  }
  std::set<uint32_t> kits;
  for (uint32_t k = 0; k < 40; ++k) {
    DrumPatternSet p{};
    render(request(kCorpus, 2 * k + 1, 0, 0, 4, 1, 1), p);
    kits.insert(kitOf(p));
  }
  check(kits.size() == d::kHatKitCount, "Song TAKE reaches every kit");
}

void plainLevels() {
  for (uint32_t press = 0; press < 64; ++press) {
    DrumPatternSet p1{};
    render(request(kCorpus, press, 3, 0, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x1111 && maskOf(p1, kSnare) == 0x1010 && maskOf(p1, kClap) == 0x1010,
          "P1 NORMAL: four kicks, layered snare + clap on 2 and 4");
    check(maskOf(p1, kClosedHat) == 0x5555 && maskOf(p1, kOpenHat) == 0, "P1 NORMAL: eighth hats");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x1111 && maskOf(calm, kRim) == 0, "CALM: plain kick, no percussion");
    check((maskOf(calm, kSnare) | maskOf(calm, kClap)) == 0x1010, "CALM: backbeat only");
    check(maskOf(calm, kMidTom) == 0 && maskOf(calm, kHighTom) == 0, "CALM: no fill");
    DrumPatternSet lively{};
    render(request(kCorpus, press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
  }
}

void otherRecipesKeepTheirDrums() {
  for (uint8_t recipe : {static_cast<uint8_t>(0), static_cast<uint8_t>(23)}) {
    GenreIdiom::Request r = request(recipe, 3, 7, 1, 4, 1, 1);
    if (recipe == 23) r.generativeMode = 10;
    DrumPatternSet p{};
    p.voices[kKick].steps[3].hit = 1;
    p.voices[kKick].steps[3].velocity = 33;
    DrumPatternSet before = p;
    render(r, p);
    if (recipe == 0) check(sameDrums(p, before), "Darksynth BASE: the idiom leaves the drums alone");
    if (recipe == 23) check(!sameDrums(p, before), "Techno Corpus still writes its own drums");
  }
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  otherRecipesKeepTheirDrums();
  if (failures) {
    std::printf("test_genre_lab_darksynth_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_darksynth_drums: PASS");
  return EXIT_SUCCESS;
}
