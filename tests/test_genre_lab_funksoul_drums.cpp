// Genre-lab FunkSoul recipe 35: drums from genre tables (genre_lab_recipe35_drums.h).
// Every table entry is reachable, the hat kit changes on consecutive MATERIAL presses and Song
// TAKE (odd presses) reaches every kit, ghosts stay on the snare, the clap only plays the
// backbeat, percussion never lands on a snare or fill step, and the snare pickup closes a
// 4-bar phrase. Through GenreIdiom::apply: recipe 35 keeps the FunkSoul idiom, so bass and
// Synth B equal FunkSoul BASE, the drums are exactly applyRecipe35Drums, and BASE leaves the
// drums alone.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace f = GenreIdiom::genre_lab::funksoul;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kFunkSoul = 12;
constexpr uint8_t kCorpus = 35;
constexpr uint16_t kBackbeat = 0x1010;
constexpr uint16_t kFill = 0xE000;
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

GenreIdiom::Request request(uint32_t press, uint32_t deckSeed, uint8_t bar, uint8_t phraseBars,
                            uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kFunkSoul;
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

void render(const GenreIdiom::Request& r, DrumPatternSet& drums) {
  // Stale material from an earlier bar must not survive.
  drums.voices[kMidTom].steps[5].hit = 1;
  drums.voices[kKick].steps[4].hit = 1;
  GenreIdiom::genre_lab::applyRecipe35Drums(r, drums);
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

uint32_t kitOf(const DrumPatternSet& p) {
  return (static_cast<uint32_t>(maskOf(p, kClosedHat)) << 16) | maskOf(p, kOpenHat);
}

bool inCells(uint16_t mask, const f::Cell* cells, unsigned n) {
  for (unsigned i = 0; i < n; ++i)
    if (cells[i].mask == mask) return true;
  return false;
}

constexpr uint32_t kSeeds[] = {0u, 1u, 7u, 0xFFFFu};
constexpr uint8_t kBars[] = {GenreIdiom::kNoBarOrdinal, 0, 1, 2, 3};

void invariantsOverTheMatrix() {
  long cases = 0;
  for (uint32_t press = 0; press < 64; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t phrase : {static_cast<uint8_t>(0), static_cast<uint8_t>(2), static_cast<uint8_t>(4)})
          for (uint8_t live = 0; live < 3; ++live)
            for (uint8_t level = 0; level < 3; ++level) {
              const auto r = request(press, seed, bar, phrase, live, level);
              DrumPatternSet a{};
              DrumPatternSet b{};
              render(r, a);
              render(r, b);
              check(sameDrums(a, b), "same request -> same drums");
              const uint16_t kick = maskOf(a, kKick);
              const uint16_t snare = maskOf(a, kSnare);
              const uint16_t clap = maskOf(a, kClap);
              const bool fillBar = bar == 3 && phrase != 2 && live != 0;
              check((kick & 1u) != 0, "kick on the One in every bar");
              check((kick & kBackbeat) == 0, "no kick on the backbeat");
              check(inCells(kick, f::kKickCells, 6) || kick == f::kCalmKick, "kick from the table");
              check((clap & ~kBackbeat) == 0, "the clap only plays the backbeat");
              check(((snare | clap) & kBackbeat) == kBackbeat, "backbeat on UI 5 and 13");
              const uint16_t keep = fillBar ? static_cast<uint16_t>(~kFill) : 0xFFFFu;
              bool fromTable = static_cast<uint16_t>(snare | kBackbeat) == f::kCalmSnare && live == 0;
              for (const auto& cell : f::kSnareCells)
                if (static_cast<uint16_t>((snare | kBackbeat) & keep) ==
                    static_cast<uint16_t>(cell.mask & keep))
                  fromTable = true;
              check(fromTable, "snare from the table");
              for (int s = 0; s < 16; ++s) {
                const DrumStep& st = a.voices[kSnare].steps[s];
                if (!st.hit || (kBackbeat >> s & 1u) || (fillBar && (kFill >> s & 1u))) continue;
                check(st.velocity == f::kVelGhost && !st.accent, "ghosts are quiet, unaccented");
              }
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check(maskOf(a, kMidTom) == 0 && maskOf(a, kHighTom) == 0, "no toms");
              const uint16_t rim = maskOf(a, kRim);
              check((rim & (snare | clap)) == 0, "percussion never on a snare step");
              if (fillBar) {
                check((snare & kFill) == kFill, "fill: snare pickup on UI 14..16");
                check(a.voices[kSnare].steps[13].velocity == 64 &&
                          a.voices[kSnare].steps[14].velocity == 84 &&
                          a.voices[kSnare].steps[15].velocity == 104,
                      "fill: rising velocities");
                check(((maskOf(a, kClosedHat) | maskOf(a, kOpenHat)) & kFill) == 0,
                      "fill: hats rest under the pickup");
                check((rim & kFill) == 0, "fill: no percussion under the pickup");
              }
              if (live == 2) check(rim != 0, "LIVELY: percussion always plays");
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
    render(request(press, press * 2654435761u, 0, 4, 1, 1), p);
    kicks.insert(maskOf(p, kKick));
    const uint16_t c = maskOf(p, kClap), s = maskOf(p, kSnare);
    snares.insert(static_cast<uint16_t>(s | c));
    percs.insert(maskOf(p, kRim));
    kits.insert(kitOf(p));
    const bool clapBeat = (c & kBackbeat) != 0, snareBeat = (s & kBackbeat) != 0;
    if (clapBeat && !snareBeat) sawClapOnly = true;
    if (clapBeat && snareBeat) sawBoth = true;
    if (!clapBeat && snareBeat) sawSnareOnly = true;
  }
  for (const auto& cell : f::kKickCells) check(kicks.count(cell.mask) == 1, "kick cell reachable");
  for (const auto& cell : f::kSnareCells) check(snares.count(cell.mask) == 1, "snare cell reachable");
  for (const auto& cell : f::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == f::kHatKitCount, "every hat kit reachable");
  check(sawClapOnly && sawBoth && sawSnareOnly, "all three backbeat voices reachable");
  check(kicks.size() == 6 && snares.size() == 6, "nothing outside the tables");
}

void consecutivePressesChangeTheKit() {
  uint32_t previous = 0xFFFFFFFFu;
  for (uint32_t press = 1; press < 200; ++press) {
    DrumPatternSet p{};
    render(request(press, press * 2654435761u, 0, 4, 1, 1), p);
    check(kitOf(p) != previous, "consecutive MATERIAL presses change the kit");
    previous = kitOf(p);
  }
  std::set<uint32_t> kits;
  for (uint32_t k = 0; k < 40; ++k) {
    DrumPatternSet p{};
    render(request(2 * k + 1, 0, 0, 4, 1, 1), p);
    kits.insert(kitOf(p));
  }
  check(kits.size() == f::kHatKitCount, "Song TAKE reaches every kit");
}

void plainLevels() {
  for (uint32_t press = 0; press < 64; ++press) {
    DrumPatternSet p1{};
    render(request(press, 3, 0, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x0405, "P1 NORMAL: kick UI 1, 3, 11");
    check(maskOf(p1, kSnare) == 0x1290 && maskOf(p1, kClap) == 0,
          "P1 NORMAL: snare 5, 13 + ghosts 8, 10, no clap");
    check(maskOf(p1, kClosedHat) == 0xBFFF && maskOf(p1, kOpenHat) == 0x4000,
          "P1 NORMAL: sixteenths, open on UI 15");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion");
    DrumPatternSet p1Fill{};
    render(request(press, 3, 3, 4, 1, 0), p1Fill);
    check((maskOf(p1Fill, kSnare) & kFill) == kFill, "P1 NORMAL: the pickup still plays");
    DrumPatternSet calm{};
    render(request(press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0101 && maskOf(calm, kRim) == 0, "CALM: kick 1, 9, no percussion");
    check((maskOf(calm, kSnare) | maskOf(calm, kClap)) == kBackbeat, "CALM: backbeat only, no fill");
  }
}

bool applyWith(const GenreIdiom::Request& r, DrumPatternSet& drums, SynthPattern& bass,
                         SynthPattern& lead) {
  return GenreIdiom::apply(r, bass, lead, nullptr, &drums);
}

void applyKeepsBaseBassAndLead() {
  long cases = 0;
  for (uint32_t press = 0; press < 64; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t phrase : {static_cast<uint8_t>(2), static_cast<uint8_t>(4)})
          for (uint8_t live = 0; live < 3; ++live)
            for (uint8_t level = 0; level < 3; ++level) {
              const auto r = request(press, seed, bar, phrase, live, level);
              DrumPatternSet viaApply{};
              SynthPattern bass{}, lead{};
              check(applyWith(r, viaApply, bass, lead), "recipe 35 keeps the FunkSoul idiom");
              DrumPatternSet direct{};
              render(r, direct);
              check(sameDrums(viaApply, direct), "apply writes exactly the recipe 35 drums");
              GenreIdiom::Request base = r;
              base.recipe = 0;
              DrumPatternSet baseDrums{};
              baseDrums.voices[kKick].steps[3].hit = 1;
              baseDrums.voices[kKick].steps[3].velocity = 33;
              const DrumPatternSet before = baseDrums;
              SynthPattern baseBass{}, baseLead{};
              check(applyWith(base, baseDrums, baseBass, baseLead), "FunkSoul BASE idiom");
              check(sameSynth(bass, baseBass) && sameSynth(lead, baseLead),
                    "bass and Synth B equal FunkSoul BASE");
              check(sameDrums(baseDrums, before), "FunkSoul BASE: the idiom leaves the drums alone");
              SynthPattern noBass{}, noLead{};
              check(GenreIdiom::apply(r, noBass, noLead, nullptr, nullptr),
                    "no drum destination: idiom only");
              check(sameSynth(noBass, bass) && sameSynth(noLead, lead), "drums do not move bass/lead");
              ++cases;
            }
  std::printf("apply cases: %ld\n", cases);
}

void otherRecipesKeepTheirDrums() {
  // Another mode's recipe number on FunkSoul has no idiom and touches nothing; Darksynth 28
  // still writes its own drums, never these.
  for (uint8_t recipe : {static_cast<uint8_t>(28), static_cast<uint8_t>(34), static_cast<uint8_t>(36)}) {
    GenreIdiom::Request r = request(3, 7, 1, 4, 1, 1);
    r.recipe = recipe;
    DrumPatternSet p{};
    p.voices[kKick].steps[3].hit = 1;
    p.voices[kKick].steps[3].velocity = 33;
    const DrumPatternSet before = p;
    SynthPattern bass{}, lead{};
    GenreIdiom::apply(r, bass, lead, nullptr, &p);
    check(sameDrums(p, before), "FunkSoul with a foreign recipe keeps its drums");
  }
  GenreIdiom::Request dark = request(3, 7, 1, 4, 1, 1);
  dark.generativeMode = 2;
  dark.recipe = 28;
  DrumPatternSet viaDark{}, funk{};
  SynthPattern bass{}, lead{};
  GenreIdiom::apply(dark, bass, lead, nullptr, &viaDark);
  render(request(3, 7, 1, 4, 1, 1), funk);
  check(!sameDrums(viaDark, funk), "Darksynth 28 keeps its own drums");
}

}  // namespace

int main() {
  invariantsOverTheMatrix();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  applyKeepsBaseBassAndLead();
  otherRecipesKeepTheirDrums();
  if (failures) {
    std::printf("test_genre_lab_funksoul_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_funksoul_drums: PASS");
  return EXIT_SUCCESS;
}
