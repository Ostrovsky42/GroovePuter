#include "src/ui/external_device_studio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include <M5Cardputer.h>
#include "src/ui/imu_probe.h"
#ifdef GROOVEPUTER_TILT
#include "src/input/tilt_axis.h"
#include "src/input/tilt_settings_file.h"
#endif
#include <SD.h>
#include <SPI.h>
#include "esp_system.h"
#include "esp_rom_sys.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "src/build_identity_generated.h"
#include "src/dsp/miniacid_engine.h"
#include "src/audio/drum_worker.h"
#include "src/platform/core_idle_probe.h"
#include "src/diag/melody_pending_census.h"
#include "cardputer_display.h"
#include "src/platform/cardputer_usb_role_runtime.h"
#include "src/platform/cardputer_usb_host_midi.h"
// Single binary, two USB roles: only when the core does not start TinyUSB Device before
// setup() (CDCOnBoot=default) can project code pick Device or Host from the saved role.
#if !ARDUINO_USB_CDC_ON_BOOT
#define GP_USB_ROLE_RUNTIME 1
#endif
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
#include "src/midi/latency_histogram.h"
#include "src/input/cardputer_diagnostic_shortcut.h"
static GroovePuterMidi::LatencyHistogram g_queueLatency;  // dispatch push -> loop apply
#endif
// External Mod button: tap = delete the note under the cursor, hold = clear the melody.
#include "src/midi/mod_hold_tracker.h"
#include "src/input/external_step_owner.h"
#include "src/midi/nudge_repeater.h"
static GroovePuterMidi::ModHoldTracker g_modHold;
static GroovePuterMidi::NudgeRepeater g_nudgeRepeat;
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include "src/ui/miniacid_display.h"
#include "miniacid_encoder8.h"
#include "scene_storage_cardputer.h"
#include "src/ui/led_manager.h"
#include "src/audio/audio_diagnostics.h"
#include "src/audio/audio_mutation_gate.h"
#include "src/audio/audio_ui_relief.h"
#include "src/platform/cardputer_adv_hardware.h"
#include "src/platform/cardputer_ble_midi.h"
#include "src/platform/cardputer_control_memory.h"
#include "src/platform/cardputer_smf_player_registry.h"
#include "src/platform/cardputer_midi_settings_session.h"
#include "src/platform/cardputer_performance_config_store.h"
#include "src/platform/cardputer_usb_midi_service.h"
#include "src/platform/cardputer_wdt_diagnostics.h"
#include "src/platform/gp_breadcrumb.h"
#include "src/ui/key_normalize.h"
#include "src/ui/ui_common.h"
#include "src/input/performance_keyboard.h"
#include "src/input/performance_control.h"
#include "src/input/live_parameter.h"
#include "src/ui/midi_learn_view.h"
#include "src/input/performance_harmony_bridge.h"
#include "src/input/performance_harmony_route_cache.h"
#include "src/input/call_response_listener.h"
#include "src/input/call_response_harmony.h"
#include "src/input/performance_harmony_lookahead.h"
#include "src/input/call_response_motif.h"
#include "src/input/call_response_planner.h"
#include "src/input/looper.h"
#include "src/input/monitor_click.h"
#include "src/input/performance_input_fanout.h"
#include "src/audio/pattern_paging.h"
#include "src/input/cardputer_input_edges.h"
#include "src/input/internal_synth_output.h"
#include "src/input/musical_event_queue.h"
#include "src/midi/external_midi_clock_follower.h"
#include "src/midi/external_midi_transport_event_queue.h"
#include "src/midi/transport_clock_runtime.h"
#include "src/audio/follow_mute_ramp.h"
#include "src/ui/workflow_mode.h"
#include "src/output/output_ownership.h"
#include <new>

static constexpr IGfxColor CP_BLACK = IGfxColor::Black();

CardputerDisplay g_display;
MiniAcidDisplay* g_miniDisplay = nullptr;
SceneStorageCardputer g_sceneStorage;
#include "src/audio/audio_out_i2s.h"
#include "src/platform/cardputer_capabilities.h"
#if GROOVEPUTER_ENABLE_SAMPLER
#include "src/sampler/ram_sample_store.h"
RamSampleStore g_sampleStore;
#endif

static AudioOutI2S g_audioOut;
static int16_t g_audioBuffer[kBlockFrames];
static MonitorClick g_monitorClick;
static bool g_audioOutputReady = false;
static uint32_t g_audioMidiBlockSequence = 0;

TaskHandle_t g_audioTaskHandle = nullptr;
static AudioMutationGate g_audioMutationGate;
static std::atomic<uint32_t> g_lastUiLoopUs{0};
static std::atomic<uint32_t> g_totalRenderUs{0};
static UiDrawCadence g_uiDrawCadence;
static uint32_t g_lastUiDrawUs = 0;
static uint32_t g_peakUiDrawUs = 0;

// Static engine instance to avoid heap fragmentation
static DrumWorker g_drumWorker;
static MiniAcid g_miniAcidInstance(kSampleRate, &g_sceneStorage);
static MusicalEventRouter g_musicalEventRouter;
static MusicalEventQueue g_patternMusicalEventQueue;
static ExternalMidiTransportEventQueue g_externalMidiTransportQueue;
static GroovePuterMidi::ExternalMidiClockFollower g_externalClockFollower;
GP_CONTROL_RTC_ATTR static PerformanceKeyboard g_performanceKeyboard(g_musicalEventRouter);
static GroovePuterPerformance::PerformanceHarmonyBridge g_performanceHarmonyBridge;
GP_CONTROL_RTC_ATTR static GroovePuterPerformance::PerformanceHarmonyRouteCache g_performanceHarmonyRouteCache{};
static InternalSynthOutput g_internalSynthOutput(g_miniAcidInstance, g_audioMutationGate);
static uint32_t g_lastLiveInputEpoch = 0;
// PERFORM input -> PARTNER + LOOPER (set in setup()).
static PerformanceInputFanout g_performanceInputFanout;
MiniAcid* volatile g_miniAcid = nullptr;
Encoder8Miniacid* g_encoder8 = nullptr;

#if defined(ESP32) || defined(ESP_PLATFORM)
RTC_DATA_ATTR static uint32_t g_bootStage = 0;
#else
static uint32_t g_bootStage = 0;
#endif

// Identity of this firmware: a breadcrumb written by another build is not
// reported, because its stage numbers would map to the wrong text.
static uint32_t firmwareBuildHash() {
  return GroovePuterCrash::buildHashOf(GroovePuterBuild::kVersion) ^
         (GroovePuterCrash::buildHashOf(GroovePuterBuild::kSourceCommit) * 0x9E3779B1u);
}

static void markBootStage(uint32_t stage, const char* msg = nullptr) {
  g_bootStage = stage;
  // Setup runs inside the watchdog-subscribed loop task, so every boot stage
  // both records the breadcrumb and feeds the watchdog.
  GP_MARK(Boot, stage);
  if (stage == GroovePuterCrash::kDisplayStage) GroovePuterCrash::bootDisplayReached();
  GP_WDT_FEED();
  if (msg) {
    Serial.printf("[BOOT-STAGE] %u %s\n", (unsigned)stage, msg);
  } else {
    Serial.printf("[BOOT-STAGE] %u\n", (unsigned)stage);
  }
}

static float readPatternSequencerPhase(void* context) {
  auto* engine = static_cast<MiniAcid*>(context);
  return engine ? engine->transportPhaseSteps() : 0.0f;
}

#if defined(GROOVEPUTER_BLOCK_HIST)
// Per-block render time of generateAudioBuffer: 64 bins of 8 us (last = overflow). Written by the audio task and read
// by the 5 s report; the report reads without a lock (diagnostic only; a torn read shifts one count at most).
static uint32_t g_blockHist[64];
static uint32_t g_blockHistMaxUs = 0;
static void blockHistAdd(uint32_t us) {
  uint32_t bin = us / 32u;
  g_blockHist[bin < 63u ? bin : 63u]++;
  if (us > g_blockHistMaxUs) g_blockHistMaxUs = us;
}
static uint32_t blockHistPercentileUs(uint32_t permille, uint32_t total) {
  if (total == 0) return 0;
  uint32_t target = (total * permille + 999u) / 1000u;
  uint32_t acc = 0;
  for (uint32_t i = 0; i < 64u; ++i) {
    acc += g_blockHist[i];
    if (acc >= target) return i * 32u + 32u;
  }
  return g_blockHistMaxUs;
}
#endif

void audioTask(void *param) {
  Serial.println("AudioTask: Starting...");

  if (!g_audioOutputReady) {
    Serial.println("[FATAL] I2S audio init failed");
    // The audio task is not watchdogged: this halt keeps the serial message only.
    while (true) { delay(1000); }
  }
  Serial.println("AudioTask: Loop start");
  AudioUiRelief uiRelief;
  
  while (true) {
    const uint32_t beforeGate = micros();
    g_audioMutationGate.waitAtAudioBoundary();
    uint32_t now = micros();
    uint32_t start = now;
    bool renderingPlayback = false;
    static uint32_t warmupBlocks = 32; // ~743ms at 22.05kHz/512 for codec/DMA stability

    if (warmupBlocks > 0) {
      std::fill(g_audioBuffer, g_audioBuffer + kBlockFrames, 0);
      warmupBlocks--;
      if (warmupBlocks == 0) Serial.println("AudioTask: Warmup complete");
    } else if (g_miniAcid) {
      const uint32_t midiBlockSequence = g_audioMidiBlockSequence++;
      const auto clockSource =
          GroovePuterMidi::transportClockRuntime().source();
      // Notes of this block leave one output latency after `now`; follow the
      // master at that moment so the notes, not the render, land on its beat.
      const auto externalClock = g_externalClockFollower.processBlock(
          g_externalMidiTransportQueue, clockSource, now,
          GroovePuterMidi::transportClockRuntime().externalFollowEnabled(),
          cardputerUsbMidiOutputLatencyUs());
      GroovePuterMidi::transportClockRuntime().publishExternalEstimate(
          clockSource, externalClock.estimate, g_externalClockFollower.failureCount());

      externalClock.applyTempo(*g_miniAcid);
      if (externalClock.sourceChanged ||
          (externalClock.followChanged && !externalClock.followsExternalTempo)) {
        GroovePuterMidi::transportClockRuntime().setFollowOutputMuted(false);
      }
      // A new Start from the master is a new take: GroovePuter sounds again.
      if (externalClock.command == GroovePuterMidi::ExternalTransportCommand::Start) {
        GroovePuterMidi::transportClockRuntime().setFollowOutputMuted(false);
      }

      bool restartFromBeginning = true;
      // Start arrives with the master's downbeat. Begin where the master will
      // be when this block's notes leave, so the first bar is on its grid
      // instead of catching up through the bounded trim.
      double startedAtPhaseSteps = 0.0;
      switch (externalClock.command) {
        case GroovePuterMidi::ExternalTransportCommand::Start:
          g_patternMusicalEventQueue.beginExternalTransportEpoch();
          g_miniAcid->start();
          startedAtPhaseSteps =
              g_miniAcid->advanceStartPhase(externalClock.startPhaseSteps);
          break;
        case GroovePuterMidi::ExternalTransportCommand::Continue:
          if (externalClock.sourceChanged)
            g_patternMusicalEventQueue.beginExternalTransportEpoch();
          g_miniAcid->continueTransport();
          restartFromBeginning = false;
          break;
        case GroovePuterMidi::ExternalTransportCommand::Stop:
          g_miniAcid->pauseTransport();
          break;
        case GroovePuterMidi::ExternalTransportCommand::None:
          break;
      }

      const float phaseAtBlockStart = readPatternSequencerPhase(g_miniAcid);
      renderingPlayback = g_miniAcid->isPlaying();
      g_patternMusicalEventQueue.beginMidiRenderBlock(
          midiBlockSequence,
          static_cast<uint16_t>(kBlockFrames),
          phaseAtBlockStart,
          g_miniAcid->bpm(),
          static_cast<float>(kSampleRate),
          renderingPlayback,
          GroovePuterMidi::publishesOutboundTransport(
              transportClockSourcePublishesOutboundClock(clockSource)),
          restartFromBeginning,
          static_cast<float>(startedAtPhaseSteps));
      // The transport queue is ready. Give the dispatcher this block's deadline
      // now, so a slow voice cannot hold its Clock until the end of the render.
      // The playback offset and the sequencer phase remain shared with notes.
      publishCardputerUsbMidiBlockAnchor(midiBlockSequence, now);
#if defined(GROOVEPUTER_BLOCK_HIST)
      const uint32_t blockT0 = micros();
#endif
      g_miniAcid->generateAudioBuffer(g_audioBuffer, kBlockFrames);
      g_monitorClick.mix(g_audioBuffer, kBlockFrames);
#if defined(GROOVEPUTER_BLOCK_HIST)
      blockHistAdd(micros() - blockT0);
#endif
      g_patternMusicalEventQueue.endMidiRenderBlock();
      // Space while following silences GroovePuter but keeps it rendering in
      // phase; MidiDispatchTask silences its MIDI notes on the same flag.
      static float followMuteGain = 1.0f;
      followMuteGain = applyFollowMuteRamp(
          g_audioBuffer, kBlockFrames, followMuteGain,
          GroovePuterMidi::followOutputSilenced() ? 0.0f : 1.0f);
    } else {
      std::fill(g_audioBuffer, g_audioBuffer + kBlockFrames, 0);
    }
    
    uint32_t dsp_time = micros() - start;
    
    // Publish one coherent cross-core telemetry snapshot.
    if (g_miniAcid) {
      auto& stats = g_miniAcid->perfStats;
      constexpr uint32_t idealPeriodUs = PerfStats::blockBudgetUs;
      const uint32_t previousCallback =
          stats.lastCallbackMicros.load(std::memory_order_relaxed);
      uint32_t actualPeriodUs = previousCallback > 0
          ? now - previousCallback
          : idealPeriodUs;
      if (actualPeriodUs == 0) actualPeriodUs = idealPeriodUs;

      const float idealCpu =
          static_cast<float>(dsp_time) * 100.0f /
          static_cast<float>(idealPeriodUs);
      const float actualCpu =
          static_cast<float>(dsp_time) * 100.0f /
          static_cast<float>(actualPeriodUs);

      stats.beginWrite();
      stats.recordPlaybackBlock(renderingPlayback, dsp_time, actualPeriodUs, now - beforeGate);
      stats.cpuAudioPctIdeal.store(idealCpu, std::memory_order_relaxed);
      stats.cpuAudioPctActual.store(actualCpu, std::memory_order_relaxed);
      stats.dspTimeUs.store(dsp_time, std::memory_order_relaxed);
      // AudioTask is the sole writer. The UI takes unsigned deltas at each poll.
      g_totalRenderUs.store(g_totalRenderUs.load(std::memory_order_relaxed) + dsp_time,
                            std::memory_order_relaxed);
      stats.lastCallbackMicros.store(now, std::memory_order_relaxed);
      const float previousPeak =
          stats.cpuAudioPeakPct.load(std::memory_order_relaxed);
      if (idealCpu > previousPeak) {
        stats.cpuAudioPeakPct.store(idealCpu, std::memory_order_relaxed);
      }
      stats.endWrite();
    }

    if (AudioDiagnostics::instance().isEnabled()) {
      AudioDiagnostics::instance().flushIfReady(millis());
    }

    // Write to I2S. Failed writes are real output underruns and must be
    // visible to diagnostics and the adaptive FX safety path.
    const uint32_t writeStartedUs = micros();
    if (!g_audioOut.writeMono16(g_audioBuffer, kBlockFrames)) {
      uiRelief = {};
      if (g_miniAcid) {
        g_miniAcid->perfStats.audioUnderruns.fetch_add(
            1, std::memory_order_relaxed);
      }
      static uint32_t lastErrorLog = 0;
      if (millis() - lastErrorLog > 1000) {
        Serial.println("[I2S] Write Timeout / Error");
        lastErrorLog = millis();
      }
      taskYIELD();
    } else if (ARDUINO_RUNNING_CORE == 1) {
      const uint32_t writtenUs = micros();
      const uint8_t ticks = uiRelief.yieldTicks(
          writtenUs, g_lastUiLoopUs.load(std::memory_order_relaxed),
          renderingPlayback, dsp_time > PerfStats::blockBudgetUs,
          writtenUs - writeStartedUs, g_audioMutationGate.pauseRequested());
      if (ticks) {
        // A plain taskYIELD() cannot let the lower-priority loop task run.
        vTaskDelay(ticks);
      }
    }
  }
}

#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
static bool g_acceptanceOverlayEnabled = false;
static void drawAcceptanceOverlay();
#endif

void drawUI() {
  const uint32_t startedAt = micros();
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
  if (g_miniDisplay) g_miniDisplay->update(
      g_acceptanceOverlayEnabled ? drawAcceptanceOverlay : nullptr);
#else
  if (g_miniDisplay) g_miniDisplay->update();
#endif
  const uint32_t finishedAt = micros();
  g_uiDrawCadence.recordDraw(startedAt, finishedAt);
  g_lastUiDrawUs = finishedAt - startedAt;
  if (g_lastUiDrawUs > g_peakUiDrawUs) {
    g_peakUiDrawUs = g_lastUiDrawUs;
  }
}

static void logHeapCaps(const char* tag) {
  auto freeInt  = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  auto largInt  = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  auto free8    = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  auto larg8    = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);

  Serial.printf("[%s] freeInt=%u largInt=%u free8=%u larg8=%u\n",
                tag, (unsigned)freeInt, (unsigned)largInt,
                (unsigned)free8, (unsigned)larg8);
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
  esp_rom_printf("[BOOT-MEM %s] free=%u largest=%u\n", tag,
                 (unsigned)freeInt, (unsigned)largInt);
#endif
}

#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
static void drawAcceptanceOverlay() {
  constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  char line[56];
  g_display.fillRect(0, 54, 240, 81, CP_BLACK);
  g_display.setTextColor(IGfxColor::White());
  snprintf(line, sizeof(line), "ROLE %s att=%lu det=%lu on=%lu",
           CardputerUsbRoleRuntime::activeRole() == UsbBootRole::Host ? "KBD" : "PC",
           (unsigned long)GroovePuterMidi::CardputerUsbHostMidi::attachCount(),
           (unsigned long)GroovePuterMidi::CardputerUsbHostMidi::detachCount(),
           (unsigned long)GroovePuterMidi::CardputerUsbHostMidi::noteOnCount());
  g_display.drawText(0, 55, line);
  snprintf(line, sizeof(line), "MEM f=%u min=%u blk=%u",
           (unsigned)heap_caps_get_free_size(caps),
           (unsigned)heap_caps_get_minimum_free_size(caps),
           (unsigned)heap_caps_get_largest_free_block(caps));
  g_display.drawText(0, 64, line);
  snprintf(line, sizeof(line), "STK loop=%u disp=%u aud=%u",
           (unsigned)(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)),
           (unsigned)cardputerUsbDispatchStackFreeBytes(),
           (unsigned)(g_audioTaskHandle ? uxTaskGetStackHighWaterMark(g_audioTaskHandle) * sizeof(StackType_t) : 0));
  g_display.drawText(0, 73, line);
  const int page = g_miniDisplay ? g_miniDisplay->currentPageIndex() : -1;
  if (g_miniAcid && (page == WorkflowPages::kPerform ||
      page == WorkflowPages::kSynthA || page == WorkflowPages::kSynthB)) {
    const int voice = page == WorkflowPages::kSynthB ? 1 :
        page == WorkflowPages::kSynthA ? 0 :
        g_performanceKeyboard.target() == MusicalEventTarget::SynthB ? 1 : 0;
    int liveNote;
    bool muted, patternOwned, testTone;
    float master, trackVolume;
    bool activeA, activeB;
    float ampA, ampB;
    int pcmPeak = 0;
    bool delayOn, tapeOn;
    int tapeMode;
    std::string engineName;
    {
      // Snapshot engine state at an audio block boundary. Release the gate
      // before formatting and drawing; no display work runs while audio waits.
      AudioMutationScope mutationScope(g_audioMutationGate);
      liveNote = g_miniAcid->liveNote(voice);
      muted = g_miniAcid->is303Muted(voice);
      patternOwned = g_miniAcid->patternOwnsInternalSynth(voice);
      testTone = g_miniAcid->isTestToneEnabled();
      master = g_miniAcid->mainVolume();
      trackVolume = g_miniAcid->getTrackVolume(
          voice == 0 ? VoiceId::SynthA : VoiceId::SynthB);
      engineName = g_miniAcid->currentSynthEngineName(voice);
      activeA = g_miniAcid->diagnostic303Active(0);
      activeB = g_miniAcid->diagnostic303Active(1);
      ampA = g_miniAcid->diagnostic303Envelope(0);
      ampB = g_miniAcid->diagnostic303Envelope(1);
      pcmPeak = g_miniAcid->lastAudioPeak();
      delayOn = g_miniAcid->is303DelayEnabled(voice);
      const auto& tape = g_miniAcid->sceneManager().currentScene().tape;
      tapeOn = GROOVEPUTER_ENABLE_TAPE && tape.fxEnabled;
      tapeMode = GROOVEPUTER_ENABLE_TAPE ? static_cast<int>(tape.mode) : static_cast<int>(TapeMode::Stop);
    }
    snprintf(line, sizeof(line), "KEY %s %s en%d nm%d arp%d",
        g_performanceKeyboard.targetName(), g_performanceKeyboard.voiceModeName(),
        g_performanceKeyboard.enabled(), g_performanceKeyboard.noteModeEnabled(),
        g_performanceKeyboard.arpeggiatorEnabled());
    g_display.drawText(0, 82, line);
    snprintf(line, sizeof(line), "NOTE h=%u key=%d live%c=%d",
        (unsigned)g_performanceKeyboard.heldCount(), g_performanceKeyboard.activeNote(),
        'A' + voice, liveNote);
    g_display.drawText(0, 91, line);
    snprintf(line, sizeof(line), "INT%d MUTE%d PAT%d LEAD%u VOL%.0f",
        GroovePuterOutput::allowsInternal(g_performanceKeyboard.target(),
            GroovePuterOutput::SourceClass::Performance), muted, patternOwned,
        (unsigned)g_performanceKeyboard.leadMode(), trackVolume * 100.0f);
    g_display.drawText(0, 100, line);
    snprintf(line, sizeof(line), "ENG%c %.10s MASTER%.0f TONE%d",
        'A' + voice, engineName.c_str(), master * 100.0f, testTone);
    g_display.drawText(0, 109, line);
    if (engineName == "TB303") {
      snprintf(line, sizeof(line), "DSP A%d:%.2f B%d:%.2f P%d",
          activeA, ampA, activeB, ampB, pcmPeak);
      g_display.drawText(0, 118, line);
      snprintf(line, sizeof(line), "FX D%d T%d L%d Q%u DROP%u/%u",
          delayOn, tapeOn, tapeMode,
          (unsigned)g_performanceKeyboard.scheduledDepth(),
          (unsigned)g_performanceKeyboard.staleGeneratedNoteOnDrops(),
          (unsigned)g_performanceKeyboard.staleTransportPulseDrops());
      g_display.drawText(0, 127, line);
    }
    return;
  }
  snprintf(line, sizeof(line), "Q held=%u drop=%lu ring=%lu",
           (unsigned)g_performanceKeyboard.externalHeldCount(),
           (unsigned long)cardputerExternalNoteQueue().dropped(),
           (unsigned long)GroovePuterMidi::CardputerUsbHostMidi::droppedPackets());
  g_display.drawText(0, 82, line);
  const auto& ringLat = cardputerUsbRingLatency();
  snprintf(line, sizeof(line), "LAT usb>disp n=%lu %lu/%lu/%lu",
           (unsigned long)ringLat.count(), (unsigned long)ringLat.percentileUs(50),
           (unsigned long)ringLat.percentileUs(95), (unsigned long)ringLat.maxUs());
  g_display.drawText(0, 91, line);
  snprintf(line, sizeof(line), "LAT disp>keys n=%lu %lu/%lu/%lu",
           (unsigned long)g_queueLatency.count(),
           (unsigned long)g_queueLatency.percentileUs(50),
           (unsigned long)g_queueLatency.percentileUs(95),
           (unsigned long)g_queueLatency.maxUs());
  g_display.drawText(0, 100, line);
  cardputerUsbClockRxText(line, sizeof(line));
  g_display.drawText(0, 109, line);
  cardputerUsbLastRawText(line, sizeof(line));
  g_display.drawText(0, 118, line);
  {
    char cc[40], pb[40];
    cardputerUsbRampText(cc, sizeof(cc), pb, sizeof(pb));
    snprintf(line, sizeof(line), "%s  %s", cc, pb);
    g_display.drawText(0, 127, line);
  }
}
#endif

// After a watchdog, panic or brownout reset, shows where the last run stopped
// and waits for a key. Runs right after M5Cardputer.begin(), before the sketch's
// own display setup, so it also appears when that setup is what failed.
static void showPendingBootReportAndWait() {
  GroovePuterCrash::BootReport report{};
  char lines[GroovePuterCrash::kReportLines][GroovePuterCrash::kReportLineChars];
  if (!GroovePuterCrash::pendingBootReport(report, lines)) return;
  for (int i = 0; i < GroovePuterCrash::kReportLines; ++i) Serial.println(lines[i]);
  M5Cardputer.Display.fillScreen(0);
  M5Cardputer.Display.setTextColor(0xffff);
  M5Cardputer.Display.setTextSize(1);
  for (int i = 0; i < GroovePuterCrash::kReportLines; ++i) {
    M5Cardputer.Display.drawString(lines[i], 0, 6 + i * 14);
  }
  // Reads complete key snapshots, like the rest of the sketch's input path.
  const auto anyKeyDown = []() {
    const auto& ks = M5Cardputer.Keyboard.keysState();
    return !ks.word.empty() || !ks.hid_keys.empty() || ks.shift || ks.ctrl ||
           ks.alt || ks.fn || ks.opt || ks.tab || ks.del || ks.enter || ks.space;
  };
  GroovePuterCrash::RecoveryScreen screen{GroovePuterCrash::RecoveryPhase::HoldKeys, millis()};
  for (;;) {
    GP_WDT_FEED();
    M5Cardputer.update();
    if (GroovePuterCrash::recoveryStep(screen, millis(), anyKeyDown())) break;
    delay(20);
  }
  M5Cardputer.Display.fillScreen(0);
}

static void startAudioTask() {
  // Reserve the realtime stack before allocating lazy UI pages. Reducing this
  // stack masks the allocation failure but risks an audio-task overflow.
  Serial.println("8. Creating AudioTask...");
  markBootStage(80, "before AudioTask create");
  g_audioTaskHandle = nullptr;
  const BaseType_t taskOk = xTaskCreatePinnedToCore(
      audioTask, "AudioTask", 8192, nullptr, 3, &g_audioTaskHandle, 1);
  if (taskOk != pdPASS) {
    Serial.printf("[FATAL] AudioTask create failed: %d\n", (int)taskOk);
    markBootStage(902, "fatal-audio-task");
    while (true) { GP_WDT_FEED(); delay(1000); }
  }

  Serial.printf("[DEBUG] AudioTask created successful, handle: %p\n",
                (void*)g_audioTaskHandle);
  g_audioMutationGate.setAudioTaskActive(true);
  markBootStage(81, "after AudioTask create");
}

void setup() {
  // The breadcrumb of the previous run is read before the first mark of this
  // boot overwrites it. The watchdog is armed after that, so a hang in any later
  // setup stage resets the device.
  GroovePuterCrash::captureBootFromHardware(firmwareBuildHash());
  GroovePuterCrash::watchdogStart();
  // Enable the Cardputer ADV power amplifier. This pin is not RGB data.
  pinMode(GroovePuterHardware::kPowerAmplifierEnablePin, OUTPUT);
  digitalWrite(GroovePuterHardware::kPowerAmplifierEnablePin, HIGH);
  // pinMode(42, OUTPUT); digitalWrite(42, LOW); // Possible I2S conflict
  
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.begin(115200);
#endif
  // Keep diagnostics off by default on hardware; detailed profiling can exceed
  // the real-time audio budget and cause underruns.
  AudioDiagnostics::instance().enable(false);
  delay(500);
  Serial.println("\n\n!! BOOTING !!");
  Serial.printf("[BUILD] version=%s commit=%s tree=%s\n",
                GroovePuterBuild::kVersion,
                GroovePuterBuild::kSourceCommit,
                GroovePuterBuild::kSourceDirty ? "dirty" : "clean");
  uint32_t prevBootStage = g_bootStage;
  Serial.printf("[BOOT] Previous stage retained: %u\n", (unsigned)prevBootStage);
  markBootStage(1, "setup-entry");
  auto cfg = M5.config();
  // GroovePuter owns the ES8311 I2S bus. Keep M5Unified from creating either
  // audio channel; the codec is configured directly below over I2C.
  cfg.internal_mic = false;
  cfg.internal_spk = false;
  markBootStage(10, "before M5Cardputer.begin");
  M5Cardputer.begin(cfg);
  markBootStage(11, "after M5Cardputer.begin");
  showPendingBootReportAndWait();

  // Configure ES8311 without creating a temporary M5Unified I2S channel.
  // These values match M5Unified's Cardputer ADV speaker callback.
  markBootStage(20, "before ES8311 config");
  const uint8_t es8311_addr = GroovePuterHardware::kEs8311I2cAddress;
  M5Cardputer.In_I2C.writeRegister8(es8311_addr, 0x00, 0x80, 100000); // RESET / CSM POWER ON
  M5Cardputer.In_I2C.writeRegister8(es8311_addr, 0x01, 0xB5, 100000); // CLOCK_MANAGER: MCLK=BCLK
  M5Cardputer.In_I2C.writeRegister8(es8311_addr, 0x02, 0x18, 100000); // CLOCK_MANAGER/ MULT_PRE=3
  M5Cardputer.In_I2C.writeRegister8(es8311_addr, 0x0D, 0x01, 100000); // SYSTEM: Power up analog circuitry
  M5Cardputer.In_I2C.writeRegister8(es8311_addr, 0x12, 0x00, 100000); // SYSTEM: power-up DAC
  M5Cardputer.In_I2C.writeRegister8(es8311_addr, 0x13, 0x10, 100000); // SYSTEM: Enable output to HP drive
  M5Cardputer.In_I2C.writeRegister8(es8311_addr, 0x32, 0xBF, 100000); // DAC: DAC volume max (0xBF == +/-0 dB)
  M5Cardputer.In_I2C.writeRegister8(es8311_addr, 0x37, 0x08, 100000); // DAC: Bypass DAC equalizer
  
  Serial.println("[Audio] ES8311 custom I2C Config complete (MCLK derived from BCLK)");

  esp_reset_reason_t reason = esp_reset_reason();
  Serial.println("\n\n=== MiniAcid STARTUP DIAGNOSTICS ===");
  Serial.printf("Reset Reason: %d\n", (int)reason);
  printAndClearCardputerWdtDiagnostic();

  Serial.println("Creating Display...");
  logHeapCaps("before-display");
  CardputerBle::capture(CardputerBle::Point::BeforeDisplay);
  markBootStage(30, "before display.begin");
  g_display.setRotation(1);
  g_display.begin();
  if (!g_display.bufferReady()) {
    markBootStage(930, "display framebuffer allocation failed");
    esp_rom_printf("[BOOT-FAIL] framebuffer unavailable; free=%u largest=%u\n",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    M5Cardputer.Display.fillScreen(0);
    M5Cardputer.Display.setCursor(0, 0);
    M5Cardputer.Display.setTextColor(0xffff);
    M5Cardputer.Display.println("BOOT: DISPLAY MEMORY LOW");
    M5Cardputer.Display.printf("Free %u  Max %u",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    // Deliberate halt that keeps this message on the panel. It feeds the
    // watchdog so a reset does not replace it with a boot loop.
    while (true) { GP_WDT_FEED(); delay(1000); }
  }
  markBootStage(31, "after display.begin");
  
  Serial.println("Clearing Display...");
  g_display.clear(CP_BLACK);
  g_display.setTextColor(IGfxColor::White());
  logHeapCaps("after-display");
  CardputerBle::capture(CardputerBle::Point::Display);

  Serial.printf("[DISPLAY] %s %u B\n", g_display.bufferFormat(), unsigned(g_display.bufferBytes()));
  // The ADV uses one indexed framebuffer throughout startup and playback.
  // Allocate it before I2S reserves its internal stereo/DMA buffers, then
  // initialize I2S before creating the audio task as before.
  markBootStage(21, "before direct I2S init");
  g_audioOutputReady = g_audioOut.begin(kSampleRate, kBlockFrames);
  markBootStage(g_audioOutputReady ? 22 : 922,
                g_audioOutputReady ? "after direct I2S init"
                                   : "direct I2S init failed");
  logHeapCaps("after-i2s-init");
  CardputerBle::capture(CardputerBle::Point::I2s);

  // Seed random number generator with hardware RNG
  srand(esp_random());
  
  
  // Speaker initialization removed - using direct I2S in audioTask
  // Serial.println("Init Speaker...");
  // M5Cardputer.Speaker.begin();
  // M5Cardputer.Speaker.setVolume(160);
  // Serial.println("Speaker OK");
  // logHeapCaps("after-speaker");
    
  auto screenLog = [&](const char* msg) {
    static int logY = 0;
    Serial.println(msg);
    g_display.drawText(0, logY, msg);
    logY += 10;
    if (logY > 120) { g_display.clear(CP_BLACK); logY = 0; }
  };

  screenLog("1. M5 Hardware OK");
  char buf[64];
  snprintf(buf, sizeof(buf), "2. PSRAM: %d KB free", (int)(ESP.getFreePsram() / 1024));
  screenLog(buf);

  screenLog("4. Engine Static OK");
  // Reserve the realtime stack while the display allocation is still the only
  // large heap consumer. audioTask outputs silence until g_miniAcid is set
  // after MiniAcid::init() completes below.
  logHeapCaps("before-audio-task");
  startAudioTask();
  logHeapCaps("after-audio-task");
  CardputerBle::capture(CardputerBle::Point::AudioTask);

  // Each TempoDelay needs one contiguous 8.6KB block. Reserve both before SD
  // and SMF runtime fragment the DRAM-only Cardputer ADV heap.
  screenLog("4a. DSP Buffers...");
  markBootStage(86, "before critical DSP buffers");
  g_miniAcidInstance.preallocateConstrainedDelayBuffers();
  markBootStage(87, "after critical DSP buffers");
  logHeapCaps("after-critical-dsp-buffers");
  CardputerBle::capture(CardputerBle::Point::Delay);

  // Mount SD while enough contiguous internal memory remains. MiniAcid::init()
  // calls initializeStorage() again, but SceneStorageCardputer treats that as
  // an idempotent readiness check instead of remounting the shared SD object.
  screenLog("4b. SD Init...");
  markBootStage(82, "before early SD init");
  g_sceneStorage.initializeStorage();
  markBootStage(83, "after early SD init");
  CardputerBle::capture(CardputerBle::Point::Sd);

  // LazyCardputerSmfPlayer registers itself statically. Allocate the SMF task
  // stack and parser/timing storage only on the first player command; eager boot
  // startup was the measured 7.0-7.4 KiB residency loss banked before MEMORY-R1.
  screenLog("4c. SMF Runtime (lazy)...");
  markBootStage(84, "SMF runtime deferred");
  markBootStage(85, "after SMF runtime deferral");

  // Global MIDI settings must be restored before the dispatcher starts. The
  // profile runtime is an input to later route projection; letting UI creation
  // initialize it would make the USB task observe only the SEQTRAK fallback.
  GroovePuterPlatform::initializeCardputerMidiSettingsSession();

  // Start the dispatcher before engine/UI activity. Its full 4KB stack is
  // statically reserved, so startup no longer depends on the largest free heap
  // block left by SD and SMF initialization.
  g_musicalEventRouter.addSink(g_internalSynthOutput);
  CardputerUsbRoleRuntime::init();
#ifdef GP_USB_ROLE_RUNTIME
  if (CardputerUsbRoleRuntime::activeRole() == UsbBootRole::Host) {
    screenLog("4d. USB Host Init...");
    if (!GroovePuterMidi::CardputerUsbHostMidi::begin(nullptr)) markBootStage(952, "USB Host begin failed");
  }
#endif
  screenLog("4d. USB MIDI Runtime...");
  markBootStage(52, "before USB MIDI sink");
  if (!registerCardputerUsbMidiSink(
          g_musicalEventRouter,
          g_patternMusicalEventQueue,
          g_externalMidiTransportQueue)) {
    Serial.println("[ERROR] USB MIDI runtime unavailable");
    markBootStage(952, "USB MIDI runtime unavailable");
  } else {
    markBootStage(53, "after USB MIDI sink");
    GroovePuterPlatform::initializeCardputerMidiInputSettings();
  }
  GroovePuterPlatform::initializeCardputerPerformanceConfig(
      g_performanceKeyboard);
  GroovePuterCallResponse::callResponseListener().setNowFunction(callResponseNowMicros);
  GroovePuterCallResponse::callResponseListener().setOutputRouter(&g_musicalEventRouter);
  // LOOPER: borrows the PARTNER's ResponsePlayer (one player, never both
  // playing: Z/C refuse while the PARTNER is on, PARTNER ON stops the loop).
  // PERFORM input goes to both through a fixed two-way fan-out.
  GroovePuterLooper::looper().setNowFunction(callResponseNowMicros);
  GroovePuterLooper::looper().setCountIn(true);
  GroovePuterLooper::looper().setPlayer(&GroovePuterCallResponse::callResponseListener().responder());
  g_performanceInputFanout.set(&GroovePuterCallResponse::callResponseListener(),
                               &GroovePuterLooper::looper());
  g_performanceKeyboard.setInputObserver(&g_performanceInputFanout);

  screenLog("5. Creating Encoder8");
  markBootStage(40, "before Encoder8 alloc");
  g_encoder8 = new (std::nothrow) Encoder8Miniacid(g_miniAcidInstance);
  if (!g_encoder8) {
    Serial.println("[FATAL] Encoder8 allocation failed");
    markBootStage(900, "fatal-encoder8-alloc");
    while (true) { GP_WDT_FEED(); delay(1000); }
  }
  markBootStage(41, "after Encoder8 alloc");
  CardputerBle::capture(CardputerBle::Point::UsbMidi);

  screenLog("6. Engine Init...");
  // Link sample store before init
#if GROOVEPUTER_ENABLE_SAMPLER
  g_miniAcidInstance.sampleStore = &g_sampleStore;
#endif
  markBootStage(50, "before MiniAcid::init");
  g_miniAcidInstance.init();
  CoreIdleProbe::begin();
  if (g_drumWorker.begin()) {
    g_miniAcidInstance.attachDrumWorker(g_drumWorker);
    g_miniAcidInstance.setRenderMode(RenderMode::Dual);
  }
  g_miniAcid = &g_miniAcidInstance;
  g_patternMusicalEventQueue.setPhaseReader(
      readPatternSequencerPhase, g_miniAcid);
  g_miniAcid->setPatternEventQueue(&g_patternMusicalEventQueue);
  g_lastLiveInputEpoch = g_miniAcid->liveInputEpoch();
  markBootStage(51, "after MiniAcid::init");
  CardputerBle::capture(CardputerBle::Point::Engine);

#if GROOVEPUTER_ENABLE_SAMPLER
  // Scan samples from SD card (SD initialized by engine->init->sceneStorage)
  screenLog("6b. Scan /sd/samples...");
  markBootStage(60, "before sample scan");
  g_miniAcid->sampleIndex.scanDirectory("/sd/samples");
  
  if (g_miniAcid->sampleIndex.getFiles().empty()) {
     // Fallback: try different path if /sd/samples is not right
     g_miniAcid->sampleIndex.scanDirectory("/samples");
  }
  markBootStage(61, "after sample scan");

  for (const auto& file : g_miniAcid->sampleIndex.getFiles()) {
      Serial.printf("Found sample: %s (id=%u)\n", file.filename.c_str(), file.id.value);
      // Register with RamSampleStore. 
      // Note: "registerFile" just stores the path for lazy loading.
      g_sampleStore.registerFile(file.id, file.fullPath);
  }
#endif

  
  Serial.println("7a. UI Instance Created");
  markBootStage(70, "before MiniAcidDisplay alloc");
  g_miniDisplay = new (std::nothrow) MiniAcidDisplay(
      g_display, *g_miniAcid, g_performanceKeyboard);
  if (!g_miniDisplay) {
    Serial.println("[FATAL] MiniAcidDisplay allocation failed");
    markBootStage(901, "fatal-display-alloc");
    while (true) { GP_WDT_FEED(); delay(1000); }
  }
  markBootStage(71, "after MiniAcidDisplay alloc");
  CardputerBle::capture(CardputerBle::Point::Ui);
  Serial.println("7b. UI setAudioGuard");
  
  // Pause the renderer only at a block boundary while existing UI mutation
  // lambdas update engine state. No mutex is held while DSP is rendering.
  AudioGuard guard;
  guard.context = &g_audioMutationGate;
  guard.lock = [](void* context) {
      static_cast<AudioMutationGate*>(context)->lockControl();
  };
  guard.unlock = [](void* context) {
      static_cast<AudioMutationGate*>(context)->unlockControl();
  };
  g_miniDisplay->setAudioGuard(guard);
  g_miniAcid->setAcceptAudioMutationGate(&g_audioMutationGate);
  
  Serial.println("9. Final Init...");
  markBootStage(90, "before encoder init");
  g_encoder8->initialize();
  markBootStage(91, "after encoder init");
  markBootStage(92, "before led init");
  LedManager::instance().init();
  markBootStage(93, "after led init");

  Serial.println("10. First drawUI...");
  markBootStage(94, "before first drawUI");
  drawUI();
  markBootStage(95, "after first drawUI");
  CardputerBle::capture(CardputerBle::Point::Ready);
  Serial.println("setup() complete");
  markBootStage(100, "setup-complete");
}


// One external pitch-button step: the active page may take it (notes tab: cursor), otherwise it steps
// the ARP rate when ARP is on. Returns true when the page took it (those steps auto-repeat).
static bool applyExternalNudge(int direction) {
  bool pageTookIt = false;
  if (g_miniDisplay) {
    UIEvent offered{};
    offered.event_type = GROOVEPUTER_APPLICATION_EVENT;
    offered.app_event_type = GROOVEPUTER_APP_EVENT_EXTERNAL_NUDGE;
    offered.x = direction;
    pageTookIt = g_miniDisplay->handleEvent(offered);
  }
  if (!pageTookIt && g_performanceKeyboard.arpeggiatorEnabled()) {
    g_performanceKeyboard.cycleArpRate(direction);
    char toast[32];
    snprintf(toast, sizeof(toast), "ARP RATE: %s", g_performanceKeyboard.arpRateName());
    UI::showToast(toast, 700);
  }
  return pageTookIt;
}

static void updatePerformanceHarmonyContext() {
  GroovePuterHarmony::HarmonySnapshot snapshot{};
  snapshot.status = GroovePuterHarmony::HarmonyStatus::NoHarmony;
  GroovePuterPerformance::HarmonyPlaybackPosition position{};
  const auto* origin = g_miniAcid ? g_miniAcid->generatedSynthAOrigin() : nullptr;
  const auto* recipe = g_miniAcid ? g_miniAcid->generatedPhraseRecipe() : nullptr;
  HarmonyCapture songCapture = HarmonyCapture::Invalid;
  if (g_miniAcid && origin && recipe) {
    songCapture = g_miniAcid->tryCaptureHarmonyPlaybackPosition(position);
    // A seqlock miss is "unknown", not "no harmony": keep the previous PERFORM
    // harmony context untouched instead of clearing it for one loop pass.
    if (songCapture == HarmonyCapture::Unavailable) return;
  }
  if (songCapture == HarmonyCapture::Valid) {
    if (origin->common.harmonicAuthority ==
        GroovePuterHarmony::HarmonicAuthority::Graph) {
      using GroovePuterHarmony::SongHarmonicParticipant;
      SongHarmonicParticipant participants[
          GroovePuterHarmony::kMaxSongHarmonyParticipants]{};
      uint8_t participantCount = 0;
      if (recipe->songSlot >= 0 && recipe->songSlot < 2 &&
          recipe->songStart >= 0 && recipe->songStart < 128 &&
          recipe->bars > 0 && recipe->bars <= 8 &&
          g_miniAcid->tryCaptureSongHarmonicParticipants(
              static_cast<uint8_t>(recipe->songSlot),
              static_cast<uint8_t>(recipe->songStart), recipe->bars,
              participants, GroovePuterHarmony::kMaxSongHarmonyParticipants,
              participantCount)) {
        auto& cache = g_performanceHarmonyRouteCache;
        const std::string& project = PatternPagingService::currentProjectName();
        const uint32_t now = millis();
        if (cache.shouldLookup(project, static_cast<uint8_t>(recipe->songSlot),
                               static_cast<uint8_t>(recipe->songStart),
                               participants, participantCount, now)) {
          GroovePuterHarmony::SongHarmonicState loaded{};
          const auto result = PatternPagingService::loadSongHarmonicState(
              static_cast<uint8_t>(recipe->songSlot),
              static_cast<uint8_t>(recipe->songStart), participants,
              participantCount, loaded);
          const bool ok = result == SongHarmonicStorageStatus::Ok;
          const bool retryable = result == SongHarmonicStorageStatus::NotFound ||
                                 result == SongHarmonicStorageStatus::IoError;
          cache.rememberResult(project, static_cast<uint8_t>(recipe->songSlot),
                               static_cast<uint8_t>(recipe->songStart),
                               participants, participantCount, now, ok,
                               retryable, ok ? &loaded : nullptr);
        }
        if (const auto* state = cache.stateFor(
                project, static_cast<uint8_t>(recipe->songSlot),
                static_cast<uint8_t>(recipe->songStart), participants,
                participantCount)) {
          (void)GroovePuterPerformance::makeGraphHarmonySnapshot(
              *state, participants, participantCount, *origin, *recipe,
              position, snapshot);
        }
      }
    } else {
      (void)GroovePuterPerformance::makeLegacyHarmonySnapshot(
          *origin, *recipe, position, snapshot);
    }
  } else if (g_miniAcid && !g_miniAcid->songModeEnabled()) {
    const auto* patternOrigin = g_miniAcid->generatedPatternHarmonyOrigin();
    GroovePuterPerformance::PatternHarmonyPlaybackPosition patternPosition{};
    if (patternOrigin) {
      const HarmonyCapture patternCapture =
          g_miniAcid->tryCapturePatternHarmonyPlaybackPosition(patternPosition);
      if (patternCapture == HarmonyCapture::Unavailable) return;  // keep state
      if (patternCapture == HarmonyCapture::Valid)
        (void)GroovePuterPerformance::makePatternHarmonySnapshot(
            *patternOrigin, patternPosition, snapshot);
    }
  }
  g_performanceHarmonyBridge.update(g_performanceKeyboard, snapshot);
}

static uint32_t callResponseNowMicros() { return micros(); }

// CALL/RESPONSE phase 2: the chord of every strong beat of the answer (answer
// steps 0, 4, ..., 28), looked ahead from the published playback position with
// in-memory data only (origin/recipe, Song participants from the Song table, the
// Graph state already in the route cache; never loadSongHarmonicState). A beat
// without a lookahead snapshot falls back to the current PERFORM harmony, then
// to none (phase 1). answerStartStep is in transport steps (the CALL clock).
// Phase 4: windowSteps 64 (BARS 4) looks 16 beats ahead (offset <= 80 steps,
// up to 4 Song rows); 16 and 32 keep the phase-2 span (8 beats, <= 48, 2 rows).
static void collectCallResponseHarmony(
    int32_t answerStartStep, int32_t windowSteps,
    const GroovePuterPerformance::PerformanceContext& context,
    GroovePuterCallResponse::ResponseHarmony& harmony) {
  using GroovePuterCallResponse::ResponseHarmony;
  using GroovePuterCallResponse::kStrongBeatSteps;
  harmony = ResponseHarmony{};
  const bool longWindow =
      windowSteps > GroovePuterCallResponse::PhraseCapture::kWindowSteps;
  const uint8_t beats = longWindow ? ResponseHarmony::kBeats : ResponseHarmony::kDefaultBeats;
  const int64_t maxOffset = longWindow ? 80 : 48;
  const int32_t maxRows = longWindow ? 4 : 2;
  // Bits 0..11 chord pcs, bits 12..15 root pc + 1 (phase 8; 0 = unknown).
  uint16_t ahead[ResponseHarmony::kBeats]{};
  bool aheadOk[ResponseHarmony::kBeats]{};
  auto packed = [](uint16_t pcs, uint8_t rootPc) -> uint16_t {
    return static_cast<uint16_t>((pcs & 0x0fffu) | (rootPc < 12 ? (rootPc + 1u) << 12 : 0u));
  };
  if (g_miniAcid && g_miniAcid->isPlaying()) {
    GroovePuterHarmony::HarmonySnapshot snapshot{};
    GroovePuterPerformance::HarmonyPlaybackPosition position{};
    const auto* origin = g_miniAcid->generatedSynthAOrigin();
    const auto* recipe = g_miniAcid->generatedPhraseRecipe();
    if (origin && recipe &&
        g_miniAcid->tryCaptureHarmonyPlaybackPosition(position) ==
            HarmonyCapture::Valid) {
      using GroovePuterHarmony::SongHarmonicParticipant;
      SongHarmonicParticipant participants[
          GroovePuterHarmony::kMaxSongHarmonyParticipants]{};
      uint8_t participantCount = 0;
      const bool haveParticipants =
          recipe->songSlot >= 0 && recipe->songSlot < 2 &&
          recipe->songStart >= 0 && recipe->songStart < 128 &&
          recipe->bars > 0 && recipe->bars <= 8 &&
          g_miniAcid->tryCaptureSongHarmonicParticipants(
              static_cast<uint8_t>(recipe->songSlot),
              static_cast<uint8_t>(recipe->songStart), recipe->bars, participants,
              GroovePuterHarmony::kMaxSongHarmonyParticipants, participantCount);
      // Rows reachable by plain +1 steps: not in reverse, not past the loop end
      // or the Song end (the next row would jump elsewhere).
      int16_t lastSequentialRow = position.songRow;
      if (!g_miniAcid->isSongReverse()) {
        int last = g_miniAcid->songLength() - 1;
        if (g_miniAcid->loopModeEnabled() && position.songRow >= g_miniAcid->loopStartRow() &&
            position.songRow <= g_miniAcid->loopEndRow()) {
          last = g_miniAcid->loopEndRow();
        }
        if (last > position.songRow) lastSequentialRow = static_cast<int16_t>(last);
      }
      const GroovePuterHarmony::SongHarmonicState* state = nullptr;
      const bool graph = origin->common.harmonicAuthority ==
                         GroovePuterHarmony::HarmonicAuthority::Graph;
      // Phase 8: a genre template (Idiom authority) has no snapshot; its
      // chord comes from the template's stabs (flash tables, no generator).
      const bool idiom = origin->common.harmonicAuthority ==
                         GroovePuterHarmony::HarmonicAuthority::Idiom;
      if (graph && haveParticipants) {
        state = g_performanceHarmonyRouteCache.stateFor(
            PatternPagingService::currentProjectName(),
            static_cast<uint8_t>(recipe->songSlot),
            static_cast<uint8_t>(recipe->songStart), participants, participantCount);
      }
      for (uint8_t beat = 0; beat < beats; ++beat) {
        const int64_t target = static_cast<int64_t>(answerStartStep) + beat * kStrongBeatSteps;
        const int64_t offset = target - static_cast<int64_t>(position.absoluteStep);
        if (offset < -16 || offset > maxOffset) continue;
        bool ok = false;
        if (idiom) {
          uint16_t pcs = 0;
          uint8_t rootPc = 0xFF;
          if (GroovePuterPerformance::idiomChordAhead(
                  *origin, *recipe, haveParticipants ? participants : nullptr,
                  participantCount, position, static_cast<int32_t>(offset),
                  lastSequentialRow, pcs, rootPc, maxRows)) {
            ahead[beat] = packed(pcs, rootPc);
            aheadOk[beat] = true;
          }
          continue;
        }
        if (graph) {
          ok = state && GroovePuterPerformance::graphHarmonyAhead(
              *state, participants, participantCount, *origin, *recipe, position,
              static_cast<int32_t>(offset), lastSequentialRow, snapshot, maxRows);
        } else {
          ok = GroovePuterPerformance::legacyHarmonyAhead(
              *origin, *recipe, haveParticipants ? participants : nullptr,
              participantCount, position, static_cast<int32_t>(offset),
              lastSequentialRow, snapshot, maxRows);
        }
        if (ok) { ahead[beat] = packed(snapshot.base.pitchMask, snapshot.base.rootPc); aheadOk[beat] = true; }
      }
    } else if (!g_miniAcid->songModeEnabled()) {
      const auto* patternOrigin = g_miniAcid->generatedPatternHarmonyOrigin();
      GroovePuterPerformance::PatternHarmonyPlaybackPosition patternPosition{};
      if (patternOrigin &&
          g_miniAcid->tryCapturePatternHarmonyPlaybackPosition(patternPosition) ==
              HarmonyCapture::Valid) {
        for (uint8_t beat = 0; beat < beats; ++beat) {
          const int64_t target = static_cast<int64_t>(answerStartStep) + beat * kStrongBeatSteps;
          const int64_t offset = target - static_cast<int64_t>(patternPosition.absoluteStep);
          if (offset < 0 || offset > maxOffset) continue;
          if (patternOrigin->authority == GroovePuterHarmony::HarmonicAuthority::Idiom) {
            uint16_t pcs = 0;
            uint8_t rootPc = 0xFF;
            if (GroovePuterPerformance::idiomPatternChordAhead(
                    *patternOrigin, patternPosition, static_cast<int32_t>(offset), pcs, rootPc,
                    static_cast<int32_t>(maxOffset))) {
              ahead[beat] = packed(pcs, rootPc);
              aheadOk[beat] = true;
            }
            continue;
          }
          if (GroovePuterPerformance::patternHarmonyAhead(
                  *patternOrigin, patternPosition, static_cast<int32_t>(offset), snapshot,
                  static_cast<int32_t>(maxOffset))) {
            ahead[beat] = packed(snapshot.base.pitchMask, snapshot.base.rootPc);
            aheadOk[beat] = true;
          }
        }
      }
    }
  }
  for (uint8_t beat = 0; beat < beats; ++beat) {
    GroovePuterCallResponse::ChordSource source = GroovePuterCallResponse::ChordSource::None;
    const uint16_t chord = GroovePuterCallResponse::chooseAnswerChord(
        aheadOk[beat], ahead[beat], context.hasHarmony, context.harmonyPitchClasses, &source);
    // Phase 8: the chord root (genre ending colour): the snapshot / template
    // root, or the current PERFORM chord root (rootMidi is the chord root).
    const uint8_t rootPc = source == GroovePuterCallResponse::ChordSource::Ahead
        ? ((ahead[beat] >> 12) ? static_cast<uint8_t>((ahead[beat] >> 12) - 1u) : 0xFF)
        : source == GroovePuterCallResponse::ChordSource::Current
        ? static_cast<uint8_t>(context.rootMidi % 12u) : 0xFF;
    harmony.set(beat, chord, source, rootPc);
  }
}

// CALL/RESPONSE: phase 0 capture + [CR] log; phase 1 (PARTNER ANSWER) plays a
// template answer on the PERFORM DX MIDI route and logs it as [CR-A]. Off by
// default (PERFORMANCE TOOLS > INPUT > PARTNER). Main loop only.
static void logCallResponseCancel() {
  static uint32_t s_seenCancels = 0;
  const auto& responder = GroovePuterCallResponse::callResponseListener().responder();
  if (responder.answersCancelled() == s_seenCancels) return;
  s_seenCancels = responder.answersCancelled();
  Serial.printf("[CR-A] cancel played=%u human=%lu\n",
                static_cast<unsigned>(responder.lastCancelPlayed()),
                static_cast<unsigned long>(
                    GroovePuterCallResponse::callResponseListener().humanCancels()));
}

static void serviceCallResponseLog() {
  auto& listener = GroovePuterCallResponse::callResponseListener();
  logCallResponseCancel();
  if (!listener.enabled()) return;
  GroovePuterMidi::ProjectTransportBlockSnapshot snapshot{};
  GroovePuterCallResponse::TransportView transport{};
  if (!GroovePuterMidi::projectTransportTimeline().trySnapshot(snapshot)) {
    // Writer mid-update (seqlock retries exhausted): not "PLAY stopped". Keep
    // the previous view so the CALL clock is not reset for one loop pass.
    transport = listener.lastTransport();
  } else if (snapshot.valid && snapshot.playing && snapshot.bpmQ16 != 0) {
    transport.playing = true;
    transport.epoch = snapshot.transportEpoch;
    transport.blockSequence = snapshot.blockSequence;
    transport.steps = snapshot.absoluteSteps();
    transport.bpm = snapshot.bpm();
  }
  GroovePuterCallResponse::PhraseCapture::Phrase phrase;  // 136 bytes, loop stack
  // LOOP: human notes of a window too thin to replace the loop (phase 5).
  GroovePuterCallResponse::PhraseCapture::Phrase heard;  // 136 bytes, loop stack
  if (listener.service(micros(), transport, g_performanceKeyboard.tempoBpm(), phrase,
                       &heard) != GroovePuterCallResponse::PhraseCapture::CloseResult::Phrase) {
    return;
  }
  const int8_t* intervals = nullptr;
  uint8_t intervalCount = 0;
  if (!g_performanceKeyboard.scaleIntervals(intervals, intervalCount)) return;
  GroovePuterCallResponse::MotifDescriptor motif{};
  if (!GroovePuterCallResponse::describe(phrase, g_performanceKeyboard.rootPitchClass(),
                                         intervals, intervalCount, motif)) {
    return;
  }
  char line[224];  // 4 bars: 64-bit mask
  // [CR] shows what the person played: the thin window when the loop was kept.
  GroovePuterCallResponse::MotifDescriptor heardMotif{};
  const bool logHeard = heard.count > 0 &&
      GroovePuterCallResponse::describe(heard, g_performanceKeyboard.rootPitchClass(),
                                        intervals, intervalCount, heardMotif);
  GroovePuterCallResponse::formatMotifLog(
      line, sizeof(line), static_cast<uint32_t>(phrase.firstBar() + 1),
      logHeard ? heardMotif : motif, listener.clockName(),
      logHeard ? heard.dropped : phrase.dropped);
  Serial.println(line);

  // Answer key: the Smart Play harmony key when the project provides one, else the PERFORM key.
  // Phase 8: its tonic is the key's tonic (snapshot tonal.tonicPc), not the chord root.
  const GroovePuterPerformance::PerformanceContext context =
      g_performanceKeyboard.performanceContextSnapshot();
  const GroovePuterCallResponse::ResponseKey key = context.hasHarmony
      ? GroovePuterCallResponse::responseKeyFromHarmony(context.tonicPc, context.rootMidi,
                                                        context.scalePitchClasses)
      : GroovePuterCallResponse::responseKeyFromIntervals(
            g_performanceKeyboard.rootPitchClass(), intervals, intervalCount);
  if (!listener.canAnswer(phrase)) return;
  // Phase 2: chord per strong beat (next bar = +16, fallback current, then none)
  // and the genre's ending from the idiom dictionary (no generator call).
  GroovePuterCallResponse::ResponseHarmony harmony;  // 36 bytes, loop stack
  collectCallResponseHarmony(
      phrase.windowStartStep + phrase.windowSteps,
      phrase.windowSteps, context, harmony);
  // PARTNER GENRE: AUTO = project genre (phase 2), NONE = phase-1 ending.
  const uint8_t genre = listener.answerGenre(g_miniAcid
      ? static_cast<uint8_t>(g_miniAcid->genreManager().generativeMode())
      : GroovePuterCallResponse::kNoGenre);
  const GroovePuterCallResponse::ResponseStyle style =
      GroovePuterCallResponse::pickResponseStyle(genre,
                                                 GroovePuterCallResponse::responseSeed(phrase));
  using namespace GroovePuterCallResponse;
  const uint32_t callSignatureValue = callSignature(phrase, motif);
  ReplyStrategy replyStrategy{};
  ResponsePlan plan;
  ResponseHarmonyReport report;
  if (!planPerformanceReply(phrase, motif, key, harmony, style, listener.replyMemory(),
      listener.mode() == CallResponseListener::Mode::Loop,
      listener.mode() == CallResponseListener::Mode::Duet,
      listener.loopEvolve(), plan, replyStrategy, report,
      listener.answerCadence(), listener.loopCycle())) return;
  const uint32_t startMicros = micros();
  if (!listener.startAnswer(phrase, plan, startMicros)) return;
  listener.rememberStartedReply(callSignatureValue, replyStrategy);
  // loop=0: new loop phrase, loop=n: n-th replay (LOOP: always on the grid);
  // skip=k: human notes that did not replace the loop (PARTNER REPLACE).
  // Phase 7: late=us how long after the window downbeat the reply was started
  // (its first NoteOn waits for that; > one 1/16 drops a 1-step note), stale=
  // answer notes dropped as too late since boot (ResponsePlayer::staleDrops).
  Serial.printf("[CR-A] strategy=%u evolve=%u hold=%u loop=%u skip=%u late=%ld stale=%lu\n",
                static_cast<unsigned>(replyStrategy), listener.loopEvolve(), listener.loopHold(),
                static_cast<unsigned>(listener.loopCycle()), static_cast<unsigned>(heard.count),
                static_cast<long>(static_cast<int32_t>(startMicros - listener.lastReplyGridMicros())),
                static_cast<unsigned long>(listener.responder().staleDrops()));
  char answer[576];  // 4 bars: up to 32 notes of "ss:nn:vvv:ll,"
  const int used = GroovePuterCallResponse::formatResponseLog(
      answer, sizeof(answer),
      static_cast<uint32_t>(phrase.firstBar() + 1 +
                            phrase.windowSteps /
                                GroovePuterCallResponse::PhraseCapture::kStepsPerBar),
      plan);
  if (used > 0 && static_cast<size_t>(used) < sizeof(answer)) {
    GroovePuterCallResponse::formatHarmonyLog(answer + used, sizeof(answer) - used, harmony,
                                              performanceReplyStyle(style, listener.mode() == CallResponseListener::Mode::Loop, listener.loopEvolve()), report);
  }
  // Phase 3: where the answer goes (0 = PERFORM DX route) and the CALL length;
  // phase 9: len= PARTNER LENGTH in % (already applied to the logged lengths).
  const size_t logged = strnlen(answer, sizeof(answer));
  if (logged + 1 < sizeof(answer)) {
    snprintf(answer + logged, sizeof(answer) - logged, " ch=%u bars=%u len=%u",
             static_cast<unsigned>(listener.answerChannel()),
             static_cast<unsigned>(listener.answerBars()),
             static_cast<unsigned>(listener.answerLengthPercent()));
  }
  Serial.println(answer);
}

// LOOPER (phase 1): clock + passes, after serviceCallResponseLog() so the two
// loop-stack frames never add up. [LP] one line per state change and per pass:
// late=us how long after the pass downbeat the pass was started (its first
// NoteOn waits for that), stale= notes the shared player dropped as too late
// since boot. Main loop only.
static void serviceLooper() {
  auto& lp = GroovePuterLooper::looper();
  GroovePuterMidi::ProjectTransportBlockSnapshot snapshot{};
  GroovePuterCallResponse::TransportView transport{};
  const GroovePuterCallResponse::TransportView* view = &transport;
  if (!GroovePuterMidi::projectTransportTimeline().trySnapshot(snapshot)) {
    view = nullptr;  // writer mid-update: not "PLAY stopped", the clock extrapolates
  } else if (snapshot.valid && snapshot.playing && snapshot.bpmQ16 != 0) {
    transport.playing = true;
    transport.epoch = snapshot.transportEpoch;
    transport.blockSequence = snapshot.blockSequence;
    transport.steps = snapshot.absoluteSteps();
    transport.bpm = snapshot.bpm();
  }
  const uint32_t now = micros();
  const bool passStarted = lp.service(now, view, g_performanceKeyboard.tempoBpm());
  g_monitorClick.request(lp.takeClick());
  static uint8_t s_lastState = 0;
  const uint8_t state = static_cast<uint8_t>(lp.state()) | (lp.hold() ? 0x80u : 0u);
  if (!passStarted && state == s_lastState) return;
  s_lastState = state;
  Serial.printf("[LP] state=%s%s pass=%u notes=%u new=%u drop=%u bars=%u ch=%u late=%ld stale=%lu\n",
                lp.stateName(), lp.hold() ? "+HOLD" : "",
                static_cast<unsigned>(lp.passCount()),
                static_cast<unsigned>(lp.noteCount()),
                static_cast<unsigned>(lp.layer().newCount()),
                static_cast<unsigned>(lp.layer().dropped()),
                static_cast<unsigned>(lp.bars()),
                static_cast<unsigned>(lp.channel()),
                passStarted ? static_cast<long>(static_cast<int32_t>(now - lp.passDownbeatMicros())) : 0L,
                static_cast<unsigned long>(
                    GroovePuterCallResponse::callResponseListener().responder().staleDrops()));
}

// The core feeds the watchdog before each call of loop(); a single pass longer
// than the timeout resets the device. The breadcrumb names the loop phase reached.
#ifdef GROOVEPUTER_BLE_PROBE
#include "src/platform/cardputer_ble_probe.h"
#endif
void loop() {
  const uint32_t uiLoopUs = micros();
  g_lastUiLoopUs.store(uiLoopUs, std::memory_order_relaxed);
  if (g_miniAcid) {
    g_miniAcid->perfStats.recordUiLoop(
        g_miniAcid->isPlaying(), uiLoopUs, g_totalRenderUs.load(std::memory_order_relaxed),
        g_uiDrawCadence.takeDrawUs());
  }
#ifdef GROOVEPUTER_BLE_PROBE
  GroovePuterBleProbe::service();
#else
  CardputerBle::service();
#endif
  GP_PROGRESS(LoopTop, 1);  // phase 1: input, before the codec update
  const uint64_t answerPermit = g_miniAcid ? g_miniAcid->answerEnterPermit() : 0;
  // Diagnostic only; compiles to (void)0 unless GROOVEPUTER_MELODY_CENSUS is set.
  MELODY_CENSUS_TICK(g_miniAcid && g_miniAcid->isPlaying());
  M5Cardputer.update();
#ifdef GROOVEPUTER_IMU_PROBE
  {
    static uint32_t lastImuMs = 0;
    const uint32_t imuNow = millis();
    if (imuNow - lastImuMs >= 20) {
      lastImuMs = imuNow;
      const uint32_t t0 = micros();
      ImuProbe::enabled = M5.Imu.isEnabled();
      if (ImuProbe::enabled) {
        if (M5.Imu.update()) {
          const auto& d = M5.Imu.getImuData();
          ImuProbe::ax10 = static_cast<int16_t>(d.accel.x * 10.0f + (d.accel.x < 0 ? -0.5f : 0.5f));
          ImuProbe::ay10 = static_cast<int16_t>(d.accel.y * 10.0f + (d.accel.y < 0 ? -0.5f : 0.5f));
          ImuProbe::az10 = static_cast<int16_t>(d.accel.z * 10.0f + (d.accel.z < 0 ? -0.5f : 0.5f));
          ++ImuProbe::winCount;
        }
        if (imuNow - ImuProbe::winStartMs >= 1000) {
          ImuProbe::fps = ImuProbe::winCount;
          ImuProbe::winCount = 0;
          ImuProbe::winStartMs = imuNow;
        }
      }
      const uint32_t cost = micros() - t0;
      ImuProbe::lastCostUs = cost > 65535u ? 65535u : static_cast<uint16_t>(cost);
      if (ImuProbe::lastCostUs > ImuProbe::peakCostUs) ImuProbe::peakCostUs = ImuProbe::lastCostUs;
    }
  }
#endif
#ifdef GROOVEPUTER_TILT
  {
    // Tilt to CC offset. The apostrophe latches the mode across page changes;
    // Live Control can also acquire it for one physical hold (RETURN on release).
    // Both are off at boot. The IMU is read only while tilt is active.
    using namespace GroovePuterTilt;
    if (gSaveRequested) {
      gSaveRequested = false;
      GroovePuterTilt::saveSettingsFile();
    }
    if (gZeroRequested) {
      gZeroRequested = false;
      if (gController.enabled()) gController.recalibrate();
    }
    const bool toggle = gToggleRequested;
    gToggleRequested = false;
    // Read shared settings once before the first switch-on, including a clutch
    // press. Capture the current time after the SD read.
    static bool settingsLoaded = false;
    if ((toggle || gClutchHeld) && !settingsLoaded) {
      settingsLoaded = true;
      GroovePuterTilt::loadSettingsFile();
    }
    const uint32_t tiltNow = millis();
    switch (gController.serviceActivation(gClutchHeld, toggle, M5.Imu.isEnabled(), tiltNow)) {
      case TiltActivation::LatchedOn: UI::showToast("TILT ON: ZERO = THIS POSE", 900); break;
      case TiltActivation::LatchedOff: UI::showToast("TILT OFF", 700); break;
      case TiltActivation::ClutchOn: UI::showToast("TILT CLUTCH: HOLD", 700); break;
      case TiltActivation::ClutchOff: UI::showToast("TILT CLUTCH: RETURN", 700); break;
      case TiltActivation::AlreadyLatched: UI::showToast("TILT ALREADY ON", 700); break;
      case TiltActivation::NoImu: UI::showToast("TILT: NO IMU", 900); break;
      case TiltActivation::SensorLost: UI::showToast("TILT OFF: SENSOR LOST", 900); break;
      case TiltActivation::None: break;
    }
    if (gController.due(tiltNow) && M5.Imu.update()) {
      const auto& d = M5.Imu.getImuData();
      if (!gController.feed(d.accel.x, d.accel.y, d.accel.z, tiltNow, d.gyro.z)) {
        UI::showToast("TILT OFF: NOT STEADY", 900);
      }
    }
    const uint32_t tiltWord = gController.word();
    if (tiltWord != gWord.loadRelaxed()) gWord.storeRelease(tiltWord);
  }
#endif
  GroovePuterPlatform::serviceCardputerPerformanceConfig(
      g_performanceKeyboard, millis());
  LedManager::instance().update();
#ifdef GP_USB_ROLE_RUNTIME
  if (CardputerUsbRoleRuntime::activeRole() == UsbBootRole::Host) {
    GroovePuterMidi::CardputerUsbHostMidi::service();
  }
#endif

  if (g_miniAcid && g_miniDisplay) {
    g_performanceKeyboard.setEnabled(
        WorkflowPages::allowsPerformanceKeyboard(g_miniDisplay->currentPageIndex()));
    g_performanceKeyboard.setTransportPlaying(g_miniAcid->isPlaying());
    updatePerformanceHarmonyContext();
    g_performanceKeyboard.service(micros());
    GroovePuterMidi::ProjectTransportBlockSnapshot motionPosition{};
    if (GroovePuterMidi::projectTransportTimeline().trySnapshot(motionPosition))
      LiveLearn::serviceMotion(*g_miniAcid,motionPosition,&g_audioMutationGate);
    g_internalSynthOutput.syncPatternOwnership();
    // External keyboard (MIDI IN target PERFORM): the dispatch task only enqueues; the PERFORM
    // keyboard is owned here, so chords / arp / latch / rhythms see the notes like built-in keys.
    {
      const auto routing = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
      constexpr auto bleSource = static_cast<uint8_t>(GroovePuterMidi::InputSource::Ble);
      constexpr auto usbSource = static_cast<uint8_t>(GroovePuterMidi::InputSource::Usb);
      static uint32_t session = 0, bleSession = 0;
      static uint8_t modSource = 0, nudgeSource = 0;
      auto syncSource = [&](uint8_t source, uint32_t& previous, uint32_t current) {
        if (current == previous) return;
        if (previous) {
          g_performanceKeyboard.releaseExternalInput(source, previous);
          if (modSource == source) g_modHold.reset();
          if (nudgeSource == source) g_nudgeRepeat.reset();
          LiveLearn::state().disconnectSource(source);
        }
        previous = current;
      };
      auto syncInputs = [&] {
        const auto radio = CardputerBle::session();
        syncSource(bleSource, bleSession, routing.enabled && (radio & 1u) ? radio : 0u);
        syncSource(usbSource, session, routing.enabled ? cardputerLearnSession() : 0u);
      };
      syncInputs();
      if (GroovePuterUi::midiLearnOpen()) g_modHold.reset();
      StepCapture::releaseIf([&](auto k) {
        return !routing.enabled || !cardputerMidiInputIdentityCurrent(k);
      });
      auto& externalNotes = cardputerExternalNoteQueue();
      GroovePuterMidi::ExternalNoteQueue::Event note;
      static uint32_t seenPanic=0;
      if(!GlobalPanic::current(seenPanic)){
        g_modHold.reset();g_nudgeRepeat.reset();
        seenPanic=GlobalPanic::requested.load();
      }
      while (externalNotes.pop(note)) {
        if(!GlobalPanic::current(note.panicEpoch)) continue;
        if (note.hasInputIdentity) {
          // A fresh controller may attach between the loop snapshot and pop.
          // Remember its session before playing its first note so a subsequent
          // detach can release that note even when it occurs within one frame.
          const auto& current = note.input.source == bleSource ? bleSession : session;
          if (current != note.input.generation) syncInputs();
          if (!current || current != note.input.generation ||
              !cardputerMidiInputIdentityCurrent(note.input)) continue;
        }
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
        if (note.stampUs != 0) g_queueLatency.add(micros() - note.stampUs);
#endif
        if (note.controlChange) {
          if (!note.hasInputIdentity || !routing.route(note.input.source, note.input.channel)) continue;
          if (LiveLearn::deliver(*g_miniAcid,note,&g_audioMutationGate)) continue;
          PerformanceIntent intent{};
          if (GroovePuterPerformance::makeGenericMidiToggleIntent(
                  note.controller, note.velocity, note.input, intent) &&
              !g_performanceKeyboard.dispatchIntent(intent) &&
              intent.kind == PerformanceIntentKind::SetLatchEnabled &&
              intent.value != 0u) {
            UI::showToast("LATCH NEEDS ARP", 900);
          }
          continue;
        }
        if (note.sustain) {
          if (note.hasInputIdentity)
            g_performanceKeyboard.externalSustain(note.on, note.input);
          else
            g_performanceKeyboard.externalSustain(note.on);
          continue;
        }
        if (note.allSoundOff) {
          if (note.hasInputIdentity) {
            StepCapture::releaseIf([&](auto k) {
              return k.source == note.input.source && k.generation == note.input.generation &&
                     k.channel == note.input.channel && k.cable == note.input.cable;
            });
            g_performanceKeyboard.releaseExternalChannel(
                note.input.source, note.input.generation, note.input.channel,
                note.input.cable);
          }
          continue;
        }
        if (note.mod != 0) {
          if (GroovePuterUi::midiLearnOpen()) continue;
          // Mod button: a tap deletes the sound under the cursor (on the release), holding it for
          // ModHoldTracker::kHoldMs clears the whole melody (fired by the timer below). The active page
          // decides whether it uses either; elsewhere the button is unused.
          if (note.mod == static_cast<uint8_t>(GroovePuterMidi::ModPhase::Press)) {
            modSource = note.input.source;
            g_modHold.onPress(millis());
          } else if (note.mod == static_cast<uint8_t>(GroovePuterMidi::ModPhase::Release)) {
            if (g_modHold.onRelease() && g_miniDisplay) {
              UIEvent offered{};
              offered.event_type = GROOVEPUTER_APPLICATION_EVENT;
              offered.app_event_type = GROOVEPUTER_APP_EVENT_EXTERNAL_MOD;
              (void)g_miniDisplay->handleEvent(offered);
            }
          } else {
            g_modHold.reset();   // cancel: the session ended while the button was down
          }
          continue;
        }
        if (note.nudge != 0) {
          // Pitch buttons: the active page first (notes tab: cursor), otherwise the ARP rate. Only a
          // step the page took auto-repeats while the button stays down (like a held arrow key).
          if (note.nudge == GroovePuterMidi::ExternalNoteQueue::kNudgeEnd) {
            g_nudgeRepeat.onRelease();
          } else if (applyExternalNudge(note.nudge)) {
            nudgeSource = note.input.source;
            g_nudgeRepeat.onPress(note.nudge, millis());
          } else {
            g_nudgeRepeat.reset();
          }
          continue;
        }
        // Route Note Off by the original physical key, regardless of current page or PLAY/STEP.
        auto key = note.input;
        key.inputNote = note.note;
        if (!note.on && releaseExternalStep(key)) continue;
        if (note.on && offerExternalStep(routing.stepEntry, key, [&]() {
          UIEvent offered{};
          offered.event_type = GROOVEPUTER_APPLICATION_EVENT;
          offered.app_event_type = GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE;
          offered.x = note.note;
          offered.y = note.velocity;
          return g_miniDisplay->handleEvent(offered);
        })) continue;
        if (note.on) {
          if (note.hasInputIdentity)
            g_performanceKeyboard.externalNoteOn(note.note, note.velocity, note.input);
          else
            g_performanceKeyboard.externalNoteOn(note.note, note.velocity);
        } else if (note.hasInputIdentity) {
          g_performanceKeyboard.externalNoteOff(note.note, note.input);
        } else {
          g_performanceKeyboard.externalNoteOff(note.note);
        }
      }
      {
        const int repeatDirection = g_nudgeRepeat.poll(millis());
        if (repeatDirection != 0 && !applyExternalNudge(repeatDirection)) g_nudgeRepeat.reset();
      }
      if (g_modHold.pollLongHold(millis())) {
        if (g_miniDisplay) {
          UIEvent offered{};
          offered.event_type = GROOVEPUTER_APPLICATION_EVENT;
          offered.app_event_type = GROOVEPUTER_APP_EVENT_EXTERNAL_CLEAR;
          (void)g_miniDisplay->handleEvent(offered);
        }
      }
      if (externalNotes.takeGlobalRecovery()) {
        cancelExternalStep();
        g_modHold.reset();
        g_nudgeRepeat.reset();
        g_performanceKeyboard.releaseAllExternalNotes();
        g_performanceKeyboard.externalSustain(false);
      } else {
        PerformanceInputIdentity recovery{};
        while (externalNotes.popRecovery(recovery)) {
          StepCapture::releaseIf([&](auto k) {
            return k.source == recovery.source && k.generation == recovery.generation;
          });
          g_modHold.reset();
          g_nudgeRepeat.reset();
          g_performanceKeyboard.releaseExternalInput(recovery.source,
                                                    recovery.generation);
        }
      }
    }
    const uint32_t epoch = g_miniAcid->liveInputEpoch();
    if (epoch != g_lastLiveInputEpoch) {
      cancelExternalStep();
      g_performanceKeyboard.panic();
      GroovePuterCallResponse::callResponseListener().cancelAnswer();
      g_lastLiveInputEpoch = epoch;
    }
    GP_MARK_LIGHT(LoopTop, 2);  // phase 2: services
    serviceCallResponseLog();
    serviceLooper();
  }

  if (g_encoder8) g_encoder8->update();

  if (M5Cardputer.BtnA.wasClicked()) {
    if (!g_miniAcid->isPlaying() &&
        GroovePuterUi::ExternalDeviceStudio::melodyBusy()) {
      UI::showToast("FINISH MELODY EDIT", 1000);
    } else
    if (GroovePuterMidi::externalClockOwnsTransport()) {
      UI::showToast(GroovePuterMidi::toggleFollowOutputMute(), 900);
    } else {
      AudioMutationScope mutationScope(g_audioMutationGate);
      if (g_miniAcid->isPlaying()) {
        g_miniAcid->stop();
      } else {
        g_performanceKeyboard.setTransportPlaying(true);
        g_miniAcid->start();
      }
    }
    g_performanceKeyboard.setTransportPlaying(g_miniAcid->isPlaying());
    GP_MARK_LIGHT(LoopTop, 3);  // phase 3: draw
    drawUI();
  }

  static constexpr unsigned long KEY_REPEAT_DELAY_MS = 350;
  static constexpr unsigned long KEY_REPEAT_INTERVAL_MS = 80;
  static Keyboard_Class::KeysState previousKeysState{};
  static bool hasPreviousKeysState = false;
  static UIEvent repeatEvent{};
  static uint8_t repeatHid = 0;
  static bool repeatActive = false;
  static uint32_t repeatPressId = 0;
  static uint32_t nextPressId = 1;
  static unsigned long nextRepeatAt = 0;

  auto handleWithFallback = [&](UIEvent evt,
                                const char* source,
                                uint32_t pressId,
                                bool repeat) {
    Serial.printf("[KEY] press=%u src=%s repeat=%d fn=%d alt=%d ctrl=%d shift=%d key=0x%02X sc=%d\n",
      (unsigned)pressId, source, repeat ? 1 : 0,
      evt.meta ? 1 : 0, evt.alt ? 1 : 0, evt.ctrl ? 1 : 0,
      evt.shift ? 1 : 0, (uint8_t)evt.key, evt.scancode);
    evt.event_type = GROOVEPUTER_KEY_DOWN;
    evt.repeat = repeat;

#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
    if (!repeat && evt.meta && !evt.alt && !evt.ctrl &&
        (evt.key == 'd' || evt.key == 'D')) {
      g_acceptanceOverlayEnabled = !g_acceptanceOverlayEnabled;
      Serial.printf("[DIAG-OVERLAY] %s (Fn+D toggles)\n",
                    g_acceptanceOverlayEnabled ? "ON" : "OFF");
      drawUI();
      return;
    }
#endif

    if (evt.scancode == GROOVEPUTER_ESCAPE || evt.key == '`' || evt.key == 0x1B) {
      if (UI::dismissHintOverlay()) {
        drawUI();
      }
    }

    bool handled = false;
    {
      AudioMutationScope mutationScope(g_audioMutationGate);
      handled = g_miniDisplay ? g_miniDisplay->handleEvent(evt) : false;
    }
    GroovePuterUi::ExternalDeviceStudio::serviceImport();
    g_performanceKeyboard.setTransportPlaying(g_miniAcid->isPlaying());
    if (handled) {
      drawUI();
      return;
    }

    GP_MARK_LIGHT(LoopTop, 4);  // phase 4: events
    bool needsDraw = false;
    {
      // Guard only control-plane mutations. Releasing the gate before drawUI()
      // prevents a full display redraw from intentionally pausing audio output.
      AudioMutationScope mutationScope(g_audioMutationGate);
      char c = evt.key;
      if (c == '\t' && g_miniDisplay) {
        UIEvent app_evt{};
        app_evt.event_type = GROOVEPUTER_APPLICATION_EVENT;
        app_evt.app_event_type = GROOVEPUTER_APP_EVENT_MULTIPAGE_DOWN;
        needsDraw = g_miniDisplay->handleEvent(app_evt);
      } else if (c == '\n' || c == '\r') {
        if (g_miniDisplay) g_miniDisplay->dismissSplash();
        needsDraw = true;
      } else if (c == '[') {
        if (g_miniDisplay) g_miniDisplay->previousPage();
        needsDraw = true;
      } else if (c == ']') {
        if (g_miniDisplay) g_miniDisplay->nextPage();
        needsDraw = true;
      } else if (c == 'k' || c == 'K') {
        if (!GroovePuterMidi::externalClockOwnsTransport()) {
          g_miniAcid->setBpm(g_miniAcid->projectBpm() - 2.5f);
        } else {
          UI::showToast("EXTERNAL CLOCK BPM", 700);
        }
        needsDraw = true;
      } else if (c == 'l' || c == 'L') {
        if (!GroovePuterMidi::externalClockOwnsTransport()) {
          g_miniAcid->setBpm(g_miniAcid->projectBpm() + 2.5f);
        } else {
          UI::showToast("EXTERNAL CLOCK BPM", 700);
        }
        needsDraw = true;
      } else if (c == '-' || c == '_') {
        g_miniAcid->adjustParameter(MiniAcidParamId::MainVolume, -3);
        needsDraw = true;
      } else if (c == '=' || c == '+') {
        g_miniAcid->adjustParameter(MiniAcidParamId::MainVolume, 3);
        needsDraw = true;
      } else if (c == ';' || c == '\'') {
#ifdef GROOVEPUTER_TILT
        // Global tilt toggle: only reached when the page did not take the key, so
        // text entry on any page still types an apostrophe.
        if (c == '\'') GroovePuterTilt::gToggleRequested = true;
#endif
        needsDraw = true;
      } else if (c == ' ') {
        if (GroovePuterMidi::externalClockOwnsTransport()) {
          UI::showToast(GroovePuterMidi::toggleFollowOutputMute(), 900);
        } else if (g_miniAcid->isPlaying()) {
          g_miniAcid->stop();
        } else {
          g_miniAcid->start();
        }
        needsDraw = true;
      }
    }

    if (needsDraw) drawUI();
  };

  auto applyCtrlLetter = [](const Keyboard_Class::KeysState& ks, uint8_t hid, UIEvent& evt) -> bool {
    constexpr uint8_t HID_KEY_A = 0x04;
    constexpr uint8_t HID_KEY_Z = 0x1D;
    if (!ks.ctrl || hid < HID_KEY_A || hid > HID_KEY_Z) return false;
    evt.key = static_cast<char>('a' + (hid - HID_KEY_A));
    return true;
  };
  auto applyAltLetter = [](const Keyboard_Class::KeysState& ks, uint8_t hid, UIEvent& evt) -> bool {
    constexpr uint8_t HID_KEY_A = 0x04;
    constexpr uint8_t HID_KEY_Z = 0x1D;
    if (!ks.alt || hid < HID_KEY_A || hid > HID_KEY_Z) return false;
    evt.key = static_cast<char>('a' + (hid - HID_KEY_A));
    return true;
  };
  auto mapHidLetterScancode = [](uint8_t hid, KeyScanCode& sc) -> bool {
    constexpr uint8_t HID_KEY_A = 0x04;
    constexpr uint8_t HID_KEY_Z = 0x1D;
    if (hid < HID_KEY_A || hid > HID_KEY_Z) return false;
    sc = static_cast<KeyScanCode>(GROOVEPUTER_A + (hid - HID_KEY_A));
    return true;
  };
  auto mapAsciiLetterScancode = [](char c) -> KeyScanCode {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    if (c < 'a' || c > 'z') return GROOVEPUTER_NO_SCANCODE;
    return static_cast<KeyScanCode>(GROOVEPUTER_A + (c - 'a'));
  };

  auto reconcilePerformanceKeys = [&](const Keyboard_Class::KeysState& ks) {
    char pressed[PerformanceKeyboard::kMaxHeldNotes]{};
    size_t count = 0;
    if (!ks.alt && !ks.ctrl && !ks.shift && !ks.fn) {
      for (auto hid : ks.hid_keys) {
        if (hid < 0x04 || hid > 0x1D) continue;
        const char key = static_cast<char>('a' + (hid - 0x04));
        uint8_t degree = 0;
        if (PerformanceKeyboard::scaleDegreeForKey(key, degree) &&
            count < PerformanceKeyboard::kMaxHeldNotes) {
          pressed[count++] = key;
        }
      }
    }
    g_performanceKeyboard.releaseMissingKeys(pressed, count);
  };

  auto processKeyEdges = [&](const Keyboard_Class::KeysState& ks,
                             const Keyboard_Class::KeysState& previous,
                             bool hadPrevious,
                             uint32_t pressId) -> bool {
    if (g_miniAcid && (g_miniAcid->answerFor(0) || g_miniAcid->answerFor(1))) {
      const char exitKey = GroovePuterInput::answerExitEdge(ks, previous, hadPrevious);
      if (exitKey) {
        repeatActive = false;
        UIEvent evt{};
        evt.key = exitKey;
        evt.alt = exitKey == ' ' && ks.alt;
        handleWithFallback(evt, "ANSWER", pressId, false);
        return true;
      }
    }
    bool dispatched = false;
    bool sawEdge = false;
    bool armedRepeat = false;
    uint16_t dispatchedDigitMask = 0;
    uint32_t dispatchedLetterMask = 0;

    for (auto hid : ks.hid_keys) {
      if (!GroovePuterInput::shouldDispatchHid(
              ks, previous, hadPrevious, static_cast<uint8_t>(hid))) {
        continue;
      }
      sawEdge = true;

      UIEvent evt{};
      evt.alt = ks.alt;
      evt.ctrl = ks.ctrl;
      evt.shift = false;  // Shift is not a control modifier.
      evt.meta = ks.fn;
      bool shouldSend = false;
      auto mapFKey = [&](uint8_t h, KeyScanCode& sc) -> bool {
        if (h >= 0x3A && h <= 0x41) {
            sc = static_cast<KeyScanCode>(GROOVEPUTER_F1 + (h - 0x3A));
            return true;
        }
        return false;
      };

      if (mapFKey(hid, evt.scancode)) {
        shouldSend = true;
      } else if (hid == 0x33) {
        evt.scancode = GROOVEPUTER_UP;
        shouldSend = true;
      } else if (hid == 0x37) {
        evt.scancode = GROOVEPUTER_DOWN;
        shouldSend = true;
      } else if (hid == 0x36) {
        evt.scancode = GROOVEPUTER_LEFT;
        shouldSend = true;
      } else if (hid == 0x38) {
        evt.scancode = GROOVEPUTER_RIGHT;
        shouldSend = true;
      } else if (hid == 0x28 || hid == 0x58) {
        const bool held = hadPrevious && GroovePuterInput::containsHid(previous, hid);
        if (g_miniAcid && !g_miniAcid->allowAnswerEnter(answerPermit, held)) continue;
        evt.key = '\n';
        shouldSend = true;
      } else if (hid == KEY_BACKSPACE) {
        evt.key = '\b';
        shouldSend = true;
      } else if (hid == KEY_TAB || hid == 0x2B) {
        evt.key = '\t';
        evt.scancode = GROOVEPUTER_TAB;
        shouldSend = true;
      } else if (hid >= 0x1E && hid <= 0x27) {
        evt.key = hid == 0x27 ? '0' : static_cast<char>('1' + (hid - 0x1E));
        dispatchedDigitMask |= GroovePuterInput::digitDispatchMask(evt.key);
        shouldSend = true;
#ifdef GROOVEPUTER_USB_ACCEPT_DIAG
      } else if (GroovePuterInput::claimDiagnosticFnD(
                     ks, hid, evt.key, dispatchedLetterMask)) {
        // Fn+D is reserved only in the diagnostic image for the overlay toggle.
        mapHidLetterScancode(hid, evt.scancode);
        shouldSend = true;
#endif
      } else if (!ks.ctrl && !ks.alt && !ks.fn && hid >= 0x04 && hid <= 0x1D) {
        evt.key = static_cast<char>('a' + (hid - 0x04));
        mapHidLetterScancode(hid, evt.scancode);
        dispatchedLetterMask |= GroovePuterInput::letterDispatchMask(evt.key);
        shouldSend = true;
      } else if (applyCtrlLetter(ks, hid, evt)) {
        mapHidLetterScancode(hid, evt.scancode);
        shouldSend = true;
      } else if (applyAltLetter(ks, hid, evt)) {
        mapHidLetterScancode(hid, evt.scancode);
        shouldSend = true;
      }

      if (!shouldSend) continue;
      handleWithFallback(evt, "HID", pressId, false);
      dispatched = true;

      if (GroovePuterInput::mayArmRepeatForPhysicalKey(
              ks, static_cast<uint8_t>(hid), evt,
              g_miniDisplay != nullptr && g_miniDisplay->repeatsAltVertical())) {
        repeatEvent = evt;
        repeatHid = static_cast<uint8_t>(hid);
        repeatPressId = pressId;
        nextRepeatAt = millis() + KEY_REPEAT_DELAY_MS;
        armedRepeat = true;
      }
    }

    const bool suppressWordAfterModifierRelease =
        hadPrevious && GroovePuterInput::modifierReleased(ks, previous);
    if (!suppressWordAfterModifierRelease) {
      for (auto inputChar : ks.word) {
        if (!GroovePuterInput::shouldDispatchWord(
                ks, previous, hadPrevious, inputChar)) {
          continue;
        }
        sawEdge = true;

        if (inputChar != 0) {
          const unsigned char u = static_cast<unsigned char>(inputChar);
          if (GroovePuterInput::wordDigitAlreadyDispatched(
                  inputChar, dispatchedDigitMask)) {
            continue;
          }
          if (GroovePuterInput::wordLetterAlreadyDispatched(
                  inputChar, dispatchedLetterMask)) {
            continue;
          }
          if (u == '\n' || u == '\r' || u == '\b' || u == '\t') continue;

          if (ks.ctrl || ks.alt) {
            const bool isLetter =
                (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
            const bool isCtrlChar = u >= 1 && u <= 26;
            if ((isLetter || isCtrlChar) && !GroovePuterInput::altTWordOnly(ks, u)) {
              if (!GroovePuterInput::claimHistoryZWord(
                      ks, previous, hadPrevious, u, dispatchedLetterMask)) continue;
              inputChar = 'z';
            }
          }
        }

        UIEvent evt{};
        evt.alt = ks.alt;
        evt.ctrl = ks.ctrl;
        evt.shift = false;  // Shift is not a control modifier.
        evt.meta = ks.fn;
        evt.key = normalizeKeyChar(inputChar);
        evt.scancode = mapAsciiLetterScancode(evt.key);
        if (evt.key == '`' || evt.key == '~') {
          evt.scancode = GROOVEPUTER_ESCAPE;
        }
        handleWithFallback(evt, "WORD", pressId, false);
        dispatched = true;
      }
    }

    if (sawEdge) {
      repeatActive = armedRepeat;
      if (!repeatActive) {
        repeatHid = 0;
        repeatPressId = 0;
      }
    }
    return dispatched;
  };

  const Keyboard_Class::KeysState currentKeysState =
      M5Cardputer.Keyboard.keysState();
  reconcilePerformanceKeys(currentKeysState);
  // Opt alone (a modifier the library reports without a key code): one key
  // for Alt+R, STEPS <-> MELODY on the synth pages. Alt+R stays for SDL.
  if (currentKeysState.opt && !(hasPreviousKeysState && previousKeysState.opt) &&
      currentKeysState.hid_keys.empty() && currentKeysState.word.empty() &&
      g_miniDisplay) {
    UIEvent toggle{};
    toggle.event_type = GROOVEPUTER_APPLICATION_EVENT;
    toggle.app_event_type = GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE;
    if (!g_miniDisplay->handleEvent(toggle)) UI::showToast("OPT: ON SYNTH A/B/DX", 900);
  }
  // Aa (Shift) tapped alone: the Melody grid step. Fires on release, and only
  // when nothing else was pressed while it was held, so Shift+arrows and
  // capitals keep working.
  static bool shiftTapArmed = false;
  const bool shiftAlone = currentKeysState.shift && currentKeysState.hid_keys.empty() &&
                          currentKeysState.word.empty() && !currentKeysState.alt &&
                          !currentKeysState.ctrl && !currentKeysState.fn &&
                          !currentKeysState.opt && !currentKeysState.tab &&
                          !currentKeysState.del && !currentKeysState.enter &&
                          !currentKeysState.space;
  if (currentKeysState.shift && !(hasPreviousKeysState && previousKeysState.shift)) {
    shiftTapArmed = shiftAlone;
  } else if (currentKeysState.shift && !shiftAlone) {
    shiftTapArmed = false;
  } else if (!currentKeysState.shift && hasPreviousKeysState &&
             previousKeysState.shift && shiftTapArmed) {
    shiftTapArmed = false;
    if (g_miniDisplay) {
      UIEvent grid{};
      grid.event_type = GROOVEPUTER_APPLICATION_EVENT;
      grid.app_event_type = GROOVEPUTER_APP_EVENT_CYCLE_GRID;
      if (!g_miniDisplay->handleEvent(grid)) UI::showToast("Aa: GRID ON MELODY", 900);
    }
  }

  const bool hHeld = !(g_miniDisplay && g_miniDisplay->liveControlVisible()) &&
                     (GroovePuterInput::containsHid(currentKeysState, 0x0B) ||
                      GroovePuterInput::containsWord(currentKeysState, 'h') ||
                      GroovePuterInput::containsWord(currentKeysState, 'H') ||
                      M5Cardputer.Keyboard.isKeyPressed('h') ||
                      M5Cardputer.Keyboard.isKeyPressed('H')) &&
                     !currentKeysState.alt && !currentKeysState.ctrl && !currentKeysState.fn;
  if (UI::updateHintOverlay(hHeld, millis())) {
    drawUI();
  }

  const uint32_t candidatePressId = nextPressId;
  const bool dispatched = processKeyEdges(
      currentKeysState,
      previousKeysState,
      hasPreviousKeysState,
      candidatePressId);
  if (dispatched) {
    ++nextPressId;
    if (g_miniDisplay) g_miniDisplay->dismissSplash();
  }

  // Live Control owns only keys it received on key-down. Reconcile against
  // physical HID (or word fallback) every scan, including modifier release.
  if (g_miniDisplay && g_miniDisplay->liveControlVisible()) {
    uint16_t digits = 0;
    uint8_t punches = 0;
    bool tilt = false;
    if (!currentKeysState.alt && !currentKeysState.ctrl &&
        !currentKeysState.fn && !currentKeysState.shift && !currentKeysState.opt) {
      for (uint8_t i = 0; i < 10; ++i) {
        const char key = i == 9 ? '0' : static_cast<char>('1' + i);
        if (GroovePuterInput::containsHid(currentKeysState, 0x1e + i) ||
            GroovePuterInput::containsWord(currentKeysState, key))
          digits |= static_cast<uint16_t>(1u << i);
      }
      constexpr char kPunchKeys[] = "qwer";
      for (uint8_t i = 0; i < 4; ++i) {
        const char key = kPunchKeys[i];
        if (GroovePuterInput::containsHid(currentKeysState, 0x04 + key - 'a') ||
            GroovePuterInput::containsWord(currentKeysState, key))
          punches |= static_cast<uint8_t>(1u << i);
      }
      tilt = GroovePuterInput::containsHid(currentKeysState, 0x17) ||
             GroovePuterInput::containsWord(currentKeysState, 't');
    }
    if (g_miniDisplay->reconcileLiveControlKeys(digits, punches, tilt)) drawUI();
  }

  if (repeatActive &&
      !GroovePuterInput::repeatKeyStillHeld(
          currentKeysState, repeatHid, repeatEvent)) {
    Serial.printf("[KEY] press=%u src=REPEAT blocked=1 hid=0x%02X\n",
                  (unsigned)repeatPressId, (unsigned)repeatHid);
    repeatActive = false;
  }

  const unsigned long nowMs = millis();
  if (repeatActive &&
      static_cast<int32_t>(nowMs - nextRepeatAt) >= 0) {
    handleWithFallback(repeatEvent, "REPEAT", repeatPressId, true);
    nextRepeatAt = nowMs + KEY_REPEAT_INTERVAL_MS;
  }

  // The UI normally consumes key-down edges only. Sampler audition also
  // needs physical release edges to hold loops for exactly the key duration.
  if (hasPreviousKeysState && g_miniDisplay) {
    for (uint8_t i = 0; i < 7; ++i) {
      const char key = char('1' + i);
      const uint8_t hid = uint8_t(0x1e + i);
      const bool wasHeld = GroovePuterInput::containsHid(previousKeysState, hid) ||
                           GroovePuterInput::containsWord(previousKeysState, key);
      const bool isHeld = GroovePuterInput::containsHid(currentKeysState, hid) ||
                          GroovePuterInput::containsWord(currentKeysState, key);
      if (wasHeld && !isHeld) {
        UIEvent released{};
        released.event_type = GROOVEPUTER_KEY_UP;
        released.key = key;
        g_miniDisplay->handleEvent(released);
      }
    }
  }
  previousKeysState = currentKeysState;
  hasPreviousKeysState = true;

  if (g_uiDrawCadence.due(micros())) drawUI();

  static unsigned long lastMemLog = 0;
  if (millis() - lastMemLog > 5000) {
    lastMemLog = millis();
    // logHeapCaps("periodic");
    if (g_miniAcid) {
       auto& stats = g_miniAcid->perfStats;
       uint32_t s1 = 0, s2 = 0;
       uint32_t underruns = 0;
       float cpuAvg = 0.0f;
       float cpuPeak = 0.0f;
       uint32_t dv = 0, dd = 0, ds = 0, df = 0;
       do {
           s1 = stats.seq;
           underruns = stats.audioUnderruns;
           cpuAvg = stats.cpuAudioPctIdeal;
           cpuPeak = stats.cpuAudioPeakPct;
           dv = stats.dspVoicesUs;
           dd = stats.dspDrumsUs;
           ds = stats.dspSamplerUs;
           df = stats.dspFxUs;
           s2 = stats.seq;
       } while (s1 != s2 || (s1 & 1));
       const uint32_t freeInt = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
       const uint32_t largestInt = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
       Serial.printf("[PERF] audio=%.1f%% peak=%.1f%% underruns=%u ui=%uus uiPeak=%uus freeInt=%u largest=%u dsp=%u/%u/%u/%u\n",
           cpuAvg, cpuPeak, (unsigned)underruns,
           (unsigned)g_lastUiDrawUs, (unsigned)g_peakUiDrawUs,
           (unsigned)freeInt, (unsigned)largestInt,
           (unsigned)dv, (unsigned)dd, (unsigned)ds, (unsigned)df);
#if defined(GROOVEPUTER_BLOCK_HIST)
       {
         uint32_t total = 0;
         for (uint32_t i = 0; i < 64u; ++i) total += g_blockHist[i];
         Serial.printf("[BLOCK] n=%u budget=%uus p50=%uus p95=%uus p99=%uus max=%uus\n",
             (unsigned)total, (unsigned)(kBlockFrames * 1000000u / kSampleRate),
             (unsigned)blockHistPercentileUs(500, total), (unsigned)blockHistPercentileUs(950, total),
             (unsigned)blockHistPercentileUs(990, total), (unsigned)g_blockHistMaxUs);
         for (uint32_t i = 0; i < 64u; ++i) g_blockHist[i] = 0;
         g_blockHistMaxUs = 0;
       }
#endif
#ifdef GROOVEPUTER_IMU_PROBE
       Serial.printf("[IMU] en=%d fps=%u cost=%uus peak=%uus a=%d/%d/%d (x0.1g)\n",
           (int)ImuProbe::enabled, (unsigned)ImuProbe::fps,
           (unsigned)ImuProbe::lastCostUs, (unsigned)ImuProbe::peakCostUs,
           (int)ImuProbe::ax10, (int)ImuProbe::ay10, (int)ImuProbe::az10);
       ImuProbe::peakCostUs = 0;
#endif
       g_peakUiDrawUs = g_lastUiDrawUs;
    }
  }

  delay(5);
}
