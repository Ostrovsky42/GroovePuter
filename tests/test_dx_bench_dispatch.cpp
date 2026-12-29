#include <cassert>
#include <cstdio>
#include "midi_trace_receiver.h"
#include "src/midi/dx_bench_dispatch.h"
#include "src/midi/midi_control_event_queue.h"

int main() {
  using namespace GroovePuterMidi;
  using namespace MidiTest;
  using Type = MusicalEventType;
  using Source = MusicalEventSource;
  using Target = MusicalEventTarget;
  using Sync = MidiTransportEventType;
  Receiver usb(false), din(true);
  DxBenchDispatch dispatch(usb, din);
  auto pass = [&](uint32_t at) {
    usb.now = din.now = at;
    dispatch.service(at);
  };
  auto step = MusicalEvent{Type::NoteOn, Source::PatternPlayer, Target::Dx, 0, 60, 87};
  auto live = MusicalEvent{Type::NoteOn, Source::PerformanceKeyboard, Target::Dx, 0, 60, 104};
  auto off = step;
  off.type = Type::NoteOff;
  MidiOutputSettings settings{};
  dispatch.configure(settings, false, MidiOutDestination::UsbAndDin);
  dispatch.event(step);
  dispatch.configure(settings, true, MidiOutDestination::Usb);
  dispatch.event(step);
  settings.enabled = false;
  dispatch.configure(settings, true, MidiOutDestination::UsbAndDin);
  dispatch.event(step);
  pass(0);
  assert(!usb.ons && !din.ons);
  settings.enabled = true;
  dispatch.configure(settings, true, MidiOutDestination::UsbAndDin);
  assert(dispatch.active());
  dispatch.transport(Sync::Start);
  dispatch.event(step);
  dispatch.event(live);
  pass(1);
  assert(usb.held[2][60] && din.held[9][60]);
  dispatch.panic(true);
  pass(2);
  assert(usb.offs == 1 && !din.offs);
  live.type = Type::NoteOff;
  dispatch.event(live);
  pass(3);
  assert(din.offs == 1);
  dispatch.event(step);
  pass(4);
  dispatch.event(off);
  dispatch.event(step);
  pass(5);
  assert(usb.ons == 3 && din.ons == 3);
  MidiControlEventQueue pending;
  live.type = Type::NoteOn;
  assert(pending.tryPush(live));
  dispatch.transport(Sync::Stop);
  pending.discardPending();
  MusicalEvent queued{};
  assert(!pending.tryPop(queued));
  assert(pending.tryPush(live) && pending.tryPop(queued));
  pass(6);
  usb.silent();
  din.silent();
  dispatch.transport(Sync::Start);
  dispatch.event(step);
  pass(7);
  dispatch.setClockSource(TransportClockSource::GroovePuterInternal);
  dispatch.transport(Sync::Clock);
  dispatch.songPosition(7);
  pass(8);
  assert(!usb.clocks && din.clocks == 1);
  dispatch.configure(settings, true, MidiOutDestination::Din);
  pass(9);
  usb.silent();
  din.silent();
  assert(!dispatch.active() && din.stops == 2 && !usb.stops);
  dispatch.configure(settings, true, MidiOutDestination::UsbAndDin);
  dispatch.event(step);
  pass(10);
  usb.cable = false;
  pass(11);
  assert(dispatch.checkOutput());
  usb.cable = true;
  pass(12);
  dispatch.event(off);
  pass(13);
  assert(usb.ons == 5 && usb.offs == 4); // no replay and no stale release
  din.silent();
  // A mount transition seen by another dispatcher poll must invalidate
  // accepted and paced notes even if the endpoint is already mounted again.
  usb.held[2][60] = false;  // receiver cleared it, the host cannot do so
  dispatch.event(step);
  pass(14);
  ++usb.epoch;
  pass(15);
  dispatch.event(off);
  pass(16);
  assert(usb.ons == 6 && usb.offs == 4);
  din.silent();
  std::printf("DX bench dispatcher PASS (%zu bytes)\n", sizeof(dispatch));
}
