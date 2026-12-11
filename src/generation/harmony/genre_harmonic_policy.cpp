#include "genre_harmonic_policy.h"

#include "scenes.h"
#include "generated/genre_harmonic_policy_data.h"

namespace GroovePuterHarmony {
namespace {

constexpr uint8_t kHouseCorpusRecipe = 22;  // genre-lab House: harmony of House BASE
constexpr uint8_t kTechnoCorpusRecipe = 23;  // genre-lab Techno: harmony of Techno BASE
constexpr uint8_t kRaveCorpusRecipe = 24;  // genre-lab Rave: harmony of Rave BASE
constexpr uint8_t kAcidCorpusRecipe = 25;  // genre-lab Acid: harmony of Acid BASE
constexpr uint8_t kElectroCorpusRecipe = 26;  // genre-lab Electro: harmony of Electro BASE
constexpr uint8_t kDnbCorpusRecipe = 27;  // genre-lab DnB: harmony of DnB BASE
constexpr uint8_t kDarksynthCorpusRecipe = 28;  // genre-lab Darksynth: harmony of Darksynth BASE
constexpr uint8_t kMaxCurrentRecipeId = 43;

// Genre-lab Corpus 29..37 and Corpus+ 38..43: each recipe has the harmony of BASE, only in its own mode.
// Returns the owning generative mode, or 0xFF for any other recipe.
constexpr uint8_t corpusBaseHarmonyMode(uint8_t recipe) {
  return recipe == 29   ? 1    // Outrun
         : recipe == 30 ? 5    // Reggae
         : recipe == 31 ? 6    // TripHop
         : recipe == 32 ? 7    // Broken
         : recipe == 33 ? 8    // Chip
         : recipe == 34 ? 11   // HipHop
         : recipe == 35 ? 12   // FunkSoul
         : recipe == 36 ? 13   // UkGarage
         : recipe == 37 ? 15   // LoFi
         : recipe == 38 ? 13   // UkGarage Corpus+
         : recipe == 39 ? 8    // Chip Corpus+
         : recipe == 40 ? 15   // LoFi Corpus+
         : recipe == 41 ? 6    // TripHop Corpus+
         : recipe == 42 ? 11   // HipHop Corpus+
         : recipe == 43 ? 1    // Outrun Corpus+
                        : 0xFF;
}

bool mapRecipe(uint8_t recipe, HarmonicStyleId& out) {
  switch (recipe) {
    case 1:
    case 8:
    case 9:
      out = HarmonicStyleId::UkGarage;
      return true;
    case 2:
    case 18:
    case 19:
    case 20:
    case 21:
      out = HarmonicStyleId::DnB;
      return true;
    case 3:
      out = HarmonicStyleId::Footwork;
      return true;
    case 5:
    case 10:
    case 11:
      out = HarmonicStyleId::DubTechno;
      return true;
    case 4:  // Psytrance (Rave): static phrygian drone
    case 6:  // Chicago Jack (Acid)
    case 7:
      out = HarmonicStyleId::Acid;
      return true;
    case 12:
    case 13:
    case 15:
      out = HarmonicStyleId::LoFi;
      return true;
    case 14:  // LoFi House
      out = HarmonicStyleId::DeepHouse;
      return true;
    case 16:
    case 17:
      out = HarmonicStyleId::HipHop;
      return true;
    default:
      return false;
  }
}

bool mapBaseMode(uint8_t mode, HarmonicStyleId& out) {
  switch (mode) {
    case 0:
      out = HarmonicStyleId::Acid;
      return true;
    case 1:
      out = HarmonicStyleId::Synthwave;
      return true;
    case 2:  // Darksynth: minor, chromatic, no ninths
      out = HarmonicStyleId::EBM;
      return true;
    case 3:
      out = HarmonicStyleId::Electro;
      return true;
    case 4:  // Rave: hardcore -> jungle lineage, static minor stabs
      out = HarmonicStyleId::Jungle;
      return true;
    case 5:   // Reggae: same style as its recipes 5/10/11
    case 10:  // Techno: one or two chords, modal
      out = HarmonicStyleId::DubTechno;
      return true;
    case 6:  // TripHop: downtempo minor
      out = HarmonicStyleId::Chillout;
      return true;
    case 7:  // Broken: same style as its recipes 1/8/9
      out = HarmonicStyleId::UkGarage;
      return true;
    case 8:  // Chip: diatonic 80s pop
      out = HarmonicStyleId::Synthwave;
      return true;
    case 9:  // House: m7/m9 stab vamps
      out = HarmonicStyleId::DeepHouse;
      return true;
    case 11:
      out = HarmonicStyleId::HipHop;
      return true;
    case 12:  // FunkSoul: functional, dominant sevenths allowed
      out = HarmonicStyleId::Salsa;
      return true;
    case 13:
      out = HarmonicStyleId::UkGarage;
      return true;
    case 14:
      out = HarmonicStyleId::DnB;
      return true;
    case 15:
      out = HarmonicStyleId::LoFi;
      return true;
    default:
      return false;
  }
}

}  // namespace

const GenreHarmonicPolicy* policyFor(HarmonicStyleId style) {
  const uint8_t id = static_cast<uint8_t>(style);
  if (id >= GeneratedGenrePolicy::kPolicyCount) return nullptr;
  return &GeneratedGenrePolicy::kPolicies[id];
}

bool policyAllowsCandidate(const GenreHarmonicPolicy& policy,
                           const HarmonicCandidatePolicyFacts& facts) {
  if (facts.qualityId >= 32 || facts.scaleId >= 32 ||
      static_cast<uint8_t>(facts.section) >
          static_cast<uint8_t>(SectionIntent::Return) || facts.usesPortal > 1 ||
      facts.isHold > 1 || facts.structuralMotionAllowed > 1 ||
      facts.requestsFunctionalPreparation > 1) {
    return false;
  }
  if ((policy.qualityMask & (1u << facts.qualityId)) == 0 ||
      (policy.scaleMask & (1u << facts.scaleId)) == 0 ||
      facts.colorCount > policy.colorBudget ||
      (facts.requestsFunctionalPreparation && !policy.functionalPreparation)) {
    return false;
  }
  if (!facts.structuralMotionAllowed && !facts.isHold) return false;
  if (facts.usesPortal &&
      (!policy.allowPortals || facts.section == SectionIntent::Take ||
       facts.section == SectionIntent::Keep)) {
    return false;
  }

  uint8_t outsideLimit = policy.maxOutsideBreak;
  uint8_t changeLimit = policy.changesPerSection;
  uint8_t modulationLimit = policy.maxModulationsBreak;
  switch (facts.section) {
    case SectionIntent::Take:
      outsideLimit = policy.maxOutsideTakeKeep;
      changeLimit = changeLimit < 1 ? changeLimit : 1;
      modulationLimit = 0;
      break;
    case SectionIntent::Keep:
      outsideLimit = policy.maxOutsideTakeKeep;
      changeLimit = changeLimit < 2 ? changeLimit : 2;
      modulationLimit = 0;
      break;
    case SectionIntent::Develop:
      outsideLimit = policy.maxOutsideDevelop;
      modulationLimit = policy.maxModulationsDevelop;
      break;
    case SectionIntent::Break:
      outsideLimit = policy.maxOutsideBreak;
      modulationLimit = policy.maxModulationsBreak;
      break;
    case SectionIntent::Return:
      outsideLimit = policy.maxOutsideBreak;
      changeLimit = 255;  // RETURN depth is bounded by the directed path planner.
      modulationLimit = policy.maxModulationsBreak;
      break;
  }
  return facts.targetOutOfScaleTones <= outsideLimit &&
         facts.changesInSection <= changeLimit &&
         facts.modulationsInSection <= modulationLimit;
}

HarmonyStatus harmonicStyleFor(const ::GenreSettings& settings,
                               HarmonicStyleId& out) {
  if (settings.generativeMode >= 16 || settings.recipe > kMaxCurrentRecipeId ||
      settings.morphTarget > kMaxCurrentRecipeId) {
    return HarmonyStatus::Invalid;
  }
  if (settings.morphAmount > 0 && settings.morphTarget != settings.recipe)
    return HarmonyStatus::Unsupported;

  HarmonicStyleId result{};
  constexpr uint8_t kHouseMode = 9;
  constexpr uint8_t kTechnoMode = 10;
  constexpr uint8_t kRaveMode = 4;
  constexpr uint8_t kAcidMode = 0;
  constexpr uint8_t kElectroMode = 3;
  constexpr uint8_t kDnbMode = 14;
  constexpr uint8_t kDarksynthMode = 2;
  bool mapped = false;
  if (settings.recipe == 0)
    mapped = mapBaseMode(settings.generativeMode, result);
  else if (settings.recipe == kHouseCorpusRecipe)  // House only: harmony of House BASE
    mapped = settings.generativeMode == kHouseMode && mapBaseMode(settings.generativeMode, result);
  else if (settings.recipe == kTechnoCorpusRecipe)  // Techno only: harmony of Techno BASE
    mapped = settings.generativeMode == kTechnoMode && mapBaseMode(settings.generativeMode, result);
  else if (settings.recipe == kRaveCorpusRecipe)  // Rave only: harmony of Rave BASE
    mapped = settings.generativeMode == kRaveMode && mapBaseMode(settings.generativeMode, result);
  else if (settings.recipe == kAcidCorpusRecipe)  // Acid only: harmony of Acid BASE
    mapped = settings.generativeMode == kAcidMode && mapBaseMode(settings.generativeMode, result);
  else if (settings.recipe == kElectroCorpusRecipe)  // Electro only: harmony of Electro BASE
    mapped = settings.generativeMode == kElectroMode && mapBaseMode(settings.generativeMode, result);
  else if (settings.recipe == kDnbCorpusRecipe)  // DnB only: harmony of DnB BASE
    mapped = settings.generativeMode == kDnbMode && mapBaseMode(settings.generativeMode, result);
  else if (settings.recipe == kDarksynthCorpusRecipe)  // Darksynth only: harmony of Darksynth BASE
    mapped = settings.generativeMode == kDarksynthMode && mapBaseMode(settings.generativeMode, result);
  else if (corpusBaseHarmonyMode(settings.recipe) != 0xFF)  // Corpus 29..37: harmony of own BASE
    mapped = settings.generativeMode == corpusBaseHarmonyMode(settings.recipe) &&
             mapBaseMode(settings.generativeMode, result);
  else
    mapped = mapRecipe(settings.recipe, result);
  if (!mapped) return HarmonyStatus::Unsupported;
  out = result;
  return HarmonyStatus::Ready;
}

}  // namespace GroovePuterHarmony
