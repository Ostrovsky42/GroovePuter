// Genre-lab Lo-Fi recipe 37: drums from genre tables (genre_lab_recipe37_drums.h). Every table
// entry is reachable, the hat kit changes on consecutive MATERIAL presses and Song TAKE (odd
// presses) reaches every kit, the backbeat and the kick under the BASE bass always play, the
// percussion never sits on a snare step, P1 NORMAL / CALM / LIVELY keep their contract. Through
// GenreIdiom::apply: bass and Synth B equal Lo-Fi BASE, the other Lo-Fi recipes leave the drums
// to the Stage 7 vocabulary.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace t = GenreIdiom::genre_lab::r37;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kMode = 15;
constexpr uint8_t kCorpus = 37;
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

GenreIdiom::Request request(uint32_t press, uint32_t deckSeed, uint8_t bar, uint8_t phraseBars,
                            uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kMode;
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

void dirty(DrumPatternSet& drums) {
  for (auto& v : drums.voices)
    for (auto& s : v.steps) {
      s.hit = 1;
      s.timing = 5;
      s.probability = 40;
    }
}

// Through the product entry point, from a dirty set: the recipe owns every lane it does not write.
void render(const GenreIdiom::Request& r, DrumPatternSet& drums) {
  dirty(drums);
  SynthPattern bass{};
  SynthPattern lead{};
  check(GenreIdiom::apply(r, bass, lead, nullptr, &drums), "recipe 37 has the Lo-Fi BASE idiom");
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
              const auto r = request(press, seed, bar, phrase, live, level);
              DrumPatternSet a{};
              DrumPatternSet b{};
              render(r, a);
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              const uint16_t kick = maskOf(a, kKick);
              const uint16_t backbeat = static_cast<uint16_t>(maskOf(a, kSnare) | maskOf(a, kClap));
              check((kick & 0x0401) == 0x0401, "kick on UI 1 and 11 in every bar");
              check((backbeat & 0x1010) == 0x1010, "backbeat on UI 5 and 13 in every bar");
              check((maskOf(a, kClap) & ~0x1010u) == 0, "the clap only plays the backbeat");
              check((kick & maskOf(a, kSnare)) == 0, "kick and snare never share a step");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check((maskOf(a, kRim) & maskOf(a, kSnare)) == 0, "percussion never on a snare step");
              check((maskOf(a, kRim) & kick) == 0, "percussion never on a kick step");
              check(maskOf(a, kMidTom) == 0 && maskOf(a, kHighTom) == 0, "no toms");
              const bool fillBar = bar != GenreIdiom::kNoBarOrdinal && phrase >= 4 && bar % 4 == 3 && live != 0;
              check(((maskOf(a, kSnare) & 0xC000) == 0xC000) == fillBar,
                    "pickup UI 15-16 exactly in the last bar of a 4-bar phrase, never CALM");
              if (fillBar)
                check(((maskOf(a, kClosedHat) | maskOf(a, kOpenHat)) & 0xC000) == 0,
                      "the fill owns its steps");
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
  bool sawSnareOnly = false, sawBoth = false, sawClapOnly = false;
  for (uint32_t press = 0; press < 3000; ++press) {
    DrumPatternSet d{};
    render(request(press, press * 2654435761u, 0, 4, 1, 1), d);
    kicks.insert(maskOf(d, kKick));
    snares.insert(static_cast<uint16_t>(maskOf(d, kSnare) | (maskOf(d, kClap) & 0x1010)));
    kits.insert(kitOf(d));
    const bool clap = maskOf(d, kClap) == 0x1010;
    const bool snare = (maskOf(d, kSnare) & 0x1010) == 0x1010;
    if (snare && !clap) sawSnareOnly = true;
    if (snare && clap) sawBoth = true;
    if (!snare && clap) sawClapOnly = true;
    // A snare ghost may mute one percussion step; collect the cells only where no ghost plays.
    if ((maskOf(d, kSnare) & ~0x1010u) == 0) percs.insert(maskOf(d, kRim));
  }
  for (const auto& cell : t::kKickCells) check(kicks.count(cell.mask) == 1, "kick cell reachable");
  for (const auto& cell : t::kSnareCells) check(snares.count(cell.mask) == 1, "snare cell reachable");
  for (const auto& cell : t::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == t::kHatKitCount, "every hat kit reachable");
  check(sawSnareOnly && sawBoth && sawClapOnly, "all three backbeat voices reachable");
  check(kicks.size() == 5 && snares.size() == 5, "nothing outside the tables");
}

void consecutivePressesChangeTheKit() {
  uint32_t previous = 0xFFFFFFFFu;
  for (uint32_t press = 1; press < 200; ++press) {
    DrumPatternSet d{};
    render(request(press, press * 2654435761u, 0, 4, 1, 1), d);
    check(kitOf(d) != previous, "consecutive MATERIAL presses change the kit");
    previous = kitOf(d);
  }
  std::set<uint32_t> kits;
  for (uint32_t k = 0; k < 40; ++k) {
    DrumPatternSet d{};
    render(request(2 * k + 1, 0, 0, 4, 1, 1), d);
    kits.insert(kitOf(d));
  }
  check(kits.size() == t::kHatKitCount, "Song TAKE reaches every kit");
}

void plainLevels() {
  for (uint32_t press = 0; press < 64; ++press) {
    DrumPatternSet p1{};
    render(request(press, 3, 0, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x0401 && maskOf(p1, kSnare) == 0x1010 && maskOf(p1, kClap) == 0,
          "P1 NORMAL: kick 1 and 11, snare on 5 and 13");
    check(maskOf(p1, kClosedHat) == 0x5555 && maskOf(p1, kOpenHat) == 0,
          "P1 NORMAL: plain eighths");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion");
    DrumPatternSet p1Fill{};
    render(request(press, 3, 3, 4, 1, 0), p1Fill);
    check(maskOf(p1Fill, kSnare) == 0xD010, "P1 NORMAL keeps the pickup in the last bar");
    DrumPatternSet calm{};
    render(request(press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0401 && maskOf(calm, kSnare) == 0x1010 &&
              maskOf(calm, kClap) == 0 && maskOf(calm, kRim) == 0,
          "CALM: plain kick and backbeat, no fill, no percussion");
    DrumPatternSet lively{};
    render(request(press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
  }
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

void bassAndLeadEqualBase() {
  for (uint32_t press = 0; press < 64; ++press)
    for (uint8_t bar : kBars)
      for (uint8_t live = 0; live < 3; ++live)
        for (uint8_t level = 0; level < 3; ++level) {
          SynthPattern bassBase{}, leadBase{}, bassCorpus{}, leadCorpus{};
          DrumPatternSet dBase{}, dCorpus{};
          auto r = request(press, press * 7u, bar, 4, live, level);
          r.recipe = 0;
          const bool a = GenreIdiom::apply(r, bassBase, leadBase, nullptr, &dBase);
          r.recipe = kCorpus;
          const bool b = GenreIdiom::apply(r, bassCorpus, leadCorpus, nullptr, &dCorpus);
          check(a && b, "both recipes have the Lo-Fi idiom");
          check(sameSynth(bassBase, bassCorpus), "bass of 37 equals Lo-Fi BASE");
          check(sameSynth(leadBase, leadCorpus), "Synth B of 37 equals Lo-Fi BASE");
        }
}

void otherRecipesKeepTheirDrums() {
  // BASE and the Lo-Fi recipes 12-15 (and Corpus IDs of other modes) never get these drums:
  // a dirty set comes back untouched.
  for (uint8_t recipe : {0, 12, 13, 14, 15, 22, 27, 28, 29, 36}) {
    for (uint32_t press = 0; press < 8; ++press) {
      DrumPatternSet before{};
      dirty(before);
      DrumPatternSet after = before;
      SynthPattern bass{}, lead{};
      auto r = request(press, 3, 1, 4, 1, 1);
      r.recipe = recipe;
      GenreIdiom::apply(r, bass, lead, nullptr, &after);
      check(sameDrums(before, after), "other Lo-Fi recipes leave the drums alone");
    }
  }
  // Recipe 37 in another mode does nothing to the drums either.
  DrumPatternSet before{};
  dirty(before);
  DrumPatternSet after = before;
  SynthPattern bass{}, lead{};
  auto r = request(5, 3, 1, 4, 1, 1);
  r.generativeMode = 11;
  GenreIdiom::apply(r, bass, lead, nullptr, &after);
  check(sameDrums(before, after), "recipe 37 outside Lo-Fi leaves the drums alone");
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  bassAndLeadEqualBase();
  otherRecipesKeepTheirDrums();
  if (failures) {
    std::printf("test_genre_lab_lofi_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_lofi_drums: PASS");
  return EXIT_SUCCESS;
}
