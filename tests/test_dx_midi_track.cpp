#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>
#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"
#include "src/state/undo_receipts.h"

SerialMock Serial;
SDMock SD;

int main() {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(120);
  auto& scene = engine.sceneManager().currentScene();
  auto& dx = scene.dx;
  MusicalEventQueue q;
  q.setPhaseReader([](void* context) {
    return static_cast<MiniAcid*>(context)->transportPhaseSteps();
  }, &engine);
  engine.setPatternEventQueue(&q);
  bool audible = false;
  int frame = 0;
  uint32_t block = 0;
  std::vector<int> notes;
  auto drain = [&]() {
    ScheduledMusicalEvent s;
    while (q.tryPop(s)) {
      const auto& ev = s.event;
      if (ev.target != MusicalEventTarget::Dx) continue;
      assert(ev.source == MusicalEventSource::PatternPlayer);
      if (ev.type == MusicalEventType::NoteOn) {
        assert(ev.velocity == 87);
        notes.push_back(ev.note);
      } else if (ev.type == MusicalEventType::NoteOff) notes.push_back(-ev.note);
    }
  };
  auto until = [&](int tick) {
    const int end = tick * SAMPLE_RATE / 192 + 2;
    while (frame < end) {
      int16_t buf[128]{};
      const int count = std::min(128, end-frame);
      q.beginMidiRenderBlock(++block, count, engine.transportPhaseSteps(),
                             engine.bpm(), SAMPLE_RATE, true, false);
      engine.generateAudioBuffer(buf, count);
      for (int i=0;i<count;++i) if (std::abs(int(buf[i]))>20) audible=true;
      q.endMidiRenderBlock();
      drain();
      frame += count;
    }
  };
  for(int i=0; i<10; ++i) engine.setTrackMuted(i,true);
  engine.start();
  until(48);
  assert(notes.empty());
  engine.stop();
  dx.patterns[0].steps[0] = {60,87,12};
  dx.patterns[0].steps[1] = {62,87,24};
  dx.patterns[0].steps[2] = {63,87,24};
  dx.patterns[1].steps[0] = {70,87,24};
  engine.setDxLocalEnabled(true);
  assert(engine.togglePairPlay(2) == MiniAcid::PairPlayResult::Started);
  assert(!engine.pairPlayActive(0) && !engine.pairPlayActive(1));
  frame=0; engine.start(); until(23);
  assert((notes == std::vector<int>{60,-60}));
  until(385); assert(notes.back()==70 && engine.dxPlayingPattern()==2);
  until(769); assert(notes.back()==60 && engine.dxPlayingPattern()==1);
  assert(dx.selected==0);
  assert(audible);
  engine.stop(); drain(); notes.clear();
  engine.setPatternEventQueue(nullptr);
  audible=false; frame=0; engine.start(); until(23); assert(audible);
  engine.stop(); engine.setPatternEventQueue(&q);
  engine.setDxLocalEnabled(false);
  assert(engine.togglePairPlay(2) == MiniAcid::PairPlayResult::Stopped);
  dx.selected=7;
  assert(engine.togglePairPlay(2) == MiniAcid::PairPlayResult::NoNextSlot);
  dx.selected=0;
  frame=0;
  engine.start();
  until(11); assert(notes == std::vector<int>{60});
  until(12); assert((notes == std::vector<int>{60,-60}));
  until(24); assert(notes.back()==62);
  q.takePendingAllNotesOffMask();
  engine.setTrackMuted(10,true); drain();
  assert(dx.muted && q.takePendingAllNotesOffMask() == q.kDxMask);
  const auto n=notes.size();
  until(48);
  assert(notes.size()==n && (engine.trackPulseMask() & 1024));
  engine.setTrackMuted(10,false);
  dx.selected=1;
  until(384); assert(notes.back()==70);
  engine.pauseTransport(); drain();
  assert((q.takePendingAllNotesOffMask() & q.kDxMask) && !engine.trackPulseMask());
  engine.stop();
  auto& song=engine.sceneManager().editSong();
  song.length=3;
  song.positions[0].dx=1;
  song.positions[1].dx=0;
  song.positions[2].dx=2;
  scene.feel.patternBars=1;
  engine.setSongPosition(0);
  engine.setSongMode(true);
  frame=0; notes.clear();
  engine.start();
  until(767);
  assert((notes==std::vector<int>{60,-60,62,-62,63,-63}));
  until(768); assert(notes.back()==70);
  q.takePendingAllNotesOffMask();
  engine.stop(); drain();
  assert((q.takePendingAllNotesOffMask() & q.kDxMask) && q.droppedCount()==0);
  // Alt+M between two steps must not leak notes from the previous source.
  engine.setSongMode(false);
  dx.selected=0;
  song.positions[0].dx=0;
  engine.setSongPosition(0);
  frame=0; notes.clear();
  engine.start();
  until(11); assert(notes==std::vector<int>{60});
  q.takePendingAllNotesOffMask();
  engine.setSongMode(true);
  assert(q.takePendingAllNotesOffMask() & q.kDxMask);
  until(25); assert(notes==std::vector<int>{60});
  engine.setSongMode(false);
  until(49); assert((notes==std::vector<int>{60,63}));
  engine.stop();
  // A two-bar DX Melody has independent overlapping releases and no 303 output.
  drain();
  frame = 0;
  notes.clear();
  scene.dxMelodies.slots[0] = std::make_shared<PhraseRuntime::RuntimeSynthEventBuffer>();
  auto& melody = *scene.dxMelodies.slots[0];
  melody.lengthTicks = 768;
  melody.count = 3;
  // RuntimePhraseEdit permits events in non-chronological storage order.
  melody.events[0] = {396, 12*16, 67, 87};
  melody.events[1] = {12, 24*16, 60, 87};
  melody.events[2] = {12, 12*16, 64, 87};
  scene.dxMelodies.enabled = 1;
  engine.start();
  until(410);
  assert((notes == std::vector<int>{60,64,-64,-60,67,-67}));
  engine.stop();
  frame=0; notes.clear();
  melody.count = 1;
  melody.events[0] = {0, 600*16, 71, 87};
  engine.start();
  until(4);
  assert((notes == std::vector<int>{71}));
  q.takePendingAllNotesOffMask();
  engine.setDxMelodyActive(false);
  assert(!scene.dxMelodyActive() && (q.takePendingAllNotesOffMask() & q.kDxMask));
  engine.stop();
  engine.setPatternEventQueue(nullptr);
  std::puts("DX Pattern, SONG, mute pulse, gates, stop and rest PASS");
}
