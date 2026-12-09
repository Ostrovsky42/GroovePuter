// Genre-lab UK garage recipe 36: drums from genre tables (genre_lab_recipe36_drums.h). Every table
// entry is reachable, the hat kit changes on consecutive MATERIAL presses and Song TAKE (odd
// presses) reaches every kit, the kick is always 2-step (1 and 11, never 5, 9 or 13), the backbeat
// is clap-led, bass and Synth B equal UK garage BASE, and BASE still gets no drums from the idiom.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace t = GenreIdiom::genre_lab::ukg;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kMode = 13;
constexpr uint8_t kCorpus = 36;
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

bool render(const GenreIdiom::Request& r, DrumPatternSet& drums) {
  SynthPattern bass{};
  SynthPattern lead{};
  return GenreIdiom::apply(r, bass, lead, nullptr, &drums);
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
              check(render(r, a), "recipe 36 has the UK garage idiom");
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              const uint16_t kick = maskOf(a, kKick);
              check((kick & 0x0401) == 0x0401, "kick on UI 1 and 11 in every bar");
              check((kick & 0x1110) == 0, "never a kick on UI 5, 9 or 13");
              const uint16_t backbeat = static_cast<uint16_t>(maskOf(a, kSnare) | maskOf(a, kClap));
              check((backbeat & 0x1010) == 0x1010, "backbeat on UI 5 and 13 in every bar");
              check((maskOf(a, kClap) & ~0x1010u) == 0, "the clap plays only the backbeat");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check((maskOf(a, kRim) & backbeat) == 0, "percussion never on a snare, clap or fill step");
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
    const uint16_t clap = maskOf(d, kClap);
    const uint16_t snareBackbeat = maskOf(d, kSnare) & 0x1010;
    kicks.insert(maskOf(d, kKick));
    // The snare cell is the snare lane plus the backbeat, whichever voice plays it.
    snares.insert(static_cast<uint16_t>(maskOf(d, kSnare) | clap));
    if ((maskOf(d, kSnare) | clap) == 0x1010) percs.insert(maskOf(d, kRim));
    kits.insert(kitOf(d));
    if (clap == 0x1010 && snareBackbeat == 0) sawClapOnly = true;
    if (clap == 0x1010 && snareBackbeat == 0x1010) sawBoth = true;
    if (clap == 0 && snareBackbeat == 0x1010) sawSnareOnly = true;
  }
  for (const auto& cell : t::kKickCells) check(kicks.count(cell.mask) == 1, "kick cell reachable");
  for (const auto& cell : t::kSnareCells) check(snares.count(cell.mask) == 1, "snare cell reachable");
  for (const auto& cell : t::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == t::kHatKitCount, "every hat kit reachable");
  check(sawClapOnly && sawBoth && sawSnareOnly, "all three backbeat voices reachable");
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
    check(maskOf(p1, kKick) == 0x0401 && maskOf(p1, kClap) == 0x1010 && maskOf(p1, kSnare) == 0,
          "P1 NORMAL: 2-step kick, clap alone on 5 and 13");
    check(maskOf(p1, kClosedHat) == 0x4C0C && maskOf(p1, kOpenHat) == 0x0040,
          "P1 NORMAL: the garage skip kit");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion");
    DrumPatternSet p1Fill{};
    render(request(kCorpus, press, 3, 3, 4, 1, 0), p1Fill);
    check(maskOf(p1Fill, kSnare) == 0xC000, "P1 NORMAL keeps the pickup at the end of the phrase");
    check((maskOf(p1Fill, kClosedHat) & 0xC000) == 0, "the pickup owns its hat steps");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0401 && maskOf(calm, kClap) == 0x1010 &&
              maskOf(calm, kSnare) == 0 && maskOf(calm, kRim) == 0,
          "CALM: plain 2-step, no pickup, no percussion");
    DrumPatternSet lively{};
    render(request(kCorpus, press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
    DrumPatternSet fill{};
    render(request(kCorpus, press, 3, 3, 4, 1, 1), fill);
    check((maskOf(fill, kSnare) & 0xC000) == 0xC000, "last bar of the phrase: snare pickup");
    DrumPatternSet loop{};
    render(request(kCorpus, press, 3, GenreIdiom::kNoBarOrdinal, 4, 1, 1), loop);
    check((maskOf(loop, kSnare) & 0x4000) == 0, "a single looping bar has no pickup");
    DrumPatternSet twoBar{};
    render(request(kCorpus, press, 3, 3, 2, 1, 1), twoBar);
    check((maskOf(twoBar, kSnare) & 0x4000) == 0, "a 2-bar phrase has no pickup");
  }
}

void bassAndLeadEqualBase() {
  for (uint32_t press = 0; press < 64; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t level = 0; level < 3; ++level) {
          SynthPattern bassBase{}, leadBase{}, bassCorpus{}, leadCorpus{};
          DrumPatternSet dBase{}, dCorpus{};
          auto r = request(0, press, seed + press * 7u, bar, 4, 1, level);
          const bool a = GenreIdiom::apply(r, bassBase, leadBase, nullptr, &dBase);
          r.recipe = kCorpus;
          const bool b = GenreIdiom::apply(r, bassCorpus, leadCorpus, nullptr, &dCorpus);
          check(a && b, "both recipes have the UK garage idiom");
          check(GenreIdiom::variantForRequest(r) ==
                    GenreIdiom::variantFor(kMode, 0, GenreIdiom::mix(r.salt) >> 7, r.press),
                "recipe 36 picks the BASE template (same salt choice)");
          check(sameSynth(bassBase, bassCorpus), "bass of 36 equals UK garage BASE");
          check(sameSynth(leadBase, leadCorpus), "Synth B of 36 equals UK garage BASE");
        }
}

void otherRecipesUntouched() {
  // Other recipes in mode 13 have no idiom: apply writes nothing, drums stay as the route made them.
  for (uint8_t recipe : {static_cast<uint8_t>(1), static_cast<uint8_t>(8), static_cast<uint8_t>(9),
                         static_cast<uint8_t>(27), static_cast<uint8_t>(35), static_cast<uint8_t>(37)}) {
    SynthPattern bass{}, lead{};
    DrumPatternSet d{};
    d.voices[kKick].steps[8].hit = 1;
    const bool applied = GenreIdiom::apply(request(recipe, 3, 5, 0, 4, 1, 1), bass, lead, nullptr, &d);
    check(!applied, "other recipes of mode 13 have no idiom");
    check(maskOf(d, kKick) == 0x0100, "other recipes of mode 13 keep their drums");
  }
  // Recipe 36 in another mode never writes these drums.
  for (uint8_t mode : {static_cast<uint8_t>(7), static_cast<uint8_t>(14), static_cast<uint8_t>(9)}) {
    SynthPattern bass{}, lead{};
    DrumPatternSet d{};
    d.voices[kKick].steps[8].hit = 1;
    auto r = request(kCorpus, 3, 5, 0, 4, 1, 1);
    r.generativeMode = mode;
    GenreIdiom::apply(r, bass, lead, nullptr, &d);
    check(maskOf(d, kKick) == 0x0100, "recipe 36 outside mode 13 leaves the drums alone");
  }
}

void baseIdiomWritesNoDrums() {
  // UK garage BASE: the idiom writes bass and Synth B; the drums stay those of the route.
  for (uint32_t press = 0; press < 16; ++press) {
    SynthPattern bass{}, lead{};
    DrumPatternSet d{};
    d.voices[kKick].steps[8].hit = 1;  // a marker the idiom must keep
    const bool applied = GenreIdiom::apply(request(0, press, 5, 0, 4, 1, 1), bass, lead, nullptr, &d);
    check(applied, "UK garage BASE has its idiom");
    check(maskOf(d, kKick) == 0x0100 && maskOf(d, kClap) == 0, "BASE idiom leaves the drums alone");
  }
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  bassAndLeadEqualBase();
  otherRecipesUntouched();
  baseIdiomWritesNoDrums();
  if (failures) {
    std::printf("test_genre_lab_ukgarage_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_ukgarage_drums: PASS");
  return EXIT_SUCCESS;
}
