// Genre-lab Acid recipe 25: drums from genre tables (genre_lab_recipe25_drums.h).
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

namespace t = GenreIdiom::genre_lab::acid;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kAcid = 0;
constexpr uint8_t kCorpus = 25;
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
  r.generativeMode = kAcid;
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
              check(render(r, a), "recipe 25 has an Acid idiom");
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              check((maskOf(a, kKick) & 0x1111) == 0x1111, "kick on 0/4/8/12 in every bar");
              check(((maskOf(a, kClap) | maskOf(a, kSnare)) & 0x1010) == 0x1010, "backbeat on 4/12 in every bar");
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
  check(snares.count(0) == 0, "the backbeat never drops out");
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
    check((maskOf(calm, kClap) | maskOf(calm, kSnare)) == 0x1010, "CALM: plain backbeat");
    DrumPatternSet lively{};
    render(request(kCorpus, press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
  }
}

void otherRecipesKeepTheirDrums() {
  for (uint8_t recipe : {static_cast<uint8_t>(0), static_cast<uint8_t>(22)}) {
    GenreIdiom::Request r = request(recipe, 3, 7, 1, 4, 1, 1);
    if (recipe == 22) r.generativeMode = 9;  // House Corpus
    DrumPatternSet d{};
    d.voices[kKick].steps[3].hit = 1;
    d.voices[kKick].steps[3].velocity = 33;
    DrumPatternSet before = d;
    render(r, d);
    if (recipe == 0) check(sameDrums(d, before), "Acid BASE: the idiom leaves the drums alone");
    if (recipe == 22) check(!sameDrums(d, before), "House Corpus still writes its own drums");
  }
}

void bassAndLeadMatchBase() {
  // Recipe 25 keeps the Acid idioms: bass and Synth B equal Acid BASE for the same request.
  for (uint32_t press = 0; press < 64; ++press)
    for (uint8_t bar : kBars)
      for (uint8_t level = 0; level < 3; ++level) {
        SynthPattern b0{}, l0{}, b1{}, l1{};
        DrumPatternSet d0{}, d1{};
        const bool ok0 = GenreIdiom::apply(request(0, press, 5, bar, 4, 1, level), b0, l0, nullptr, &d0);
        const bool ok1 = GenreIdiom::apply(request(kCorpus, press, 5, bar, 4, 1, level), b1, l1, nullptr, &d1);
        check(ok0 && ok1, "both recipes have the Acid idiom");
        bool same = true;
        for (int s = 0; s < 16; ++s) {
          same = same && b0.steps[s].note == b1.steps[s].note && b0.steps[s].slide == b1.steps[s].slide &&
                 b0.steps[s].accent == b1.steps[s].accent && l0.steps[s].note == l1.steps[s].note;
        }
        check(same, "bass and Synth B of recipe 25 equal Acid BASE");
      }
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  otherRecipesKeepTheirDrums();
  bassAndLeadMatchBase();
  if (failures) {
    std::printf("test_genre_lab_acid_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_acid_drums: PASS");
  return EXIT_SUCCESS;
}
