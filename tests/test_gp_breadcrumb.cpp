// Host tests for the crash breadcrumb, watchdog feed hooks and recovery screen
// rules. Built with src/platform/gp_breadcrumb.cpp (see run_gp_breadcrumb_tests.sh).

#include "src/platform/gp_breadcrumb.h"

#include "src/audio/audio_mutation_gate.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace G = GroovePuterCrash;

static int gFailures = 0;

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
      ++gFailures;                                                           \
    }                                                                        \
  } while (0)

namespace {

constexpr uint32_t kHash = 0x12345678u;

void resetSlots(uint32_t hash = kHash) {
  for (G::Record& slot : G::gRecordSlots) G::initRecord(slot, hash);
}

// A valid record as a mark would leave it, for seeding slots in tests.
G::Record makeRecord(G::Stage stage, uint16_t sub, uint32_t counter, uint32_t hash,
                     uint8_t streak = 0) {
  G::Record r{};
  r.magic = G::kRecordMagic;
  r.buildHash = hash;
  r.counter = counter;
  r.stage = static_cast<uint16_t>(stage);
  r.sub = sub;
  r.millisAtMark = 2500;
  r.freeHeap = 40 * 1024;
  r.largestFreeBlock = 12 * 1024;
  r.bootFaultStreak = streak;
  G::sealRecord(r);
  return r;
}

bool contains(const char* haystack, const char* needle) {
  return std::strstr(haystack, needle) != nullptr;
}

// Stores lines for a report and returns them.
void reportFor(G::Stage stage, uint16_t sub, G::ResetKind reset, char (&lines)[G::kReportLines][G::kReportLineChars]) {
  G::BootReport report{};
  report.reset = reset;
  report.stage = stage;
  report.sub = sub;
  report.millisAtMark = 2500;
  report.freeHeap = 40 * 1024;
  report.largestFreeBlock = 12 * 1024;
  report.heapStage = stage;
  report.counter = 7;
  G::formatBootReport(report, lines);
}

void testEncodeValidate() {
  G::Record r{};
  G::initRecord(r, kHash);
  CHECK(G::recordIsValid(r));
  CHECK(r.magic == G::kRecordMagic);

  // Every byte of the record is covered: any single-byte flip is rejected.
  unsigned char bytes[sizeof(G::Record)];
  std::memcpy(bytes, &r, sizeof(r));
  for (std::size_t i = 0; i < sizeof(bytes); ++i) {
    unsigned char copy[sizeof(bytes)];
    std::memcpy(copy, bytes, sizeof(bytes));
    copy[i] ^= 0x5Au;
    G::Record flipped{};
    std::memcpy(&flipped, copy, sizeof(flipped));
    CHECK(!G::recordIsValid(flipped));
  }

  G::Record badMagic = r;
  badMagic.magic = 0;
  CHECK(!G::recordIsValid(badMagic));

  G::Record badStage = r;
  badStage.stage = static_cast<uint16_t>(G::Stage::Count);
  G::sealRecord(badStage);
  CHECK(!G::recordIsValid(badStage));

  // Gate and streak fields are covered by the checksum.
  G::Record gate = r;
  gate.gateBlocks = 3;
  CHECK(!G::recordIsValid(gate));
  G::Record streak = r;
  streak.bootFaultStreak = 1;
  CHECK(!G::recordIsValid(streak));
}

void testDoubleBufferNewestValidWins() {
  G::Record slots[G::kRecordSlots];
  slots[0] = makeRecord(G::Stage::SceneLoad, 3, 10, kHash);
  slots[1] = makeRecord(G::Stage::SceneLoad, 4, 11, kHash);
  CHECK(G::newestValidSlot(slots) == 1);

  // A torn write at panic corrupts the newest slot; the previous mark survives.
  slots[1].sub = 99;  // checksum no longer matches
  CHECK(G::newestValidSlot(slots) == 0);

  slots[0].magic = 0;
  CHECK(G::newestValidSlot(slots) == -1);

  // Several live marks: a corrupted newest slot leaves the previous mark, which
  // would be lost if marks always wrote one fixed slot.
  resetSlots();
  G::gHostTaskIsOwner = true;
  for (uint16_t i = 1; i <= 5; ++i) GP_MARK_LIGHT(PageSwitch, i);
  const int newest = G::newestValidSlot(G::gRecordSlots);
  CHECK(newest >= 0);
  const uint32_t newestCounter = G::gRecordSlots[newest].counter;
  G::gRecordSlots[newest].sub = 99;  // torn write: checksum no longer matches
  G::Record previous = G::latestRecord();
  CHECK(previous.sub == 4);
  CHECK(previous.counter == newestCounter - 1);
  CHECK(previous.stage == static_cast<uint16_t>(G::Stage::PageSwitch));

  // Counter wrap: 0 is newer than 0xFFFFFFFF.
  slots[0] = makeRecord(G::Stage::LoopTop, 1, 0, kHash);
  slots[1] = makeRecord(G::Stage::LoopTop, 2, 0xFFFFFFFFu, kHash);
  CHECK(G::newestValidSlot(slots) == 0);
}

void testCaptureBoot() {
  G::Record slots[G::kRecordSlots];

  // Power-on: no report, both slots start fresh.
  slots[0] = makeRecord(G::Stage::SceneLoad, 3, 5, kHash);
  slots[1] = makeRecord(G::Stage::SceneLoad, 3, 4, kHash);
  G::BootReport out{};
  CHECK(!G::captureBoot(slots, G::ResetKind::Other, kHash, out));
  CHECK(G::recordIsValid(slots[0]) && G::recordIsValid(slots[1]));
  CHECK(slots[0].counter == 0 && slots[1].counter == 0);

  // Watchdog reset after a scene load: reported with its stage and sub.
  slots[0] = makeRecord(G::Stage::SceneLoad, 5, 9, kHash);
  slots[1] = makeRecord(G::Stage::SceneLoad, 4, 8, kHash);
  CHECK(G::captureBoot(slots, G::ResetKind::Watchdog, kHash, out));
  CHECK(out.stage == G::Stage::SceneLoad && out.sub == 5 && out.counter == 9);
  CHECK(out.reset == G::ResetKind::Watchdog);

  // Different build: nothing is reported, its stage numbers mean other things.
  slots[0] = makeRecord(G::Stage::SceneLoad, 5, 9, kHash + 1);
  slots[1] = makeRecord(G::Stage::SceneLoad, 5, 9, kHash + 1);
  CHECK(!G::captureBoot(slots, G::ResetKind::Watchdog, kHash, out));

  // Stage None is never reported.
  slots[0] = makeRecord(G::Stage::None, 0, 1, kHash);
  slots[1] = makeRecord(G::Stage::None, 0, 1, kHash);
  CHECK(!G::captureBoot(slots, G::ResetKind::Panic, kHash, out));

  // Brownout and panic keep their kind.
  slots[0] = makeRecord(G::Stage::Boot, 40, 3, kHash);
  slots[1] = makeRecord(G::Stage::Boot, 40, 2, kHash);
  CHECK(G::captureBoot(slots, G::ResetKind::Brownout, kHash, out));
  CHECK(out.reset == G::ResetKind::Brownout);
  CHECK(out.stage == G::Stage::Boot);
}

void testBootFaultStreak() {
  G::Record slots[G::kRecordSlots];
  G::BootReport out{};

  // First fault before display: streak 1, carried in both slots.
  slots[0] = makeRecord(G::Stage::Boot, 22, 4, kHash);
  slots[1] = makeRecord(G::Stage::Boot, 22, 3, kHash);
  CHECK(G::captureBoot(slots, G::ResetKind::Watchdog, kHash, out));
  CHECK(out.bootFaultStreak == 1);
  CHECK(slots[0].bootFaultStreak == 1 && slots[1].bootFaultStreak == 1);

  // The next boot faults before display again: streak 2 (suppression level).
  slots[0] = makeRecord(G::Stage::Boot, 22, 2, kHash, 1);
  slots[1] = makeRecord(G::Stage::Boot, 22, 1, kHash, 1);
  CHECK(G::captureBoot(slots, G::ResetKind::Watchdog, kHash, out));
  CHECK(out.bootFaultStreak == G::kBootStreakSuppressWatchdog);

  // Faults after bootDisplayReached() (flag set) do not count, whatever the sub:
  // stage 40 and the fatal audio halt 902 both run after display ready.
  slots[0] = makeRecord(G::Stage::Boot, 40, 6, kHash, 0);
  slots[1] = makeRecord(G::Stage::Boot, 40, 5, kHash, 0);
  slots[0].bootFlags = G::kBootDisplayReached;
  slots[1].bootFlags = G::kBootDisplayReached;
  G::sealRecord(slots[0]);
  G::sealRecord(slots[1]);
  CHECK(G::captureBoot(slots, G::ResetKind::Watchdog, kHash, out));
  CHECK(out.bootFaultStreak == 0);
  slots[0] = makeRecord(G::Stage::Boot, 902, 2, kHash, 1);
  slots[0].bootFlags = G::kBootDisplayReached;
  G::sealRecord(slots[0]);
  slots[1] = slots[0];
  slots[1].counter = 1;
  G::sealRecord(slots[1]);
  CHECK(G::captureBoot(slots, G::ResetKind::Panic, kHash, out));
  CHECK(out.bootFaultStreak == 0);

  // A fault in a non-boot stage does not count.
  slots[0] = makeRecord(G::Stage::LoopTop, 2, 6, kHash, 0);
  slots[1] = makeRecord(G::Stage::LoopTop, 1, 5, kHash, 0);
  CHECK(G::captureBoot(slots, G::ResetKind::Watchdog, kHash, out));
  CHECK(out.bootFaultStreak == 0);

  // A power-on (no fault) clears the streak.
  slots[0] = makeRecord(G::Stage::Boot, 22, 2, kHash, 2);
  slots[1] = makeRecord(G::Stage::Boot, 22, 1, kHash, 2);
  CHECK(!G::captureBoot(slots, G::ResetKind::Other, kHash, out));
  CHECK(slots[0].bootFaultStreak == 0 && slots[1].bootFaultStreak == 0);
}

void testLiveMarksAndOwnerFilter() {
  resetSlots();
  G::gHostTaskIsOwner = true;
  const uint32_t before = G::latestRecord().counter;

  GP_MARK_LIGHT(LoopTop, 2);
  G::Record latest = G::latestRecord();
  CHECK(latest.counter == before + 1);
  CHECK(latest.stage == static_cast<uint16_t>(G::Stage::LoopTop));
  CHECK(latest.sub == 2);  // sub is the loop phase, not an iteration count
  CHECK(G::recordIsValid(G::gRecordSlots[latest.counter & 1u]));

  // Marks from another task (MIDI dispatch through the gate) are ignored.
  G::gHostTaskIsOwner = false;
  GP_MARK_LIGHT(AudioGate, 1);
  GP_MARK(SceneSave, 2);
  CHECK(G::latestRecord().counter == before + 1);
  CHECK(G::latestRecord().stage == static_cast<uint16_t>(G::Stage::LoopTop));
  G::gHostTaskIsOwner = true;
}

void testFullMarkSealsStageBeforeHeap() {
  resetSlots();
  G::gHostTaskIsOwner = true;
  const uint32_t before = G::latestRecord().counter;
  GP_MARK(SceneLoad, 4);
  G::Record latest = G::latestRecord();
  // The record is written twice (stage, then heap), one counter step each.
  CHECK(latest.counter == before + 2);
  CHECK(latest.stage == static_cast<uint16_t>(G::Stage::SceneLoad));
  CHECK(latest.heapStage == static_cast<uint16_t>(G::Stage::SceneLoad));
  CHECK(G::recordIsValid(latest));
}

void testProgressFeedsOncePerIteration() {
  resetSlots();
  G::gHostTaskIsOwner = true;
  G::gHostFeedCount = 0;
  const uint32_t before = G::latestRecord().counter;
  constexpr int kIterations = 37;
  for (int page = 0; page < kIterations; ++page) {
    GP_PROGRESS(FileOp, G::FileOpSite::CopyPages);
  }
  CHECK(G::gHostFeedCount == static_cast<uint32_t>(kIterations));
  CHECK(G::latestRecord().counter == before + kIterations);
  CHECK(G::latestRecord().stage == static_cast<uint16_t>(G::Stage::FileOp));
  CHECK(G::latestRecord().sub == static_cast<uint16_t>(G::FileOpSite::CopyPages));

  // A feed from another task does nothing.
  G::gHostTaskIsOwner = false;
  GP_PROGRESS(FileOp, G::FileOpSite::CopyBlock);
  CHECK(G::gHostFeedCount == static_cast<uint32_t>(kIterations));
  G::gHostTaskIsOwner = true;
}

void testGateWaitRecord() {
  resetSlots();
  G::gHostTaskIsOwner = true;
  G::markGateWait(static_cast<uint16_t>(G::AudioGateStep::LockWait), 0,
                  G::kGatePauseRequested);
  G::Record latest = G::latestRecord();
  CHECK(latest.stage == static_cast<uint16_t>(G::Stage::AudioGate));
  CHECK(latest.gateBlocks == 0);
  CHECK(latest.gateFlags == G::kGatePauseRequested);

  G::markGateWait(static_cast<uint16_t>(G::AudioGateStep::LockWait), 70000,
                  G::kGatePauseRequested | G::kGateAudioPaused);
  latest = G::latestRecord();
  CHECK(latest.gateBlocks == 0xFFFFu);  // saturates
  CHECK(latest.gateFlags == (G::kGatePauseRequested | G::kGateAudioPaused));
  CHECK(G::recordIsValid(latest));
}

void testStageTextAndReport() {
  // Every boot label is a name, not "boot step N", and the report line keeps it.
  const uint16_t bootSubs[] = {1, 10, 11, 20, 21, 22, 30, 31, 40, 41, 50, 51, 52, 53, 60, 61,
                               70, 71, 80, 81, 82, 83, 84, 85, 86, 87, 90, 91, 92, 93, 94, 95,
                               100, 900, 901, 902, 922, 930, 952};
  for (uint16_t sub : bootSubs) {
    char text[64];
    G::formatStageText(G::Stage::Boot, sub, text, sizeof(text));
    CHECK(!contains(text, "step"));
    char lines[G::kReportLines][G::kReportLineChars];
    reportFor(G::Stage::Boot, sub, G::ResetKind::Watchdog, lines);
    CHECK(std::strlen(lines[2]) <= 38);
    CHECK(contains(lines[2], text));
  }

  char lines[G::kReportLines][G::kReportLineChars];
  reportFor(G::Stage::FileOp, 9, G::ResetKind::Watchdog, lines);
  CHECK(contains(lines[2], "SD file op: sample scan"));

  // Open and close must stay distinguishable on the panel.
  reportFor(G::Stage::SeqtrakOpen, 3, G::ResetKind::Watchdog, lines);
  CHECK(contains(lines[2], "SEQTRAK open"));
  reportFor(G::Stage::SeqtrakClose, 0, G::ResetKind::Watchdog, lines);
  CHECK(contains(lines[2], "SEQTRAK close"));

  // Longest labels: "Stage: <title>: <label>" stays within 38 characters.
  reportFor(G::Stage::AudioGate, 3, G::ResetKind::Watchdog, lines);
  CHECK(contains(lines[2], "audio gate: IO window close"));
  CHECK(std::strlen(lines[2]) <= 38);
  reportFor(G::Stage::FileOp, 3, G::ResetKind::Watchdog, lines);
  CHECK(contains(lines[2], "SD file op: migrate legacy"));
  CHECK(std::strlen(lines[2]) <= 38);
  reportFor(G::Stage::SceneLoad, 6, G::ResetKind::Watchdog, lines);
  CHECK(contains(lines[2], "scene load: pattern bank"));
  reportFor(G::Stage::LoopTop, 3, G::ResetKind::Watchdog, lines);
  CHECK(contains(lines[2], "main loop: draw"));

  // The retired SmfCommand number is a named reserved stage.
  G::formatStageText(G::Stage::Reserved15, 0, lines[0], sizeof(lines[0]));
  CHECK(std::strcmp(lines[0], "reserved") == 0);

  // Headline per fault kind; the gate line only appears for audio-gate waits.
  reportFor(G::Stage::Boot, 22, G::ResetKind::Panic, lines);
  CHECK(contains(lines[0], "CRASH"));
  CHECK(contains(lines[1], "panic"));
  CHECK(lines[4][0] == '\0');
  reportFor(G::Stage::Boot, 22, G::ResetKind::Brownout, lines);
  CHECK(contains(lines[0], "BROWNOUT"));
  reportFor(G::Stage::Boot, 22, G::ResetKind::Watchdog, lines);
  CHECK(contains(lines[0], "FREEZE"));
  CHECK(contains(lines[3], "Sub-step 22"));
  CHECK(contains(lines[3], "2.5 s"));
  CHECK(contains(lines[5], "Heap free 40 KB  largest 12 KB"));
  CHECK(contains(lines[8], "Mark 7."));
}

void testGateLineAndCoreDumpLine() {
  char lines[G::kReportLines][G::kReportLineChars];
  G::BootReport report{};
  report.reset = G::ResetKind::Watchdog;
  report.stage = G::Stage::AudioGate;
  report.sub = static_cast<uint16_t>(G::AudioGateStep::LockWait);
  report.gateBlocks = 0;
  report.gateFlags = G::kGatePauseRequested;
  report.heapStage = G::Stage::AudioGate;
  report.coreDump = true;
  std::strcpy(report.coreTask, "loopTask");
  report.corePc = 0x42001234u;
  G::formatBootReport(report, lines);
  CHECK(std::strcmp(lines[4], "AUDIO +0 BLK P1 A0") == 0);
  CHECK(contains(lines[2], "audio gate: lock wait"));
  CHECK(std::strcmp(lines[7], "COREDUMP SAVED: loopTask PC 0x42001234") == 0);
  CHECK(std::strlen(lines[7]) <= 38);

  // A wait that ended keeps a note while the loop phase stays the stage.
  report.stage = G::Stage::LoopTop;
  report.sub = 3;
  report.gateBlocks = 2;
  report.gateFlags = G::kGateWaited | G::kGateAudioPaused;
  G::formatBootReport(report, lines);
  CHECK(contains(lines[2], "main loop: draw"));
  CHECK(std::strcmp(lines[4], "AUDIO last wait +2 BLK A1") == 0);

  report.stage = G::Stage::AudioGate;
  report.sub = static_cast<uint16_t>(G::AudioGateStep::LockWait);
  report.gateBlocks = 3;
  report.gateFlags = G::kGatePauseRequested | G::kGateAudioPaused;
  G::formatBootReport(report, lines);
  CHECK(std::strcmp(lines[4], "AUDIO +3 BLK P1 A1") == 0);

  report.coreDump = false;
  G::formatBootReport(report, lines);
  CHECK(lines[7][0] == '\0');
}

void testRecoveryScreenRules() {
  using P = G::RecoveryPhase;
  // Keys held when the screen appears: wait for release, then a press.
  {
    G::RecoveryScreen s{P::HoldKeys, 0};
    CHECK(!G::recoveryStep(s, 100, true));
    CHECK(!G::recoveryStep(s, 2000, true));  // still held: no dismissal
    CHECK(s.phase == P::HoldKeys);
    CHECK(!G::recoveryStep(s, 2100, false));  // released
    CHECK(s.phase == P::AwaitPress);
    CHECK(!G::recoveryStep(s, 2200, false));
    CHECK(!G::recoveryStep(s, 2300, true));  // press after the minimum time
    CHECK(s.phase == P::ReleaseKeys);
    CHECK(!G::recoveryStep(s, 2400, true));  // still held
    CHECK(G::recoveryStep(s, 2500, false));  // released: done
  }
  // A press during the first second is ignored.
  {
    G::RecoveryScreen s{P::AwaitPress, 0};
    CHECK(!G::recoveryStep(s, 300, true));
    CHECK(s.phase == P::AwaitPress);
    CHECK(!G::recoveryStep(s, 400, false));
    CHECK(!G::recoveryStep(s, 1200, true));  // accepted now
    CHECK(s.phase == P::ReleaseKeys);
  }
  // A press held through the minimum time counts once it is seen after it.
  {
    G::RecoveryScreen s{P::AwaitPress, 0};
    CHECK(!G::recoveryStep(s, 1500, true));
    CHECK(s.phase == P::ReleaseKeys);
  }
  // No key at all: continues by itself after the auto-continue time.
  {
    G::RecoveryScreen s{P::AwaitPress, 0};
    CHECK(!G::recoveryStep(s, G::kRecoveryAutoContinueMs - 1, false));
    CHECK(G::recoveryStep(s, G::kRecoveryAutoContinueMs, false));
  }
  // Stuck key in release phase: auto-continue still applies.
  {
    G::RecoveryScreen s{P::ReleaseKeys, 0};
    CHECK(G::recoveryStep(s, G::kRecoveryAutoContinueMs + 5, true));
  }
}

void testBootDisplayClearsStreak() {
  resetSlots();
  G::BootReport out{};
  G::Record slots[G::kRecordSlots];
  slots[0] = makeRecord(G::Stage::Boot, 22, 2, kHash, 1);
  slots[1] = makeRecord(G::Stage::Boot, 22, 1, kHash, 1);
  G::captureBoot(slots, G::ResetKind::Watchdog, kHash, out);
  std::memcpy(G::gRecordSlots, slots, sizeof(slots));
  // The previous boot faulted once, so this boot's fault makes the streak 2.
  CHECK(G::latestRecord().bootFaultStreak == 2);
  G::bootDisplayReached();
  CHECK(G::latestRecord().bootFaultStreak == 0);
  CHECK(G::latestRecord().bootFlags & G::kBootDisplayReached);
  CHECK(G::recordIsValid(G::latestRecord()));
}

// Gate restore semantics, with threads. A stalled audio task leaves the wait
// visible; a finished wait restores the loop phase and keeps the gate note; a
// wait with no iteration writes nothing; a non-owner call writes nothing.
void testGateRestoresLoopPhase() {
  using Step = G::AudioGateStep;
  resetSlots();
  G::gHostTaskIsOwner = true;

  // 1) Outer lock with audio inactive: no wait, the loop phase is untouched.
  {
    AudioMutationGate gate;
    GP_MARK_LIGHT(PageSwitch, 7);
    const uint32_t before = G::latestRecord().counter;
    gate.lockControl();
    gate.unlockControl();
    CHECK(G::latestRecord().counter == before);
    CHECK(G::latestRecord().stage == static_cast<uint16_t>(G::Stage::PageSwitch));
    CHECK(G::latestRecord().sub == 7);
  }

  // 2) Stalled audio: the wait is visible, then audio starts and the loop phase
  //    is restored with a note. A wait that ran while audio advanced has blocks > 0.
  {
    AudioMutationGate gate;
    gate.setAudioTaskActive(true);
    GP_MARK_LIGHT(PageSwitch, 7);
    std::thread control([&gate] {
      gate.lockControl();
      gate.unlockControl();
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    // The spin writes the record; retry on a torn read (fields are constant here).
    G::Record seen{};
    for (int attempt = 0; attempt < 200; ++attempt) {
      seen = G::latestRecord();
      if (seen.stage == static_cast<uint16_t>(G::Stage::AudioGate)) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(seen.stage == static_cast<uint16_t>(G::Stage::AudioGate));
    CHECK(seen.sub == static_cast<uint16_t>(Step::LockWait));
    CHECK(seen.gateBlocks == 0);
    CHECK(seen.gateFlags == G::kGatePauseRequested);  // P1 A0
    std::atomic<bool> stop{false};
    std::thread audio([&gate, &stop] {
      while (!stop.load()) {
        gate.waitAtAudioBoundary();
        std::this_thread::yield();
      }
    });
    control.join();
    stop = true;
    audio.join();
    const G::Record done = G::latestRecord();
    CHECK(done.stage == static_cast<uint16_t>(G::Stage::PageSwitch));
    CHECK(done.sub == 7);
    CHECK(done.gateFlags & G::kGateWaited);
    CHECK(done.gateBlocks > 0);  // audio advanced during the wait
  }

  // 3) IO window: open with audio running, then close while audio is stopped and
  //    started late. The close wait advances audio blocks; the loop phase returns.
  {
    AudioMutationGate gate;
    gate.setAudioTaskActive(true);
    GP_MARK_LIGHT(PageSwitch, 7);
    std::atomic<bool> stop{false};
    std::thread audio1([&gate, &stop] {
      while (!stop.load()) {
        gate.waitAtAudioBoundary();
        std::this_thread::yield();
      }
    });
    gate.lockControl();
    CHECK(gate.openControlIoWindow());
    CHECK(G::latestRecord().stage == static_cast<uint16_t>(G::Stage::PageSwitch));
    stop = true;  // safe: pause is released by the open
    audio1.join();

    std::thread closer([&gate] { CHECK(gate.closeControlIoWindow()); });
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    std::atomic<bool> stop2{false};
    std::thread audio2([&gate, &stop2] {
      while (!stop2.load()) {
        gate.waitAtAudioBoundary();
        std::this_thread::yield();
      }
    });
    closer.join();
    const G::Record closed = G::latestRecord();
    CHECK(closed.stage == static_cast<uint16_t>(G::Stage::PageSwitch));
    CHECK(closed.sub == 7);
    CHECK(closed.gateFlags & G::kGateWaited);
    CHECK(closed.gateBlocks > 0);
    gate.unlockControl();
    stop2 = true;
    audio2.join();
  }

  // 4) A call from a non-owner task (MIDI dispatch through the gate) writes nothing.
  {
    AudioMutationGate gate;
    gate.setAudioTaskActive(true);
    std::atomic<bool> stop{false};
    std::thread audio([&gate, &stop] {
      while (!stop.load()) {
        gate.waitAtAudioBoundary();
        std::this_thread::yield();
      }
    });
    const uint32_t before = G::latestRecord().counter;
    G::gHostTaskIsOwner = false;
    std::thread dispatch([&gate] {
      gate.lockControl();
      gate.unlockControl();
    });
    dispatch.join();
    G::gHostTaskIsOwner = true;
    stop = true;
    audio.join();
    CHECK(G::latestRecord().counter == before);
  }
}

// A non-owner wait (MIDI dispatch) that runs while the owner's wait is pending
// must not touch the owner's saved state. Same-gate overlap is already blocked by
// controlDepth_; here the non-owner waits on its own gate, with the owner flag
// cleared for the duration, and the owner's restore is checked afterwards.
void testNonOwnerWaitLeavesOwnerRestore() {
  resetSlots();
  G::gHostTaskIsOwner = true;
  AudioMutationGate owner;
  owner.setAudioTaskActive(true);
  GP_MARK_LIGHT(PageSwitch, 7);

  std::thread ownerThread([&owner] {
    owner.lockControl();
    owner.unlockControl();
  });
  // Wait until the owner has started its wait and written its first record.
  G::Record seen{};
  for (int attempt = 0; attempt < 500; ++attempt) {
    seen = G::latestRecord();
    if (seen.stage == static_cast<uint16_t>(G::Stage::AudioGate)) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  CHECK(seen.stage == static_cast<uint16_t>(G::Stage::AudioGate));

  // Non-owner wait on another gate, stalled audio, overlapping the owner's wait.
  AudioMutationGate dispatch;
  dispatch.setAudioTaskActive(true);
  G::gHostTaskIsOwner = false;
  // Let the owner's in-flight write (it read the flag before the change) land first.
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  const uint32_t before = G::latestRecord().counter;
  std::thread dispatchThread([&dispatch] {
    dispatch.lockControl();
    dispatch.unlockControl();
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  CHECK(G::latestRecord().counter == before);  // non-owner wrote nothing while spinning

  std::atomic<bool> stopDispatch{false};
  std::thread dispatchAudio([&dispatch, &stopDispatch] {
    while (!stopDispatch.load()) {
      dispatch.waitAtAudioBoundary();
      std::this_thread::yield();
    }
  });
  dispatchThread.join();
  stopDispatch = true;
  dispatchAudio.join();
  G::gHostTaskIsOwner = true;

  // The owner's wait is still pending; let its audio run and check the restore.
  std::atomic<bool> stopOwner{false};
  std::thread ownerAudio([&owner, &stopOwner] {
    while (!stopOwner.load()) {
      owner.waitAtAudioBoundary();
      std::this_thread::yield();
    }
  });
  ownerThread.join();
  stopOwner = true;
  ownerAudio.join();
  const G::Record done = G::latestRecord();
  CHECK(done.stage == static_cast<uint16_t>(G::Stage::PageSwitch));
  CHECK(done.sub == 7);
  CHECK(done.gateFlags & G::kGateWaited);
}

}  // namespace

int main() {
  testEncodeValidate();
  testDoubleBufferNewestValidWins();
  testCaptureBoot();
  testBootFaultStreak();
  testLiveMarksAndOwnerFilter();
  testFullMarkSealsStageBeforeHeap();
  testProgressFeedsOncePerIteration();
  testGateWaitRecord();
  testStageTextAndReport();
  testGateLineAndCoreDumpLine();
  testRecoveryScreenRules();
  testBootDisplayClearsStreak();
  testGateRestoresLoopPhase();
  testNonOwnerWaitLeavesOwnerRestore();
  if (gFailures != 0) {
    std::fprintf(stderr, "gp_breadcrumb tests: %d failure(s)\n", gFailures);
    return 1;
  }
  std::printf("gp_breadcrumb tests: OK\n");
  return 0;
}
