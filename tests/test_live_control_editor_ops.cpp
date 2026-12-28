#include <cassert>
#include <cstdio>
#include <cstring>

#include "src/performance/live_control_editor_ops.h"
#include "src/state/synth_pattern_edit.h"
#include "src/ui/live_control_editor_keys.h"

namespace {
bool sameDrumStep(const DrumStep& a, const DrumStep& b) {
  return a.hit == b.hit && a.accent == b.accent && a.unused == b.unused &&
         a.velocity == b.velocity && a.timing == b.timing &&
         a.fx == b.fx && a.fxParam == b.fxParam && a.probability == b.probability;
}

void testDrumRotation() {
  DrumPatternSet pattern{};
  for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
    for (int step = 0; step < DrumPattern::kSteps; ++step) {
      auto& value = pattern.voices[v].steps[step];
      value.hit = uint8_t((v + step) % 2);
      value.accent = uint8_t(step % 3 == 0);
      value.velocity = uint8_t(step + 63 + v);
      value.probability = uint8_t(step + 55);
      value.timing = int8_t(step - 8);
      value.fx = uint8_t(step % 7);
      value.fxParam = uint8_t(step % 4);
    }
  }
  pattern.lanes[0].targetParam = DRUM_AUTOMATION_REVERB_MIX;
  pattern.lanes[0].nodeCount = 1;
  pattern.lanes[0].nodes[0].step = 7;
  pattern.lanes[0].nodes[0].value = 0.7f;
  pattern.groove.swing = 0.42f;
  pattern.groove.humanize = 0.31f;
  const DrumPatternSet original = pattern;
  constexpr int voice = 3;
  GroovePuterLiveControl::rotateDrumLane(pattern, voice, 1);
  for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
    for (int s = 0; s < DrumPattern::kSteps; ++s) {
      const int from = (v == voice) ? (s + DrumPattern::kSteps - 1) % DrumPattern::kSteps : s;
      assert(sameDrumStep(pattern.voices[v].steps[s], original.voices[v].steps[from]));
    }
  }
  assert(std::memcmp(pattern.lanes, original.lanes, sizeof(pattern.lanes)) == 0);
  assert(pattern.groove.swing == original.groove.swing);
  assert(pattern.groove.humanize == original.groove.humanize);
  GroovePuterLiveControl::rotateDrumLane(pattern, voice, -1);
  assert(std::memcmp(&pattern, &original, sizeof(pattern)) == 0);
  GroovePuterLiveControl::rotateDrumLane(pattern, voice, 16);
  GroovePuterLiveControl::rotateDrumLane(pattern, -1, 1);
  GroovePuterLiveControl::rotateDrumLane(pattern, DrumPatternSet::kVoices, -1);
  assert(std::memcmp(&pattern, &original, sizeof(pattern)) == 0);
}

void testSynthRotation() {
  SynthPattern pattern{};
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    auto& value = pattern.steps[s];
    value.note = int8_t(s % 4 == 0 ? -2 : s % 4 == 1 ? -1 : 48 + s);
    value.slide = uint8_t(s % 2);
    value.accent = uint8_t(s % 3 == 0);
    value.ghost = uint8_t(s % 5 == 0);
    value.velocity = uint8_t(100 - s);
    value.probability = uint8_t(88 + s);
    value.timing = int8_t(s - 7);
    value.fx = static_cast<uint8_t>(StepFx::Retrig);
    value.fxParam = uint8_t((s % 8) + 1);
  }
  const SynthPattern original = pattern;
  GroovePuterUndo::PatternEdit::rotate(pattern, -1);
  for (int s = 0; s < SynthPattern::kSteps; ++s)
    assert(GroovePuterUndo::PatternEdit::sameStep(
        pattern.steps[s], original.steps[(s + 1) % SynthPattern::kSteps]));
  GroovePuterUndo::PatternEdit::rotate(pattern, 1);
  assert(GroovePuterUndo::PatternEdit::samePattern(pattern, original));
}

void testParameterDefault() {
  Parameter cutoff("Cutoff", "Hz", 60.0f, 2500.0f, 800.0f, 19.0625f);
  // Off-grid input (can arrive via automation or external MIDI).
  cutoff.setValue(624.3f);
  const float before = cutoff.value();
  float target = -1.0f;
  assert(GroovePuterLiveControl::continuousDefaultNormalized(cutoff, target));
  assert(cutoff.value() == before);
  cutoff.setNormalized(target);
  assert(std::fabs(cutoff.value() - 800.0f) < 0.001f);

  const char* options[] = {"SAW", "PULSE"};
  Parameter oscillator("OSC", "", options, 2);
  oscillator.setValue(1.0f);
  assert(!GroovePuterLiveControl::continuousDefaultNormalized(oscillator, target));
  assert(oscillator.optionIndex() == 1);
  Parameter fixed("Fixed", "", 1.0f, 1.0f, 1.0f, 0.0f);
  assert(!GroovePuterLiveControl::continuousDefaultNormalized(fixed, target));
}

void testChords() {
  UIEvent event{};
  event.event_type = GROOVEPUTER_KEY_DOWN;
  event.ctrl = true;
  event.key = 'j';
  assert(GroovePuterLiveControl::rotateChord(event) == -1);
  event.key = 'K';
  assert(GroovePuterLiveControl::rotateChord(event) == 1);
  event.key = 0;
  event.scancode = GROOVEPUTER_J;
  assert(GroovePuterLiveControl::rotateChord(event) == -1);
  event.scancode = GROOVEPUTER_R;
  assert(GroovePuterLiveControl::rotateChord(event) == 0);
  assert(GroovePuterLiveControl::resetFocusedParameterChord(event));
  event.alt = true;
  assert(!GroovePuterLiveControl::resetFocusedParameterChord(event));
  event.alt = false;
  event.meta = true;
  assert(!GroovePuterLiveControl::resetFocusedParameterChord(event));
  event.meta = false;
  event.ctrl = false;
  event.scancode = GROOVEPUTER_K;
  assert(GroovePuterLiveControl::rotateChord(event) == 0);
  event.ctrl = true;
  event.event_type = GROOVEPUTER_MOUSE_DOWN;
  assert(GroovePuterLiveControl::rotateChord(event) == 0);
}
}  // namespace

int main() {
  testDrumRotation();
  testSynthRotation();
  testParameterDefault();
  testChords();
  std::puts("Live Control editor operations: PASS");
}
