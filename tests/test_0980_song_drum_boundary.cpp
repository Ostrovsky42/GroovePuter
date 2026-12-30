// Clear the playing SONG drum cell with Backspace on beat 3. The project
// changes immediately, the last kick still plays, and the next bar is empty.
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include "tests/seqtrak_ui_screen.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"
#include "src/ui/pages/song_page.h"

SerialMock Serial;
SDMock SD;

int main() {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(120);
  auto& manager = engine.sceneManager();
  manager.setCurrentDrumPatternIndex(0);
  auto& drums = manager.editCurrentDrumPattern();
  drums = {};
  for (int step : {0, 12}) drums.voices[0].steps[step].hit = true;
  engine.setSongLength(1);
  engine.setSongPattern(0, SongTrack::SynthA, -1);
  engine.setSongPattern(0, SongTrack::SynthB, -1);
  engine.setSongPattern(0, SongTrack::Drums, 0);
  engine.setSongPosition(0);
  engine.setSongMode(true);
  engine.setTrackMuted(2, false);
  Screen screen;
  SongPage page(screen, engine, AudioGuard{});
  page.onEnter(1);
  MusicalEventQueue queue;
  queue.setPhaseReader([](void* context) {
    return static_cast<MiniAcid*>(context)->transportPhaseSteps();
  }, &engine);
  engine.setPatternEventQueue(&queue);
  engine.start();
  std::vector<int> ticks;
  int frame = 0;
  uint32_t block = 0;
  auto renderUntil = [&](int end) {
    while (frame < end) {
      int16_t samples[256]{};
      const int count = std::min(256, end - frame);
      queue.beginMidiRenderBlock(++block, count, engine.transportPhaseSteps(),
                                 engine.bpm(), SAMPLE_RATE, true, false);
      engine.generateAudioBuffer(samples, count);
      queue.endMidiRenderBlock();
      ScheduledMusicalEvent event;
      while (queue.tryPop(event)) {
        if (event.event.type == MusicalEventType::NoteOn &&
            event.event.target == MusicalEventTarget::Drums)
          ticks.push_back(std::lround((frame + event.frameOffset) * 192.0 / SAMPLE_RATE));
      }
      frame += count;
    }
  };
  renderUntil(SAMPLE_RATE);  // Half a bar at 120 BPM.
  assert(ticks == std::vector<int>{0});
  // SONG opens on Synth A. Move through Synth B and DX to DRUMS.
  UIEvent right{};
  right.event_type = GROOVEPUTER_KEY_DOWN;
  right.scancode = GROOVEPUTER_RIGHT;
  assert(page.handleEvent(right));
  assert(page.handleEvent(right));
  assert(page.handleEvent(right));
  UIEvent erase{};
  erase.event_type = GROOVEPUTER_KEY_DOWN;
  erase.key = '\b';
  assert(page.handleEvent(erase));
  assert(engine.songPatternAtSlot(engine.songPlaybackSlot(), 0, SongTrack::Drums) == -1);
  using namespace GroovePuterRhythm::LiveSongArrangementDetail;
  assert(pendingSongMetadata(engine));
  const auto* audible = pendingAudibleSongDrumPatternSet(engine);
  assert(audible && audible->voices[0].steps[12].hit);
  renderUntil(4 * SAMPLE_RATE);
  engine.setPatternEventQueue(nullptr);
  assert(queue.droppedCount() == 0);
  assert((ticks == std::vector<int>{0, 288}));
  assert(engine.isPlaying() && !pendingSongMetadata(engine));
  std::puts("SONG drum clear at the row boundary: PASS");
}
