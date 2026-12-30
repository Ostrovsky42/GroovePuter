#ifndef GROOVEPUTER_PLATFORM_GP_BREADCRUMB_H
#define GROOVEPUTER_PLATFORM_GP_BREADCRUMB_H

// Crash breadcrumb, UI-task watchdog and recovery screen support.
//
// Two RTC_NOINIT record slots hold the latest marks. A mark writes the slot
// chosen by its counter parity, so a torn write (reset or panic in the middle
// of a write) leaves the other slot with the previous mark. The boot reads both
// slots and keeps the valid one with the newest counter.
//
// Marks are written only by the UI loop task. A mark reached from another task
// through shared code (MIDI dispatch calling the audio gate, for example) is
// ignored, so the record describes the UI loop.
//
// Host builds (SDL, host tests) keep the same record in ordinary memory and
// count watchdog feeds instead of feeding a watchdog.

#include <cstddef>
#include <cstdint>

#if defined(ESP32) || defined(ESP_PLATFORM)
#include <Arduino.h>
#include <esp_heap_caps.h>
#define GP_BREADCRUMB_DEVICE 1
#else
#include <chrono>
#define GP_BREADCRUMB_DEVICE 0
#endif

namespace GroovePuterCrash {

constexpr uint32_t kRecordMagic = 0x47504243u;  // "GPBC"
constexpr int kRecordSlots = 2;
constexpr uint32_t kWatchdogTimeoutMs = 12000u;
// Boot stage at which the display is ready. The watchdog is subscribed here
// when a boot loop is suspected, and a fault before this stage counts toward
// the boot-loop guard.
constexpr uint32_t kDisplayStage = 31u;
// Recovery screen: lines, and the byte size of each. A glyph is 6 px on the
// 240 px panel, so at most 38 characters are visible per line.
constexpr int kReportLines = 9;
constexpr int kReportLineChars = 39;
constexpr uint32_t kRecoveryMinShowMs = 1000u;
constexpr uint32_t kRecoveryAutoContinueMs = 60000u;
// Consecutive boot faults before the watchdog stays unsubscribed until display.
constexpr uint8_t kBootStreakSuppressWatchdog = 2u;

// Stage ids are stored in RTC memory. Append new values; do not renumber.
enum class Stage : uint16_t {
  None = 0,
  Boot = 1,           // sub = markBootStage() number in GroovePuter.ino
  LoopTop = 2,        // sub = LoopPhase
  PageSwitch = 3,     // sub = page index
  SceneLoad = 4,      // sub = SceneLoadStep
  SceneSave = 5,      // sub = SceneSaveStep
  AudioGate = 6,      // sub = AudioGateStep
  SeqtrakOpen = 7,    // sub = studio view
  SeqtrakClose = 8,   // sub = 0
  SeqtrakAlloc = 9,   // sub = allocation site tag
  SeqtrakReader = 10, // sub = SeqtrakReaderStep
  SeqtrakImport = 11, // sub = SeqtrakImportStep
  SeqtrakPaste = 12,  // sub = paste index
  UsbRole = 13,       // sub = 1 role write begins
  MidiSettings = 14,  // sub = 1 MIDI settings write begins
  Reserved15 = 15,    // was SmfCommand; no mark uses it, the number stays reserved
  FileOp = 16,        // sub = FileOpSite (bounded SD loops)
  Count
};

enum class LoopPhase : uint16_t { Input = 1, Services = 2, Draw = 3, Events = 4 };
enum class SceneLoadStep : uint16_t {
  Begin = 1, Select = 2, AutosaveRead = 3, SceneRead = 4, Apply = 5, PatternBank = 6, Done = 7
};
enum class SceneSaveStep : uint16_t { Begin = 1, CopyPages = 2, Write = 3, Done = 4 };
// Written from inside the spin. Once the wait ends the loop phase is restored and
// only the gate note (kGateWaited, blocks) is kept.
enum class AudioGateStep : uint16_t { LockWait = 1, IoWindowOpen = 2, IoWindowClose = 3 };
enum class SeqtrakReaderStep : uint16_t { Request = 1, Close = 2 };
enum class SeqtrakImportStep : uint16_t { Preview = 1, Commit = 2 };
enum class FileOpSite : uint16_t {
  CopyPages = 1,
  ClearPages = 2,
  MigrateLegacy = 3,
  CopyHarmonic = 4,
  ClearHarmonic = 5,
  CopyMelody = 6,
  ClearMelody = 7,
  CopyBlock = 8,
  ScanDirectory = 9,  // one sample-directory entry
};

// Gate state bits written with each audio-gate wait.
constexpr uint8_t kGatePauseRequested = 1u;
constexpr uint8_t kGateAudioPaused = 2u;
// A wait ran earlier; gateBlocks is the audio blocks it saw.
constexpr uint8_t kGateWaited = 4u;
// Boot flag: set by bootDisplayReached(). Faults before it count toward the streak.
constexpr uint8_t kBootDisplayReached = 1u;

// Why the previous run ended. Only the three fault kinds produce a report.
enum class ResetKind : uint8_t { Other, Watchdog, Panic, Brownout };

// POD, no member initialisers: it sits in RTC memory and is never constructed.
struct Record {
  uint32_t magic;
  uint32_t buildHash;
  uint32_t counter;          // marks written since the record was started
  uint32_t millisAtMark;     // millis() when the stage was entered
  uint32_t freeHeap;         // MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT
  uint32_t largestFreeBlock;
  uint16_t stage;
  uint16_t sub;
  uint16_t heapStage;        // stage that sampled the heap (light marks do not)
  uint16_t gateBlocks;       // audio blocks since the gate wait began (saturating)
  uint8_t gateFlags;         // kGatePauseRequested | kGateAudioPaused
  uint8_t bootFaultStreak;   // consecutive faults before display ready
  uint8_t bootFlags;         // kBootDisplayReached
  uint8_t reserved;
  uint32_t checksum;
};
static_assert(sizeof(Record) == 40, "breadcrumb layout changed");

struct BootReport {
  ResetKind reset;
  Stage stage;
  uint16_t sub;
  uint32_t millisAtMark;
  uint32_t freeHeap;
  uint32_t largestFreeBlock;
  Stage heapStage;
  uint32_t counter;
  uint16_t gateBlocks;
  uint8_t gateFlags;
  uint8_t bootFaultStreak;
  bool coreDump;             // a crash dump of this build is kept for the developer
  char coreTask[16];        // task that faulted, from the dump summary
  uint32_t corePc;          // program counter of the fault, from the dump summary
};

inline uint32_t mixWord(uint32_t hash, uint32_t word) {
  return (hash ^ word) * 0x01000193u;
}

// Covers every field except the checksum itself.
inline uint32_t checksumOf(const Record& r) {
  uint32_t h = 0x811C9DC5u;
  h = mixWord(h, r.magic);
  h = mixWord(h, r.buildHash);
  h = mixWord(h, r.counter);
  h = mixWord(h, r.millisAtMark);
  h = mixWord(h, r.freeHeap);
  h = mixWord(h, r.largestFreeBlock);
  h = mixWord(h, (uint32_t(r.stage) << 16) | r.sub);
  h = mixWord(h, (uint32_t(r.heapStage) << 16) | r.gateBlocks);
  h = mixWord(h, (uint32_t(r.gateFlags) << 24) | (uint32_t(r.bootFaultStreak) << 16) |
                 (uint32_t(r.bootFlags) << 8) | r.reserved);
  return h;
}

inline void sealRecord(Record& r) { r.checksum = checksumOf(r); }

inline bool recordIsValid(const Record& r) {
  return r.magic == kRecordMagic &&
         r.stage < static_cast<uint16_t>(Stage::Count) &&
         r.checksum == checksumOf(r);
}

// Index of the valid slot with the newest counter, or -1 when neither is valid.
inline int newestValidSlot(const Record* slots) {
  int best = -1;
  for (int i = 0; i < kRecordSlots; ++i) {
    if (!recordIsValid(slots[i])) continue;
    if (best < 0 || static_cast<int32_t>(slots[i].counter - slots[best].counter) > 0) best = i;
  }
  return best;
}

// FNV-1a over a build identity string. Ties a record to one firmware.
uint32_t buildHashOf(const char* text);

// Writes a fresh, sealed record for this firmware with no marks.
void initRecord(Record& r, uint32_t buildHash);

// Pure decision, testable on the host. Starts a fresh record in both slots for
// this boot. Returns true and fills `out` only when the previous run ended in a
// fault, a valid record exists, and it was written by the same build. Also
// works out the boot fault streak: a fault at a Boot stage before kDisplayStage
// adds one to the previous streak.
bool captureBoot(Record (&slots)[kRecordSlots], ResetKind reset, uint32_t buildHash,
                 BootReport& out);

// Recovery screen text. Returns the number of lines written (kReportLines).
int formatBootReport(const BootReport& report, char lines[kReportLines][kReportLineChars]);

// "<stage>: <sub label>" or "<stage> step N" into out. Always NUL-terminated.
void formatStageText(Stage stage, uint16_t sub, char* out, std::size_t outSize);

// Recovery screen state machine. Pure, so the key rules are testable on the
// host. The screen waits for every key to be released first, then accepts a
// press that comes at least kRecoveryMinShowMs after it appeared, then waits for
// that press to be released. It continues by itself after
// kRecoveryAutoContinueMs in any phase.
enum class RecoveryPhase : uint8_t { HoldKeys, AwaitPress, ReleaseKeys, Done };
struct RecoveryScreen {
  RecoveryPhase phase;
  uint32_t shownAtMs;
};
// Returns true once the screen should be dismissed.
inline bool recoveryStep(RecoveryScreen& screen, uint32_t nowMs, bool anyKeyDown) {
  if (screen.phase == RecoveryPhase::Done) return true;
  const uint32_t elapsed = nowMs - screen.shownAtMs;
  if (elapsed >= kRecoveryAutoContinueMs) {
    screen.phase = RecoveryPhase::Done;
    return true;
  }
  switch (screen.phase) {
    case RecoveryPhase::HoldKeys:
      if (!anyKeyDown) screen.phase = RecoveryPhase::AwaitPress;
      break;
    case RecoveryPhase::AwaitPress:
      if (anyKeyDown && elapsed >= kRecoveryMinShowMs) screen.phase = RecoveryPhase::ReleaseKeys;
      break;
    case RecoveryPhase::ReleaseKeys:
      if (!anyKeyDown) screen.phase = RecoveryPhase::Done;
      break;
    case RecoveryPhase::Done:
      break;
  }
  return screen.phase == RecoveryPhase::Done;
}

#if GP_BREADCRUMB_DEVICE
// The live records sit in RTC memory and are defined in gp_breadcrumb.cpp.
extern Record gRecordSlots[kRecordSlots];
// True when the calling task may write marks: the UI loop task, or any task
// before watchdogStart() has recorded it.
bool currentTaskOwnsMarks();
#else
// Host: ordinary memory, inline so host builds that compile the engine need no
// extra translation unit.
inline Record gRecordSlots[kRecordSlots]{};
inline bool gHostTaskIsOwner = true;   // test hook: marks from "another task" are ignored
inline uint32_t gHostFeedCount = 0;    // test hook: watchdog feeds from the owner task
inline bool currentTaskOwnsMarks() { return gHostTaskIsOwner; }
#endif

// Newest valid slot, or a sealed empty record when neither slot is valid yet.
inline Record latestRecord() {
  const int index = newestValidSlot(gRecordSlots);
  if (index >= 0) return gRecordSlots[index];
  Record empty{};
  empty.magic = kRecordMagic;
  sealRecord(empty);
  return empty;
}

// Seals the record and writes the slot selected by its counter parity.
inline void commitRecord(Record& next) {
  sealRecord(next);
  gRecordSlots[next.counter & 1u] = next;
}

// Milliseconds since boot (device) or since first use (host).
inline uint32_t breadcrumbNowMs() {
#if GP_BREADCRUMB_DEVICE
  return static_cast<uint32_t>(millis());
#else
  static const auto start = std::chrono::steady_clock::now();
  return static_cast<uint32_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start).count());
#endif
}

// Full mark: two writes. The stage is written and sealed before the heap is
// sampled, and the sample is written again to the other slot, so a fault inside
// the heap walk keeps the stage. One mark advances the counter by two. Heap
// queries walk the allocator: use only for rare events, never per frame.
inline void markFull(Stage stage, uint16_t sub) {
  if (!currentTaskOwnsMarks()) return;
  Record next = latestRecord();
  next.stage = static_cast<uint16_t>(stage);
  next.sub = sub;
  next.millisAtMark = breadcrumbNowMs();
  ++next.counter;
  commitRecord(next);

  uint32_t freeBytes = 0;
  uint32_t largestBytes = 0;
#if GP_BREADCRUMB_DEVICE
  constexpr uint32_t kCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  freeBytes = static_cast<uint32_t>(heap_caps_get_free_size(kCaps));
  largestBytes = static_cast<uint32_t>(heap_caps_get_largest_free_block(kCaps));
#endif
  next.freeHeap = freeBytes;
  next.largestFreeBlock = largestBytes;
  next.heapStage = static_cast<uint16_t>(stage);
  // Second write takes the other slot (counter + 1), so a fault during the write
  // keeps the stage record in the first slot.
  ++next.counter;
  commitRecord(next);
}

// Light mark: stage, sub, time and counter only, no heap query. The heap fields
// keep the last full mark; heapStage says which stage sampled them.
inline void markLight(Stage stage, uint16_t sub) {
  if (!currentTaskOwnsMarks()) return;
  Record next = latestRecord();
  next.stage = static_cast<uint16_t>(stage);
  next.sub = sub;
  next.millisAtMark = breadcrumbNowMs();
  ++next.counter;
  commitRecord(next);
}

// Audio-gate wait diagnostics: the stage plus how many audio blocks ran since the
// wait began, and the pause flags. Called from the spin; writes no heap.
// Sets stage and sub together with the gate note.
inline void markGateState(Stage stage, uint16_t sub, uint32_t blocksSinceWait, uint8_t flags) {
  if (!currentTaskOwnsMarks()) return;
  Record next = latestRecord();
  next.stage = static_cast<uint16_t>(stage);
  next.sub = sub;
  next.gateBlocks = blocksSinceWait > 0xFFFFu ? static_cast<uint16_t>(0xFFFFu)
                                              : static_cast<uint16_t>(blocksSinceWait);
  next.gateFlags = flags;
  next.millisAtMark = breadcrumbNowMs();
  ++next.counter;
  commitRecord(next);
}

inline void markGateWait(uint16_t step, uint32_t blocksSinceWait, uint8_t flags) {
  markGateState(Stage::AudioGate, step, blocksSinceWait, flags);
}

// Feeds the UI task watchdog. Owner task only. Never call it from inside a wait
// that is meant to trip the watchdog (the audio-gate spin does not feed).
#if GP_BREADCRUMB_DEVICE
void watchdogFeed();
#else
inline void watchdogFeed() {
  if (currentTaskOwnsMarks()) ++gHostFeedCount;
}
#endif

// Starts the task watchdog for the UI loop task (12 s, panic on trigger) and
// subscribes that task, unless captureBootFromHardware() found a boot loop; then
// the subscription waits for bootDisplayReached(). Records the calling task as
// the owner. Host: no-op.
void watchdogStart();

// Called when the display is ready (boot stage kDisplayStage). Clears the boot
// fault streak and subscribes the loop task if the watchdog was held back.
void bootDisplayReached();

// Boot entry: reads the hardware reset reason, runs captureBoot() on the live
// records and keeps the report for the session. Must run before watchdogStart()
// and before the first mark of this boot.
void captureBootFromHardware(uint32_t buildHash);

// Copies the pending report and its text. Non-consuming: the report stays
// available for the rest of the session. Returns false when there is none.
bool pendingBootReport(BootReport& out, char (&lines)[kReportLines][kReportLineChars]);

}  // namespace GroovePuterCrash

// Stage marks. `stage` is a GroovePuterCrash::Stage enumerator name.
#define GP_MARK(stage, sub) \
  ::GroovePuterCrash::markFull(::GroovePuterCrash::Stage::stage, static_cast<uint16_t>(sub))
#define GP_MARK_LIGHT(stage, sub) \
  ::GroovePuterCrash::markLight(::GroovePuterCrash::Stage::stage, static_cast<uint16_t>(sub))
#define GP_WDT_FEED() ::GroovePuterCrash::watchdogFeed()
// For each iteration of a BOUNDED loop that can run long (SD copy and delete
// loops): light mark plus watchdog feed. Never use it in a spin or an open-ended
// wait.
#define GP_PROGRESS(stage, sub) \
  do {                          \
    GP_MARK_LIGHT(stage, sub);  \
    GP_WDT_FEED();              \
  } while (0)

#endif  // GROOVEPUTER_PLATFORM_GP_BREADCRUMB_H
