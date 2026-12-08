// Genre-lab stage 4D: drums of House recipe 22 from the corpus profile header.
// Plan: docs/superpowers/plans/2026-12-08-genre-lab-stage4-generator.md, stage D.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kHouse = 9;
constexpr uint8_t kCorpus = 22;
int failures = 0;

void check(bool ok, const char* what) {
  if (!ok && failures < 20) std::printf("FAIL: %s\n", what);
  if (!ok) ++failures;
}

uint16_t maskOf(const DrumPatternSet& d, int voice) {
  uint16_t m = 0;
  for (int s = 0; s < 16; ++s)
    if (d.voices[voice].steps[s].hit) m = static_cast<uint16_t>(m | (1u << s));
  return m;
}

int popcount(uint16_t m) {
  int n = 0;
  for (; m; m &= static_cast<uint16_t>(m - 1)) ++n;
  return n;
}

GenreIdiom::Request request(uint8_t recipe, uint32_t press, uint32_t deckSeed, uint8_t bar,
                            uint8_t phraseBars, uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kHouse;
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

bool render(const GenreIdiom::Request& r, DrumPatternSet& drums) {
  SynthPattern bass{};
  SynthPattern lead{};
  return GenreIdiom::apply(r, bass, lead, nullptr, &drums);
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

constexpr uint32_t kSeeds[] = {0u, 1u, 7u, 0xFFFFu};
constexpr uint8_t kBars[] = {GenreIdiom::kNoBarOrdinal, 0, 1, 2, 3};
constexpr uint8_t kPhrase[] = {2, 4};

void invariantsOverTheMatrix() {
  long cases = 0;
  for (uint32_t press = 0; press < 64; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t phrase : kPhrase)
          for (uint8_t live = 0; live < 3; ++live)
            for (uint8_t level = 0; level < 3; ++level) {
              const auto r = request(kCorpus, press, seed, bar, phrase, live, level);
              DrumPatternSet a{};
              DrumPatternSet b{};
              check(render(r, a), "recipe 22 has a House idiom");
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              check((maskOf(a, kKick) & 0x1111) == 0x1111, "kick on 0/4/8/12 in every bar");
              check(((maskOf(a, kSnare) | maskOf(a, kClap)) & 0x1010) == 0x1010,
                    "snare/clap on 4/12 in every bar");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              for (int v = 0; v < DrumPatternSet::kVoices; ++v)
                for (int s = 0; s < 16; ++s) {
                  const DrumStep& st = a.voices[v].steps[s];
                  if (!st.hit) continue;
                  check(st.probability == 100 && st.timing == 0, "probability 100, timing 0");
                  check(st.velocity >= 1 && st.velocity <= 127, "note-on velocity");
                }
              check(maskOf(a, kMidTom) == 0 && maskOf(a, kHighTom) == 0 && maskOf(a, kRim) == 0,
                    "no toms or rim");
              ++cases;
            }
  std::printf("matrix cases: %ld\n", cases);
}

void hatKitsWalkTheDeck() {
  for (uint32_t seed : kSeeds) {
    std::set<uint32_t> kits;
    uint32_t previous = 0xFFFFFFFFu;
    for (uint32_t press = 0; press < 8; ++press) {
      DrumPatternSet d{};
      render(request(kCorpus, press, seed, 0, 4, 1, 1), d);
      const uint32_t kit = (static_cast<uint32_t>(maskOf(d, kClosedHat)) << 16) | maskOf(d, kOpenHat);
      kits.insert(kit);
      check(kit != previous, "successive presses change the hat kit");
      previous = kit;
    }
    check(kits.size() >= 4, ">= 4 distinct hat kits in 8 presses");
  }
}

// MATERIAL G changes deckSeed together with press (the attempt identity): consecutive
// presses must still change the kit (review of stage 4, finding 2).
void hatKitsChangeWhenTheDeckSeedFollowsThePress() {
  uint32_t previous = 0xFFFFFFFFu;
  std::set<uint32_t> kits;
  for (uint32_t press = 1; press < 200; ++press) {
    DrumPatternSet d{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), d);
    const uint32_t kit = (static_cast<uint32_t>(maskOf(d, kClosedHat)) << 16) | maskOf(d, kOpenHat);
    check(kit != previous, "consecutive presses change the kit whatever the deckSeed");
    kits.insert(kit);
    previous = kit;
  }
  check(kits.size() == 6, "all six hat kits are reachable");
}

// Every authored snare cell is reachable (the corpus density filter is for measured roles).
void everySnareCellIsReachable() {
  std::set<uint16_t> cells;
  for (uint32_t press = 0; press < 2000; ++press) {
    DrumPatternSet d{};
    render(request(kCorpus, press, 3, 0, 4, 1, 1), d);
    cells.insert(static_cast<uint16_t>(maskOf(d, kSnare) | maskOf(d, kClap)));
  }
  for (uint16_t want : {0x1010, 0x9010, 0x1090, 0x5010})
    check(cells.count(static_cast<uint16_t>(want)) == 1, "snare cell reachable at NORMAL");
  check(cells.size() == 4, "only the authored snare cells at NORMAL bar 1");
}

void kickDensity() {
  for (uint8_t live = 0; live < 3; ++live) {
    long hits = 0;
    long bars = 0;
    long offProtected[16]{};
    for (uint32_t press = 0; press < 256; ++press)
      for (uint32_t seed : kSeeds)
        for (uint8_t bar = 0; bar < 4; ++bar) {
          DrumPatternSet d{};
          render(request(kCorpus, press, seed, bar, 4, live, 1), d);
          const uint16_t k = maskOf(d, kKick);
          hits += popcount(k);
          for (int s = 0; s < 16; ++s)
            if ((k >> s & 1u) && !(0x1111 >> s & 1)) ++offProtected[s];
          ++bars;
        }
    const double mean = static_cast<double>(hits) / static_cast<double>(bars);
    double worst = 0.0;
    for (int s = 0; s < 16; ++s)
      if (static_cast<double>(offProtected[s]) / static_cast<double>(bars) > worst)
        worst = static_cast<double>(offProtected[s]) / static_cast<double>(bars);
    std::printf("liveliness %u: kick %.2f hits/bar, max off-protected step %.3f\n",
                static_cast<unsigned>(live), mean, worst);
    if (live == 0) check(mean == 4.0, "CALM kick is exactly the protected steps");
    if (live == 1) check(mean >= 4.0 && mean <= 5.0, "NORMAL kick density in [4, 5]");
    if (live == 2) check(mean <= 6.0, "LIVELY kick density <= 6");
    // GO of stage 4 (user, 2026-12-08) is measured at the default liveliness (NORMAL).
    // LIVELY adds corpus-probability extras on top and may exceed it (recorded above).
    if (live < 2) check(worst <= 0.2, "no unprotected kick step in more than 20% of bars");
  }
}

void canonicalLevelIsTheClassic() {
  DrumPatternSet d{};
  render(request(kCorpus, 5, 7, 0, 4, 1, 0), d);
  check(maskOf(d, kKick) == 0x1111, "P1 NORMAL: four-on-the-floor only");
  check(maskOf(d, kOpenHat) == 0x4444 && maskOf(d, kClosedHat) == 0, "P1 NORMAL: kit K1");
}

void fillOnlyOnTheLastBarOfAFourBarPhrase() {
  bool sawFill = false;
  for (uint32_t press = 0; press < 64; ++press) {
    for (uint8_t bar = 0; bar < 4; ++bar) {
      DrumPatternSet d{};
      render(request(kCorpus, press, 1, bar, 4, 1, 1), d);
      const bool fill = (maskOf(d, kSnare) & 0xE000) == 0xE000;
      if (bar != 3) check(!fill, "no fill outside bar 4");
      sawFill = sawFill || fill;
    }
    DrumPatternSet two{};
    render(request(kCorpus, press, 1, 1, 2, 1, 1), two);
    check((maskOf(two, kSnare) & 0xE000) != 0xE000, "no fill in a two-bar phrase");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 1, 3, 4, 0, 1), calm);
    check((maskOf(calm, kSnare) & 0xE000) != 0xE000, "no fill in CALM");
  }
  check(sawFill, "the fill happens on some bar 4");
}

void otherRecipesKeepTheirDrums() {
  for (uint8_t recipe : {static_cast<uint8_t>(0), static_cast<uint8_t>(21)}) {
    GenreIdiom::Request r = request(recipe, 3, 7, 1, 4, 1, 1);
    if (recipe == 21) r.generativeMode = 14;
    DrumPatternSet d{};
    d.voices[kKick].steps[3].hit = 1;
    d.voices[kKick].steps[3].velocity = 33;
    DrumPatternSet before = d;
    render(r, d);
    if (recipe == 0) check(sameDrums(d, before), "House BASE: the idiom leaves the drums alone");
    if (recipe == 21) check(!sameDrums(d, before), "DnB still writes its own drums");
  }
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  hatKitsWalkTheDeck();
  hatKitsChangeWhenTheDeckSeedFollowsThePress();
  everySnareCellIsReachable();
  kickDensity();
  canonicalLevelIsTheClassic();
  fillOnlyOnTheLastBarOfAFourBarPhrase();
  otherRecipesKeepTheirDrums();
  if (failures) {
    std::printf("test_genre_lab_house_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_house_drums: PASS");
  return EXIT_SUCCESS;
}
