#include "legacy_generation_fixture.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
// The old engine has no public fixture setter for an eight-bar working Melody.
// Access is only used to seed that payload before the normal accept and save calls.
#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "platform_sdl/scene_storage_sdl.h"
#include "src/state/melody_promotion.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/state/generation_request_state.h"
SerialMock Serial;
SDMock SD;

static PhraseRuntime::RuntimeSynthEventBuffer melody(int voice) {
  PhraseRuntime::RuntimeSynthEventBuffer out{};
  out.lengthTicks = 8 * PhraseRuntime::kTicksPerBar;
  out.count = 8;
  for (int i = 0; i < 8; ++i) {
    auto& e = out.events[i];
    e.startTick = i * PhraseRuntime::kTicksPerBar + 24;
    e.durationSubticks = 48 * PhraseRuntime::kSubticksPerTick;
    e.note = 48 + voice * 12 + i;
    e.velocity = 110;
    e.probability = 100;
  }
  return out;
}

int main(int argc, char** argv) {
  assert(argc == 5);
  SD.setRoot(std::filesystem::current_path());
  const std::string action(argv[1]), name(argv[2]);
  const int recipe = std::stoi(argv[3]), graph = std::stoi(argv[4]);
  const int midi = ((recipe == 22 ? 2 : 0) + graph) % 3;
  SceneStorageSdl storage;
  if (action == "write") assert(storage.setCurrentSceneName(name));
  MiniAcid engine{44100.0f, &storage};
  engine.init();
  assert(storage.getCurrentSceneName() == name);
  if (action == "write") {
    engine.setSongMode(false);
    auto& s = engine.sceneManager().currentScene();
    s.songs[0] = Song{};
    s.songs[1] = Song{};
    s.activeSongSlot = 0;
    for (int b = 0; b < kBankCount; ++b) {
      s.synthABanks[b] = {};
      s.synthBBanks[b] = {};
      s.drumBanks[b] = {};
    }
    engine.genreManager().setGenerativeMode(GenerativeMode::House);
    engine.genreManager().setRecipe(recipe);
    s.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::House);
    s.genre.recipe = recipe;
    s.genre.harmonicStrategy = graph == 1;
    s.genre.harmonicAuto = graph == 2;
    engine.setBpm(122);
    engine.modeManager().setGenerationSeed(27);
    GroovePuterState::setGenerationLevel(GroovePuterRhythm::RealizationLevel::P3Transformation);
    const auto result = GeneratedPhraseSong::generate(engine, 4, 0, [](auto&& body) { body(); });
    assert(result.status == GeneratedPhraseSong::LifecycleStatus::CommittedNow);
    if (name.find("canonical") != std::string::npos) {
      engine.setLoopRange(1, 3);
      engine.sceneManager().setMode(GrooveboxMode::Minimal);
      engine.modeManager().setMode(GrooveboxMode::Minimal);
    }
    s.songMarks[0] = 2;
    engine.setSongMode(false);
    engine.sceneManager().setMidiOutDestination(midi);
    for (int v = 0; v < 2; ++v) {
      engine.set303BankIndex(v, kBankCount - 1);
      engine.set303PatternIndex(v, Bank<SynthPattern>::kPatterns - 1);
      engine.workingMaterial_[v].storeMelody(melody(v));
      assert(engine.acceptMaterialWorking(v) == MiniAcid::AcceptResult::Accepted);
    }
    auto& a = s.synthABanks[0].patterns[1].steps[3];
    a.note = 54; a.velocity = 92; a.timing = -1; a.accent = 1;
    auto& b = s.synthBBanks[0].patterns[2].steps[11];
    b.note = 70; b.velocity = 79; b.probability = 77;
    auto& d = s.drumBanks[0].patterns[3].voices[6].steps[15];
    d.hit = true; d.velocity = 72; d.timing = 1;
    assert(engine.saveSceneToStorage());
  } else {
    assert(engine.loadSceneByName(name));
    assert(!engine.lastSceneLoadRecoveredAutosave());
  }
  const auto& s = engine.sceneManager().currentScene();
  assert(s.genre.generativeMode == static_cast<uint8_t>(GenerativeMode::House));
  assert(s.genre.recipe == recipe && s.genre.harmonicAuto == (graph == 2) &&
         (graph == 2 || s.genre.harmonicStrategy == graph));
  assert(s.songs[0].length == 4 && s.songMarks[0] == 2 && s.midiOutDest == midi);
  assert(engine.bpm() == 122);
  for (int v = 0; v < 2; ++v) {
    const auto* restored = engine.readableWorkingMelody(v);
    assert(restored && MelodyPromotion::sameMelody(*restored, melody(v)));
  }
  const auto& a = s.synthABanks[0].patterns[1].steps[3];
  const auto& b = s.synthBBanks[0].patterns[2].steps[11];
  const auto& d = s.drumBanks[0].patterns[3].voices[6].steps[15];
  assert(a.note == 54 && a.velocity == 92 && a.timing == -1 && a.accent);
  assert(b.note == 70 && b.velocity == 79 && b.probability == 77);
  assert(d.hit && d.velocity == 72 && d.timing == 1);
  if (action == "resave") assert(engine.saveSceneToStorage());
  std::cout << "PASS " << name << " " << action << std::endl;
}
