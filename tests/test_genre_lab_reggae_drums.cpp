// Genre-lab Reggae recipe 30: drums from genre tables (genre_lab_recipe30_drums.h).
// Reggae has no bass/lead idiom: apply() writes only the drums and returns false (as Rave 24).
// Every table entry is reachable, the hat kit changes on consecutive presses on the real
// MATERIAL path (deckSeed follows press) and on Song TAKE (odd presses), the kick and the
// backbeat always meet on UI 9, and rim percussion never lands on a backbeat step.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace g = GenreIdiom::genre_lab::reggae;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kReggae = 5;
constexpr uint8_t kCorpus = 30;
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

uint16_t maskAt(const DrumPatternSet& d, int voice, uint8_t velocity) {
  uint16_t m = 0;
  for (int s = 0; s < 16; ++s)
    if (d.voices[voice].steps[s].hit && d.voices[voice].steps[s].velocity == velocity)
      m = static_cast<uint16_t>(m | (1u << s));
  return m;
}

GenreIdiom::Request request(uint8_t recipe, uint32_t press, uint32_t deckSeed, uint8_t bar,
                            uint8_t phraseBars, uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kReggae;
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

void render(const GenreIdiom::Request& r, DrumPatternSet& drums) {
  GenreIdiom::genre_lab::applyRecipe30Drums(r, drums);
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

uint32_t kitOf(const DrumPatternSet& d) {
  return (static_cast<uint32_t>(maskOf(d, kClosedHat)) << 16) | maskOf(d, kOpenHat);
}

// The backbeat lane: snare hits, or rim hits at backbeat/ghost velocity (rim also carries
// percussion at its own velocity).
uint16_t backbeatOf(const DrumPatternSet& d) {
  return static_cast<uint16_t>(maskOf(d, kSnare) | maskAt(d, kRim, g::kVelRim) |
                               maskAt(d, kRim, g::kVelGhost));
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
              render(r, a);
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              const uint16_t kick = maskOf(a, kKick);
              const uint16_t backbeat = backbeatOf(a);
              check((kick & g::kDrop) != 0, "kick on UI 9 in every bar");
              check((backbeat & g::kDrop) != 0, "backbeat on UI 9 in every bar");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check(maskOf(a, kClap) == 0, "no clap in Reggae");
              const uint16_t perc = maskAt(a, kRim, g::kVelPerc);
              check((perc & backbeat) == 0 && (perc & g::kDrop) == 0,
                    "rim percussion never on a backbeat step");
              const bool fillBar = bar == 3 && phrase == 4 && live != 0;
              const uint16_t toms = static_cast<uint16_t>(maskOf(a, kMidTom) | maskOf(a, kHighTom));
              if (fillBar) {
                check(toms == g::kFillMask && maskOf(a, kHighTom) == 0x3000,
                      "fill: high toms UI 13-14, mid toms UI 15-16");
                check(((maskOf(a, kClosedHat) | maskOf(a, kOpenHat)) & g::kFillMask) == 0,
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
  std::set<uint16_t> kicks, backbeats, percs;
  std::set<uint32_t> kits;
  bool sawSnareOnly = false, sawRimOnly = false, sawBoth = false;
  for (uint32_t press = 0; press < 3000; ++press) {
    DrumPatternSet p{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), p);
    kicks.insert(maskOf(p, kKick));
    const uint16_t s = maskOf(p, kSnare);
    const uint16_t rim = static_cast<uint16_t>(maskAt(p, kRim, g::kVelRim) | maskAt(p, kRim, g::kVelGhost));
    backbeats.insert(static_cast<uint16_t>(s | rim));
    kits.insert(kitOf(p));
    if (s && !rim) sawSnareOnly = true;
    if (!s && rim) sawRimOnly = true;
    if (s && rim) sawBoth = true;
    // Percussion as drawn: the backbeat steps are subtracted, so compare against the cells.
    const uint16_t perc = maskAt(p, kRim, g::kVelPerc);
    for (const auto& cell : g::kPercCells)
      if (static_cast<uint16_t>(cell.mask & ~(s | rim)) == perc) percs.insert(cell.mask);
  }
  unsigned kickCells = 0;
  for (const auto& family : g::kFamilies)
    for (unsigned i = 0; i < family.kickCount; ++i, ++kickCells)
      check(kicks.count(family.kicks[i].mask) == 1, "kick cell reachable");
  for (const auto& cell : g::kBackbeatCells) check(backbeats.count(cell.mask) == 1, "backbeat cell reachable");
  for (const auto& cell : g::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == g::kHatKitCount, "every hat kit reachable");
  check(sawSnareOnly && sawRimOnly && sawBoth, "all three backbeat voices reachable");
  check(kicks.size() == kickCells && backbeats.size() == 4, "nothing outside the tables");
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
  check(kits.size() == g::kHatKitCount, "Song TAKE reaches every kit");
}

void plainLevels() {
  for (uint32_t press = 0; press < 64; ++press) {
    DrumPatternSet p1{};
    render(request(kCorpus, press, 3, 0, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x0100 && maskOf(p1, kSnare) == 0 && maskOf(p1, kRim) == 0x0100,
          "P1 NORMAL: one drop, kick and cross-stick on UI 9");
    check(maskOf(p1, kClosedHat) == 0x5555 && maskOf(p1, kOpenHat) == 0, "P1 NORMAL: eighth hats");
    DrumPatternSet p1Fill{};
    render(request(kCorpus, press, 3, 3, 4, 1, 0), p1Fill);
    check(maskOf(p1Fill, kHighTom) == 0x3000 && maskOf(p1Fill, kMidTom) == 0xC000,
          "P1 NORMAL: the fill closes the phrase");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0100 && maskOf(calm, kRim) == 0x0100 && maskOf(calm, kSnare) == 0,
          "CALM: one drop with cross-stick, no percussion");
    check(maskOf(calm, kMidTom) == 0 && maskOf(calm, kHighTom) == 0, "CALM: no fill");
    DrumPatternSet lively{};
    render(request(kCorpus, press, 3, 0, 4, 2, 1), lively);
    check(maskAt(lively, kRim, g::kVelPerc) != 0, "LIVELY: percussion always plays");
  }
}

// Through GenreIdiom::apply: Reggae/30 writes these drums and returns false (bass and Synth B
// stay the route's, as for BASE); BASE and the other Reggae recipes leave the drums alone.
void wiredThroughApply() {
  for (uint32_t press = 0; press < 32; ++press) {
    const auto r = request(kCorpus, press, press * 7u, static_cast<uint8_t>(press % 4), 4, 1, 1);
    DrumPatternSet direct{};
    render(r, direct);
    DrumPatternSet viaApply{};
    SynthPattern bass{}, lead{}, bass0{}, lead0{};
    check(!GenreIdiom::apply(r, bass, lead, nullptr, &viaApply), "Reggae 30: apply returns false");
    check(sameDrums(direct, viaApply), "Reggae 30: apply writes the table drums");
    auto base = r;
    base.recipe = 0;
    DrumPatternSet baseDrums{};
    check(!GenreIdiom::apply(base, bass0, lead0, nullptr, &baseDrums), "Reggae BASE: no idiom");
    check(sameSynth(bass, bass0) && sameSynth(lead, lead0), "bass and Synth B equal Reggae BASE");
  }
  for (uint8_t recipe : {static_cast<uint8_t>(0), static_cast<uint8_t>(5), static_cast<uint8_t>(10),
                         static_cast<uint8_t>(11)}) {
    GenreIdiom::Request r = request(recipe, 3, 7, 1, 4, 1, 1);
    DrumPatternSet d{};
    d.voices[kKick].steps[3].hit = 1;
    d.voices[kKick].steps[3].velocity = 33;
    DrumPatternSet before = d;
    SynthPattern bass{}, lead{};
    GenreIdiom::apply(r, bass, lead, nullptr, &d);
    check(sameDrums(d, before), "Reggae BASE and recipes 5/10/11: the idiom leaves the drums alone");
  }
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  wiredThroughApply();
  if (failures) {
    std::printf("test_genre_lab_reggae_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_reggae_drums: PASS");
  return EXIT_SUCCESS;
}
