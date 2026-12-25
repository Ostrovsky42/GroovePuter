#ifndef SEQTRAK_EDIT_SIMULATOR
#define SEQTRAK_EDIT_SIMULATOR
#endif
#ifndef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#define GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#endif
#include "src/midi/seqtrak/edit.h"
#include "src/midi/seqtrak/quick_midi.h"
#include "src/midi/seqtrak/reader.h"
#include "src/ui/project_key.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <vector>

namespace {

struct MidiMsg {
  enum class Kind { NoteOn, NoteOff, Cc } kind;
  uint8_t ch;
  uint8_t d1;
  uint8_t d2;
};

seqtrak::Snapshot makeSnapshot(uint8_t count = 1, uint16_t steps = 16) {
  seqtrak::Snapshot s{};
  s.globalPart = 7;
  s.localPart = 0;
  s.slot = 0;
  s.mode = 1;
  s.steps = steps;
  s.count = count;
  s.usbGeneration = 1;
  for (uint8_t i = 0; i < count; ++i) {
    s.raw[i] = {0, 60, 0, 60, 100, 64, 0, 120};
  }
  return s;
}

seqtrak::EditContext makeContext() {
  return {true, true, true, true, 55, 1, 7, 0, 0, 1, 16, 1, 16383, 60};
}

void testPreviewErrors() {
  using namespace seqtrak;
  std::array<uint8_t, 8> out{};
  EditContext ctx = makeContext();

  // Ok
  {
    Snapshot s = makeSnapshot(1);
    assert(EditTransaction::previewDetailed(s, 0, EditField::Pitch, 2, ctx, true, out) ==
           PreviewError::Ok);
    assert(out[3] == 62);
  }
  // InvalidContext
  {
    Snapshot s = makeSnapshot(1);
    EditContext badCtx = ctx;
    badCtx.stopped = false;
    assert(EditTransaction::previewDetailed(s, 0, EditField::Pitch, 1, badCtx, true, out) ==
           PreviewError::InvalidContext);
    assert(EditTransaction::previewDetailed(s, 1, EditField::Pitch, 1, ctx, true, out) ==
           PreviewError::InvalidContext);
  }
  // MaxNotes
  {
    Snapshot s = makeSnapshot(127);
    assert(EditTransaction::previewDetailed(s, 127, EditField::Add, 1, ctx, true, out) ==
           PreviewError::MaxNotes);
  }
  // OutOfBounds (start < origin)
  {
    Snapshot s = makeSnapshot(1);
    s.raw[0] = {0, 0, 0, 60, 100, 64, 0, 120};
    assert(EditTransaction::previewDetailed(s, 0, EditField::Pitch, 1, ctx, true, out) ==
           PreviewError::OutOfBounds);
  }
  // EndOfCycle (step 16 with gate 240 exceeds 16*120)
  {
    Snapshot s = makeSnapshot(1);
    InsertDefaults ins{60, 100, 64, 240};
    assert(EditTransaction::previewDetailed(s, 1, EditField::Add, 16, ctx, true, out, ins) ==
           PreviewError::EndOfCycle);
  }
  // SamePitchOverlap
  {
    Snapshot s = makeSnapshot(1);
    InsertDefaults ins{60, 100, 64, 120};
    assert(EditTransaction::previewDetailed(s, 1, EditField::Add, 1, ctx, true, out, ins) ==
           PreviewError::SamePitchOverlap);
  }
  // DifferentPitchOverlap when allowDifferent == false
  {
    Snapshot s = makeSnapshot(1);
    InsertDefaults ins{64, 100, 64, 120};
    assert(EditTransaction::previewDetailed(s, 1, EditField::Add, 1, ctx, false, out, ins) ==
           PreviewError::DifferentPitchOverlap);
    assert(EditTransaction::previewDetailed(s, 1, EditField::Add, 1, ctx, true, out, ins) ==
           PreviewError::Ok);
  }
  // ValueRange
  {
    Snapshot s = makeSnapshot(1);
    s.raw[0][3] = 127;
    assert(EditTransaction::previewDetailed(s, 0, EditField::Pitch, 1, ctx, true, out) ==
           PreviewError::ValueRange);
    InsertDefaults badVel{60, 0, 64, 120};
    assert(EditTransaction::previewDetailed(s, 1, EditField::Add, 2, ctx, true, out, badVel) ==
           PreviewError::ValueRange);
  }
  // BadEvent
  {
    Snapshot s = makeSnapshot(1);
    s.raw[0][2] = 1;
    assert(EditTransaction::previewDetailed(s, 0, EditField::Pitch, 1, ctx, true, out) ==
           PreviewError::BadEvent);
  }
}

void testQuickMidiAuditionAndNoteOff() {
  seqtrak::QuickMidi qm;
  std::vector<MidiMsg> sent;
  auto noteOn = [&](uint8_t ch, uint8_t n, uint8_t v) {
    sent.push_back({MidiMsg::Kind::NoteOn, ch, n, v});
    return true;
  };
  auto noteOff = [&](uint8_t ch, uint8_t n, uint8_t v) {
    sent.push_back({MidiMsg::Kind::NoteOff, ch, n, v});
    return true;
  };
  auto cc = [&](uint8_t ch, uint8_t c, uint8_t v) {
    sent.push_back({MidiMsg::Kind::Cc, ch, c, v});
    return true;
  };

  qm.service(100, true, false, noteOn, noteOff, cc);
  assert(sent.empty());

  qm.requestAudition(7, 60, 100, 120);
  qm.service(100, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 1);
  assert(sent[0].kind == MidiMsg::Kind::NoteOn && sent[0].ch == 7 &&
         sent[0].d1 == 60 && sent[0].d2 == 100);

  // Before duration elapses -> no NoteOff.
  qm.service(219, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 1);

  // At 120ms -> auto NoteOff.
  qm.service(220, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 2);
  assert(sent[1].kind == MidiMsg::Kind::NoteOff && sent[1].ch == 7 &&
         sent[1].d1 == 60 && sent[1].d2 == 0);

  // No duplicate NoteOff.
  qm.service(400, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 2);

  // Retrigger before expiry -> NoteOff old, then NoteOn new.
  sent.clear();
  qm.requestAudition(7, 62, 90, 100);
  qm.service(500, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 1);
  qm.requestAudition(8, 67, 110, 80);
  qm.service(540, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 3);
  assert(sent[1].kind == MidiMsg::Kind::NoteOff && sent[1].ch == 7 && sent[1].d1 == 62);
  assert(sent[2].kind == MidiMsg::Kind::NoteOn && sent[2].ch == 8 &&
         sent[2].d1 == 67 && sent[2].d2 == 110);

  // Latest wins when requested multiple times before service().
  sent.clear();
  qm.requestAudition(7, 48, 80, 50);
  qm.requestAudition(7, 55, 95, 60);
  qm.service(700, true, false, noteOn, noteOff, cc);
  // Expiry of (8, 67) happened at 540+80=620, so NoteOff(8,67) + NoteOn(7,55).
  assert(sent.size() == 2);
  assert(sent[0].kind == MidiMsg::Kind::NoteOff && sent[0].ch == 8 && sent[0].d1 == 67);
  assert(sent[1].kind == MidiMsg::Kind::NoteOn && sent[1].ch == 7 &&
         sent[1].d1 == 55 && sent[1].d2 == 95);
  qm.service(760, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 3);
  assert(sent[2].kind == MidiMsg::Kind::NoteOff && sent[2].ch == 7 && sent[2].d1 == 55);
}

void testQuickMidiBackpressureAndDisconnect() {
  seqtrak::QuickMidi qm;
  std::vector<MidiMsg> sent;
  bool allowNoteOn = false;
  bool allowNoteOff = false;

  auto noteOn = [&](uint8_t ch, uint8_t n, uint8_t v) {
    if (!allowNoteOn) return false;
    sent.push_back({MidiMsg::Kind::NoteOn, ch, n, v});
    return true;
  };
  auto noteOff = [&](uint8_t ch, uint8_t n, uint8_t v) {
    if (!allowNoteOff) return false;
    sent.push_back({MidiMsg::Kind::NoteOff, ch, n, v});
    return true;
  };
  auto cc = [&](uint8_t ch, uint8_t c, uint8_t v) {
    sent.push_back({MidiMsg::Kind::Cc, ch, c, v});
    return true;
  };

  // Backpressure on NoteOn -> retries cleanly without stuck NoteOff.
  qm.requestAudition(7, 60, 100, 50);
  qm.service(10, true, false, noteOn, noteOff, cc);
  assert(sent.empty());
  allowNoteOn = true;
  qm.service(20, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 1 && sent[0].kind == MidiMsg::Kind::NoteOn);

  // Backpressure on NoteOff -> retries until accepted, doesn't start next note early.
  qm.requestAudition(7, 64, 100, 50);
  qm.service(80, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 1);
  allowNoteOff = true;
  qm.service(90, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 3);
  assert(sent[1].kind == MidiMsg::Kind::NoteOff && sent[1].d1 == 60);
  assert(sent[2].kind == MidiMsg::Kind::NoteOn && sent[2].d1 == 64);

  // Disconnect (!wireReady) clears active state and consumes pending without emitting.
  sent.clear();
  qm.requestCc(7, 74, 50);
  qm.service(100, false, false, noteOn, noteOff, cc);
  assert(sent.empty());
  assert(qm.ccSentCount() == 0);
  qm.service(200, true, false, noteOn, noteOff, cc);
  assert(sent.empty());
}

void testQuickMidiSysexSuppressionAndCcDedup() {
  seqtrak::QuickMidi qm;
  std::vector<MidiMsg> sent;
  auto noteOn = [&](uint8_t ch, uint8_t n, uint8_t v) {
    sent.push_back({MidiMsg::Kind::NoteOn, ch, n, v});
    return true;
  };
  auto noteOff = [&](uint8_t ch, uint8_t n, uint8_t v) {
    sent.push_back({MidiMsg::Kind::NoteOff, ch, n, v});
    return true;
  };
  auto cc = [&](uint8_t ch, uint8_t c, uint8_t v) {
    sent.push_back({MidiMsg::Kind::Cc, ch, c, v});
    return true;
  };

  // Start note while SysEx idle.
  qm.requestAudition(7, 60, 100, 100);
  qm.service(1000, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 1);

  // While SysEx busy, neither expiry NoteOff nor CC nor new audition emits.
  qm.requestCc(7, 74, 20);
  qm.requestCc(7, 74, 99);
  qm.service(1200, true, true, noteOn, noteOff, cc);
  assert(sent.size() == 1);
  assert(qm.ccSentCount() == 0);

  // Once SysEx finishes, expiry NoteOff and latest CC emit once.
  qm.service(1210, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 3);
  assert(sent[1].kind == MidiMsg::Kind::NoteOff && sent[1].d1 == 60);
  assert(sent[2].kind == MidiMsg::Kind::Cc && sent[2].ch == 7 &&
         sent[2].d1 == 74 && sent[2].d2 == 99);
  assert(qm.ccSentCount() == 1);

  // No duplicate CC on subsequent services.
  qm.service(1220, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 3);
  assert(qm.ccSentCount() == 1);

  // Exercise 14-bit sequence wrap past 16383 -> 1.
  for (int i = 0; i < 16400; ++i) {
    qm.requestCc(7, 71, static_cast<uint8_t>(i & 0x7f));
  }
  qm.service(1300, true, false, noteOn, noteOff, cc);
  assert(qm.ccSentCount() == 2);
  assert(sent.back().kind == MidiMsg::Kind::Cc && sent.back().d1 == 71);

  // Singleton check.
  seqtrak::quickMidi().requestCc(9, 10, 64);
  seqtrak::quickMidi().service(10, true, false, noteOn, noteOff, cc);
  assert(seqtrak::quickMidi().ccSentCount() >= 1);
}

void testProjectKeyStepIntegration() {
  using namespace GroovePuterRhythm;
  assert(ProjectKey::step(60, 1, 0, kScaleMajor) == 62);
  assert(ProjectKey::step(62, 1, 0, kScaleMajor) == 64);
  assert(ProjectKey::step(64, 1, 0, kScaleMajor) == 65);
  assert(ProjectKey::step(65, -1, 0, kScaleMajor) == 64);
  assert(ProjectKey::step(61, 1, 0, kScaleMajor) == 62);
  assert(ProjectKey::step(61, -1, 0, kScaleMajor) == 60);
  assert(ProjectKey::step(127, 1, 0, kScaleMajor) == -1);
  assert(ProjectKey::step(0, -1, 0, kScaleMajor) == -1);
}

void testQuickMidiStage2FifoNoteOffAndCancel() {
  using namespace seqtrak;
  QuickMidi qm;
  std::vector<MidiMsg> sent;
  auto noteOn = [&](uint8_t ch, uint8_t n, uint8_t v) {
    sent.push_back({MidiMsg::Kind::NoteOn, ch, n, v});
    return true;
  };
  auto noteOff = [&](uint8_t ch, uint8_t n, uint8_t v) {
    sent.push_back({MidiMsg::Kind::NoteOff, ch, n, v});
    return true;
  };
  auto cc = [&](uint8_t ch, uint8_t c, uint8_t v) {
    sent.push_back({MidiMsg::Kind::Cc, ch, c, v});
    return true;
  };

  // Held sampler note remains on after 14 seconds and releases during SysEx wait.
  qm.requestAudition(10, 62, 100, 0);
  qm.service(1, true, false, false, noteOn, noteOff, cc);
  qm.service(14001, true, false, false, noteOn, noteOff, cc);
  assert(sent.size() == 1 && sent[0].kind == MidiMsg::Kind::NoteOn);
  qm.requestCc(10, 7, 99);
  qm.releaseAudition();
  qm.service(14002, true, true, true, noteOn, noteOff, cc);
  assert(sent.size() == 1);
  qm.service(14003, true, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 2 && sent[1].kind == MidiMsg::Kind::NoteOff && sent[1].d1 == 62);
  qm.service(14004, true, false, false, noteOn, noteOff, cc);
  assert(sent.size() == 3 && sent[2].kind == MidiMsg::Kind::Cc);
  sent.clear();
  // A released note that never reached USB must not sound later.
  qm.requestAudition(10, 61, 100, 0);
  qm.releaseAudition();
  qm.service(14005, true, false, false, noteOn, noteOff, cc);
  assert(sent.empty());
  // A newer key survives a release of the previous key.
  qm.requestAudition(10, 60, 100, 0);
  qm.service(14006, true, false, false, noteOn, noteOff, cc);
  qm.releaseAudition();
  qm.requestAudition(10, 61, 100, 0);
  qm.service(14007, true, false, false, noteOn, noteOff, cc);
  assert(sent.size() == 3 && sent[1].kind == MidiMsg::Kind::NoteOff &&
         sent[2].kind == MidiMsg::Kind::NoteOn && sent[2].d1 == 61);
  qm.releaseAudition();
  qm.service(14008, true, false, false, noteOn, noteOff, cc);
  sent.clear();

  // 1) Independent CC7 and CC23 delivery on the same channel in FIFO order, plus
  //    coalescing rapid updates per (ch, cc) across multiple channels.
  qm.requestCc(0, 7, 100);
  qm.requestCc(0, 7, 108);  // coalesces with CC7
  qm.requestCc(0, 23, 127); // distinct CC23 must NOT overwrite CC7!
  qm.requestCc(1, 7, 64);   // distinct channel CC7!
  qm.service(10, true, false, false, noteOn, noteOff, cc);
  assert(sent.size() == 3);
  assert(sent[0].kind == MidiMsg::Kind::Cc && sent[0].ch == 0 && sent[0].d1 == 7 && sent[0].d2 == 108);
  assert(sent[1].kind == MidiMsg::Kind::Cc && sent[1].ch == 0 && sent[1].d1 == 23 && sent[1].d2 == 127);
  assert(sent[2].kind == MidiMsg::Kind::Cc && sent[2].ch == 1 && sent[2].d1 == 7 && sent[2].d2 == 64);
  assert(qm.ccSentCount() == 4);

  // 2) Urgent NoteOff fires when sysexTransferActive==true & sysexFrameActive==false,
  //    but is held while sysexFrameActive==true (never splits SysEx TX frame).
  sent.clear();
  qm.requestAudition(7, 60, 100, 40);
  qm.service(100, true, false, false, noteOn, noteOff, cc);
  assert(sent.size() == 1 && sent[0].kind == MidiMsg::Kind::NoteOn);
  qm.requestCc(7, 7, 90);
  qm.requestAudition(7, 64, 100, 40);
  // Mid-frame: NoteOff must wait!
  qm.service(150, true, true, true, noteOn, noteOff, cc);
  assert(sent.size() == 1);
  // Frame ended, session still transferring: urgent NoteOff fires NOW, while new NoteOn & CC wait!
  qm.service(151, true, true, false, noteOn, noteOff, cc);
  assert(sent.size() == 2);
  assert(sent[1].kind == MidiMsg::Kind::NoteOff && sent[1].ch == 7 && sent[1].d1 == 60);
  // Session finishes: queued NoteOn & CC drain.
  qm.service(152, true, false, false, noteOn, noteOff, cc);
  assert(sent.size() == 4);
  assert(sent[2].kind == MidiMsg::Kind::NoteOn && sent[2].d1 == 64);
  assert(sent[3].kind == MidiMsg::Kind::Cc && sent[3].d1 == 7 && sent[3].d2 == 90);

  // 3) cancelPending() drops queued CC/NoteOn while releasing already-sounding NoteOff.
  sent.clear();
  qm.requestCc(2, 7, 50);
  qm.requestAudition(7, 67, 110, 500);
  qm.cancelPending();
  qm.service(160, true, false, false, noteOn, noteOff, cc);
  assert(sent.size() == 1);
  assert(sent[0].kind == MidiMsg::Kind::NoteOff && sent[0].ch == 7 && sent[0].d1 == 64);

  // 4) Reader in Ready state (after completed pull) allows QuickMidi immediately;
  //    USB generation change cancels stale commands in serviceForTransport().
  Reader reader({true, true, true, true, 0}, 0x3ffffu);
  Assembler reqAsm{0};
  std::vector<Packet> rxQueue;
  uint32_t now = 200;
  reader.request(0);
  for (int tick = 0; tick < 500 && !reader.view(); ++tick) {
    reader.service(now, 1, true, true, true, [&](const Packet& p) {
      if (reqAsm.consume(p) == AssembleResult::Complete) {
        const auto f = reqAsm.frame();
        Frame r = f;
        r.bytes[2] = 0x10;
        r.size = 9;
        if (f.bytes[6] == 0x75) {
          if (f.bytes[8] == 0) {
            for (uint8_t b : std::array<uint8_t, 8>{0, 60, 0, 60, 100, 64, 0, 120})
              r.bytes[r.size++] = b;
          }
        } else if (f.bytes[8] == 0x16) {
          r.bytes[r.size++] = 0;
          r.bytes[r.size++] = 16;
        } else if (f.bytes[8] == 0x15) {
          r.bytes[r.size++] = 1;
        } else {
          r.bytes[r.size++] = 0;
        }
        r.bytes[r.size++] = 0xf7;
        for (size_t pos = 0; pos < r.size;) {
          const size_t rem = r.size - pos;
          const size_t cnt = rem > 3 ? 3 : rem;
          Packet pk{};
          pk.bytes[0] = static_cast<uint8_t>(rem > 3 ? 4 : 4 + cnt);
          for (size_t i = 0; i < cnt; ++i) pk.bytes[i + 1] = r.bytes[pos++];
          rxQueue.push_back(pk);
        }
      }
      return true;
    });
    for (const auto& pk : rxQueue) reader.receive(pk, now, 1);
    rxQueue.clear();
    now += 2;
  }
  assert(reader.view() && reader.engaged());
  assert(!reader.sysexTransferActive() && !reader.sysexFrameActive());
  sent.clear();
  qm.serviceForTransport(now, 1, true, true, reader, noteOn, noteOff, cc);
  qm.requestAudition(7, 60, 100, 100);
  qm.requestCc(7, 7, 111);
  qm.serviceForTransport(now + 1, 1, true, true, reader, noteOn, noteOff, cc);
  assert(sent.size() == 2);
  assert(sent[0].kind == MidiMsg::Kind::NoteOn && sent[1].kind == MidiMsg::Kind::Cc);
  // Generation change (1 -> 2) drops stale queued commands while releasing active note.
  sent.clear();
  qm.requestCc(7, 23, 127);
  qm.serviceForTransport(now + 2, 2, true, true, reader, noteOn, noteOff, cc);
  assert(sent.size() == 1 && sent[0].kind == MidiMsg::Kind::NoteOff);
}

// While a SysEx exchange blocks the wire, a sweep of the HUB must not
// evict CH01 when the ninth (or the eleventh) mute arrives.
void testDeferredHubMutes() {
  seqtrak::QuickMidi qm;
  std::vector<MidiMsg> out;
  auto note = [](uint8_t, uint8_t, uint8_t) { return true; };
  auto cc = [&](uint8_t ch, uint8_t id, uint8_t value) {
    out.push_back({MidiMsg::Kind::Cc, ch, id, value});
    return true;
  };
  for (uint8_t ch = 0; ch < 11; ++ch) {
    qm.requestCc(ch, 23, 127);
    qm.service(ch, true, true, false, note, note, cc);
  }
  assert(out.empty());
  qm.service(12, true, false, false, note, note, cc);
  assert(out.size() == 11);
  for (uint8_t ch = 0; ch < 11; ++ch) {
    assert(out[ch].ch == ch && out[ch].d1 == 23 && out[ch].d2 == 127);
  }

  out.clear();
  qm.requestAudition(7, 60, 100, 10);
  qm.service(20, true, false, false, note, note, cc);
  for (unsigned i = 0; i < seqtrak::QuickMidi::kCcSlots; ++i)
    assert(qm.requestCc(0, uint8_t(40+i), 64));
  assert(!qm.requestCc(1, 23, 127));
  assert(qm.requestCc(0, 40, 88)); // still coalesces while full
  int releases = 0;
  auto off = [&](uint8_t, uint8_t, uint8_t) { ++releases; return true; };
  qm.service(30, true, true, false, note, off, cc);
  assert(releases == 1 && out.empty());
  qm.service(31, true, false, false, note, off, cc);
  assert(out.size() == seqtrak::QuickMidi::kCcSlots && out.back().d1 == 40 && out.back().d2 == 88);
  assert(qm.requestCc(1, 23, 127));
  qm.service(32, true, false, false, note, off, cc);
  assert(out.size() == seqtrak::QuickMidi::kCcSlots + 1 && out.back().ch == 1);
}

}  // namespace

int main() {
  testPreviewErrors();
  testQuickMidiAuditionAndNoteOff();
  testQuickMidiBackpressureAndDisconnect();
  testQuickMidiSysexSuppressionAndCcDedup();
  testProjectKeyStepIntegration();
  testQuickMidiStage2FifoNoteOffAndCancel();
  testDeferredHubMutes();
  std::puts("seqtrak quick midi PASS");
  return 0;
}
