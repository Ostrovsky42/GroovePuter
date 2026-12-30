#include <cassert>
#include <cstring>

#include "src/ui/pages/genre_action_text.h"

namespace {
using namespace GroovePuterState;
using namespace GenreActionText;
using GroovePuterRhythm::RealizationLevel;

// The read-only part of the engine the page can see before G switches source.
struct Sources {
  const PhraseRuntime::RuntimeSynthEventBuffer* held[2]{};
  bool playing = false;
  bool isPlaying() const { return playing; }
  bool slot = false;
  bool pair = false;
  struct { unsigned count; } steps[2]{};
  const auto* retainedWorkingMelody(int voice) const { return held[voice]; }
  int current303BankIndex(int) const { return 0; }
  int display303LocalPatternIndex(int) const { return 0; }
  bool isMelodySlot(int, int, int) const { return slot; }
  bool pairPlayActive(int) const { return pair; }
  const auto& activePatternRuntimeEvents(int voice) const { return steps[voice]; }
};

void check(const Sources& sources, unsigned bpm, const char* expected) {
  char text[64];
  formatAction(sources, bpm, text, sizeof text);
  assert(std::strlen(text) <= 27);
  assert(std::strcmp(text, expected) == 0);
}

void actions() {
  Sources sources;
  setRequestedPhraseBars(8);
  check(sources, 0, "STEPS 1B DRUMS+A+B");
  check(sources, 172, "STEPS 1B DRUMS+A+B 172BPM");
  toggleGenerationKeepsDrums();
  check(sources, 0, "STEPS 1B KEEP DRUMS");
  check(sources, 122, "STEPS 1B KEEP DRUMS 122BPM");
  toggleGenerationKeepsDrums();

  cycleGenerationTarget();
  check(sources, 122, "MELODY A 8B KEEP DRUMS");
  sources.steps[0].count = 1;
  check(sources, 0, "MELODY A 1B KEEP DRUMS");
  sources.pair = true;
  check(sources, 0, "MELODY A 2B KEEP DRUMS");
  sources.pair = false;
  sources.slot = true;
  check(sources, 0, "MELODY A SLOT KEEP DRUMS");
  PhraseRuntime::RuntimeSynthEventBuffer melody;
  sources.held[0] = &melody;
  check(sources, 0, "MELODY A 8B KEEP DRUMS");
  melody.count = 1;
  check(sources, 0, "MELODY A 1B KEEP DRUMS");
  melody.count = 0;
  melody.lengthTicks = 4 * PhraseRuntime::kTicksPerBar;
  check(sources, 0, "MELODY A 4B KEEP DRUMS");
  cycleGenerationTarget();
  sources.slot = false;
  check(sources, 172, "MELODY B 8B KEEP DRUMS");
  cycleGenerationTarget();
  check(sources, 172, "TAKE 4B DRAFT");
  sources.playing = true;
  check(sources, 172, "TAKE 4B DRAFT - STOP FIRST");
  cycleGenerationTarget();
}

void hints() {
  using Mode = GenerativeMode;
  setGenerationLevel(RealizationLevel::P1Canonical);
  assert(!std::strcmp(styleHint(Mode::House, 0), "Original"));
  setGenerationLevel(RealizationLevel::P2Variation);
  assert(!std::strcmp(styleHint(Mode::Electro, 0), "Variation"));
  setGenerationLevel(RealizationLevel::P3Transformation);
  assert(!std::strcmp(styleHint(Mode::House, 0), "Stab length"));
  assert(!std::strcmp(styleHint(Mode::Electro, kElectroCorpusRecipeId), "Bass timing"));
  assert(!std::strcmp(styleHint(Mode::House, kElectroCorpusRecipeId), "Transform"));
  assert(!std::strcmp(autoRhythmHint(Mode::House, kHouseCorpusRecipeId), "4 ON FLOOR"));
  assert(!std::strcmp(autoRhythmHint(Mode::Electro, 0), "BROKEN"));
  assert(!*autoRhythmHint(Mode::House, kElectroCorpusRecipeId));
  setGenerationLiveliness(GenerationLiveliness::Calm);
  assert(!std::strcmp(styleHint(Mode::House, 0), "Transform"));
  setGenerationLiveliness(GenerationLiveliness::Lively);
  toggleGenerationKeepsDrums();
  assert(!*autoRhythmHint(Mode::Electro, 0));
  cycleGenerationTarget();
  assert(!std::strcmp(styleHint(Mode::House, 0), "Transform"));
  assert(!*autoRhythmHint(Mode::House, 0));
  selectTakeTarget();
  assert(!std::strcmp(styleHint(Mode::House, kHouseCorpusRecipeId), "Stab length"));
  assert(!std::strcmp(autoRhythmHint(Mode::Electro, 0), "BROKEN"));
}
}  // namespace

int main() {
  actions();
  hints();
}
