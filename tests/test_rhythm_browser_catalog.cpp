#include "../src/generation/rhythm_browser/rhythm_browser_catalog.h"
#include "../src/generation/rhythm_browser/rhythm_browser_presets.h"
#include "../src/dsp/atlas_runtime.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <vector>

using namespace RhythmBrowser;

static bool sameSteps(const DrumPatternSet& a, const DrumPatternSet& b) {
  for (int v = 0; v < DrumPatternSet::kVoices; ++v)
    for (int s = 0; s < DrumPattern::kSteps; ++s) {
      const auto& x = a.voices[v].steps[s];
      const auto& y = b.voices[v].steps[s];
      if (x.hit != y.hit || x.accent != y.accent || x.velocity != y.velocity ||
          x.timing != y.timing || x.fx != y.fx || x.fxParam != y.fxParam ||
          x.probability != y.probability) return false;
    }
  return true;
}

int main() {
  assert(count() == 51);
  Workspace workspace{};
  Candidate candidate{};
  for (uint8_t i = 0; i < count(); ++i) {
    Descriptor entry{};
    assert(descriptorAt(i, entry));
    assert(entry.name && entry.name[0] && entry.stableId);
    assert(entry.fourFour && entry.renderability == Renderability::RequiresMaterialization);
    assert(matchesGroup(entry, Group::All));
    Descriptor same{};
    assert(lookup(entry.source, entry.stableId, same));
    assert(same.variantCount == entry.variantCount);
    for (uint8_t j = 0; j < i; ++j) {
      Descriptor previous{};
      assert(descriptorAt(j, previous));
      assert(previous.source != entry.source || previous.stableId != entry.stableId);
    }
    if (entry.source == Source::Atlas) assert(entry.variantCount == 3);
    else if (entry.source == Source::Vocabulary) assert(entry.variantCount == 1);
    else assert(entry.source == Source::Preset && entry.variantCount >= 1);
    assert(entry.provenance == (entry.source == Source::Atlas
                                    ? Provenance::CompiledAtlasRightsReview
                                : entry.source == Source::Preset
                                    ? Provenance::HandAuthoredPreset
                                    : Provenance::VocabularyGrammar));
    for (uint8_t variant = 0; variant < entry.variantCount; ++variant) {
      Identity id{entry.source, entry.stableId, variant, 12345u, 17u};
      assert(materialize(id, workspace, candidate) == Status::Ok);
      assert(candidate.identity.contextVersion == 17);
      const Candidate first = candidate;
      assert(materialize(id, workspace, candidate) == Status::Ok);
      assert(sameSteps(first.drums, candidate.drums));
      unsigned hits = 0;
      for (const auto& voice : candidate.drums.voices)
        for (const auto& step : voice.steps) hits += step.hit;
      assert(hits > 0);
      if (entry.source == Source::Atlas) {
        DrumPatternSet reference{};
        assert(AtlasRuntime::materializeDrums(static_cast<uint8_t>(entry.stableId), variant, reference));
        assert(sameSteps(candidate.drums, reference));
      }
    }
  }
  Descriptor house{}, ukg{};
  assert(lookup(Source::Vocabulary, 401, house));
  assert(matchesGroup(house, Group::House));
  assert(matchesGroup(house, Group::Techno));
  assert(lookup(Source::Vocabulary, 417, ukg));
  assert(matchesGroup(ukg, Group::UkGarage));
  assert(!matchesGroup(ukg, Group::House));
  assert(!matchesGroup(ukg, Group::Count));
  const Identity firstId{Source::Vocabulary, 401, 0, 42, 17};
  const Identity otherId{Source::Vocabulary, 417, 0, 42, 17};
  assert(materialize(firstId, workspace, candidate) == Status::Ok);
  const Candidate firstVocabulary = candidate;
  assert(materialize(otherId, workspace, candidate) == Status::Ok);
  assert(materialize(firstId, workspace, candidate) == Status::Ok);
  assert(sameSteps(firstVocabulary.drums, candidate.drums));
  for (uint8_t group = 1; group < static_cast<uint8_t>(Group::Count); ++group) {
    unsigned found = 0;
    for (uint8_t i = 0; i < count(); ++i) {
      Descriptor entry{};
      assert(descriptorAt(i, entry));
      found += matchesGroup(entry, static_cast<Group>(group));
    }
    assert(found > 0);
  }
  Identity exact{Source::Atlas, 6, 0, 100, 7};
  assert(materialize(exact, workspace, candidate) == Status::Ok);
  const Candidate firstExact = candidate;
  exact.previewSeed = 200;
  assert(materialize(exact, workspace, candidate) == Status::Ok);
  assert(sameSteps(firstExact.drums, candidate.drums));
  assert(candidate.identity.previewSeed == 200);
  Descriptor unchanged{};
  unchanged.stableId = 999;
  assert(!descriptorAt(count(), unchanged) && unchanged.stableId == 999);
  assert(!lookup(Source::Atlas, 262, unchanged) && unchanged.stableId == 999);
  candidate.identity.stableId = 777;
  candidate.drums.voices[0].steps[0].hit = true;
  candidate.drums.groove.swing = 0.25f;
  const Candidate sentinel = candidate;
  assert(materialize({Source::Atlas, 6, 3, 1, 0}, workspace, candidate) == Status::InvalidVariant);
  assert(materialize({Source::Vocabulary, 401, 1, 1, 0}, workspace, candidate) == Status::InvalidVariant);
  assert(materialize({Source::Atlas, 262, 0, 1, 0}, workspace, candidate) == Status::UnknownId);
  assert(materialize({static_cast<Source>(99), 1, 0, 1, 0}, workspace, candidate) == Status::InvalidSource);
  assert(candidate.identity.stableId == 777 && sameSteps(candidate.drums, sentinel.drums));
  assert(candidate.drums.groove.swing == 0.25f);

  // Verify Lo-Fi group, 4x4 kick presets, zero duplicate events, and zero PERC1 merge collisions.
  Descriptor lofiHouse{}, pure4x4{}, dilla{};
  assert(lookup(Source::Preset, 111, lofiHouse));
  assert(matchesGroup(lofiHouse, Group::LoFi));
  assert(matchesGroup(lofiHouse, Group::House));
  assert(!matchesGroup(lofiHouse, Group::Techno));
  assert(lookup(Source::Preset, 112, pure4x4));
  assert(matchesGroup(pure4x4, Group::House));
  assert(matchesGroup(pure4x4, Group::Techno));
  assert(!matchesGroup(pure4x4, Group::LoFi));
  assert(lookup(Source::Preset, 107, dilla));
  assert(matchesGroup(dilla, Group::LoFi));
  assert(matchesGroup(dilla, Group::HipHop));

  for (const auto& entry : Presets::kEntries) {
    assert(entry.recipe.patternCount >= 2);
    for (uint8_t v = 0; v < entry.recipe.patternCount; ++v) {
      const auto& pat = entry.recipe.patterns[v];
      bool seen[8][16]{};
      for (uint16_t e = 0; e < pat.eventCount; ++e) {
        const auto& ev = pat.events[e];
        assert(ev.target >= 0 && ev.target < 8);
        assert(ev.step >= 0 && ev.step < 16);
        assert(!seen[ev.target][ev.step]);  // no duplicate (target, step)
        seen[ev.target][ev.step] = true;
      }
      if (entry.recipe.runtimeRecipeId >= 106) {
        // New presets keep MidTom(4) and Rim(6) on disjoint steps for 0 SEQTRAK PERC1 collisions.
        for (int s = 0; s < 16; ++s) {
          assert(!(seen[4][s] && seen[6][s]));
        }
      }
      if (entry.recipe.runtimeRecipeId >= 111 && entry.recipe.runtimeRecipeId <= 116) {
        // All six new 4x4 presets carry a true four-on-the-floor kick on 0, 4, 8, 12.
        assert(seen[0][0] && seen[0][4] && seen[0][8] && seen[0][12]);
      }
    }
  }

  // Full-catalog all-pairs uniqueness across ALL sources (Vocabulary, Atlas, Preset)
  // and ALL variants (84 total) in both 8-voice internal and 7-lane SEQTRAK projections.
  static constexpr uint8_t kLocalToSeqtrak[8] = {0, 1, 3, 4, 5, 6, 5, 2};
  struct VariantProjection {
    Source source{};
    uint16_t stableId{};
    uint8_t variant{};
    std::array<uint16_t, 8> mask8{};
    std::array<uint16_t, 7> mask7{};
  };
  std::vector<VariantProjection> allVariants;
  for (uint8_t i = 0; i < count(); ++i) {
    Descriptor d{};
    assert(descriptorAt(i, d));
    for (uint8_t v = 0; v < d.variantCount; ++v) {
      assert(materialize({d.source, d.stableId, v, kBrowserPreviewSeed, 1u},
                         workspace, candidate) == Status::Ok);
      VariantProjection vp{d.source, d.stableId, v};
      for (int voice = 0; voice < 8; ++voice) {
        for (int s = 0; s < 16; ++s) {
          if (candidate.drums.voices[voice].steps[s].hit) {
            vp.mask8[voice] |= static_cast<uint16_t>(1u << s);
            vp.mask7[kLocalToSeqtrak[voice]] |= static_cast<uint16_t>(1u << s);
          }
        }
      }
      allVariants.push_back(vp);
    }
  }
  assert(allVariants.size() == 84);

  auto isKnownLegacyOverlap = [](const VariantProjection& a,
                                 const VariantProjection& b) {
    if (a.source != b.source || a.variant != b.variant) return false;
    if (a.source == Source::Vocabulary && a.variant == 0) {
      return (a.stableId == 401 && b.stableId == 405) ||
             (a.stableId == 403 && b.stableId == 711);
    }
    if (a.source == Source::Atlas) {
      return (a.stableId == 6 && b.stableId == 7) ||
             (a.stableId == 8 && b.stableId == 9 && a.variant == 2) ||
             (a.stableId == 10 && b.stableId == 11 && a.variant == 0);
    }
    return false;
  };

  unsigned legacyOverlaps = 0;
  for (size_t a = 0; a < allVariants.size(); ++a) {
    for (size_t b = a + 1; b < allVariants.size(); ++b) {
      const bool same8 = (allVariants[a].mask8 == allVariants[b].mask8);
      const bool same7 = (allVariants[a].mask7 == allVariants[b].mask7);
      if (!same8 && !same7) continue;
      // No Preset variant (101..121, V1 or V2) may ever collide with any variant in the catalog.
      assert(allVariants[a].source != Source::Preset);
      assert(allVariants[b].source != Source::Preset);
      assert(isKnownLegacyOverlap(allVariants[a], allVariants[b]));
      ++legacyOverlaps;
    }
  }
  assert(legacyOverlaps == 7);

  std::puts("Rhythm Browser catalog and candidate: PASS");
}
