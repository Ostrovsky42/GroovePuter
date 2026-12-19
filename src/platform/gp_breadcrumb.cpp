#include "src/platform/gp_breadcrumb.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#if GP_BREADCRUMB_DEVICE
#include <esp_attr.h>
#include <esp_core_dump.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp32-hal.h>  // enableLoopWDT(): the UI loop task subscription
#include <esp_app_desc.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#define GP_RTC_NOINIT RTC_NOINIT_ATTR
#else
#define GP_RTC_NOINIT
#endif

namespace GroovePuterCrash {

#if GP_BREADCRUMB_DEVICE
GP_RTC_NOINIT Record gRecordSlots[kRecordSlots];

namespace {
TaskHandle_t gOwnerTask = nullptr;
bool gWatchdogSubscribed = false;
}  // namespace

bool currentTaskOwnsMarks() {
  return gOwnerTask == nullptr || xTaskGetCurrentTaskHandle() == gOwnerTask;
}
#endif

namespace {

struct PendingReport {
  bool valid;
  BootReport report;
};
PendingReport gPending{};
// Set when the boot-loop guard holds back the loop task subscription.
bool gWatchdogSuppressed = false;

struct SubLabel {
  uint16_t sub;
  const char* text;
};

// Labels are kept short: "Stage: <title>: <label>" must fit in one 38-character
// line on the panel. The boot table maps markBootStage() numbers to text here,
// so the record itself carries only numbers.
constexpr SubLabel kBootLabels[] = {
    {1, "setup entry"},          {10, "M5Cardputer begin"},  {11, "M5Cardputer ready"},
    {20, "ES8311 config"},       {21, "I2S init"},           {22, "I2S ready"},
    {30, "display begin"},       {31, "display ready"},      {40, "Encoder8 alloc"},
    {41, "Encoder8 ready"},      {50, "MiniAcid init"},      {51, "MiniAcid ready"},
    {52, "USB MIDI sink"},       {53, "USB MIDI sink ready"}, {60, "sample scan"},
    {61, "sample scan done"},    {70, "display obj alloc"},  {71, "display obj ready"},
    {80, "AudioTask create"},    {81, "AudioTask created"},  {82, "early SD init"},
    {83, "early SD done"},       {84, "SMF runtime (lazy)"}, {85, "SMF deferred"},
    {86, "DSP buffers"},         {87, "DSP buffers done"},   {90, "encoder init"},
    {91, "encoder ready"},       {92, "LED init"},           {93, "LED ready"},
    {94, "first drawUI"},        {95, "first drawUI done"},  {100, "setup complete"},
    {900, "FATAL encoder8"},     {901, "FATAL display obj"}, {902, "FATAL audio task"},
    {922, "I2S init failed"},    {930, "display memory low"}, {952, "USB MIDI/Host failed"},
};

constexpr SubLabel kLoopLabels[] = {
    {1, "input"}, {2, "services"}, {3, "draw"}, {4, "events"},
};
constexpr SubLabel kSceneLoadLabels[] = {
    {1, "begin"}, {2, "select"}, {3, "autosave read"}, {4, "scene read"},
    {5, "apply"}, {6, "pattern bank"}, {7, "done"},
};
constexpr SubLabel kSceneSaveLabels[] = {
    {1, "begin"}, {2, "copy pages"}, {3, "write"}, {4, "done"},
};
constexpr SubLabel kAudioGateLabels[] = {
    {1, "lock wait"}, {2, "IO window open"}, {3, "IO window close"},
};
constexpr SubLabel kSeqtrakReaderLabels[] = {{1, "request"}, {2, "close"}};
constexpr SubLabel kSeqtrakImportLabels[] = {{1, "preview"}, {2, "commit"}};
constexpr SubLabel kFileOpLabels[] = {
    {1, "copy pages"},     {2, "clear pages"},   {3, "migrate legacy"}, {4, "copy harmonic"},
    {5, "clear harmonic"}, {6, "copy melody"},   {7, "clear melody"},  {8, "copy block"},
    {9, "sample scan"},
};

const char* titleOf(Stage stage) {
  switch (stage) {
    case Stage::None: return "none";
    case Stage::Boot: return "boot";
    case Stage::LoopTop: return "main loop";
    case Stage::PageSwitch: return "page switch";
    case Stage::SceneLoad: return "scene load";
    case Stage::SceneSave: return "scene save";
    case Stage::AudioGate: return "audio gate";
    case Stage::SeqtrakOpen: return "SEQTRAK open";
    case Stage::SeqtrakClose: return "SEQTRAK close";
    case Stage::SeqtrakAlloc: return "SEQTRAK alloc";
    case Stage::SeqtrakReader: return "SEQTRAK reader";
    case Stage::SeqtrakImport: return "SEQTRAK import";
    case Stage::SeqtrakPaste: return "SEQTRAK paste";
    case Stage::UsbRole: return "USB role";
    case Stage::MidiSettings: return "MIDI settings";
    case Stage::Reserved15: return "reserved";
    case Stage::FileOp: return "SD file op";
    case Stage::Count: break;
  }
  return "unknown";
}

template <std::size_t N>
const char* labelOf(const SubLabel (&labels)[N], uint16_t sub) {
  for (const SubLabel& entry : labels) {
    if (entry.sub == sub) return entry.text;
  }
  return nullptr;
}

const char* subLabelOf(Stage stage, uint16_t sub) {
  switch (stage) {
    case Stage::Boot: return labelOf(kBootLabels, sub);
    case Stage::LoopTop: return labelOf(kLoopLabels, sub);
    case Stage::SceneLoad: return labelOf(kSceneLoadLabels, sub);
    case Stage::SceneSave: return labelOf(kSceneSaveLabels, sub);
    case Stage::AudioGate: return labelOf(kAudioGateLabels, sub);
    case Stage::SeqtrakReader: return labelOf(kSeqtrakReaderLabels, sub);
    case Stage::SeqtrakImport: return labelOf(kSeqtrakImportLabels, sub);
    case Stage::FileOp: return labelOf(kFileOpLabels, sub);
    default: return nullptr;
  }
}

// Report lines are fixed-width on purpose: a long value is cut at the panel
// edge rather than overflowing. The helper keeps that truncation explicit.
void setLine(char* dst, std::size_t size, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
void setLine(char* dst, std::size_t size, const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(dst, size, fmt, args);
  va_end(args);
}

#if GP_BREADCRUMB_DEVICE
// A dump is reported only when it was written by this firmware: the summary's
// app SHA prefix must match the running image.
bool coreDumpIsThisBuild(BootReport& report) {
  if (esp_core_dump_image_check() != ESP_OK) return false;
  esp_core_dump_summary_t summary{};
  if (esp_core_dump_get_summary(&summary) != ESP_OK) return false;
  if (std::strncmp(reinterpret_cast<const char*>(summary.app_elf_sha256),
                   esp_app_get_elf_sha256_str(), APP_ELF_SHA256_SZ - 1) != 0) {
    return false;
  }
  std::memcpy(report.coreTask, summary.exc_task, sizeof(report.coreTask));
  report.coreTask[sizeof(report.coreTask) - 1] = '\0';
  report.corePc = summary.exc_pc;
  return true;
}

void subscribeUiTask() {
  enableLoopWDT();
  // enableLoopWDT() does nothing while the loop task handle is still null.
  if (esp_task_wdt_status(nullptr) != ESP_OK) {
    esp_task_wdt_add(nullptr);
  }
  gWatchdogSubscribed = true;
}
#endif

}  // namespace

uint32_t buildHashOf(const char* text) {
  uint32_t h = 0x811C9DC5u;
  if (!text) return h;
  for (const char* p = text; *p; ++p) {
    h ^= static_cast<uint8_t>(*p);
    h *= 0x01000193u;
  }
  return h;
}

void initRecord(Record& r, uint32_t buildHash) {
  r = Record{};
  r.magic = kRecordMagic;
  r.buildHash = buildHash;
  sealRecord(r);
}

bool captureBoot(Record (&slots)[kRecordSlots], ResetKind reset, uint32_t buildHash,
                 BootReport& out) {
  out = BootReport{};
  const int index = newestValidSlot(slots);
  const Record newest = index >= 0 ? slots[index] : Record{};
  const bool sameBuild = index >= 0 && newest.buildHash == buildHash;
  const bool report = reset != ResetKind::Other && sameBuild &&
                      newest.stage != static_cast<uint16_t>(Stage::None);
  uint8_t streak = 0;
  if (report) {
    out.reset = reset;
    out.stage = static_cast<Stage>(newest.stage);
    out.sub = newest.sub;
    out.millisAtMark = newest.millisAtMark;
    out.freeHeap = newest.freeHeap;
    out.largestFreeBlock = newest.largestFreeBlock;
    out.heapStage = static_cast<Stage>(newest.heapStage < static_cast<uint16_t>(Stage::Count)
                                           ? newest.heapStage
                                           : 0);
    out.counter = newest.counter;
    out.gateBlocks = newest.gateBlocks;
    out.gateFlags = newest.gateFlags;
    // Before display ready: the flag is set by bootDisplayReached() in the record.
    if (out.stage == Stage::Boot && !(newest.bootFlags & kBootDisplayReached)) {
      const unsigned next = static_cast<unsigned>(newest.bootFaultStreak) + 1u;
      streak = next > 255u ? 255u : static_cast<uint8_t>(next);
    }
    out.bootFaultStreak = streak;
  }
  // Both slots start the new boot. The streak is carried in them until display.
  for (Record& slot : slots) {
    initRecord(slot, buildHash);
    slot.bootFaultStreak = streak;
    sealRecord(slot);
  }
  return report;
}

void formatStageText(Stage stage, uint16_t sub, char* out, std::size_t outSize) {
  if (!out || outSize == 0) return;
  const char* title = titleOf(stage);
  const char* label = subLabelOf(stage, sub);
  if (label) {
    std::snprintf(out, outSize, "%s: %s", title, label);
  } else if (sub == 0) {
    std::snprintf(out, outSize, "%s", title);
  } else if (stage == Stage::Boot) {
    std::snprintf(out, outSize, "boot step %u", static_cast<unsigned>(sub));
  } else {
    std::snprintf(out, outSize, "%s step %u", title, static_cast<unsigned>(sub));
  }
}

int formatBootReport(const BootReport& report, char lines[kReportLines][kReportLineChars]) {
  const char* headline = "RECOVERED FROM A FREEZE";
  const char* resetName = "watchdog";
  if (report.reset == ResetKind::Panic) {
    headline = "RECOVERED FROM A CRASH";
    resetName = "panic";
  } else if (report.reset == ResetKind::Brownout) {
    headline = "RECOVERED FROM BROWNOUT";
    resetName = "brownout";
  }

  char stageText[kReportLineChars + 16];
  formatStageText(report.stage, report.sub, stageText, sizeof(stageText));
  // The heap line names the stage only, so it stays short.
  char heapStageText[kReportLineChars];
  formatStageText(report.heapStage, 0, heapStageText, sizeof(heapStageText));

  const unsigned tenths = static_cast<unsigned>((report.millisAtMark % 1000u) / 100u);
  const unsigned seconds = static_cast<unsigned>(report.millisAtMark / 1000u);

  setLine(lines[0], kReportLineChars, "%s", headline);
  setLine(lines[1], kReportLineChars, "Reset: %s", resetName);
  setLine(lines[2], kReportLineChars, "Stage: %s", stageText);
  setLine(lines[3], kReportLineChars, "Sub-step %u  at %u.%u s after boot",
          static_cast<unsigned>(report.sub), seconds, tenths);
  // The AUDIO line is for a wait in progress only (steps 1-3). Completed steps
  // (4-6) show no audio line.
  const bool gateWaiting = report.stage == Stage::AudioGate && report.sub >= 1 && report.sub <= 3;
  if (gateWaiting) {
    setLine(lines[4], kReportLineChars, "AUDIO +%u BLK P%u A%u",
            static_cast<unsigned>(report.gateBlocks),
            (report.gateFlags & kGatePauseRequested) ? 1u : 0u,
            (report.gateFlags & kGateAudioPaused) ? 1u : 0u);
  } else if (report.gateFlags & kGateWaited) {
    // An earlier wait in this run; the loop phase is the stage above.
    setLine(lines[4], kReportLineChars, "AUDIO last wait +%u BLK A%u",
            static_cast<unsigned>(report.gateBlocks),
            (report.gateFlags & kGateAudioPaused) ? 1u : 0u);
  } else {
    setLine(lines[4], kReportLineChars, "%s", "");
  }
  setLine(lines[5], kReportLineChars, "Heap free %u KB  largest %u KB",
          static_cast<unsigned>(report.freeHeap / 1024u),
          static_cast<unsigned>(report.largestFreeBlock / 1024u));
  setLine(lines[6], kReportLineChars, "Heap sampled at: %s", heapStageText);
  if (report.coreDump) {
    setLine(lines[7], kReportLineChars, "COREDUMP SAVED: %.8s PC 0x%08x",
            report.coreTask, static_cast<unsigned>(report.corePc));
  } else {
    setLine(lines[7], kReportLineChars, "%s", "");
  }
  setLine(lines[8], kReportLineChars, "Mark %u. Press any key.",
          static_cast<unsigned>(report.counter));
  return kReportLines;
}

void watchdogStart() {
#if GP_BREADCRUMB_DEVICE
  gOwnerTask = xTaskGetCurrentTaskHandle();
  // The stock core already initialises the task WDT (5 s, panic). Stretch it and
  // keep the same CPU0 idle check.
  esp_task_wdt_config_t config{};
  config.timeout_ms = kWatchdogTimeoutMs;
  config.idle_core_mask = 1u << 0;
  config.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&config) != ESP_OK) {
    esp_task_wdt_init(&config);
  }
  if (!gWatchdogSuppressed) subscribeUiTask();
#endif
}

void bootDisplayReached() {
  Record next = latestRecord();
  next.bootFlags |= kBootDisplayReached;
  next.bootFaultStreak = 0;
  ++next.counter;
  commitRecord(next);
#if GP_BREADCRUMB_DEVICE
  if (gWatchdogSuppressed) {
    gWatchdogSuppressed = false;
    subscribeUiTask();
  }
#endif
}

#if GP_BREADCRUMB_DEVICE
void watchdogFeed() {
  // Not subscribed (boot-loop guard): feeding would log "task not found".
  if (gWatchdogSubscribed && currentTaskOwnsMarks()) esp_task_wdt_reset();
}
#endif

void captureBootFromHardware(uint32_t buildHash) {
  ResetKind kind = ResetKind::Other;
#if GP_BREADCRUMB_DEVICE
  switch (esp_reset_reason()) {
    case ESP_RST_TASK_WDT:
    case ESP_RST_INT_WDT:
    case ESP_RST_WDT:
      kind = ResetKind::Watchdog;
      break;
    case ESP_RST_PANIC:
      kind = ResetKind::Panic;
      break;
    case ESP_RST_BROWNOUT:
      kind = ResetKind::Brownout;
      break;
    default:
      break;
  }
#endif
  BootReport report{};
  gPending.valid = captureBoot(gRecordSlots, kind, buildHash, report);
  if (!gPending.valid) return;
  gPending.report = report;
#if GP_BREADCRUMB_DEVICE
  gPending.report.coreDump = (kind == ResetKind::Watchdog || kind == ResetKind::Panic) &&
                             coreDumpIsThisBuild(gPending.report);
#endif
  gWatchdogSuppressed = gPending.report.bootFaultStreak >= kBootStreakSuppressWatchdog;
}

bool pendingBootReport(BootReport& out, char (&lines)[kReportLines][kReportLineChars]) {
  if (!gPending.valid) return false;
  out = gPending.report;
  formatBootReport(out, lines);  // formatted on demand; no text kept in RAM
  return true;
}

}  // namespace GroovePuterCrash
