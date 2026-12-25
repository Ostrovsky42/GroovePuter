#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"
#include "src/generation/migration/graph_harmony_pattern_projector.h"
#include "src/generation/harmony/harmonic_quality.h"
#include "src/generation/harmony/harmonic_scale.h"
#include <cassert>
#include <cstdio>
#include <cstring>

SerialMock Serial;
SDMock SD;

using namespace GenreIdiom;
namespace cells = GenreIdiom::genre_lab::cells;

static void checkProjection(SynthPattern wet, SynthPattern dry) {
  using namespace GroovePuterHarmony;
  using namespace GroovePuterRhythm;
  PreparedGraphHarmony graph{};
  graph.materialId = graph.modelVersion = graph.publicationGeneration = 1;
  graph.authority = HarmonicAuthority::Graph;
  graph.eventCount = 2;
  HarmonicRhythmPlan rhythm{};
  rhythm.onsets = stepBit(0) | stepBit(7);
  rhythm.eventCount = 2;
  const auto scale = scaleDefinition(0)->intervalMask;
  for (uint8_t i = 0; i < 2; ++i) {
    auto& e = graph.events[i];
    const uint8_t root = i ? 5 : 7;
    e.state = {kQualityMinor, transposePitchSet(qualityDefinition(kQualityMinor)->intervalMask, root),
               root, kNoBassPc};
    e.tonal = {0, 0, scale, scale, 0, 0};
    e.timingSlotOrdinal = i;
  }
  const auto attacks = cells::onsetMask(dry);
  for (auto* pattern : {&wet, &dry}) {
    assert(projectPatternToGraphHarmony(*pattern, rhythm, graph, 0, HarmonicRole::Lead)
           == HarmonyStatus::Ready);
    assert(cells::onsetMask(*pattern) == attacks);
  }
  for (int i = 0; i < 16; ++i)
    assert(wet.steps[i].note == (wet.steps[i].slide ? wet.steps[i-1].note : dry.steps[i].note));
}

static void checkDrums(int recipe) {
  Request r{};
  r.generativeMode = 9;
  r.recipe = recipe;
  r.realizationDepth = r.liveliness = 2;
  r.phraseBars = 4;
  r.hasKeptBass = true;
  unsigned held = 0, later = 0;
  for (int press = 0; press < 52; ++press) for (int role = 0; role < 4; ++role) {
    r.press = press;
    r.barOrdinal = role;
    DrumPatternSet drums{};
    drums.voices[0].steps[press % 16].hit = 1;
    auto otherKit = drums;
    DrumPatternSet expected = drums;
    SynthPattern a{}, b{};
    IdeaPlan plan{};
    r.kickFromKept = false;
    r.keptKickMask = 0;
    assert(GenreIdiom::apply(r, a, b, &plan, &drums));
    if (recipe == 22) genre_lab::applyRecipe22Drums(r, plan, role, false, expected);
    assert(!memcmp(&drums, &expected, sizeof drums));
    auto other = r;
    other.recipe = recipe == 22 ? 0 : 22;
    SynthPattern otherA{}, otherB{};
    assert(GenreIdiom::apply(other, otherA, otherB, nullptr, &otherKit));
    // Club voices the hook differently on the same attacks and ties.
    assert(cells::onsetMask(b) == cells::onsetMask(otherB));
    for (int s = 0; s < 16; ++s) {
      assert(b.steps[s].slide == otherB.steps[s].slide);
      assert(b.steps[s].accent == otherB.steps[s].accent);
    }
    const auto kicks = cells::kickMaskOf(drums) | cells::kickMaskOf(otherKit);
    for (int i = 0; i < 16; ++i) if (b.steps[i].slide) {
      assert(!(kicks & (1u << i)));
      ++held;
    }
    r.kickFromKept = true;
    assert(GenreIdiom::apply(r, a, b, &plan, &drums));
    const auto attacks = cells::onsetMask(b);
    const uint16_t room = ~(attacks | 0x9111u | plan.protectedLeadSilence[role]);
    const auto choices = attacks & (room >> 1);
    const bool preferSecond = role & 1;
    const auto pool = preferSecond && (choices & 0xff00) ? choices & 0xff00 : choices;
    unsigned heldMask = 0;
    for (int i = 1; i < 16; ++i) if (b.steps[i].slide) {
      heldMask |= 1u << (i - 1);
      if (choices & ((1u << (i - 1)) - 1)) ++later;
    }
    assert(heldMask == unsigned(pool & -pool));
    r.keptKickMask = 0xffff;
    assert(GenreIdiom::apply(r, a, b, &plan, &drums));
    for (const auto& step : b.steps) assert(!step.slide);
  }
  assert(held);
  assert(later);
}

int main() {
  checkDrums(0);
  checkDrums(22);
  for (int recipe : {0, 22}) for (int bars : {1, 2, 4, 8}) {
    unsigned held[3] = {};
    for (int depth = 0; depth <= 2; ++depth)
    for (int press = 0; press < 26; ++press)
    for (int bar = 0; bar < bars; ++bar)
    for (int keep = 0; keep < 4; ++keep) {
      Request r{};
      r.generativeMode = 9;
      r.recipe = recipe;
      r.realizationDepth = depth;
      r.press = press;
      r.liveliness = press % 3;
      r.phraseBars = bars;
      r.barOrdinal = bar;
      r.hasKeptBass = keep & 1;
      r.keptBassMask = press % 2 ? 0x1144 : 0;
      r.kickFromKept = keep & 2;
      r.keptKickMask = 0x4088;
      r.draftReroll = true;
      StepChords chords{};
      chords.valid = true;
      for (int i = 0; i < 16; ++i) {
        Request local = r;
        local.rootPitchClass = i < 7 ? 0 : 5;
        chords.steps[i] = cells::tonicChord(local);
      }
      r.chords = &chords;
      IdeaPlan plan{};
      const uint16_t rest = bars == 1 ? 0 : press == 25 ? 0xffff : 0x0204;
      plan.protectedLeadSilence[cells::roleOf(r)] = rest;
      SynthPattern a{}, b{};
      if (r.hasKeptBass) a.steps[3].note = 91;
      const SynthPattern original = a;
      SynthPattern controlA = a, controlB{};
      // Drive the same writer outside the House dispatch as a dry control.
      Request control = r;
      control.generativeMode = 10;
      writePairedGroove(control, depth, controlA, controlB, &plan);
      writePairedGroove(r, depth, a, b, &plan);
      if (r.hasKeptBass) assert(!memcmp(&original, &a, sizeof a));
      assert(!memcmp(&controlA, &a, sizeof a));
      assert(cells::onsetMask(b) == cells::onsetMask(controlB));
      const auto bass = r.hasKeptBass ? r.keptBassMask : cells::onsetMask(a);
      unsigned ties = 0;
      for (int i = 0; i < 16; ++i) {
        const auto& step = b.steps[i];
        const auto& dry = controlB.steps[i];
        assert(!dry.slide);
        if (rest & (1u << i)) assert(step.note < 0);
        if (!step.slide) {
          assert(step.note == dry.note && step.velocity == dry.velocity && step.accent == dry.accent);
          continue;
        }
        assert(depth == 2 && r.liveliness && dry.note < 0 && !step.accent);
        assert(i && i != 7 && i != 15 && step.note == b.steps[i - 1].note);
        assert(!((bass | 0x1111 | (r.kickFromKept ? r.keptKickMask : 0)) & (1u << i)));
        ++ties;
      }
      assert(ties <= 1);
      if (ties) checkProjection(b, controlB);
      held[depth] += ties;
    }
    assert(!held[0] && !held[1] && held[2]);
    std::printf("recipe %d bars %d held %u\n", recipe, bars, held[2]);
  }
}
