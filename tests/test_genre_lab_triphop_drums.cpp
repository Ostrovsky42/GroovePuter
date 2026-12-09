// Genre-lab Trip-Hop recipe 31: drums from genre tables (genre_lab_recipe31_drums.h).
// Same checks as Electro 26: every table entry is reachable, the hat kit changes on consecutive
// presses on the real MATERIAL path (deckSeed follows press) and Song TAKE reaches every kit;
// plus the Trip-Hop decisions: ghosts are snare only, percussion skips snare steps, timing 0.
// Trip-Hop has no bass/lead idiom: apply() writes only the drums and returns false, so bass and
// Synth B stay those of the Stage 7 composition, exactly as for BASE.
#include "arduino_compat.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../src/generation/idiom/genre_idiom.h"

SerialMock Serial;
SDMock SD;

namespace {

namespace t = GenreIdiom::genre_lab::triphop;
enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
constexpr uint8_t kMode = 6;
constexpr uint8_t kCorpus = 31;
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

SynthPattern markedSynth(int note) {
  SynthPattern p{};
  p.steps[2].note = static_cast<int8_t>(note);
  p.steps[9].note = static_cast<int8_t>(note + 3);
  return p;
}

bool sameSynth(const SynthPattern& a, const SynthPattern& b) {
  for (int s = 0; s < 16; ++s)
    if (a.steps[s].note != b.steps[s].note || a.steps[s].slide != b.steps[s].slide ||
        a.steps[s].accent != b.steps[s].accent)
      return false;
  return true;
}

// The real path: GenreIdiom::apply, as the Stage 7 route calls it when G replaces drums.
void render(const GenreIdiom::Request& r, DrumPatternSet& drums) {
  // Stale material must be cleared by the recipe.
  drums.voices[kMidTom].steps[5].hit = 1;
  drums.voices[kKick].steps[4].hit = 1;
  SynthPattern bass = markedSynth(40);
  SynthPattern lead = markedSynth(60);
  const SynthPattern bassBefore = bass, leadBefore = lead;
  const bool applied = GenreIdiom::apply(r, bass, lead, nullptr, &drums);
  check(!applied, "recipe 31: apply writes drums only and returns false");
  check(sameSynth(bass, bassBefore) && sameSynth(lead, leadBefore),
        "recipe 31: bass and Synth B stay as the composition made them (BASE)");
  DrumPatternSet direct{};
  GenreIdiom::genre_lab::applyRecipe31Drums(r, direct);
  bool same = true;
  for (int v = 0; v < DrumPatternSet::kVoices; ++v)
    for (int s = 0; s < 16; ++s)
      same = same && drums.voices[v].steps[s].hit == direct.voices[v].steps[s].hit &&
             drums.voices[v].steps[s].velocity == direct.voices[v].steps[s].velocity;
  check(same, "apply writes exactly the table drums");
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
              const uint16_t kick = maskOf(a, kKick), snare = maskOf(a, kSnare);
              const uint16_t clap = maskOf(a, kClap), rim = maskOf(a, kRim);
              check((kick & 0x0001) == 0x0001, "kick on the one in every bar");
              check((kick & 0x1010) == 0, "no kick on the backbeat");
              check(((snare | clap) & 0x1010) == 0x1010, "backbeat on 2 and 4");
              check((clap & ~0x1010) == 0, "the clap plays the backbeat only: ghosts are snare");
              check((rim & (snare | clap)) == 0, "percussion skips snare steps");
              check((maskOf(a, kClosedHat) & maskOf(a, kOpenHat)) == 0, "CH and OH never share a step");
              check((maskOf(a, kMidTom) | maskOf(a, kHighTom)) == 0, "no toms in Trip-Hop");
              const bool fill = bar != GenreIdiom::kNoBarOrdinal && phrase == 4 && bar == 3 &&
                                live != 0 && !(level == 0 && live == 1);
              if (fill) {
                check((snare & 0xC000) == 0xC000, "pickup on 15 and 16 into the next phrase");
                check(((maskOf(a, kClosedHat) | maskOf(a, kOpenHat)) & 0xE000) == 0,
                      "hats rest under the pickup");
              } else {
                check((snare & ~0xDA10) == 0, "outside the fill only table ghosts");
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
  std::set<uint16_t> kicks, snares, percs;
  std::set<uint32_t> kits;
  bool sawClapOnly = false, sawBoth = false, sawSnareOnly = false;
  for (uint32_t press = 0; press < 3000; ++press) {
    DrumPatternSet d{};
    render(request(press, press * 2654435761u, 0, 4, 1, 1), d);
    kicks.insert(maskOf(d, kKick));
    const uint16_t c = maskOf(d, kClap), s = maskOf(d, kSnare);
    const uint16_t cell = static_cast<uint16_t>(c | s);
    snares.insert(cell);
    // Percussion skips snare steps: map the heard mask back to its table cell.
    const uint16_t rim = maskOf(d, kRim);
    for (const auto& p : t::kPercCells)
      if (static_cast<uint16_t>(p.mask & ~cell) == rim && (rim != 0 || p.mask == 0))
        percs.insert(p.mask);
    kits.insert(kitOf(d));
    const bool backClap = (c & 0x1010) == 0x1010, backSnare = (s & 0x1010) == 0x1010;
    if (backClap && !backSnare) sawClapOnly = true;
    if (backClap && backSnare) sawBoth = true;
    if (!backClap && backSnare) sawSnareOnly = true;
  }
  for (const auto& cell : t::kKickCells) check(kicks.count(cell.mask) == 1, "kick cell reachable");
  for (const auto& cell : t::kSnareCells) check(snares.count(cell.mask) == 1, "snare cell reachable");
  for (const auto& cell : t::kPercCells) check(percs.count(cell.mask) == 1, "percussion cell reachable");
  check(kits.size() == t::kHatKitCount, "every hat kit reachable");
  check(sawClapOnly && sawBoth && sawSnareOnly, "all three backbeat voices reachable");
  check(kicks.size() == 5 && snares.size() == 4, "nothing outside the tables");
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
    render(request(press, 3, 3, 4, 1, 0), p1);
    check(maskOf(p1, kKick) == 0x0481, "P1 NORMAL: kick 1, 8, 11");
    check(maskOf(p1, kSnare) == 0x1010 && maskOf(p1, kClap) == 0, "P1 NORMAL: snare alone on 2 and 4");
    check(maskOf(p1, kClosedHat) == 0x5555 && maskOf(p1, kOpenHat) == 0, "P1 NORMAL: eighths");
    check(maskOf(p1, kRim) == 0, "P1 NORMAL: no percussion, no fill");
    DrumPatternSet calm{};
    render(request(press, 3, 3, 4, 0, 1), calm);
    check(maskOf(calm, kKick) == 0x0481 && maskOf(calm, kRim) == 0, "CALM: plain kick, no percussion");
    check((maskOf(calm, kSnare) | maskOf(calm, kClap)) == 0x1010, "CALM: backbeat only, no fill");
    DrumPatternSet lively{};
    render(request(press, 3, 0, 4, 2, 1), lively);
    check(maskOf(lively, kRim) != 0, "LIVELY: percussion always plays");
    DrumPatternSet livelyFill{};
    render(request(press, 3, 3, 4, 2, 1), livelyFill);
    check(maskOf(livelyFill, kRim) != 0, "LIVELY: percussion plays in the fill bar too");
  }
}

void otherRecipesKeepTheirDrums() {
  // Trip-Hop BASE and every other recipe id in Trip-Hop: the idiom leaves drums and synths alone.
  // Recipe 31 in other modes (Hip-Hop, Funk/Soul, Lo-Fi share the Trip-Hop preset) is not ours.
  struct Case { uint8_t mode, recipe; };
  const Case cases[] = {{kMode, 0}, {kMode, 24}, {kMode, 30}, {kMode, 32}, {11, kCorpus},
                        {12, kCorpus}, {15, kCorpus}, {4, kCorpus}};
  for (const Case& c : cases) {
    GenreIdiom::Request r = request(3, 7, 1, 4, 1, 1);
    r.generativeMode = c.mode;
    r.recipe = c.recipe;
    DrumPatternSet d{};
    d.voices[kKick].steps[3].hit = 1;
    d.voices[kKick].steps[3].velocity = 33;
    const DrumPatternSet before = d;
    SynthPattern bass{}, lead{};
    GenreIdiom::apply(r, bass, lead, nullptr, &d);
    check(sameDrums(d, before), "only Trip-Hop recipe 31 writes these drums");
  }
  // Bass and Synth B of recipe 31 equal Trip-Hop BASE at the idiom level (both: no idiom).
  for (uint32_t press = 0; press < 32; ++press)
    for (uint8_t bar : kBars) {
      GenreIdiom::Request base = request(press, press, bar, 4, 1, 1);
      base.recipe = 0;
      const GenreIdiom::Request corpus = request(press, press, bar, 4, 1, 1);
      SynthPattern b0 = markedSynth(40), l0 = markedSynth(60), b1 = markedSynth(40), l1 = markedSynth(60);
      DrumPatternSet d0{}, d1{};
      const bool a0 = GenreIdiom::apply(base, b0, l0, nullptr, &d0);
      const bool a1 = GenreIdiom::apply(corpus, b1, l1, nullptr, &d1);
      check(a0 == a1 && sameSynth(b0, b1) && sameSynth(l0, l1),
            "recipe 31 bass and lead equal Trip-Hop BASE");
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
    std::printf("test_genre_lab_triphop_drums: %d failures\n", failures);
    return EXIT_FAILURE;
  }
  std::puts("test_genre_lab_triphop_drums: PASS");
  return EXIT_SUCCESS;
}
