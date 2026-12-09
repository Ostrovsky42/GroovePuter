// Genre-lab HipHop recipe 34: drums from boom-bap genre tables (genre_lab_recipe34_drums.h).
// Every table entry is reachable, the hat kit changes on consecutive MATERIAL presses and Song
// TAKE (odd presses) reaches every kit, ghosts always play on the snare, percussion never sits
// on a snare or fill step, P1 NORMAL / CALM / LIVELY follow the approved tables. Everything goes
// through GenreIdiom::apply: bass and Synth B of 34 equal HipHop BASE, and BASE, Golden Era (16)
// and Dusty Jazz (17) leave the drums alone (the HipHop idiom writes no drums).
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace t = GenreIdiom::genre_lab::hiphop;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kHipHop = 11;
constexpr uint8_t kCorpus = 34;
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
  r.generativeMode = kHipHop;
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
              a.voices[kMidTom].steps[2].hit = 1;  // stale material is cleared
              check(render(r, a), "recipe 34 has the HipHop idiom");
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              const uint16_t snare = maskOf(a, kSnare), clap = maskOf(a, kClap);
              check((maskOf(a, kKick) & 0x0401) == 0x0401, "kick on UI 1 and 11 in every bar");
              check(((snare | clap) & 0x1010) == 0x1010, "backbeat on UI 5 and 13 in every bar");
              check((clap & ~0x1010) == 0, "clap only on the backbeat (ghosts stay on the snare)");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check((maskOf(a, kRim) & (snare | clap)) == 0, "percussion never on a snare step");
              check(maskOf(a, kMidTom) == 0 && maskOf(a, kHighTom) == 0, "no toms");
              const bool fill = bar != GenreIdiom::kNoBarOrdinal && phrase >= 4 && bar % 4 == 3 && live != 0;
              // Only the fill puts the snare on UI 15 and 16 together; hats leave the fill alone.
              check(((snare & 0xC000) == 0xC000) == fill,
                    "pickup on UI 15-16 exactly in the last bar of a 4-bar phrase, never CALM");
              if (fill)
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
  bool sawClapOnly = false, sawBoth = false, sawSnareOnly = false;
  for (uint32_t press = 0; press < 3000; ++press) {
    DrumPatternSet d{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), d);
    kicks.insert(maskOf(d, kKick));
    const uint16_t c = maskOf(d, kClap), s = maskOf(d, kSnare);
    snares.insert(static_cast<uint16_t>(c | s));
    kits.insert(kitOf(d));
    if (c && (s & 0x1010) == 0) sawClapOnly = true;
    if (c && (s & 0x1010) == 0x1010) sawBoth = true;
    if (!c) sawSnareOnly = true;
    // Percussion before the snare mask: render without a snare overlap by reading the raw
    // cell, i.e. the rim mask plus whatever the snare hid.
    const uint16_t rim = maskOf(d, kRim);
    for (const auto& cell : t::kPercCells)
      if (rim == (cell.mask & ~(c | s))) percs.insert(cell.mask);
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
    check(maskOf(p1, kKick) == 0x0401 && maskOf(p1, kSnare) == 0x1010 && maskOf(p1, kClap) == 0,
          "P1 NORMAL: kick 1 and 11, snare on 5 and 13");
    check(maskOf(p1, kClosedHat) == 0x5555 && maskOf(p1, kOpenHat) == 0, "P1 NORMAL: eighth hats");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion");
    DrumPatternSet p1Fill{};
    render(request(kCorpus, press, 3, 3, 4, 1, 0), p1Fill);
    check(maskOf(p1Fill, kSnare) == 0xD010, "P1 NORMAL keeps the pickup in the last bar");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0401 && maskOf(calm, kSnare) == 0x1010 &&
              maskOf(calm, kClap) == 0 && maskOf(calm, kRim) == 0,
          "CALM: plain kick and backbeat, no fill, no percussion");
    DrumPatternSet lively{};
    render(request(kCorpus, press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays (bar 1)");
  }
}

void bassAndLeadEqualBase() {
  for (uint32_t press = 0; press < 64; ++press)
    for (uint8_t bar : kBars)
      for (uint8_t live = 0; live < 3; ++live)
        for (uint8_t level = 0; level < 3; ++level) {
          SynthPattern bassBase{}, leadBase{}, bassCorpus{}, leadCorpus{};
          DrumPatternSet dBase{}, dCorpus{};
          auto r = request(0, press, press * 7u, bar, 4, live, level);
          const bool a = GenreIdiom::apply(r, bassBase, leadBase, nullptr, &dBase);
          r.recipe = kCorpus;
          const bool b = GenreIdiom::apply(r, bassCorpus, leadCorpus, nullptr, &dCorpus);
          check(a && b, "both recipes have the HipHop idiom");
          check(sameSynth(bassBase, bassCorpus), "bass of 34 equals HipHop BASE");
          check(sameSynth(leadBase, leadCorpus), "Synth B of 34 equals HipHop BASE");
        }
}

void otherRecipesKeepTheirDrums() {
  for (uint8_t recipe : {static_cast<uint8_t>(0), static_cast<uint8_t>(16), static_cast<uint8_t>(17)})
    for (uint8_t bar : kBars) {
      DrumPatternSet d{};
      d.voices[kKick].steps[3].hit = 1;
      d.voices[kKick].steps[3].velocity = 33;
      const DrumPatternSet before = d;
      render(request(recipe, 3, 7, bar, 4, 1, 1), d);
      check(sameDrums(d, before), "HipHop BASE, 16 and 17: the idiom leaves the drums alone");
    }
  // Another mode with recipe 34 never reaches the HipHop tables.
  GenreIdiom::Request r = request(kCorpus, 3, 7, 0, 4, 1, 1);
  r.generativeMode = 15;  // LoFi
  DrumPatternSet d{};
  d.voices[kKick].steps[3].hit = 1;
  const DrumPatternSet before = d;
  render(r, d);
  check(sameDrums(d, before), "recipe 34 in another mode leaves the drums alone");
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
    std::printf("test_genre_lab_hiphop_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_hiphop_drums: PASS");
  return EXIT_SUCCESS;
}
