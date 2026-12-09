#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>

#include "scenes.h"
#include "src/generation/composition/generation_profile.h"

using namespace GroovePuterRhythm;

namespace {

struct ReleasedRecipes {
  GenerativeMode genre;
  std::array<GenreRecipeId, 6> recipes;
  uint8_t count;
};

constexpr ReleasedRecipes kFinal099Catalog[] = {
    {GenerativeMode::Acid, {0, 6, 7, 25, 0, 0}, 4},
    {GenerativeMode::Outrun, {0, 0, 0, 0, 0, 0}, 1},
    {GenerativeMode::Electro, {0, 26, 0, 0, 0, 0}, 2},
    // Genre-lab Darksynth Corpus (append-only ID 28).
    {GenerativeMode::Darksynth, {0, 28, 0, 0, 0, 0}, 2},
    {GenerativeMode::Rave, {0, 4, 24, 0, 0, 0}, 3},
    {GenerativeMode::Reggae, {0, 5, 10, 11, 0, 0}, 4},
    {GenerativeMode::TripHop, {0, 0, 0, 0, 0, 0}, 1},
    {GenerativeMode::Broken, {0, 1, 2, 3, 8, 9}, 6},
    {GenerativeMode::Chip, {0, 0, 0, 0, 0, 0}, 1},
    // Genre-lab stage 4: House Corpus (append-only ID 22).
    {GenerativeMode::House, {0, 22, 0, 0, 0, 0}, 2},
    // Genre-lab Techno Corpus (append-only ID 23).
    {GenerativeMode::Techno, {0, 23, 0, 0, 0, 0}, 2},
    {GenerativeMode::HipHop, {0, 16, 17, 0, 0, 0}, 3},
    {GenerativeMode::FunkSoul, {0, 0, 0, 0, 0, 0}, 1},
    {GenerativeMode::UkGarage, {0, 0, 0, 0, 0, 0}, 1},
    // 0.9.18: the DnB poles Atmos, Funk, Dance, Neuro (append-only IDs 18-21).
    {GenerativeMode::DrumAndBass, {0, 18, 19, 20, 21, 27}, 6},
    {GenerativeMode::LoFi, {0, 12, 13, 14, 15, 0}, 5},
};

GenreSettings settingsFor(GenerativeMode genre, GenreRecipeId recipe) {
  GenreSettings settings{};
  settings.generativeMode = static_cast<uint8_t>(genre);
  settings.recipe = recipe;
  return settings;
}

}  // namespace

int main() {
  static_assert(std::size(kFinal099Catalog) == kGenerativeModeCount);

  uint8_t profileCount = 0;
  uint8_t nonBaseCount = 0;
  for (const ReleasedRecipes& expected : kFinal099Catalog) {
    assert(availableRecipeCount(expected.genre) == expected.count);
    bool seen[256]{};
    for (uint8_t ordinal = 0; ordinal < expected.count; ++ordinal) {
      GenreRecipeId actual = 255;
      assert(availableRecipeAt(expected.genre, ordinal, actual));
      assert(actual == expected.recipes[ordinal]);
      assert(!seen[actual]);
      seen[actual] = true;
      assert(isRecipeAvailable(expected.genre, actual));

      const GenerationProfileView profile =
          generationProfileFor(settingsFor(expected.genre, actual));
      assert(profile.generativeMode == static_cast<uint8_t>(expected.genre));
      assert(profile.recipe == actual);
      ++profileCount;
      if (actual != kBaseRecipeId) ++nonBaseCount;
    }

    GenreRecipeId unchanged = 254;
    assert(!availableRecipeAt(expected.genre, expected.count, unchanged));
    assert(unchanged == 254);
    assert(isRecipeAvailable(expected.genre, kBaseRecipeId));
  }

  assert(profileCount == 44);
  // Only Rave 24 (drums-only, no bass/lead idiom) seeds like BASE; every other recipe seeds as itself.
  static_assert(GenreCatalog::generationSeedRecipe(4, 24) == kBaseRecipeId, "Rave 24 seeds like BASE");
  for (uint8_t mode = 0; mode < kGenerativeModeCount; ++mode)
    for (uint8_t recipe = 0; recipe < 29; ++recipe)
      assert(GenreCatalog::generationSeedRecipe(mode, recipe) ==
             ((mode == 4 && recipe == 24) ? kBaseRecipeId : recipe));
  assert(nonBaseCount == 28);

  assert(!isRecipeAvailable(GenerativeMode::Techno, 6));
  assert(!isRecipeAvailable(GenerativeMode::Acid, kDustyJazzRecipeId));
  const GenerationProfileView fallback =
      generationProfileFor(settingsFor(GenerativeMode::Techno, 6));
  assert(fallback.generativeMode == static_cast<uint8_t>(GenerativeMode::Techno));
  assert(fallback.recipe == kBaseRecipeId);

  const auto invalidGenre = static_cast<GenerativeMode>(kGenerativeModeCount);
  GenreRecipeId invalidOutput = 253;
  assert(availableRecipeCount(invalidGenre) == 0);
  assert(!availableRecipeAt(invalidGenre, 0, invalidOutput));
  assert(invalidOutput == 253);
  assert(!isRecipeAvailable(invalidGenre, kBaseRecipeId));

  std::puts("GF2-0R final v0.9.18 Recipe catalog: PASS profiles=44 non_base=28");
}
