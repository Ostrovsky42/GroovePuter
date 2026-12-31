#include "legacy_generation_fixture.h"
#include <algorithm>
#include <cassert>
#include <cstring>

namespace UI {
void showToast(const char* msg, int durationMs);
}

#define private public
#include "src/dsp/miniacid_engine.h"
#include "src/ui/material_accept_ux.h"
#include "src/ui/material_development_ux.h"
#undef private
#include "src/ui/pages/pattern_edit_page.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/phrase/melody_bar_vary.h"

SerialMock Serial;
SDMock SD;

namespace {

class NullGfx final : public IGfx {
 public:
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int, int, const char*) override {}
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int, int, int, int, IGfxColor) override {}
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* text) const override {
    return text ? static_cast<int>(std::strlen(text)) * 6 : 0;
  }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

UIEvent keyDown(char key, bool alt = false, bool ctrl = false, bool meta = false) {
  UIEvent event{};
  event.event_type = GROOVEPUTER_KEY_DOWN;
  event.key = key;
  event.alt = alt;
  event.ctrl = ctrl;
  event.meta = meta;
  return event;
}

using Melody = PhraseRuntime::RuntimeSynthEventBuffer;

template <typename Page>
void press(Page& page, char key, bool alt = false) {
  auto event = keyDown(key, alt);
  assert(page.handleEvent(event));
}

Melody prepareSteps(MiniAcid& engine, int voice) {
  engine.playing = false;
  auto& scene = engine.sceneManager().currentScene();
  scene.generatorParams.scaleRoot = 2;
  scene.generatorParams.scale = MAJOR;
  // Identical D-major motifs in two different slots. Leave room on both
  // sides of each onset so every group can move up to an eighth either way.
  for (int slot = 0; slot < 2; ++slot) {
    auto& material = scene.materialSlots[voice][slot];
    material.kind = GroovePuterMaterial::MaterialKind::Pattern;
    material.id = GroovePuterMaterial::MaterialId{static_cast<uint32_t>(
        1 + voice * Scene::kMaterialSlotsPerVoice + slot)};
    auto& pattern = voice == 0 ? scene.synthABanks[0].patterns[slot]
                               : scene.synthBBanks[0].patterns[slot];
    pattern = SynthPattern{};
    pattern.steps[2].note = 62;
    pattern.steps[5].note = 66;
    pattern.steps[5].accent = true;
    pattern.steps[9].note = 69;
    pattern.steps[9].velocity = 83;
    pattern.steps[12].note = 62;
  }
  assert(engine.rebuildPatternRuntimeEventBank());
  Melody source{};
  assert(engine.acquireWorkingMelodySource(voice, source));
  assert(source.count == 4);
  return source;
}

const Melody& nextMelody(const MiniAcid& engine, int voice) {
  assert(engine.hasPendingMaterial(voice));
  assert(engine.pendingMaterial_[voice].melody != nullptr);
  return *engine.pendingMaterial_[voice].melody;
}

bool sameMusic(const Melody& a, const Melody& b) {
  return a.count == b.count && a.lengthTicks == b.lengthTicks &&
         std::memcmp(a.events, b.events, a.count * sizeof(a.events[0])) == 0;
}

template <typename Page>
void testDevelopSteps(int voice) {
  MiniAcid engine{44100.0f, nullptr};
  NullGfx gfx;
  Page page{gfx, engine, AudioGuard{}, voice};
  const auto source = prepareSteps(engine, voice);
  const auto basis = engine.captureCurrentPreparationBasis(voice);
  const auto checkSource = [&]() {
    assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Pattern);
    assert(engine.captureCurrentPreparationBasis(voice) == basis);
    Melody current{};
    assert(engine.acquireWorkingMelodySource(voice, current));
    assert(sameMusic(current, source));
    assert(!engine.hasPendingMaterial(1 - voice));
  };

  press(page, 'd');
  auto answer = source;
  answer.events[3].note = 66;  // D to F# in D major.
  assert(sameMusic(nextMelody(engine, voice), answer));
  checkSource();
  for (int delta : {-24, 24, -48, 48}) {
    press(page, 'd');
    auto shifted = source;
    for (int i = 0; i < source.count; ++i) shifted.events[i].startTick += delta;
    assert(sameMusic(nextMelody(engine, voice), shifted));
    checkSource();
  }

  // Check each musical change independently, without fixing the rest of the order.
  auto staccato = source, legato = source, reverse = source;
  for (int i = 0; i < source.count; ++i) {
    const auto& note = source.events[i];
    staccato.events[i].durationSubticks = std::clamp<int>(
        note.durationSubticks / 2, 1, 12 * PhraseRuntime::kSubticksPerTick);
    const int end = i + 1 < source.count ? source.events[i + 1].startTick : source.lengthTicks;
    legato.events[i].durationSubticks = (end - note.startTick) * PhraseRuntime::kSubticksPerTick;
    reverse.events[i].note = source.events[source.count - 1 - i].note;
  }
  bool foundStaccato = false, foundLegato = false, foundReverse = false;
  bool changedRhythm = false, wrapped = false;
  auto previous = nextMelody(engine, voice);
  for (int n = 0; n < MelodyBarVary::kVariants + 2; ++n) {
    press(page, 'd');
    checkSource();
    const auto& next = nextMelody(engine, voice);
    assert(!sameMusic(next, previous) && !sameMusic(next, source));
    if (sameMusic(next, answer)) {
      wrapped = true;
      break;
    }
    foundStaccato |= sameMusic(next, staccato);
    foundLegato |= sameMusic(next, legato);
    foundReverse |= sameMusic(next, reverse);
    for (int i = 1; i < next.count; ++i) {
      const int gap = next.events[i].startTick - next.events[i - 1].startTick;
      changedRhythm |= gap != source.events[i].startTick - source.events[i - 1].startTick;
    }
    previous = next;
  }
  assert(foundStaccato && foundLegato && foundReverse && changedRhythm && wrapped);

  engine.playing = true;
  press(page, '\n');
  assert(engine.isGoQueued(voice));
  press(page, 0x1B);
  assert(!engine.isGoQueued(voice));
  assert(sameMusic(nextMelody(engine, voice), answer));
  press(page, '\n');
  press(page, 'd');
  assert(!engine.isGoQueued(voice));
  assert(!sameMusic(nextMelody(engine, voice), answer));
  press(page, 0x1B);
  assert(!engine.hasPendingMaterial(voice));
  checkSource();

  engine.playing = false;
  press(page, 'd', true);
  auto connected = source;
  for (int i = 0; i < source.count; ++i) connected.events[i].flags |= PhraseRuntime::kEventSlide;
  assert(sameMusic(nextMelody(engine, voice), connected));
  checkSource();
  press(page, 'd');
  assert(sameMusic(nextMelody(engine, voice), answer));
  press(page, '\n');
  assert(!engine.hasPendingMaterial(voice));
  assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Phrase);
  assert(sameMusic(engine.currentPhraseBuffer(voice), answer));

  // STEPS must never silently develop the retained MELODY behind the grid.
  engine.setSequencedSource(voice, MiniAcid::SequencedSource::Pattern);
  for (bool alt : {false, true}) {
    press(page, 'd', alt);
    assert(!engine.hasPendingMaterial(voice));
    assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Pattern);
    const auto* retained = engine.retainedWorkingMelody(voice);
    assert(retained && sameMusic(*retained, answer));
  }
}

template <typename Page>
void testDevelopContextAndNoteEntry(int voice) {
  MiniAcid engine{44100.0f, nullptr};
  NullGfx gfx;
  Page page{gfx, engine, AudioGuard{}, voice};
  auto answer = prepareSteps(engine, voice);
  answer.events[3].note = 66;
  press(page, 'd');
  press(page, 'd');
  assert(engine.tryManual303TargetSwitch(voice, 0, 1));
  press(page, 'd');
  assert(sameMusic(nextMelody(engine, voice), answer));
  const auto& prepared = engine.pendingMaterial_[voice].preparedFor;
  const auto current = engine.captureCurrentPreparationBasis(voice).reference;
  assert(prepared.address == current.address && prepared.id == current.id);

  engine.sceneManager().currentScene().generatorParams.scaleRoot = 0;
  press(page, '\n');
  assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Pattern);
  press(page, 'd');
  answer.events[3].note = 65;  // D to F after switching to C major.
  assert(sameMusic(nextMelody(engine, voice), answer));
  press(page, 0x1B);

  press(page, 'n');
  press(page, 'd');
  assert(!engine.hasPendingMaterial(voice));
  assert(engine.synthPatternForDisplay(voice).steps[0].note == 50);
}

void testDevelopUsesUnsavedSteps() {
  MiniAcid engine{44100.0f, nullptr};
  NullGfx gfx;
  SynthSequencerPage page{gfx, engine, AudioGuard{}, 0};
  auto answer = prepareSteps(engine, 0);
  press(page, 'd');
  assert(engine.adjustWorking303StepNote(0, 2, 1));
  press(page, 'd');
  answer.events[0].note = 63;
  answer.events[3].note = 66;
  assert(sameMusic(nextMelody(engine, 0), answer));
  press(page, 0x1B);
  assert(engine.hasModifiedWorking303Pattern(0));
  assert(engine.synthPatternForDisplay(0).steps[2].note == 63);
  assert(engine.sceneManager().currentScene().synthABanks[0].patterns[0].steps[2].note == 62);
}

void testBlockedShiftAndQueuedGo() {
  MiniAcid engine{44100.0f, nullptr};
  NullGfx gfx;
  SynthSequencerPage page{gfx, engine, AudioGuard{}, 0};
  prepareSteps(engine, 0);
  engine.genreManager().setGenerativeMode(GenerativeMode::House);
  auto& pattern = engine.sceneManager().currentScene().synthABanks[0].patterns[0];
  pattern = SynthPattern{};
  pattern.steps[0].note = 62;
  assert(engine.rebuildPatternRuntimeEventBank());
  engine.playing = true;
  press(page, 'd');
  assert(nextMelody(engine, 0).events[0].note == 66);
  press(page, 'd');  // Earlier cannot move a lone downbeat. Skip to later.
  const auto later = nextMelody(engine, 0);
  assert(later.count == 1 && later.events[0].startTick == 24 && later.events[0].note == 62);
  press(page, '\n');
  engine.processSequencerEvents(PhraseRuntime::kTicksPerBar - 1);
  assert(engine.isGoQueued(0));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  engine.processSequencerEvents(PhraseRuntime::kTicksPerBar);
  assert(!engine.hasPendingMaterial(0));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  assert(sameMusic(engine.currentPhraseBuffer(0), later));

  press(page, 'd', true);
  press(page, '\n');
  assert(engine.isGoQueued(0));
  engine.setSequencedSource(0, MiniAcid::SequencedSource::Pattern);
  engine.processSequencerEvents(2 * PhraseRuntime::kTicksPerBar);
  assert(!engine.isGoQueued(0));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  assert(engine.retainedWorkingMelody(0) && sameMusic(*engine.retainedWorkingMelody(0), later));
}

void preparePendingMaterial(MiniAcid& engine) {
  engine.pendingMaterial_[0].lifecycleBound = true;
  engine.pendingMaterial_[0].queued = true;
}

void testModifiedEnterIsAcceptNeverGo() {
  MiniAcid engine{44100.0f, nullptr};
  preparePendingMaterial(engine);

  const UIEvent accept = keyDown('\n', true);
  assert(GroovePuterMaterialAcceptUx::isAcceptEvent(accept));
  assert(!GroovePuterMaterialDevelopmentUx::isGoEvent(accept, engine, 0));
}

void testAltBackspaceIsDiscardNeverCancel() {
  MiniAcid engine{44100.0f, nullptr};
  preparePendingMaterial(engine);

  const UIEvent discard = keyDown('\b', true);
  assert(GroovePuterMaterialDevelopmentUx::isDiscardEvent(discard));
  assert(!GroovePuterMaterialDevelopmentUx::isCancelEvent(discard, engine, 0));
}

void testEscapeOnlyDisarmsQueuedGoAndKeepsNext() {
  MiniAcid engine{44100.0f, nullptr};
  preparePendingMaterial(engine);
  engine.goQueued_[0] = true;

  const UIEvent escape = keyDown(0x1B);
  assert(GroovePuterMaterialDevelopmentUx::isCancelEvent(escape, engine, 0));
  assert(GroovePuterMaterialDevelopmentUx::handleCancel(engine, 0));
  assert(engine.hasPendingMaterial(0));
  assert(!engine.isGoQueued(0));
}

template <typename Page>
void verifyPageDispatch(Page& page, MiniAcid& engine) {
  preparePendingMaterial(engine);
  engine.playing = true;

  UIEvent accept = keyDown('\n', true);
  assert(page.handleEvent(accept));
  assert(!engine.isGoQueued(0));
  assert(engine.hasPendingMaterial(0));

  UIEvent discard = keyDown('\b', true);
  assert(page.handleEvent(discard));
  assert(engine.hasPendingMaterial(0));

  engine.goQueued_[0] = true;
  UIEvent escape = keyDown(0x1B);
  assert(page.handleEvent(escape));
  assert(!engine.isGoQueued(0));
  assert(engine.hasPendingMaterial(0));
}

void testPatternEditPageDispatchesMaterialCommands() {
  MiniAcid engine{44100.0f, nullptr};
  NullGfx gfx;
  PatternEditPage page{gfx, engine, AudioGuard{}, 0};
  verifyPageDispatch(page, engine);
}

void testSynthSequencerPageDispatchesMaterialCommands() {
  MiniAcid engine{44100.0f, nullptr};
  NullGfx gfx;
  SynthSequencerPage page{gfx, engine, AudioGuard{}, 0};
  verifyPageDispatch(page, engine);
}

}  // namespace

int main() {
  testModifiedEnterIsAcceptNeverGo();
  testAltBackspaceIsDiscardNeverCancel();
  testEscapeOnlyDisarmsQueuedGoAndKeepsNext();
  testPatternEditPageDispatchesMaterialCommands();
  testSynthSequencerPageDispatchesMaterialCommands();
  testDevelopSteps<SynthSequencerPage>(0);
  testDevelopSteps<PatternEditPage>(1);
  testDevelopContextAndNoteEntry<SynthSequencerPage>(0);
  testDevelopContextAndNoteEntry<PatternEditPage>(1);
  testDevelopUsesUnsavedSteps();
  testBlockedShiftAndQueuedGo();
  return 0;
}
