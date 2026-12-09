// Genre-lab recipe 33 (Chip "Corpus"): drums from genre tables (genre_lab_recipe33_drums.h).
// Every table entry is reachable, the hat kit changes on consecutive MATERIAL presses and Song
// TAKE (odd presses) reaches every kit, the snare roll closes a 4-bar phrase, and the noise
// channel rule holds: no hat on a step where the snare, the clap or the roll plays. Through
// GenreIdiom::apply, bass and Synth B of recipe 33 equal Chip BASE and BASE drums are untouched.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace d = GenreIdiom::genre_lab::recipe33;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kChip = 8;
constexpr uint8_t kCorpus = 33;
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

GenreIdiom::Request request(uint8_t recipe, uint32_t press, uint32_t deckSeed, uint8_t bar,
                            uint8_t phraseBars, uint8_t liveliness, uint8_t level) {
  GenreIdiom::Request r{};
  r.generativeMode = kChip;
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
  GenreIdiom::genre_lab::applyRecipe33Drums(r, drums);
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

bool isKickCell(uint16_t mask) {
  for (const auto& family : d::kFamilies)
    for (unsigned i = 0; i < family.kickCount; ++i)
      if (family.kicks[i].mask == mask) return true;
  return false;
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
              check((kick & 1u) != 0, "kick on step 0 in every bar");
              check(isKickCell(kick), "kick is a table cell");
              // The backbeat hits are the accented ones; ghosts and the roll are not.
              uint16_t backbeat = 0;
              for (int s = 0; s < 16; ++s)
                if ((a.voices[kSnare].steps[s].hit && a.voices[kSnare].steps[s].accent) ||
                    (a.voices[kClap].steps[s].hit && a.voices[kClap].steps[s].accent))
                  backbeat = static_cast<uint16_t>(backbeat | (1u << s));
              check(backbeat == d::kBackbeat || backbeat == d::kHalfTime,
                    "backbeat (UI 5, 13) or half-time (UI 9)");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check(maskOf(a, kMidTom) == 0 && maskOf(a, kHighTom) == 0, "no toms");
              const bool fillBar = bar == 3 && phrase == 4 && live != 0;
              if (fillBar)
                check(((maskOf(a, kSnare) | maskOf(a, kClap)) & d::kRollMask) == d::kRollMask,
                      "roll: snare (backbeat clap on 12) fills 12..15");
              else
                check(((maskOf(a, kSnare) | maskOf(a, kClap)) & d::kRollMask & ~backbeat &
                       ~static_cast<uint16_t>(0x8000)) == 0,
                      "no roll outside the last bar of a 4-bar phrase (UI 16 may be a ghost)");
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

// The rule the user asked to test on its own: one noise channel, so no closed or open hat on a
// step where the snare (backbeat, ghost or roll) or the clap plays, over every request.
void noiseChannelRule() {
  long cases = 0, collisionsAvoided = 0;
  for (uint32_t press = 0; press < 400; ++press)
    for (uint8_t bar : kBars)
      for (uint8_t live = 0; live < 3; ++live)
        for (uint8_t level = 0; level < 3; ++level) {
          DrumPatternSet p{};
          render(request(kCorpus, press, press * 2654435761u, bar, 4, live, level), p);
          const uint16_t noise = static_cast<uint16_t>(maskOf(p, kSnare) | maskOf(p, kClap));
          const uint16_t hats = static_cast<uint16_t>(maskOf(p, kClosedHat) | maskOf(p, kOpenHat));
          check((noise & hats) == 0, "noise channel: no hat under snare, clap or roll");
          // The kit would have played there: the rule really removed something.
          const d::HatKit& kit = d::kHatKits[d::hatKitFor(press)];
          if (level != 0 && (noise & (kit.closedMask | kit.openMask)) != 0) ++collisionsAvoided;
          ++cases;
        }
  check(collisionsAvoided > 0, "noise channel rule is exercised");
  // P1 NORMAL: eighth hats minus the backbeat (UI 5, 13); in the roll bar minus 13..16 too.
  DrumPatternSet p1{};
  render(request(kCorpus, 5, 3, 0, 4, 1, 0), p1);
  check(maskOf(p1, kClosedHat) == (0x5555 & ~d::kBackbeat), "P1: eighths silent on 5 and 13");
  DrumPatternSet roll{};
  render(request(kCorpus, 5, 3, 3, 4, 1, 0), roll);
  check(maskOf(roll, kClosedHat) == (0x5555 & ~d::kBackbeat & ~d::kRollMask),
        "P1 roll bar: hats rest under the roll");
  std::printf("noise channel cases: %ld (rule removed a hat in %ld)\n", cases, collisionsAvoided);
}

void everyTableEntryIsReachable() {
  std::set<uint16_t> kicks, ghosts, percs;
  std::set<uint32_t> kits;
  bool sawClapOnly = false, sawBoth = false, sawSnareOnly = false, sawHalfTime = false;
  for (uint32_t press = 0; press < 3000; ++press) {
    DrumPatternSet p{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), p);
    kicks.insert(maskOf(p, kKick));
    const uint16_t c = maskOf(p, kClap), s = maskOf(p, kSnare);
    const uint16_t backbeat = static_cast<uint16_t>((c | s) & (d::kBackbeat | d::kHalfTime));
    if (backbeat == d::kHalfTime) {
      sawHalfTime = true;
      check(((c | s) & ~d::kHalfTime) == 0, "half-time: no ghost notes");
    } else {
      ghosts.insert(static_cast<uint16_t>(s & ~d::kBackbeat));
    }
    percs.insert(maskOf(p, kRim));
    kits.insert(kitOf(p));
    if (c && !s) sawClapOnly = true;
    if (c && s) sawBoth = true;
    if (!c && s) sawSnareOnly = true;
  }
  unsigned kickCells = 0;
  for (const auto& family : d::kFamilies)
    for (unsigned i = 0; i < family.kickCount; ++i, ++kickCells)
      check(kicks.count(family.kicks[i].mask) == 1, "kick cell reachable");
  for (const auto& cell : d::kGhostCells) check(ghosts.count(cell.mask) == 1, "ghost cell reachable");
  for (const auto& cell : d::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(sawHalfTime, "half-time family reachable");
  check(kits.size() >= d::kHatKitCount, "every hat kit reachable");
  check(sawClapOnly && sawBoth && sawSnareOnly, "all three snare voices reachable");
  check(kicks.size() == kickCells && ghosts.size() == 4 && percs.size() == 4,
        "nothing outside the tables");
}

// Kit identity without the noise rule: the deck entry the press picked.
void consecutivePressesChangeTheKit() {
  uint8_t previous = 0xFF;
  for (uint32_t press = 1; press < 200; ++press) {
    const uint8_t kit = d::hatKitFor(press);
    check(kit != previous, "consecutive MATERIAL presses change the kit");
    previous = kit;
  }
  std::set<uint8_t> kits;
  for (uint32_t k = 0; k < 40; ++k) kits.insert(d::hatKitFor(2 * k + 1));
  check(kits.size() == d::kHatKitCount, "Song TAKE reaches every kit");
  // Rendered: two consecutive presses never give the same hats.
  uint32_t previousHats = 0xFFFFFFFFu;
  for (uint32_t press = 1; press < 200; ++press) {
    DrumPatternSet p{};
    render(request(kCorpus, press, press * 2654435761u, 0, 4, 1, 1), p);
    check(kitOf(p) != previousHats, "consecutive presses: different hats");
    previousHats = kitOf(p);
  }
}

void plainLevels() {
  for (uint32_t press = 0; press < 64; ++press) {
    DrumPatternSet p1{};
    render(request(kCorpus, press, 3, 0, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x0501 && maskOf(p1, kSnare) == d::kBackbeat && maskOf(p1, kClap) == 0,
          "P1 NORMAL: kick 1, 9, 11, snare alone on 5 and 13");
    check(maskOf(p1, kOpenHat) == 0 && maskOf(p1, kRim) == 0, "P1 NORMAL: eighth hats, no percussion");
    check(p1.voices[kKick].steps[0].accent && p1.voices[kKick].steps[8].accent &&
              !p1.voices[kKick].steps[10].accent,
          "P1 NORMAL: loud kicks on 1 and 9");
    DrumPatternSet p1Roll{};
    render(request(kCorpus, press, 3, 3, 4, 1, 0), p1Roll);
    check(maskOf(p1Roll, kSnare) == (d::kBackbeat | d::kRollMask), "P1 NORMAL: the roll still plays");
    check(p1Roll.voices[kSnare].steps[12].velocity == d::kVelSnare &&
              p1Roll.voices[kSnare].steps[15].velocity == d::kRollVelocity[3],
          "roll: backbeat keeps its velocity, the roll rises");
    DrumPatternSet calm{};
    render(request(kCorpus, press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0501 && maskOf(calm, kRim) == 0, "CALM: plain kick, no percussion");
    check((maskOf(calm, kSnare) | maskOf(calm, kClap)) == d::kBackbeat, "CALM: backbeat only, no roll");
    DrumPatternSet lively{};
    render(request(kCorpus, press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
  }
  // A single looping bar (G on STEPS) and a 2-bar phrase have no roll.
  DrumPatternSet loop{};
  render(request(kCorpus, 4, 3, GenreIdiom::kNoBarOrdinal, 4, 1, 0), loop);
  check((maskOf(loop, kSnare) & d::kRollMask) == 0x1000, "single bar: no roll");
  DrumPatternSet two{};
  render(request(kCorpus, 4, 3, 3, 2, 1, 0), two);
  check((maskOf(two, kSnare) & d::kRollMask) == 0x1000, "2-bar phrase: no roll");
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

// The product path: GenreIdiom::apply keeps the Chip idiom for recipe 33, writes the table
// drums after it, and leaves the drums of BASE alone.
void throughTheIdiom() {
  long cases = 0;
  for (uint32_t press = 0; press < 64; ++press)
    for (uint32_t seed : kSeeds)
      for (uint8_t bar : kBars)
        for (uint8_t live = 0; live < 3; ++live)
          for (uint8_t level = 0; level < 3; ++level) {
            const auto r = request(kCorpus, press, seed, bar, 4, live, level);
            DrumPatternSet viaApply{}, direct{};
            SynthPattern bass{}, lead{}, baseBass{}, baseLead{};
            check(GenreIdiom::apply(r, bass, lead, nullptr, &viaApply), "recipe 33 keeps the Chip idiom");
            render(r, direct);
            check(sameDrums(viaApply, direct), "apply writes the recipe 33 table drums");
            DrumPatternSet baseDrums{};
            baseDrums.voices[kKick].steps[3].hit = 1;
            baseDrums.voices[kKick].steps[3].velocity = 33;
            const DrumPatternSet before = baseDrums;
            check(GenreIdiom::apply(request(0, press, seed, bar, 4, live, level), baseBass, baseLead,
                                    nullptr, &baseDrums),
                  "Chip BASE has its idiom");
            check(sameSynth(bass, baseBass) && sameSynth(lead, baseLead),
                  "bass and Synth B equal Chip BASE");
            check(sameDrums(baseDrums, before), "Chip BASE: the idiom leaves the drums alone");
            // Without a drum set the recipe still writes bass and Synth B.
            SynthPattern noDrumBass{}, noDrumLead{};
            GenreIdiom::apply(r, noDrumBass, noDrumLead, nullptr, nullptr);
            check(sameSynth(noDrumBass, bass) && sameSynth(noDrumLead, lead), "no drum set: same synths");
            ++cases;
          }
  // Recipe 33 only in mode 8: another mode with recipe 33 does not get these drums.
  for (uint8_t mode : {static_cast<uint8_t>(0), static_cast<uint8_t>(2), static_cast<uint8_t>(10)}) {
    GenreIdiom::Request r = request(kCorpus, 3, 7, 1, 4, 1, 1);
    r.generativeMode = mode;
    DrumPatternSet p{};
    p.voices[kKick].steps[3].hit = 1;
    p.voices[kKick].steps[3].velocity = 33;
    const DrumPatternSet before = p;
    SynthPattern bass{}, lead{};
    GenreIdiom::apply(r, bass, lead, nullptr, &p);
    check(sameDrums(p, before), "recipe 33 drums only in mode 8");
  }
  std::printf("idiom path cases: %ld\n", cases);
}

}  // namespace

int main() {
  throughTheIdiom();
  invariantsOverTheMatrix();
  noiseChannelRule();
  everyTableEntryIsReachable();
  consecutivePressesChangeTheKit();
  plainLevels();
  if (failures) {
    std::printf("test_genre_lab_chip_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_chip_drums: PASS");
  return EXIT_SUCCESS;
}
