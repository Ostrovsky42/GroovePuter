// A v2.6 recipe ID in a saved Scene must remain a v2.6 ID while Atlas 4 is off.
#include "../platform_sdl/arduino_compat.h"
#include "../scenes.h"
#include "../src/atlas4/provider.h"
#include "../src/dsp/atlas_runtime.h"
#include <cassert>
#include <cstdio>

SerialMock Serial;
SDMock SD;

int main() {
  SceneManager manager;
  for (uint8_t id = 6; id <= 11; ++id) {
    manager.loadDefaultScene();
    auto& scene = manager.currentScene();
    const auto mode = id < 8 ? GenerativeMode::Acid :
                      id < 10 ? GenerativeMode::UkGarage : GenerativeMode::Reggae;
    scene.genre.generativeMode = static_cast<uint8_t>(mode);
    scene.genre.recipe = id;
    scene.genre.regenerateOnApply = true;
    scene.synthABanks[0].patterns[0].steps[0].note = 51;
    scene.synthBBanks[0].patterns[1].steps[7].velocity = 79;
    scene.synthBBanks[0].patterns[1].steps[7].note = 34;
    auto& drum = scene.drumBanks[0].patterns[2].voices[5].steps[8];
    drum.hit = true;
    drum.timing = -8;
    drum.setCymbal(true);
    const auto saved = manager.dumpCurrentScene();
    assert(!saved.empty());
    manager.loadDefaultScene();
    assert(manager.loadScene(saved));
    const auto& restored = manager.currentScene();
    assert(!Atlas4::available() && restored.genre.recipe == id);
    assert(restored.genre.generativeMode == static_cast<uint8_t>(mode));
    assert(AtlasRuntime::variationCount(restored.genre.recipe) == 3);
    assert(restored.synthABanks[0].patterns[0].steps[0].note == 51);
    const auto& b = restored.synthBBanks[0].patterns[1].steps[7];
    assert(b.note == 34 && b.velocity == 79);
    const auto& hit = restored.drumBanks[0].patterns[2].voices[5].steps[8];
    assert(hit.hit && hit.timing == -8 && hit.isCymbal());
  }
  std::puts("PASS legacy Scene JSON round-trip / recipe IDs 6..11 / A, B and PERC 2");
}
