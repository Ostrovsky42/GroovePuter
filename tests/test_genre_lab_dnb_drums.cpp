// Genre-lab DnB recipe 27: drums from genre tables (genre_lab_recipe27_drums.h). Every table entry
// is reachable, the hat kit changes on consecutive MATERIAL presses and Song TAKE (odd presses)
// reaches every kit, bass and Synth B equal DnB BASE, BASE and the poles keep the two-step grammar.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace t = GenreIdiom::genre_lab::dnb;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kDnb = 14;
constexpr uint8_t kCorpus = 27;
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
  r.generativeMode = kDnb;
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

bool sameSynth(const SynthPattern& a, const SynthPattern& b) {
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    const auto& x = a.steps[s];
    const auto& y = b.steps[s];
    if (x.note != y.note || x.velocity != y.velocity || x.slide != y.slide || x.accent != y.accent)
      return false;
  }
  return true;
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
              check(render(r, a), "recipe 27 has the DnB idiom");
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              check((maskOf(a, kKick) & 0x0401) == 0x0401, "kick on UI 1 and 11 in every bar");
              check((maskOf(a, kSnare) & 0x1010) == 0x1010, "snare on UI 5 and 13 in every bar");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check((maskOf(a, kRim) & maskOf(a, kSnare)) == 0, "percussion never on a snare step");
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
  bool sawClap = false, sawSnareOnly = false;
  for (uint32_t press = 0; press < 3000; ++press) {
    DrumPatternSet d{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), d);
    kicks.insert(maskOf(d, kKick));
    snares.insert(maskOf(d, kSnare));
    percs.insert(maskOf(d, kRim));
    kits.insert(kitOf(d));
    if (maskOf(d, kClap) == 0x1010) sawClap = true;
    if (maskOf(d, kClap) == 0) sawSnareOnly = true;
  }
  for (const auto& cell : t::kKickCells) check(kicks.count(cell.mask) == 1, "kick cell reachable");
  for (const auto& cell : t::kSnareCells) check(snares.count(cell.mask) == 1, "snare cell reachable");
  for (const auto& cell : t::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == t::kHatKitCount, "every hat kit reachable");
  check(sawClap && sawSnareOnly, "both snare voices reachable");
  check(kicks.size() == 5 && snares.size() == 5, "nothing outside the tables");
}

void consecutivePressesChangeTheKit() {
  uint32_t previous = 0xFFFFFFFFu;
  for (uint32_t press = 1; press < 200; ++press) {
    DrumPatternSet d{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), d);
    check(kitOf(d) != previous, "consecutive MATERIAL presses change the kit");
    previous = kitOf(d);
  }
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
    check(maskOf(p1, kKick) == 0x0401 && maskOf(p1, kSnare) == 0x1010 && maskOf(p1, kClap) == 0,
          "P1 NORMAL: two-step kick, snare on 5 and 13");
    check(maskOf(p1, kClosedHat) == 0x1555 && maskOf(p1, kOpenHat) == 0x4000,
          "P1 NORMAL: eighths and the open hat on UI 15");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0401 && maskOf(calm, kSnare) == 0x1010 && maskOf(calm, kRim) == 0,
          "CALM: plain two-step, no fill, no percussion");
    DrumPatternSet lively{};
    render(request(kCorpus, press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
    DrumPatternSet fill{};
    render(request(kCorpus, press, 3, 3, 4, 1, 1), fill);
    check((maskOf(fill, kSnare) & 0xE000) == 0xE000, "last bar of the phrase: snare fill");
  }
}

void bassAndLeadEqualBase() {
  for (uint32_t press = 0; press < 64; ++press)
    for (uint8_t bar : kBars)
      for (uint8_t level = 0; level < 3; ++level) {
        SynthPattern bassBase{}, leadBase{}, bassCorpus{}, leadCorpus{};
        DrumPatternSet dBase{}, dCorpus{};
        auto r = request(0, press, press * 7u, bar, 4, 1, level);
        const bool a = GenreIdiom::apply(r, bassBase, leadBase, nullptr, &dBase);
        r.recipe = kCorpus;
        const bool b = GenreIdiom::apply(r, bassCorpus, leadCorpus, nullptr, &dCorpus);
        check(a && b, "both recipes have the DnB idiom");
        check(sameSynth(bassBase, bassCorpus), "bass of 27 equals DnB BASE");
        check(sameSynth(leadBase, leadCorpus), "Synth B of 27 equals DnB BASE");
      }
}

void baseKeepsTheTwoStepGrammar() {
  // BASE (0) and the Dance pole (20) share the two-step grammar: ghost hats by probability.
  for (uint8_t recipe : {static_cast<uint8_t>(0), static_cast<uint8_t>(20)}) {
    DrumPatternSet d{};
    render(request(recipe, 3, 7, 1, 4, 1, 1), d);
    bool ghost = false;
    for (int s = 1; s < 16; s += 2)
      if (d.voices[kClosedHat].steps[s].hit && d.voices[kClosedHat].steps[s].probability < 100) ghost = true;
    check(ghost, "BASE and Dance keep the probabilistic ghost hats of the two-step grammar");
  }
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  bassAndLeadEqualBase();
  baseKeepsTheTwoStepGrammar();
  if (failures) {
    std::printf("test_genre_lab_dnb_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_dnb_drums: PASS");
  return EXIT_SUCCESS;
}
