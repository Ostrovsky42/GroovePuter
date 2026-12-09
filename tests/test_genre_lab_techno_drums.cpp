// Genre-lab Techno recipe 23: drums from genre tables (genre_lab_recipe23_drums.h).
// Lessons of the House review are tested directly: every table entry is reachable, the hat
// kit changes on consecutive presses on the real MATERIAL path (deckSeed follows press) and
// on Song TAKE (odd presses).
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace t = GenreIdiom::genre_lab::techno;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kTechno = 10;
constexpr uint8_t kCorpus = 23;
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

GenreIdiom::Request request(uint8_t recipe, uint32_t press, uint32_t deckSeed, uint8_t bar,
                            uint8_t phraseBars, uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kTechno;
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

uint32_t kitOf(const DrumPatternSet& d) {
  return (static_cast<uint32_t>(maskOf(d, kClosedHat)) << 16) | maskOf(d, kOpenHat);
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
              check(render(r, a), "recipe 23 has a Techno idiom");
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              check((maskOf(a, kKick) & 0x1111) == 0x1111, "kick on 0/4/8/12 in every bar");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check(maskOf(a, kMidTom) == 0 && maskOf(a, kHighTom) == 0, "no toms");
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
    DrumPatternSet d{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), d);
    kicks.insert(maskOf(d, kKick));
    const uint16_t c = maskOf(d, kClap), s = maskOf(d, kSnare);
    snares.insert(static_cast<uint16_t>(c | s));
    percs.insert(maskOf(d, kRim));
    kits.insert(kitOf(d));
    if (c && !s) sawClapOnly = true;
    if (c && s) sawBoth = true;
    if (!c && s) sawSnareOnly = true;
  }
  for (const auto& cell : t::kKickCells) check(kicks.count(cell.mask) == 1, "kick cell reachable");
  for (const auto& cell : t::kSnareCells) check(snares.count(cell.mask) == 1, "snare cell reachable");
  for (const auto& cell : t::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == t::kHatKitCount, "every hat kit reachable");
  check(sawClapOnly && sawBoth && sawSnareOnly, "all three snare voices reachable");
  check(kicks.size() == 4 && snares.size() == 4 && percs.size() == 4, "nothing outside the tables");
}

void consecutivePressesChangeTheKit() {
  // MATERIAL G: deckSeed follows the attempt, together with press.
  uint32_t previous = 0xFFFFFFFFu;
  for (uint32_t press = 1; press < 200; ++press) {
    DrumPatternSet d{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), d);
    check(kitOf(d) != previous, "consecutive MATERIAL presses change the kit");
    previous = kitOf(d);
  }
  // Song TAKE: press = seed | 1 (always odd, random seed), deckSeed 0: the odd deck still
  // reaches every kit (House reached 3 of 6). Neighbouring TAKEs are not guaranteed to differ.
  std::set<uint32_t> kits;
  for (uint32_t k = 0; k < 40; ++k) {
    DrumPatternSet d{};
    render(request(kCorpus, 2 * k + 1, 0, 0, 4, 1, 1), d);
    kits.insert(kitOf(d));
  }
  check(kits.size() == t::kHatKitCount, "Song TAKE reaches every kit");
}

void plainLevels() {
  for (uint32_t press = 0; press < 64; ++press) {
    DrumPatternSet p1{};
    render(request(kCorpus, press, 3, 0, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x1111 && maskOf(p1, kClap) == 0x1010 && maskOf(p1, kSnare) == 0,
          "P1 NORMAL: four kicks, clap on 2 and 4");
    check(maskOf(p1, kOpenHat) == 0x4444 && maskOf(p1, kClosedHat) == 0, "P1 NORMAL: off-beat open hat");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 3, 0, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x1111 && maskOf(calm, kRim) == 0, "CALM: plain kick, no percussion");
    DrumPatternSet lively{};
    render(request(kCorpus, press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
  }
}

void otherRecipesKeepTheirDrums() {
  for (uint8_t recipe : {static_cast<uint8_t>(0), static_cast<uint8_t>(22)}) {
    GenreIdiom::Request r = request(recipe, 3, 7, 1, 4, 1, 1);
    if (recipe == 22) r.generativeMode = 9;
    DrumPatternSet d{};
    d.voices[kKick].steps[3].hit = 1;
    d.voices[kKick].steps[3].velocity = 33;
    DrumPatternSet before = d;
    render(r, d);
    if (recipe == 0) check(sameDrums(d, before), "Techno BASE: the idiom leaves the drums alone");
    if (recipe == 22) check(!sameDrums(d, before), "House Corpus still writes its own drums");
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
    std::printf("test_genre_lab_techno_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_techno_drums: PASS");
  return EXIT_SUCCESS;
}
