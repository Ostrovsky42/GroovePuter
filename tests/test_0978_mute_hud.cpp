// A muted lane still shows its rhythm, without sounding or sending notes.
#include <algorithm>
#include <cassert>
#include "tests/seqtrak_ui_screen.h"
#include "src/input/musical_event_queue.h"
#include "src/midi/pattern_route_view.h"
#include "src/ui/ui_common.h"
#include "src/ui/screen_geometry.h"

SerialMock Serial;
SDMock SD;

int main() {
  GroovePuterMidi::publishPatternRouteView({});  // Unrouted DX still owns '3'.
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(120);
  auto& manager = engine.sceneManager();
  for (int i = 0; i < 2; ++i) manager.editCurrentSynthPattern(i) = SynthPattern{};
  manager.editCurrentSynthPattern(0).steps[0].note = 40;
  assert(engine.rebuildPatternRuntimeEventBank());
  auto& drums = manager.editCurrentDrumPattern();
  drums = {};
  drums.groove = {0.25f, 0.0f};
  drums.voices[0].steps[0].hit = true;
  drums.voices[0].steps[1].hit = true;  // Swung from tick 24 to tick 30.
  drums.voices[1].steps[0].hit = true;
  drums.voices[1].steps[0].probability = 0;
  for (int i : {0, 2, 3}) engine.setTrackMuted(i, true);

  MusicalEventQueue queue;
  queue.setPhaseReader([](void* context) {
    return static_cast<MiniAcid*>(context)->transportPhaseSteps();
  }, &engine);
  engine.setPatternEventQueue(&queue);
  Screen screen;
  screen.begin();
  unsigned muted = (1u << 0) | (1u << 2) | (1u << 3);
  auto check = [&](unsigned expected) {
    for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC, VisualStyle::AMBER}) {
      UI::currentStyle = style;
      screen.clear(IGfxColor::Black());
      screen.text.clear();
      screen.fills.clear();
      UI::drawMutesOverlay(screen, engine);
      assert(screen.text == "1\n2\n3\n4\n5\n6\n7\n8\n9\n0\n");
      unsigned flashes = 0, underlines = 0;
      for (auto& fill : screen.fills) {
        if (fill.w == 6 && fill.h == 1) {
          const int dx = fill.x - Layout::PERFORMANCE_MUTE_X;
          assert(dx >= 0 && dx <= 81 && dx % 9 == 0);
          assert(fill.y == Layout::PERFORMANCE_HUD.y + Layout::PERFORMANCE_HUD.h - 1);
          underlines |= 1u << (dx / 9);
          continue;
        }
        assert(fill.w == 8 && fill.h == 8);
        const int dx = fill.x + 1 - Layout::PERFORMANCE_MUTE_X;
        assert(dx >= 0 && dx <= 81 && dx % 9 == 0);
        assert(fill.y == Layout::PERFORMANCE_HUD.y && fill.rgb != 0);
        flashes |= 1u << (dx / 9);
      }
      // Display order is A, B, DX, then drums. Engine IDs stay stable.
      const auto hudBits = [](unsigned mask) {
        unsigned result = 0;
        constexpr unsigned groups[] = {1u, 2u, 1024u, 4u, 8u, 512u, 16u, 32u, 320u, 128u};
        for (int i = 0; i < 10; ++i)
          if (mask & groups[i]) result |= 1u << i;
        return result;
      };
      assert(underlines == hudBits(muted));
      assert(flashes == hudBits(expected));
    }
  };
  int frame = 0;
  uint32_t block = 0;
  auto renderTo = [&](int tick) {
    const int ticksPerSecond = static_cast<int>(engine.bpm() * kPPQN / 60);
    const int end = (tick * SAMPLE_RATE) / ticksPerSecond + 2;
    while (frame < end) {
      int16_t samples[256]{};
      const int count = std::min(256, end - frame);
      queue.beginMidiRenderBlock(++block, count, engine.transportPhaseSteps(),
                                 engine.bpm(), SAMPLE_RATE, true, false);
      engine.generateAudioBuffer(samples, count);
      queue.endMidiRenderBlock();
      frame += count;
    }
  };
  engine.setTrackMuted(6, true);
  check(0);  // Rim is still audible, so the lane remains enabled.
  engine.setTrackMuted(8, true);
  muted |= 0x140;
  check(0);
  engine.setTrackMuted(6, false);
  engine.setTrackMuted(8, false);
  muted &= ~0x140;
  engine.start();
  check(0);
  renderTo(0);
  check((1u << 0) | (1u << 2));
  renderTo(16);
  check(0);
  renderTo(25);
  check(0);
  renderTo(31);
  check(1u << 2);
  assert(!engine.isTrackActive(0) && !engine.isTrackActive(2));
  ScheduledMusicalEvent event;
  while (queue.tryPop(event)) assert(event.event.type != MusicalEventType::NoteOn);
  engine.stop();
  check(0);
  engine.setTrackMuted(2, false);
  muted &= ~(1u << 2);
  engine.start();
  check(0);
  frame = 0;
  renderTo(0);
  check((1u << 0) | (1u << 2));
  bool heardKick = false;
  while (queue.tryPop(event)) {
    if (event.event.type == MusicalEventType::NoteOn &&
        event.event.target == MusicalEventTarget::Drums) heardKick = true;
  }
  assert(heardKick && queue.droppedCount() == 0);
  engine.setPatternEventQueue(nullptr);
  engine.pauseTransport();
  check(0);
  engine.setBpm(240);
  engine.start();
  frame = 0;
  renderTo(18);  // 47 ms, long enough for one Cardputer refresh at fast tempos.
  check((1u << 0) | (1u << 2));
  engine.reset();
  muted = (~engine.liveControlActiveMask()) & 0x7ffu;
  check(0);
}
