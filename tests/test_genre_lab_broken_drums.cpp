// Genre-lab Broken recipe 32: drums from genre tables (genre_lab_recipe32_drums.h).
// Every table entry is reachable, the hat kit changes on consecutive MATERIAL presses and Song
// TAKE (odd presses) reaches every kit, the fill closes a 4-bar phrase, percussion never sits
// on a snare step, P1 NORMAL is the canon and CALM is plain; bass and Synth B of recipe 32
// equal Broken BASE (the same idiom writes them) and the other Broken recipes keep their drums.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace b = GenreIdiom::genre_lab::broken;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kBroken = 7;
constexpr uint8_t kCorpus = 32;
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
  r.generativeMode = kBroken;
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

bool sameSynth(const SynthPattern& x, const SynthPattern& y) {
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    const SynthStep& p = x.steps[s];
    const SynthStep& q = y.steps[s];
    if (p.note != q.note || p.slide != q.slide || p.accent != q.accent || p.ghost != q.ghost ||
        p.velocity != q.velocity || p.timing != q.timing || p.fx != q.fx ||
        p.fxParam != q.fxParam || p.probability != q.probability)
      return false;
  }
  return true;
}

bool sameDrums(const DrumPatternSet& x, const DrumPatternSet& y) {
  for (int v = 0; v < DrumPatternSet::kVoices; ++v)
    for (int s = 0; s < 16; ++s) {
      const DrumStep& p = x.voices[v].steps[s];
      const DrumStep& q = y.voices[v].steps[s];
      if (p.hit != q.hit || p.velocity != q.velocity || p.accent != q.accent ||
          p.probability != q.probability || p.timing != q.timing)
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
              DrumPatternSet x{};
              DrumPatternSet y{};
              y.voices[kMidTom].steps[2].hit = 1;  // stale content is cleared
              SynthPattern bassA{}, leadA{}, bassB{}, leadB{};
              check(render(r, x, &bassA, &leadA), "recipe 32 keeps the Broken idiom");
              render(r, y);
              check(sameDrums(x, y), "same request -> same drums");
              DrumPatternSet base{};
              render(request(0, press, seed, bar, phrase, live, level), base, &bassB, &leadB);
              check(sameSynth(bassA, bassB) && sameSynth(leadA, leadB),
                    "bass and Synth B equal Broken BASE");
              const uint16_t kick = maskOf(x, kKick);
              check((kick & 0x0001) == 0x0001, "kick on the one in every bar");
              check((kick & 0x1110) == 0, "no kick on beats 2, 3 and 4");
              const uint16_t sn = static_cast<uint16_t>(maskOf(x, kSnare) | maskOf(x, kClap));
              check((sn & 0x1010) == 0x1010, "backbeat on 2 and 4");
              check((maskOf(x, kClosedHat) & maskOf(x, kOpenHat)) == 0, "CH and OH never share a step");
              check((maskOf(x, kRim) & sn) == 0, "percussion never on a snare or clap step");
              const bool plain = live == 0 || (level == 0 && live == 1);
              const bool fill = bar != GenreIdiom::kNoBarOrdinal && phrase == 4 && bar == 3 && !plain;
              check(maskOf(x, kHighTom) == (fill ? 0x8000 : 0), "high tom only as the fill");
              check(maskOf(x, kMidTom) == 0, "no mid tom");
              if (fill) check((maskOf(x, kSnare) & 0x6000) == 0x6000, "fill: snare on 13 and 14");
              if (plain) check(maskOf(x, kRim) == 0, "plain levels: no percussion");
              if (live == 2) check(maskOf(x, kRim) != 0, "LIVELY: percussion always plays");
              for (int v = 0; v < DrumPatternSet::kVoices; ++v)
                for (int s = 0; s < 16; ++s) {
                  const DrumStep& st = x.voices[v].steps[s];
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
    // Percussion is the cell minus the snare steps of the same bar.
    const uint16_t sn = static_cast<uint16_t>(c | s);
    const uint16_t rim = maskOf(d, kRim);
    for (const auto& cell : b::kPercCells)
      if (static_cast<uint16_t>(cell.mask & ~sn) == rim) percs.insert(cell.mask);
    kits.insert(kitOf(d));
    if (c && !s) sawClapOnly = true;
    if (c && s) sawBoth = true;
    if (!c && s) sawSnareOnly = true;
  }
  for (const auto& cell : b::kKickCells) check(kicks.count(cell.mask) == 1, "kick cell reachable");
  for (const auto& cell : b::kSnareCells) check(snares.count(cell.mask) == 1, "snare cell reachable");
  for (const auto& cell : b::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == b::kHatKitCount, "every hat kit reachable");
  check(sawClapOnly && sawBoth && sawSnareOnly, "all three snare voices reachable");
  check(kicks.size() == 5 && snares.size() == 4, "nothing outside the tables");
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
  check(kits.size() == b::kHatKitCount, "Song TAKE reaches every kit");
}

void plainLevels() {
  for (uint32_t press = 0; press < 64; ++press) {
    DrumPatternSet p1{};
    render(request(kCorpus, press, 3, 3, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x0481, "P1 NORMAL: kick 1, 8, 11");
    check(maskOf(p1, kClap) == 0x1010 && maskOf(p1, kSnare) == 0x1010, "P1 NORMAL: snare + clap on 2 and 4");
    check(maskOf(p1, kClosedHat) == 0xBFFF && maskOf(p1, kOpenHat) == 0x4000,
          "P1 NORMAL: sixteenths, open hat on 15");
    check(maskOf(p1, kRim) == 0 && maskOf(p1, kMidTom) == 0 && maskOf(p1, kHighTom) == 0,
          "P1 NORMAL: no percussion, no fill");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0481 && maskOf(calm, kRim) == 0 && maskOf(calm, kHighTom) == 0,
          "CALM: plain kick, no percussion, no fill");
    check((maskOf(calm, kSnare) | maskOf(calm, kClap)) == 0x1010, "CALM: backbeat only");
  }
}

void otherRecipesKeepTheirDrums() {
  for (uint8_t recipe : {0, 1, 2, 3, 8, 9}) {
    DrumPatternSet p{};
    p.voices[kKick].steps[3].hit = 1;
    p.voices[kKick].steps[3].velocity = 33;
    const DrumPatternSet before = p;
    render(request(recipe, 3, 7, 1, 4, 1, 1), p);
    check(sameDrums(p, before), "other Broken recipes: the idiom leaves the drums alone");
  }
  // Recipe 32 in another genre does not write these drums.
  GenreIdiom::Request r = request(kCorpus, 3, 7, 1, 4, 1, 1);
  r.generativeMode = 3;  // Electro
  DrumPatternSet p{};
  p.voices[kKick].steps[3].hit = 1;
  p.voices[kKick].steps[3].velocity = 33;
  const DrumPatternSet before = p;
  render(r, p);
  check(sameDrums(p, before), "recipe 32 outside Broken leaves the drums alone");
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  otherRecipesKeepTheirDrums();
  if (failures) {
    std::printf("test_genre_lab_broken_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_broken_drums: PASS");
  return EXIT_SUCCESS;
}
