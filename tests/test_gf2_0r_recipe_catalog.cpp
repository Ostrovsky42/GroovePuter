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
  std::array<GenreRecipeId, 7> recipes;
  uint8_t count;
};

constexpr ReleasedRecipes kFinal099Catalog[] = {
    // Genre-lab Corpus 29..37 (append-only, drums-only): one per mode below, seeding like BASE.
    // Genre-lab Corpus+ 38 (UK garage) and 39 (Chip): Corpus drums, cell synths, seeding like BASE.
    {GenerativeMode::Acid, {0, 6, 7, 25, 0, 0, 0}, 4},
    {GenerativeMode::Outrun, {0, 29, 43, 0, 0, 0, 0}, 3},
    {GenerativeMode::Electro, {0, 26, 0, 0, 0, 0, 0}, 2},
    // Genre-lab Darksynth Corpus (append-only ID 28).
    {GenerativeMode::Darksynth, {0, 28, 0, 0, 0, 0, 0}, 2},
    {GenerativeMode::Rave, {0, 4, 24, 0, 0, 0, 0}, 3},
    {GenerativeMode::Reggae, {0, 5, 10, 11, 30, 0, 0}, 5},
    {GenerativeMode::TripHop, {0, 31, 41, 0, 0, 0, 0}, 3},
    {GenerativeMode::Broken, {0, 1, 2, 3, 8, 9, 32}, 7},
    {GenerativeMode::Chip, {0, 33, 39, 0, 0, 0, 0}, 3},
    // Genre-lab stage 4: House Corpus (append-only ID 22).
    {GenerativeMode::House, {0, 22, 0, 0, 0, 0, 0}, 2},
    // Genre-lab Techno Corpus (append-only ID 23).
    {GenerativeMode::Techno, {0, 23, 0, 0, 0, 0, 0}, 2},
    {GenerativeMode::HipHop, {0, 16, 17, 34, 42, 0, 0}, 5},
    {GenerativeMode::FunkSoul, {0, 35, 0, 0, 0, 0, 0}, 2},
    {GenerativeMode::UkGarage, {0, 36, 38, 0, 0, 0, 0}, 3},
    // 0.9.18: the DnB poles Atmos, Funk, Dance, Neuro (append-only IDs 18-21).
    {GenerativeMode::DrumAndBass, {0, 18, 19, 20, 21, 27, 0}, 6},
    {GenerativeMode::LoFi, {0, 12, 13, 14, 15, 37, 40}, 7},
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

  assert(profileCount == 59);
  // Only the drums-only recipes and Corpus+ seed like BASE, each in its own mode: Rave 24,
  // Corpus 29..37 and Corpus+ 38..43.
  // Every other (mode, recipe) seeds as itself.
  static_assert(GenreCatalog::generationSeedRecipe(9, 22) == kBaseRecipeId, "Club Groove shares House harmonic rhythm");
  static_assert(GenreCatalog::generationSeedRecipe(4, 24) == kBaseRecipeId, "Rave 24 seeds like BASE");
  constexpr uint8_t kCorpusSeedMode[15] = {1, 5, 6, 7, 8, 11, 12, 13, 15, 13, 8, 15, 6, 11, 1};  // recipes 29..43
  static_assert(GenreCatalog::generationSeedRecipe(1, 29) == kBaseRecipeId, "Outrun 29 seeds like BASE");
  static_assert(GenreCatalog::generationSeedRecipe(15, 37) == kBaseRecipeId, "LoFi 37 seeds like BASE");
  static_assert(GenreCatalog::generationSeedRecipe(13, 38) == kBaseRecipeId, "UKG 38 seeds like BASE");
  static_assert(GenreCatalog::generationSeedRecipe(8, 39) == kBaseRecipeId, "Chip 39 seeds like BASE");
  static_assert(GenreCatalog::generationSeedRecipe(15, 40) == kBaseRecipeId, "LoFi 40 seeds like BASE");
  static_assert(GenreCatalog::generationSeedRecipe(8, 38) == 38, "Corpus+ 38 only in its own mode");
  static_assert(GenreCatalog::generationSeedRecipe(16, 1) == 1, "invalid mode keeps the recipe");
  for (uint8_t mode = 0; mode <= kGenerativeModeCount; ++mode)
    for (uint8_t recipe = 0; recipe < 45; ++recipe) {
      const bool corpus = recipe >= 29 && recipe <= 43 && kCorpusSeedMode[recipe - 29] == mode;
      assert(GenreCatalog::generationSeedRecipe(mode, recipe) ==
             (((mode == 4 && recipe == 24) || (mode == 9 && recipe == 22) || corpus) ? kBaseRecipeId : recipe));
    }
  assert(nonBaseCount == 43);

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

  std::puts("GF2-0R final v0.9.18 Recipe catalog: PASS profiles=59 non_base=43");
}
