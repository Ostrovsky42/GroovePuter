#include "src/midi/seqtrak/simulator.h"
#include "src/ui/phrase_notes_view.h"
#include <cassert>
using namespace seqtrak;

int main() {
  for (uint8_t p = 0; p < 3; ++p)
    for (unsigned field = 0; field < 3; ++field) {
      Session session;
      SimulatedDevice device;
      auto h = device.pull(session, p);
      auto* s = session.snapshot(h);
      assert(s && s->localPart == p && s->globalPart == 7 + p);
      EditSimulator edit(session);
      EditCapabilities caps{};
      caps.overlapDifferentPitches = true;
      auto before = device.notes;
      const EventRef ref{s->sessionId, s->revision, 1};
      assert(!edit.stage(h, ref, EditField(field), 1, caps, device.context(p)));
      caps.enabled[p][field] = true;
      assert(edit.stage(h, ref, EditField(field), 1, caps, device.context(p)));
      assert(edit.confirm() && !edit.confirm());
      auto compare = device.pull(session, p);
      assert(edit.checkSnapshot(compare, device.context(p)));
      assert(session.release(compare));
      assert(device.apply(edit, p, 1) && device.changes == 1);
      assert(!device.apply(edit, p, 1) && device.changes == 1);
      auto verify = device.pull(session, p);
      assert(edit.verifySnapshot(verify, device.context(p)));
      if (!field) {
        before[p][1][6] = 1;
        before[p][1][7] = 112;
      } else
        ++before[p][1][field + 2];
      assert(before == device.notes);
      assert(session.release(verify) && session.release(h));
    }
  PhraseNotesView::RemoteFocus focus;
  Snapshot s{};
  s.steps = 13;
  focus.load(s, 60);
  assert(focus.index == -1);
  s.count = 127;
  for (int i = 0; i < 127; ++i) s.raw[i] = {0, 60, 0, 60, 100, 64, 0, 120};
  focus.load(s, 60);
  for (int i = 1; i <= 127; ++i) {
    int pos = 0;
    assert(focus.chord(s, pos, true) == 127);
    assert(focus.index == i % 127 && pos == focus.index + 1);
  }
  s.raw[0][1] = 59;
  focus.load(s, 60);
  assert(focus.step == 12);
  focus.move(s, 1);
  assert(focus.index == 0);
  focus.move(s, -1);
  assert(focus.index == -1);
  assert(PhraseNotesView::scroll(0, 126, 127) == 122);
  PhraseRuntime::RuntimeSynthEventBuffer local{};
  local.events[0].startTick = 24;
  local.events[0].durationSubticks = 384;
  s.raw[0][0] = 1;
  s.raw[0][1] = 52;
  auto a = PhraseNotesView::event(local, 0), b = PhraseNotesView::event(s, 0, 60);
  assert(a.start == b.start && a.length == b.length);
  for (unsigned time = 0; time < 384; ++time)
    assert(PhraseNotesView::x(time * 80, 0, 24, 212) == int(24 + time * 212 / 384));
}
