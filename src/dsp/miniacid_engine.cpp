#include "src/debug_log.h"
#include "../state/generation_access.h"
#include "src/platform/gp_breadcrumb.h"
#include "miniacid_engine.h"
#include "drum_timing.h"
#include "output_dither.h"
#include "../audio/drum_worker.h"
#if defined(ESP32) || defined(ESP_PLATFORM)
#include <esp_cpu.h>
#include <esp_timer.h>
#include <esp_rom_sys.h>
#endif
#include "src/midi/midi_learn.h"
#include "src/performance/knob_automation.h"
#include "sound_quality_presets.h"
#include "src/performance/performance_macro_cc.h"
#include "src/performance/live_control_editor_ops.h"
#include "p0_preservation_evaluator.h"
#include "src/dsp/musical_development.h"
#include "src/phrase/melody_bar_vary.h"
#include "src/phrase/runtime_phrase_edit.h"
#include "src/state/undo_owner.h"
#include "src/state/undo_receipts.h"
#include "src/state/material_version.h"
#include "src/state/melody_promotion.h"
#include "src/state/synth_pattern_edit.h"
#include "src/audio/audio_mutation_gate.h"
#include "../input/performance_harmony_bridge.h"
#include "../midi/project_transport_timeline.h"
#include "../midi/transport_clock_runtime.h"
#include "../phrase/melody_answer.h"
#include "song_cycle_boundary.h"
#include "../audio/song_page_transition.h"

#if defined(ARDUINO)
#include <Arduino.h>
#include <SD.h>
#include "wav_header.h"
#else
#include "../../platform_sdl/arduino_compat.h"
#include "wav_header.h"
#endif
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstring>
#include <memory>
#include <new>
#include <string>

#include "../audio/audio_diagnostics.h"
#include "../audio/pattern_paging.h"
#include "../input/musical_event_queue.h"
#include "../generation/migration/quantized_generation_commit.h"

namespace {
GroovePuterRhythm::QuantizedGenerationDetail::AuditionContext
rhythmAuditionContext(const MiniAcid& engine) {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  AuditionContext context{};
  context.owner = &engine;
  context.target = captureTarget(engine.sceneManager());
  context.revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  context.songMode = engine.songModeEnabled();
  if (context.songMode) {
    context.songSlot = engine.songPlaybackSlot();
    context.songRow = engine.currentSongPosition();
    context.drumAddress = engine.songPatternAtSlot(
        context.songSlot, context.songRow, SongTrack::Drums);
  } else {
    context.drumAddress = targetValid(context.target) ? patternAddressFor(context.target) : -1;
  }
  return context;
}
}  // namespace

#if GROOVEPUTER_ENABLE_SAMPLER
#include "../sampler/sample_index.h"
#endif
#if defined(ARDUINO) || !GROOVEPUTER_ENABLE_SAMPLER
#include "../sampler/sample_scene_persistence.h"
#endif
#include "../ui/led_manager.h"

#if defined(ESP32) || defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#include <esp_psram.h>
#endif

#include "../platform/log.h"
#include "swappable_synth_voice.h"
#include "advanced_pattern_generator.h"
#include "atlas_runtime.h"

namespace {
constexpr int kDrumKickVoice = 0;
constexpr int kDrumSnareVoice = 1;
constexpr int kDrumHatVoice = 2;
constexpr int kDrumOpenHatVoice = 3;
constexpr int kDrumMidTomVoice = 4;
constexpr int kDrumHighTomVoice = 5;
constexpr int kDrumRimVoice = 6;
constexpr int kDrumClapVoice = 7;

constexpr SynthPattern makeEmptySynthPattern() {
  SynthPattern pattern{};
  for (int i = 0; i < SynthPattern::kSteps; ++i) {
    pattern.steps[i].note = -1;
    pattern.steps[i].accent = false;
    pattern.steps[i].slide = false;
  }
  return pattern;
}

constexpr DrumPatternSet makeEmptyDrumPatternSet() {
  DrumPatternSet set{};
  for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
    for (int s = 0; s < DrumPattern::kSteps; ++s) {
      set.voices[v].steps[s].hit = false;
      set.voices[v].steps[s].accent = false;
    }
  }
  return set;
}

constexpr SynthPattern kEmptySynthPattern = makeEmptySynthPattern();
constexpr DrumPatternSet kEmptyDrumPatternSet = makeEmptyDrumPatternSet();

std::string toLowerCopy(std::string value) {
  for (char& ch : value) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return value;
}
}

TempoDelay::TempoDelay(float sampleRate)
  : buffer(),
    writeIndex(0),
    delaySamples(1),
    sampleRate(0.0f),
    maxDelaySamples(0),
    beats(0.25f),
    mix(0.35f),
    feedback(0.45f),
    enabled(false) {
  // Defer allocation to init()
  // setSampleRate(sampleRate); 
  // Store sampleRate for later use
  if (sampleRate <= 0.0f) this->sampleRate = 44100.0f;
  else this->sampleRate = sampleRate;
  
  // DONT calculate maxDelaySamples here, wait for init()
  maxDelaySamples = 0;
}

void TempoDelay::init(float maxSeconds) {
#if GROOVEPUTER_EXPERIMENT_NO_TEMPO_DELAY
  (void)maxSeconds;
  return;
#endif
  silentRun_ = 0;
  if (maxSeconds <= 0.0f) maxSeconds = 1.0f;
  
  // Calculate required
  int newMaxSamples = static_cast<int>(this->sampleRate * maxSeconds);
  if (newMaxSamples < 1) newMaxSamples = 44100;
  
  // Prevent double allocation if already sufficient
  if (!buffer.empty() && maxDelaySamples == newMaxSamples) {
     LOG_PRINTLN("TempoDelay::init: already initialized, skipping allocation");
     return;
  }

  LOG_PLATFORM_DEBUG("TempoDelay::init: sr=%.1f maxSeconds=%.3f => samples=%d\n",
          sampleRate, maxSeconds, newMaxSamples);
  
  const size_t required = static_cast<size_t>(newMaxSamples);
  
  // Log allocation attempt
  LOG_PLATFORM_DEBUG("TempoDelay::init: Allocating %d samples (%.1f KB)...\n",
                newMaxSamples, (newMaxSamples * sizeof(float)) / 1024.0f);

  try {
    buffer.assign(required, 0.0f);
  } catch (const std::bad_alloc&) {
    buffer.clear();
    maxDelaySamples = 0;
    LOG_PRINTLN("TempoDelay::init: allocation failed; delay disabled");
    return;
  }
  maxDelaySamples = newMaxSamples;
  
  reset();
}

void TempoDelay::reset() {
  if (buffer.empty())
    return;
  std::fill(buffer.begin(), buffer.end(), 0.0f);
  writeIndex = 0;
  silentRun_ = 0;
  if (delaySamples < 1)
    delaySamples = 1;
  if (delaySamples >= maxDelaySamples)
    delaySamples = maxDelaySamples - 1;
}

void TempoDelay::setSampleRate(float sr) {
  if (sr <= 0.0f) sr = 44100.0f;
  sampleRate = sr;
  maxDelaySamples = static_cast<int>(sampleRate * kMaxDelaySeconds);
  if (maxDelaySamples < 1)
    maxDelaySamples = 1;
  
  // Resize only if we are initialized (buffer not empty)
  // or if we are explicitly re-configuring
  if (!buffer.empty()) {
    buffer.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
  }
  silentRun_ = 0;
  if (delaySamples >= maxDelaySamples)
    delaySamples = maxDelaySamples - 1;
  if (delaySamples < 1)
    delaySamples = 1;
}

void TempoDelay::setBpm(float bpm) {
  if (bpm < 40.0f)
    bpm = 40.0f;
  float secondsPerBeat = 60.0f / bpm;
  float delaySeconds = secondsPerBeat * beats;
  int samples = static_cast<int>(delaySeconds * sampleRate);
  if (samples < 1)
    samples = 1;
  if (samples >= maxDelaySamples)
    samples = maxDelaySamples - 1;
  delaySamples = samples;
}

void TempoDelay::setBeats(float b) {
  if (b < 0.125f)
    b = 0.125f;
  beats = b;
}

void TempoDelay::setMix(float m) {
  if (m < 0.0f)
    m = 0.0f;
  if (m > 1.0f)
    m = 1.0f;
  mix = m;
}

void TempoDelay::setFeedback(float fb) {
  if (fb < 0.0f)
    fb = 0.0f;
  if (fb > 0.95f)
    fb = 0.95f;
  feedback = fb;
}

void TempoDelay::setEnabled(bool on) { enabled = on; }

bool TempoDelay::isEnabled() const { return enabled; }

float TempoDelay::process(float input) {
  if (!enabled || buffer.empty()) {
    return input;
  }
  // Silent and already rung out: every slot holds 0, so the full path below
  // would read 0, write 0 and return input + 0. Same bits, no work.
  if (input == 0.0f && silentRun_ >= maxDelaySamples) {
    if (++writeIndex >= maxDelaySamples) writeIndex = 0;
    return input + 0.0f;
  }

  int readIndex = writeIndex - delaySamples;
  if (readIndex < 0)
    readIndex += maxDelaySamples;

  float delayed = buffer[readIndex];
  // Soft limit feedback sum to prevent accumulation/runaway
  float fbSum = input + delayed * feedback;
  fbSum = fbSum / (1.0f + fabsf(fbSum) * 0.8f);  // gentle limiting
  buffer[writeIndex] = fbSum;
  if (input == 0.0f && delayed == 0.0f && fbSum == 0.0f) {
    if (silentRun_ < maxDelaySamples) ++silentRun_;
  } else {
    silentRun_ = 0;
  }

  writeIndex++;
  if (writeIndex >= maxDelaySamples)
    writeIndex = 0;

  return input + delayed * mix;
}

MiniAcid::MiniAcid(float sampleRate, SceneStorage* sceneStorage)
  : drums(std::make_unique<TR808DrumSynthVoice>(sampleRate)),
    sampleRateValue(sampleRate),
    drumEngineName_("808"),
    sceneStorage_(sceneStorage),
#if GROOVEPUTER_ENABLE_SAMPLER
    samplerTrack(std::make_unique<DrumSamplerTrack>()),
#endif
#if GROOVEPUTER_ENABLE_TAPE
    tapeFX(std::make_unique<TapeFX>()),
    tapeLooper(std::make_unique<TapeLooper>()),
#endif
    playing(false),
    mute303(false),
    mute303_2(false),
    muteKick(false),
    muteSnare(false),
    muteHat(false),
    muteOpenHat(false),
    muteMidTom(false),
    muteHighTom(false),
    muteRim(false),
    muteClap(false),
    delay303Enabled(false),
    delay3032Enabled(false),
    distortion303Enabled(false),
    distortion3032Enabled(false),
    currentTimingOffset_(0),
    bpmValue(100.0f),
    projectBpmValue(100.0f),
    currentStepIndex(-1),
    tickPhaseAccum_(0),
    tickPhaseInc_(0),
    currentTick_(0),
    samplesPerStep_(10000.0f),
    songMode_(false),
    drumCycleIndex_(0),
    songPlayheadPosition_(0),
    songPlaybackSlot_(0),
    liveMixMode_(false),
    patternModeDrumPatternIndex_(0),
    patternModeDrumBankIndex_(0),
    patternModeSynthPatternIndex_{0, 0},
    patternModeSynthBankIndex_{0, 0},
    delay303(sampleRate),
    delay3032(sampleRate),
    distortion303(),
    distortion3032() {
  if (sampleRateValue <= 0.0f) sampleRateValue = 44100.0f;

  // One bounded reservation, at construction, for the session-only NEXT and
  // source-anchor history. It never occurs on the audio path.
  (void)initPendingMaterial();
  
  // Initialize Drum FX
  drumReverb.setSampleRate(sampleRateValue);
  drumTransientShaper.setSampleRate(sampleRateValue);
  
  // NEW: Configure voice processing chain
  // HPF @ 150Hz is built-in to compressor
  voiceCompressor_.setThreshold(0.3f);      // -10dB
  voiceCompressor_.setRatio(4.0f);          // 4:1 compression
  voiceCompressor_.setMakeupGain(2.8f);     // +9dB boost
  voiceCompressor_.setPresenceBoost(0.5f);  // +3dB @ 2kHz

  // Initialize synth engines (default to TB303 for both)
  dxVoice_.reset(new (std::nothrow) TB303Voice(sampleRate));
  synthVoices_[0] = std::make_unique<SwappableSynthVoice>(sampleRate, SynthEngineType::TB303);
  synthEngineNames_[0] = "TB303";
  synthVoices_[1] = std::make_unique<SwappableSynthVoice>(sampleRate, SynthEngineType::TB303);
  synthEngineNames_[1] = "TB303";
}

void MiniAcid::preallocateConstrainedDelayBuffers() {
  // Cardputer ADV has no PSRAM. Reserve both equal-sized vectors before SD and
  // SMF task allocations split the remaining internal heap into small blocks.
  delay303.init(0.1f);
  delay3032.init(0.1f);
}


void MiniAcid::init() {
  bool hasPsram = false;
#if defined(ESP32) || defined(ESP_PLATFORM)
  // Check for ACTUAL usable PSRAM, not just if it was detected
  // psramFound() can return true even if init failed
  size_t freePsram = ESP.getFreePsram();
  hasPsram = (freePsram > 512 * 1024); // Require at least 512KB usable
  LOG_PLATFORM_DEBUG("  - MiniAcid::init: freePsram=%u, hasPsram=%d", (unsigned)freePsram, hasPsram);
#endif

  if (hasPsram) {
    LOG_PRINTLN("  - MiniAcid::init: PSRAM mode (high performance)");
    // PSRAM: High-performance mode (44.1kHz = ~176KB per second float)
#if GROOVEPUTER_ENABLE_TAPE
    if (tapeLooper) tapeLooper->init(8);           // 8s looper (~1.4MB)
#endif
#if GROOVEPUTER_ENABLE_SAMPLER
    if (sampleStore) sampleStore->setPoolSize(2 * 1024 * 1024); // 2MB pool
#endif
    delay303.init(1.0f);
    delay3032.init(1.0f);
  } else {
    LOG_PRINTLN("  - MiniAcid::init: DRAM-only mode (constrained)");
    // DRAM: Constrained mode (44.1kHz is expensive!)
    // Keep a practical looper length so REC/PLAY is musically usable without PSRAM.
    // 1.0s mono int16 looper ~= 88KB.
#if GROOVEPUTER_ENABLE_TAPE
    if (tapeLooper) tapeLooper->init(0.5f);
#endif
#if GROOVEPUTER_ENABLE_SAMPLER
    if (sampleStore) sampleStore->setPoolSize(32 * 1024); // 32KB sampler pool
#endif
    delay303.init(0.1f);
    delay3032.init(0.1f);
    
    // TAPE FX DISABLED BY DEFAULT IN DRAM MODE
#if GROOVEPUTER_ENABLE_TAPE
    if (tapeFX) tapeFX->setEnabled(false);
#endif
    
    LOG_PRINTLN("  - MiniAcid::init: DRAM MODE ACTIVE (Reduced buffers)");
  }

  LOG_PRINTLN("  - MiniAcid::init: Memory strategy applied");

  // Replaces existing default params initialization
  // Allow extra headroom for quiet built-in speakers; final stage is soft-limited.
  params[static_cast<int>(MiniAcidParamId::MainVolume)] = Parameter("vol", "", 0.0f, 1.8f, 0.6f, 1.0f / 64);
  params[static_cast<int>(MiniAcidParamId::VoicePitch)] = Parameter("v_pch", "Hz", 60.0f, 400.0f, 150.0f, 1.0f); // Was 120
  params[static_cast<int>(MiniAcidParamId::VoiceSpeed)] = Parameter("v_spd", "x", 0.5f, 2.0f, 1.2f, 0.1f);   // Was 1.0
  params[static_cast<int>(MiniAcidParamId::VoiceRobotness)] = Parameter("v_rob", "%", 0.0f, 1.0f, 0.7f, 0.05f); // Was 0.8
  params[static_cast<int>(MiniAcidParamId::VoiceVolume)] = Parameter("v_vol", "%", 0.0f, 1.0f, 0.8f, 0.05f); // Was 1.0
  setMasterOutputHighCutHz(kMasterHighCutHz);
  


  if (sceneStorage_) {
    LOG_PRINTLN("  - MiniAcid::init: Initializing scene storage...");
    sceneStorage_->initializeStorage();
    
    // Initialize voice cache (SD card)
    if (voiceCache_.init()) {
        LOG_PRINTLN("  - MiniAcid::init: Voice cache initialized");
    }
    
    LOG_PRINTLN("  - MiniAcid::init: Loading scene from storage...");
    loadSceneFromStorage();
  }
  
  // Initialize FX buffers (deferred allocation) - done in if/else above now
  // delay303.init();
  // delay3032.init();

  // Ensure drums are allocated before reset
  if (!drums) {
    LOG_PRINTLN("  - MiniAcid::init: Allocating default drum engine (909)...");
    setDrumEngine("909"); 
  }

  playing = false; // Safety
  LOG_PRINTLN("  - MiniAcid::init: reset()...");
  reset();
  AudioDiagnostics::instance().enable(false);
  LOG_PRINTLN("  - MiniAcid::init: applySceneStateFromManager()...");
  applySceneStateFromManager();
  // P2 startup publication is a playback precondition. Playback is still
  // stopped here: publish a complete resident bank and only then mirror
  // the actual paging identity into MiniAcid runtime selection.
  const int residentPage = PatternPagingService::activePageIndex();
  if (rebuildPatternRuntimeEventBank() &&
      patternRuntimeBank_.pageIdentity() == residentPage) {
    setCurrentPage(static_cast<int8_t>(residentPage));
  } else {
    patternRuntimeBank_.invalidatePageIdentity();
    LOG_PRINTLN("  - MiniAcid::init: Pattern runtime bank publication failed");
  }
  LOG_PRINTLN("  - MiniAcid::init: Done");
}

void MiniAcid::reset() {
  projectGroupMute_ = {};
  auditionMutes_ = {};
  clearTrackPulses_();
  endLiveWindow();
  matrixPhase_ = 0;
  acceptedMelodyAuditionVoice_.store(-1, std::memory_order_release);
  GroovePuterRhythm::QuantizedGenerationDetail::cancelPendingGenerationActivation(*this);
  LOG_PRINTLN("    - MiniAcid::reset: Start");
  if (synthVoices_[0]) synthVoices_[0]->reset();
  if (synthVoices_[1]) synthVoices_[1]->reset();
  liveNotes_[0] = -1;
  liveNotes_[1] = -1;
  lastLiveHz_[0] = lastLiveHz_[1] = 0;
  publishPatternAllNotesOff_();
  ++liveInputEpoch_;
  LOG_PRINTLN("    - MiniAcid::reset: voices reset");
  
  // Make the second voice have different params (intentional base offset)
  // TB303 Param mapping: 0=Cutoff, 1=Res, 2=Env, 3=Decay
  if (TB303Voice* v303 = tb303Voice(1)) {
      v303->adjustParameter(TB303ParamId::Cutoff, -3);
      v303->adjustParameter(TB303ParamId::Resonance, -3);
      v303->adjustParameter(TB303ParamId::EnvAmount, -1);
  }
  
  if (drums) {
    LOG_PRINTLN("    - MiniAcid::reset: resetting drums...");
    drums->reset();
  } else {
    LOG_PRINTLN("    - MiniAcid::reset: ERROR: drums is NULL!");
  }
  playing = false;
  liveControlMask_ = kNoLiveControlMask;
  mute303 = false;
  mute303_2 = false;
  muteKick = false;
  muteSnare = false;
  muteHat = false;
  muteOpenHat = false;
  muteMidTom = false;
  muteHighTom = false;
  muteRim = false;
  muteClap = false;
  delay303Enabled = false; // Forced OFF for performance
  delay3032Enabled = false;
  distortion303Enabled = false;
  distortion3032Enabled = false;
  bpmValue = 100.0f;
  projectBpmValue = 100.0f;
  currentStepIndex = -1;
  tickPhaseAccum_ = 0;
  currentTick_ = 0;
  songBarIndex_ = -1;
  currentTimingOffset_ = 0;
  updateTickIncrement();
  masterOutputLpState_ = 0.0f;
  
  delay303.reset();
  delay303.setBeats(0.5f); // eighth note
  delay303.setMix(0.25f);
  delay303.setFeedback(0.35f);
  delay303.setEnabled(delay303Enabled);
  delay303.setBpm(bpmValue);
  
  delay3032.reset();
  delay3032.setBeats(0.5f);
  delay3032.setMix(0.22f);
  delay3032.setFeedback(0.32f);
  delay3032.setEnabled(delay3032Enabled);
  delay3032.setBpm(bpmValue);
  
  vocalMixer_.setDuckAmount(0.0f);
  voiceCompressor_.reset();
  vocalSynth_.reset();
  
  drumCompressor.reset();
  drumTransientShaper.reset();
  drumReverb.reset();
  
  updateDrumCompression(0.0f);
  updateDrumTransientAttack(0.0f);
  updateDrumTransientSustain(0.0f);
  updateDrumReverbMix(0.0f);
  updateDrumReverbDecay(0.5f);
  
  distortion303.setEnabled(distortion303Enabled);
  distortion3032.setEnabled(distortion3032Enabled);
  
#if GROOVEPUTER_ENABLE_WAVEFORM
  waveformBuffers_[0].count = waveformBuffers_[1].count = 0;
  waveReadIndex_ = 0;
  waveState_.store(WaveState::Idle, std::memory_order_relaxed);
#endif

  
  songMode_ = false;
  songPlayheadPosition_ = 0;
  songPlaybackSlot_ = sceneManager_.activeSongSlot();
  liveMixMode_ = false;
  patternModeDrumPatternIndex_ = 0;
  patternModeSynthPatternIndex_[0] = 0;
  patternModeSynthPatternIndex_[1] = 0;
  
  // Reset Retrig States
  retrigA_ = {};
  retrigB_ = {};
  patternPlaybackState_[0] = {};
  patternPlaybackState_[1] = {};
  chordInternalNote_[0] = -1;
  chordInternalNote_[1] = -1;
  patternRetrigEvent_[0] = {};
  patternRetrigEvent_[1] = {};
  for(int i=0; i<NUM_DRUM_VOICES; ++i) retrigDrums_[i] = {};

  LOG_PRINTLN("    - MiniAcid::reset: Done");
}

void MiniAcid::start() {
  if (answer_) {
    answer_->temporary = false;  // another owner has restarted the transport
    answer_->invalid.store(true);
  }
  dxPattern_.store(0, std::memory_order_relaxed);
  clearTrackPulses_();
  cancelLiveLaunch();
  matrixPhase_ = 0;
  if (draftMask_) draftBar_ = __builtin_ctz(draftMask_);
  LOG_PRINTLN("[DSP] START command received");
  // PatternPlayer takes exclusive ownership of the monophonic voices.
  allLiveNotesOff();
  publishPatternAllNotesOff_();
  playing = true;
  currentStepIndex = -1;
  // Force immediate first step trigger.
  tickPhaseAccum_ = 0x100000000ULL; // Trigger advance on first sample
  currentTick_ = 383; // Set to end of bar so first modulo triggers step 0
  // The first audible tick is 384. Use the same origin as transportElapsedTicks()
  // so a multi-bar Melody opens on bar one, including a bar just edited with D.
  if (!songMode_) {
    for (auto& origin : melodyPhaseOriginTick_) origin = PhraseRuntime::kTicksPerBar;
  }
  currentTimingOffset_ = 0;
  songBarIndex_ = -1;
  if (songMode_) {
    if (!liveMixMode_) {
      songPlaybackSlot_ = sceneManager_.activeSongSlot();
    }
    songPlayheadPosition_ = clampSongPosition(sceneManager_.getSongPosition());
    sceneManager_.setSongPosition(songPlayheadPosition_);
    applySongPositionSelection();
    for (int synth = 0; synth < NUM_303_VOICES; ++synth) {
      songPhaseResetPending_[synth] = true;
      songLoadFailedSlot_[synth] = -1;
    }
  }
}

void MiniAcid::invalidateSongPreparedNext_(int voiceIndex, int row) {
  for (int synth = 0; synth < NUM_303_VOICES; ++synth) {
    if (voiceIndex >= 0 && synth != voiceIndex) continue;
    PendingMaterial& pending = pendingMaterial_[synth];
    if (pending.songRow < 0) continue;
    if (row >= 0 && pending.songRow != row) continue;
    pending.queued = false;
    pending.songRow = -1;
    pending.lifecycleBound = false;
    pending.preparedFor = {};
    pending.acceptedVersion = {};
  }
}

void MiniAcid::dropSongPreparedNext_() {
  // A Song-prepared NEXT was read from canonical while the transport ran. Once
  // it stops, canonical may change (ACCEPT), so the next START prepares again.
  invalidateSongPreparedNext_();
}

bool MiniAcid::userOwnsNext_(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  const PendingMaterial& pending = pendingMaterial_[voiceIndex];
  return pending.queued && pending.songRow < 0 && pending.lifecycleBound;
}

bool MiniAcid::invalidateSessionNextForProjectChange() {
  if (answer_) answer_->invalid.store(true);
  acceptedMelodyAuditionVoice_.store(-1, std::memory_order_release);
  bool invalidatedUser = false;
  for (int synth = 0; synth < NUM_303_VOICES; ++synth) {
    PendingMaterial& pending = pendingMaterial_[synth];
    invalidatedUser =
        invalidatedUser || (pending.queued && pending.songRow < 0) ||
        goQueued_[synth];
    pending.queued = false;
    pending.songRow = -1;
    pending.lifecycleBound = false;
    pending.preparedFor = {};
    pending.acceptedVersion = {};
    goQueued_[synth] = false;
    stepVariation_[synth] = {};
    ++pendingGeneration_[synth];
  }
  return invalidatedUser;
}

void MiniAcid::silenceAwaitingSongVoice_(int voiceIndex) {
  const int idx = clamp303Voice(voiceIndex);
  if (synthVoices_[idx]) synthVoices_[idx]->release();
  publishPatternNoteOff_(idx);
  // Chord voices are not "the" Pattern note: release each one on the wire.
  const auto& held = patternPlaybackState_[idx];
  for (uint8_t v = 0; v < held.voiceCount(); ++v) {
    if ((held.voiceEvent(v).flags & PhraseRuntime::kEventChordVoice) != 0) {
      publishChordNoteOff_(idx, held.voiceEvent(v).note);
    }
  }
  chordInternalNote_[idx] = -1;
  patternPlaybackState_[idx] = {};
  patternRetrigEvent_[idx] = {};
  if (idx == 0) {
    gateCountdownA_ = 0;
    retrigA_ = {};
  } else {
    gateCountdownB_ = 0;
    retrigB_ = {};
  }
}

void MiniAcid::stop() {
  if (answer_) answer_->invalid.store(true);
  dxPattern_.store(0, std::memory_order_relaxed);
  clearTrackPulses_();
  cancelLiveLaunch();
  matrixPhase_ = 0;
  acceptedMelodyAuditionVoice_.store(-1, std::memory_order_release);
  {
    using namespace GroovePuterRhythm::QuantizedGenerationDetail;
    if (g_auditionSession.load(std::memory_order_acquire) != 0 &&
        g_auditionContext.owner == this) {
      // Invalidate immediately. The control owner releases the slots under
      // AudioGuard; STOP itself is also used by paths without that guarantee.
      g_auditionInvalid.store(true, std::memory_order_release);
    }
  }
  // STOP resets the transport to the start, but the user's pair selection is
  // a playback mode and must survive the next START and screen changes.
  for (auto& pair : pairPlay_) {
    if (!pair.active) continue;
    pair.phase = 0;
    pair.armed = false;
    pair.skipFlip = true;
  }
  const uint8_t patternAuthorityAtEntry =
      patternOwnedMask_.load(std::memory_order_acquire);
  // Phrase D2 has already committed persistent Song/Pattern truth. STOP must
  // settle that exact pending destination immediately instead of discarding the
  // activation and leaving the next START on the old runtime row. Ordinary C
  // generation keeps its existing cancel+runtime-settlement behavior.
  const bool songSettled =
      GroovePuterRhythm::LiveSongArrangementDetail::
          settlePendingSongArrangementOnStop(*this);
  const bool phraseSettled = !songSettled &&
      GroovePuterRhythm::PhraseLiveArrangementDetail::
          settlePendingPhraseArrangementOnStop(*this);
  if (!songSettled && !phraseSettled &&
      GroovePuterRhythm::QuantizedGenerationDetail::
          cancelPendingGenerationActivation(*this)) {
    GroovePuterRhythm::QuantizedGenerationDetail::
        synchronizeCommittedGenerationRuntime(*this);
  }
  LOG_PRINTLN("[DSP] STOP command received");
  hardBarrierPatternPlayback_();
  const bool wasPlaying = playing;
  playing = false;
  currentStepIndex = -1;
  tickPhaseAccum_ = 0;
  currentTick_ = 0;
  songBarIndex_ = -1;
  gateCountdownA_ = 0;
  gateCountdownB_ = 0;
  retrigA_ = {};
  retrigB_ = {};
  for (int i = 0; i < NUM_DRUM_VOICES; ++i) retrigDrums_[i] = {};
  cleanupLiveNotesForTransportBarrier_(patternAuthorityAtEntry);
  liveDrumFrames_ = 0;
  drums->reset();
  dropSongPreparedNext_();
  if (songMode_) {
    sceneManager_.setSongPosition(clampSongPosition(songPlayheadPosition_));
  }
  if (sounds_) { followSound(0); followSound(1); }
  if (wasPlaying) transportStopCount_.fetch_add(1, std::memory_order_release);
}

void MiniAcid::pauseTransport() {
  cancelLiveLaunch();
  if (!playing) return;
  const uint8_t patternAuthorityAtEntry =
      patternOwnedMask_.load(std::memory_order_acquire);
  LOG_PRINTLN("[DSP] PAUSE command received");
  clearTrackPulses_();
  hardBarrierPatternPlayback_();
  playing = false;
  currentStepIndex = -1;
  gateCountdownA_ = 0;
  gateCountdownB_ = 0;
  retrigA_ = {};
  retrigB_ = {};
  for (int i = 0; i < NUM_DRUM_VOICES; ++i) retrigDrums_[i] = {};
  cleanupLiveNotesForTransportBarrier_(patternAuthorityAtEntry);
  liveDrumFrames_ = 0;
  drums->reset();
  dropSongPreparedNext_();
  if (songMode_) {
    sceneManager_.setSongPosition(clampSongPosition(songPlayheadPosition_));
  }
  transportStopCount_.fetch_add(1, std::memory_order_release);
}

double MiniAcid::advanceStartPhase(double steps) {
  // Only the state start() just left: tick 383 armed to roll over to the
  // downbeat on the first sample. Anything else would skip real events.
  if (!playing || currentTick_ != 383 || tickPhaseAccum_ != 0x100000000ULL) {
    return 0.0;
  }
  if (!(steps > 0.0)) return 0.0;
  if (steps > 4.0) steps = 4.0;
  const double ticks = steps * 24.0;
  tickPhaseAccum_ += static_cast<uint64_t>(ticks * 4294967296.0);
  return steps;
}

void MiniAcid::continueTransport() {
  if (playing) return;
  LOG_PRINTLN("[DSP] CONTINUE command received");
  allLiveNotesOff();
  publishPatternAllNotesOff_();
  // Continue from a never-started engine behaves like MIDI Continue at song
  // position zero: step zero must still fire on the first rendered sample.
  if (currentTick_ == 0 && tickPhaseAccum_ == 0) {
    currentTick_ = 383;
    tickPhaseAccum_ = 0x100000000ULL;
    if (!songMode_) {
      for (auto& origin : melodyPhaseOriginTick_) origin = PhraseRuntime::kTicksPerBar;
    }
  }
  playing = true;
}

void MiniAcid::liveNoteOn(int synthIndex, uint8_t midiNote, uint8_t velocity,
                          bool overlap, bool manual) {
  const int idx = clamp303Voice(synthIndex);
  const int note = internalVoiceNote(midiNote);
  if (!synthVoices_[idx]) return;
  if (velocity < 1) velocity = 1;
  if (velocity > 127) velocity = 127;

  const float destination = noteToFreq(note);
  auto* tb = manual ? tb303Voice(idx) : nullptr;
  const auto& glide = sceneManager_.currentScene().tbGlide[idx];
  const bool fingered = overlap || liveNotes_[idx] >= 0;
  const bool enabled = glide.mode == LiveGlide::Mode::Full ||
      (glide.mode == LiveGlide::Mode::Fingered && fingered);
  // A second legato attack during a long sweep continues from the audible
  // pitch. After key-up FULL uses the previous played note, even after silence.
  const float origin = tb && fingered && lastLiveHz_[idx] > 0
      ? tb->playingFrequency() : lastLiveHz_[idx];
  synthVoices_[idx]->startNote(destination, false, false, velocity);
  if (tb && enabled && origin > 0) tb->glideFrom(origin,glide.ms);
  lastLiveHz_[idx] = tb ? destination : 0;
  // A played note (built-in or external keyboard) pulses the LED like a sequenced one.
  LedManager::instance().onVoiceTriggered(idx == 0 ? VoiceId::SynthA : VoiceId::SynthB,
                                          sceneManager_.currentScene().led);
  liveNotes_[idx] = static_cast<int16_t>(midiNote);
  if (idx == 0) gateCountdownA_ = 0;
  else gateCountdownB_ = 0;
}

void MiniAcid::pulseLedForDrumLane(uint8_t lane) {
  static constexpr VoiceId kLaneVoice[8] = {
      VoiceId::DrumKick, VoiceId::DrumSnare, VoiceId::DrumHatC, VoiceId::DrumHatO,
      VoiceId::DrumTomM, VoiceId::DrumTomH, VoiceId::DrumRim, VoiceId::DrumClap};
  if (lane >= 8) return;
  LedManager::instance().onVoiceTriggered(kLaneVoice[lane], sceneManager_.currentScene().led);
}

void MiniAcid::liveNoteOff(int synthIndex, uint8_t midiNote) {
  const int idx = clamp303Voice(synthIndex);
  if (liveNotes_[idx] != static_cast<int16_t>(midiNote)) return;
  if (synthVoices_[idx]) synthVoices_[idx]->release();
  liveNotes_[idx] = -1;
}

void MiniAcid::allLiveNotesOff() {
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    if (synthVoices_[idx]) synthVoices_[idx]->release();
    liveNotes_[idx] = -1;
    clearLiveGlide(idx);
  }
  gateCountdownA_ = 0;
  gateCountdownB_ = 0;
}

void MiniAcid::suspendLiveNoteProjection(int synthIndex) {
  clearLiveGlide(synthIndex);
  liveNotes_[clamp303Voice(synthIndex)] = -1;
}

bool MiniAcid::patternOwnsInternalSynth(int synthIndex) const {
  const int idx = clamp303Voice(synthIndex);
  const uint8_t mask = static_cast<uint8_t>(1u << idx);
  return (patternOwnedMask_.load(std::memory_order_acquire) & mask) != 0u;
}

void MiniAcid::setPatternEventQueue(MusicalEventQueue* queue) {
  barrierDx_();
  patternEventQueue_ = queue;
  patternMidiNotes_[0] = -1;
  patternMidiNotes_[1] = -1;
}

bool MiniAcid::publishPatternNoteOn_(int synthIdx,
                                     uint8_t note,
                                     uint8_t velocity,
                                     bool accent,
                                     bool slide) {
  const int idx = clamp303Voice(synthIdx);
  patternOwnedMask_.fetch_or(
      static_cast<uint8_t>(1u << idx), std::memory_order_release);
  if (!patternEventQueue_) return false;
  // MIDI has no accent message; receivers (SEQTRAK included) read accent as a
  // louder note. The internal voice gets the accent flag via startNote().
  const int wireVelocity = static_cast<int>(velocity) +
      (accent ? kPatternMidiAccentVelocityBoost : 0);
  velocity = static_cast<uint8_t>(std::clamp(wireVelocity, 1, 127));
  const MusicalEventTarget target = idx == 0
      ? MusicalEventTarget::SynthA
      : MusicalEventTarget::SynthB;
  const MusicalEvent event{
      MusicalEventType::NoteOn,
      MusicalEventSource::PatternPlayer,
      target,
      0,
      note,
      velocity,
      slide ? kMusicalEventSlide : uint8_t{0},
  };
  if (patternEventQueue_->tryPush(event)) {
    patternMidiNotes_[idx] = static_cast<int16_t>(note);
    return true;
  }
  return false;
}

void MiniAcid::publishPatternNoteOff_(int synthIdx, uint8_t velocity) {
  const int idx = clamp303Voice(synthIdx);
  const uint8_t clearMask =
      static_cast<uint8_t>(~static_cast<uint8_t>(1u << idx));
  patternOwnedMask_.fetch_and(clearMask, std::memory_order_release);
  const int16_t note = patternMidiNotes_[idx];
  if (note < 0) return;
  if (patternEventQueue_) {
    const MusicalEventTarget target = idx == 0
        ? MusicalEventTarget::SynthA
        : MusicalEventTarget::SynthB;
    patternEventQueue_->tryPush(MusicalEvent{
        MusicalEventType::NoteOff,
        MusicalEventSource::PatternPlayer,
        target,
        0,
        static_cast<uint8_t>(note),
        velocity,
    });
  }
  // A failed critical enqueue records a target-scoped panic in the queue.
  patternMidiNotes_[idx] = -1;
}

void MiniAcid::publishPatternAllNotesOff_() {
  barrierDx_();
  patternOwnedMask_.store(0u, std::memory_order_release);
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    if (patternEventQueue_) {
      patternEventQueue_->tryPush(MusicalEvent{
          MusicalEventType::AllNotesOff,
          MusicalEventSource::PatternPlayer,
          idx == 0 ? MusicalEventTarget::SynthA : MusicalEventTarget::SynthB,
          0,
          0,
          0,
      });
    }
    patternMidiNotes_[idx] = -1;
  }
}

int MiniAcid::liveNote(int synthIndex) const {
  return liveNotes_[clamp303Voice(synthIndex)];
}

void MiniAcid::setBpm(float bpm) {
  projectBpmValue = bpm;
  if (projectBpmValue < 10.0f)
    projectBpmValue = 10.0f;
  if (projectBpmValue > 250.0f)
    projectBpmValue = 250.0f;
  bpmValue = projectBpmValue;
  updateTickIncrement();
  delay303.setBpm(bpmValue);
  delay3032.setBpm(bpmValue);
}

bool MiniAcid::setPerformanceMacroState(
    const GroovePuterPerformance::Macros::State& state) {
  if (!state.valid()) return false;
  const uint32_t packed = GroovePuterPerformance::Macros::packState(state);
  performanceMacroStatePacked_.store(packed, std::memory_order_release);
  // The MIDI side reads the same state for CC LINK.
  GroovePuterPerformance::MacroCc::gPublishedMacroState.store(packed, std::memory_order_release);
  return true;
}

GroovePuterPerformance::Macros::State MiniAcid::performanceMacroState() const {
  return GroovePuterPerformance::Macros::unpackState(
      performanceMacroStatePacked_.load(std::memory_order_acquire));
}

void MiniAcid::setExternalClockBpm(float bpm) {
  bpmValue = bpm;
  if (bpmValue < 5.0f) bpmValue = 5.0f;
  if (bpmValue > 300.0f) bpmValue = 300.0f;
  updateTickIncrement();
  delay303.setBpm(bpmValue);
  delay3032.setBpm(bpmValue);
}

void MiniAcid::restoreProjectBpm() {
  bpmValue = projectBpmValue;
  updateTickIncrement();
  delay303.setBpm(bpmValue);
  delay3032.setBpm(bpmValue);
}

void MiniAcid::setMasterOutputHighCutHz(float hz) {
  float nyquist = sampleRateValue * 0.5f - 200.0f;
  if (nyquist < 4000.0f) nyquist = 4000.0f;
  if (hz < 4000.0f) hz = 4000.0f;
  if (hz > nyquist) hz = nyquist;
  masterOutputHighCutHz_ = hz;
  const float omega = 2.0f * 3.14159265f * masterOutputHighCutHz_ / sampleRateValue;
  masterOutputLpAlpha_ = 1.0f - expf(-omega);
  if (masterOutputLpAlpha_ < 0.0f) masterOutputLpAlpha_ = 0.0f;
  if (masterOutputLpAlpha_ > 1.0f) masterOutputLpAlpha_ = 1.0f;
}

float MiniAcid::bpm() const { return bpmValue; }
float MiniAcid::sampleRate() const { return sampleRateValue; }

bool MiniAcid::isPlaying() const { return playing; }

int MiniAcid::currentStep() const { 
    if (!playing) return 0;
    return (currentTick_ % 384) / 24; 
}

float MiniAcid::getStepProgress() const {
    if (!playing) return 0.0f;
    uint32_t barTick = currentTick_ % 384;
    uint32_t tickInStep = barTick % 24;
    // Account for fractional phase for sub-tick visual smoothness
    double frac = (double)(tickPhaseAccum_ & 0xFFFFFFFF) / 4294967296.0;
    return (float)(tickInStep + frac) / 24.0f;
}

float MiniAcid::transportPhaseSteps() const {
    const uint32_t barTick = currentTick_ % 384;
    const double fractionalTick =
        static_cast<double>(tickPhaseAccum_ & 0xFFFFFFFFULL) /
        4294967296.0;
    return static_cast<float>(
        (static_cast<double>(barTick) + fractionalTick) / 24.0);
}

int MiniAcid::cycleBarCount() const {
  int bars = sceneManager_.currentScene().feel.patternBars;
  if (bars != 1 && bars != 2 && bars != 4 && bars != 8) bars = 1;
  return bars;
}

int MiniAcid::cycleBarIndex() const {
  int bars = cycleBarCount();
  int bar = songBarIndex_;
  if (bar < 0) bar = 0;
  if (bar >= bars) bar = bars - 1;
  return bar;
}

int16_t MiniAcid::currentDrumPatternIndex() const {
  return sceneManager_.getCurrentDrumPatternIndex();
}

int16_t MiniAcid::current303PatternIndex(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  return sceneManager_.getCurrentSynthPatternIndex(idx);
}

int16_t MiniAcid::currentDrumBankIndex() const {
  return sceneManager_.getCurrentBankIndex(0);
}

int16_t MiniAcid::current303BankIndex(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  return sceneManager_.getCurrentBankIndex(idx + 1);
}

bool MiniAcid::is303Muted(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  return idx == 0 ? mute303 : mute303_2;
}
bool MiniAcid::isKickMuted() const { return muteKick; }
bool MiniAcid::isSnareMuted() const { return muteSnare; }
bool MiniAcid::isHatMuted() const { return muteHat; }
bool MiniAcid::isOpenHatMuted() const { return muteOpenHat; }
bool MiniAcid::isMidTomMuted() const { return muteMidTom; }
bool MiniAcid::isHighTomMuted() const { return muteHighTom; }
bool MiniAcid::isRimMuted() const { return muteRim; }
bool MiniAcid::isClapMuted() const { return muteClap; }
bool MiniAcid::is303DelayEnabled(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  return idx == 0 ? delay303Enabled : delay3032Enabled;
}
bool MiniAcid::is303DistortionEnabled(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  return idx == 0 ? distortion303Enabled : distortion3032Enabled;
}
const Parameter& MiniAcid::parameter303(TB303ParamId id, int voiceIndex) const {
  static Parameter dummyParam("dummy", "", 0, 1, 0);
  const TB303Voice* v303 = tb303Voice(voiceIndex);
  if (v303) return v303->parameter(id);
  return dummyParam;
}
const SynthPattern& MiniAcid::synthPatternForDisplay(int voiceIndex) const {
  const int idx = clamp303Voice(voiceIndex);
  // Persistent generation can be new while the old snapshot remains audible
  // until BAR_START. Display the snapshot used by playback during that wait.
  if (const auto* pending =
          GroovePuterRhythm::QuantizedGenerationDetail::pendingAudibleSynthPattern(
              *this, idx)) {
    return *pending;
  }
  if (const auto* working = currentWorking303Pattern(idx)) return *working;
  // Includes the empty Pattern for an unassigned Song row.
  return activeSynthPattern(idx);
}

const int8_t* MiniAcid::pattern303Steps(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  refreshSynthCaches(idx);
  return synthNotesCache_[idx];
}
const bool* MiniAcid::pattern303AccentSteps(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  refreshSynthCaches(idx);
  return synthAccentCache_[idx];
}
const bool* MiniAcid::pattern303SlideSteps(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  refreshSynthCaches(idx);
  return synthSlideCache_[idx];
}
const bool* MiniAcid::patternKickSteps() const {
  refreshDrumCache(kDrumKickVoice);
  return drumHitCache_[kDrumKickVoice];
}
const bool* MiniAcid::patternSnareSteps() const {
  refreshDrumCache(kDrumSnareVoice);
  return drumHitCache_[kDrumSnareVoice];
}
const bool* MiniAcid::patternHatSteps() const {
  refreshDrumCache(kDrumHatVoice);
  return drumHitCache_[kDrumHatVoice];
}
const bool* MiniAcid::patternOpenHatSteps() const {
  refreshDrumCache(kDrumOpenHatVoice);
  return drumHitCache_[kDrumOpenHatVoice];
}
const bool* MiniAcid::patternMidTomSteps() const {
  refreshDrumCache(kDrumMidTomVoice);
  return drumHitCache_[kDrumMidTomVoice];
}
const bool* MiniAcid::patternHighTomSteps() const {
  refreshDrumCache(kDrumHighTomVoice);
  return drumHitCache_[kDrumHighTomVoice];
}
const bool* MiniAcid::patternRimSteps() const {
  refreshDrumCache(kDrumRimVoice);
  return drumHitCache_[kDrumRimVoice];
}
const bool* MiniAcid::patternClapSteps() const {
  refreshDrumCache(kDrumClapVoice);
  return drumHitCache_[kDrumClapVoice];
}
const bool* MiniAcid::patternKickAccentSteps() const {
  refreshDrumCache(kDrumKickVoice);
  return drumAccentCache_[kDrumKickVoice];
}
const bool* MiniAcid::patternSnareAccentSteps() const {
  refreshDrumCache(kDrumSnareVoice);
  return drumAccentCache_[kDrumSnareVoice];
}
const bool* MiniAcid::patternHatAccentSteps() const {
  refreshDrumCache(kDrumHatVoice);
  return drumAccentCache_[kDrumHatVoice];
}
const bool* MiniAcid::patternOpenHatAccentSteps() const {
  refreshDrumCache(kDrumOpenHatVoice);
  return drumAccentCache_[kDrumOpenHatVoice];
}
const bool* MiniAcid::patternMidTomAccentSteps() const {
  refreshDrumCache(kDrumMidTomVoice);
  return drumAccentCache_[kDrumMidTomVoice];
}
const bool* MiniAcid::patternHighTomAccentSteps() const {
  refreshDrumCache(kDrumHighTomVoice);
  return drumAccentCache_[kDrumHighTomVoice];
}
const bool* MiniAcid::patternRimAccentSteps() const {
  refreshDrumCache(kDrumRimVoice);
  return drumAccentCache_[kDrumRimVoice];
}
const bool* MiniAcid::patternClapAccentSteps() const {
  refreshDrumCache(kDrumClapVoice);
  return drumAccentCache_[kDrumClapVoice];
}

bool MiniAcid::songModeEnabled() const { return songMode_; }

uint32_t MiniAcid::beginRhythmAudition() {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  if (!isPlaying() || isPageLoading()) return 0;
  return beginAuditionSession(rhythmAuditionContext(*this));
}

bool MiniAcid::stageRhythmAudition(uint32_t session, const DrumPatternSet& drums) {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  if (g_auditionContext.owner != this) return false;
  if (!validateAuditionContext(session, rhythmAuditionContext(*this))) return false;
  return stageAuditionCandidate(session, drums, sceneManager_.getCurrentDrumPattern());
}

bool MiniAcid::endRhythmAudition(uint32_t session) {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  if (g_auditionContext.owner != this) return false;
  if (!endAuditionSession(session)) return false;
  // A hardware or MIDI Stop can end HEAR before the browser ticks. Restore
  // here so the first recovery write after Stop sees the original project.
  for (int track = 0; track < kPulseTracks; ++track) {
    const auto bit = 1u << track;
    if (auditionMutes_.touched & bit) setTrackMuted(track, !(auditionMutes_.activeBefore & bit));
  }
  auditionMutes_ = {};
  if (!g_auditionInvalid.load(std::memory_order_acquire) ||
      !g_auditionCleanupPublished.exchange(true, std::memory_order_acq_rel))
    barrierRhythmAuditionDrums_();
  return true;
}

bool MiniAcid::rhythmAuditionSessionValid(uint32_t session) const {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  return session != 0 && g_auditionSession.load(std::memory_order_acquire) == session &&
      g_auditionContext.owner == this && !g_auditionInvalid.load(std::memory_order_acquire);
}

// Control side under AudioGuard: capture the current Scene/Song context safely.
bool MiniAcid::rhythmAuditionContextValid(uint32_t session) const {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  if (session == 0 || g_auditionSession.load(std::memory_order_acquire) != session ||
      g_auditionContext.owner != this) return false;
  if (isPageLoading() || !isPlaying()) {
    g_auditionInvalid.store(true, std::memory_order_release);
    return false;
  }
  return validateAuditionContext(session, rhythmAuditionContext(*this));
}

bool MiniAcid::rhythmAuditionCanStage(uint32_t session) const {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  if (!rhythmAuditionSessionValid(session)) return false;
  bool reserved = false;
  for (const auto& state : g_slotState) {
    const auto value = static_cast<SlotState>(state.load(std::memory_order_acquire));
    if (value == SlotState::AuditionReady) return false;
    if (value == SlotState::AuditionReserved) reserved = true;
  }
  return reserved;
}

bool MiniAcid::rhythmAuditionPending(uint32_t session) const {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  if (!rhythmAuditionSessionValid(session)) return false;
  for (const auto& state : g_slotState)
    if (static_cast<SlotState>(state.load(std::memory_order_acquire)) ==
        SlotState::AuditionReady) return true;
  return false;
}

bool MiniAcid::setRhythmAuditionSolo(uint32_t session, bool solo) {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  if (g_auditionContext.owner != this ||
      !validateAuditionContext(session, rhythmAuditionContext(*this))) return false;
  g_auditionSoloRequested.store(solo, std::memory_order_release);
  return true;
}

bool MiniAcid::rhythmAuditionSolo(uint32_t session) const {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  return session != 0 && g_auditionContext.owner == this &&
      g_auditionSession.load(std::memory_order_acquire) == session &&
      !g_auditionInvalid.load(std::memory_order_acquire) &&
      g_auditionSoloActive.load(std::memory_order_acquire);
}

bool MiniAcid::rhythmAuditionCleanupDue() const {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  return g_auditionSession.load(std::memory_order_acquire) != 0 &&
      g_auditionContext.owner == this &&
      g_auditionInvalid.load(std::memory_order_acquire);
}

void MiniAcid::serviceRhythmAuditionCleanup() {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  if (!rhythmAuditionCleanupDue()) return;
  (void)endRhythmAudition(g_auditionSession.load(std::memory_order_acquire));
}

void MiniAcid::barrierRhythmAuditionDrums_() {
  for (int i = 0; i < NUM_DRUM_VOICES; ++i) retrigDrums_[i] = {};
  if (patternEventQueue_) {
    patternEventQueue_->tryPush(MusicalEvent{
        MusicalEventType::AllNotesOff, MusicalEventSource::PatternPlayer,
        MusicalEventTarget::Drums, 0, 0, 0});
  }
}

const DrumPatternSet* MiniAcid::auditionDrums_() {
  if (draftMask_) {
    const int slot = draftFirst_ + draftBar_;
    return &sceneManager_.currentScene().drumBanks[slot / Bank<SynthPattern>::kPatterns]
        .patterns[slot % Bank<SynthPattern>::kPatterns];
  }
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  const uint32_t session = g_auditionSession.load(std::memory_order_acquire);
  if (!session || g_auditionContext.owner != this) return nullptr;
  if (isPageLoading()) {
    g_auditionInvalid.store(true, std::memory_order_release);
  }
  if (!isPlaying() || !validateAuditionContext(session, rhythmAuditionContext(*this))) {
    if (g_auditionInvalid.load(std::memory_order_acquire) &&
        !g_auditionCleanupPublished.exchange(true, std::memory_order_acq_rel))
      barrierRhythmAuditionDrums_();
    return nullptr;
  }
  return audibleAuditionDrums(session);
}

void MiniAcid::setSongMode(bool enabled) {
  if (enabled == songMode_) return;
  endLiveWindow();
  matrixPhase_ = 0;
  acceptedMelodyAuditionVoice_.store(-1, std::memory_order_release);
  cancelAllPairPlay("song");
  songBarIndex_ = -1;
  hardBarrierPatternPlayback_();
  if (enabled) {
    patternModeDrumPatternIndex_ = sceneManager_.getCurrentDrumPatternIndex();
    patternModeSynthPatternIndex_[0] = sceneManager_.getCurrentSynthPatternIndex(0);
    patternModeSynthPatternIndex_[1] = sceneManager_.getCurrentSynthPatternIndex(1);
    patternModeDrumBankIndex_ = sceneManager_.getCurrentBankIndex(0);
    patternModeSynthBankIndex_[0] = sceneManager_.getCurrentBankIndex(1);
    patternModeSynthBankIndex_[1] = sceneManager_.getCurrentBankIndex(2);
    for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
      songVoiceSlot_[idx] = static_cast<int16_t>(current303GlobalSlot_(idx));
      songVoiceState_[idx] = SongVoiceState::InSync;
    }
    songPlayheadPosition_ = clampSongPosition(sceneManager_.getSongPosition());
    sceneManager_.setSongPosition(songPlayheadPosition_);
    applySongPositionSelection();
  } else {
    sceneManager_.setCurrentDrumPatternIndex(patternModeDrumPatternIndex_);
    sceneManager_.setCurrentBankIndex(0, patternModeDrumBankIndex_);
    dropSongPreparedNext_();
    for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
      melodyPhaseOriginTick_[idx] = currentTick_ == 0 ? 0 : PhraseRuntime::kTicksPerBar;
      songPhaseResetPending_[idx] = false;
      // A held voice keeps its slot and its unsaved Melody in Pattern mode too.
      if (workingMelodyUnsaved_(idx)) {
        // Working/CURRENT identity is owned by ActiveMaterial, not the Song
        // row read-model. A held user GO result can outlive a seek, so restoring
        // Pattern mode must follow the actual CURRENT slot.
        const int16_t held = static_cast<int16_t>(activeMaterial_[idx].slot);
        songVoiceState_[idx] = SongVoiceState::InSync;
        if (held >= 0) {
          patternModeSynthBankIndex_[idx] = songPatternBank(held);
          patternModeSynthPatternIndex_[idx] = songPatternIndexInBank(held);
          sceneManager_.setCurrentBankIndex(idx + 1, patternModeSynthBankIndex_[idx]);
          sceneManager_.setCurrentSynthPatternIndex(idx, patternModeSynthPatternIndex_[idx]);
        }
        continue;
      }
      songVoiceState_[idx] = SongVoiceState::InSync;
      sceneManager_.setCurrentBankIndex(idx + 1, patternModeSynthBankIndex_[idx]);
      sceneManager_.setCurrentSynthPatternIndex(idx, patternModeSynthPatternIndex_[idx]);
      restoreSlotMaterialAfterSong_(idx);
    }
  }
  songMode_ = enabled;
  sceneManager_.setSongMode(songMode_);
  // Alt+M switches sources immediately, including between two DX steps.
  if (isPlaying()) latchDxPattern_();
  publishedHarmonyGeneration_.fetch_add(1, std::memory_order_acq_rel);
  publishedHarmonySongMode_.store(enabled, std::memory_order_release);
  if (enabled) {
    const int row = clampSongPosition(sceneManager_.getSongPosition());
    const int pattern = sceneManager_.songPatternAtSlot(
        songPlaybackSlot_, row, SongTrack::SynthA);
    publishedHarmonySongRow_.store(static_cast<int16_t>(row), std::memory_order_relaxed);
    publishedHarmonySongSlot_.store(static_cast<int16_t>(songPlaybackSlot_),
                                    std::memory_order_relaxed);
    publishedHarmonyPatternGlobal_.store(static_cast<int16_t>(pattern),
                                        std::memory_order_relaxed);
  } else {
    publishedHarmonySongRow_.store(-1, std::memory_order_relaxed);
    publishedHarmonySongSlot_.store(-1, std::memory_order_relaxed);
    publishedHarmonyPatternGlobal_.store(-1, std::memory_order_relaxed);
  }
  publishedHarmonyGeneration_.fetch_add(1, std::memory_order_release);
}

// Song may have left a voice on a different slot's Melody. Back in Pattern mode
// the voice plays its own slot's accepted material, as after a Q..I move.
void MiniAcid::restoreSlotMaterialAfterSong_(int voiceIndex) {
  const int idx = clamp303Voice(voiceIndex);
  const int globalSlot = current303GlobalSlot_(idx);
  if (workingMaterial_[idx].holdsMelody() && savedMelodySlot_[idx] == globalSlot) {
    return;
  }
  releaseSavedWorkingMelody_(idx);
  publishActiveMaterial(idx, static_cast<uint16_t>(globalSlot < 0 ? 0 : globalSlot),
                        GroovePuterMaterial::MaterialKind::Pattern);
  if (!isMelodySlot(idx, current303BankIndex(idx), display303LocalPatternIndex(idx))) {
    return;
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> melody(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!melody || !loadCurrentSlotMelody(idx, *melody)) return;
  workingMaterial_[idx].storeMelody(*melody);
  publishActiveMaterial(idx, static_cast<uint16_t>(globalSlot),
                        GroovePuterMaterial::MaterialKind::Melody);
  setSequencedSource(idx, SequencedSource::Phrase);
  recordSavedMelody_(idx, globalSlot, *melody);
}

MiniAcid::PairPlayResult MiniAcid::togglePairPlay(int voiceIndex) {
  const int idx = pairIndex(voiceIndex);
  if (pairPlay_[idx].active) {
    cancelPairPlay(idx, "toggle");
    return PairPlayResult::Stopped;
  }
  if (songMode_) {
    LOG_PRINTF("[PAIR] refuse voice=%d reason=song\n", idx);
    return PairPlayResult::SongOn;
  }
  if (idx == kDxPair) {
    const auto& scene = sceneManager_.currentScene();
    const int slot = scene.dx.selected;
    if (slot >= 16 || slot % 8 == 7) return PairPlayResult::NoNextSlot;
    if (scene.dxMelodies.active(slot) || scene.dxMelodies.active(slot + 1))
      return PairPlayResult::NotSteps;
    auto& pair = pairPlay_[idx];
    pair.active = true;
    pair.skipFlip = !playing;
    pair.armed = playing;
    pair.base = slot;
    pair.phase = 0;
    return PairPlayResult::Started;
  }
  const int bank = current303BankIndex(idx);
  const int slot = sceneManager_.getCurrentSynthPatternIndex(idx);
  if (slot < 0 || slot + 1 >= Bank<SynthPattern>::kPatterns) {
    LOG_PRINTF("[PAIR] refuse voice=%d reason=noslot\n", idx);
    return PairPlayResult::NoNextSlot;
  }
  // Refuse by what SOUNDS, not by slot history: a slot that once held a saved
  // Melody keeps that stored kind while the voice plays STEPS.
  if (currentSequencedSource(idx) == SequencedSource::Phrase) {
    LOG_PRINTF("[PAIR] refuse voice=%d reason=melody\n", idx);
    return PairPlayResult::NotSteps;
  }
  if (hasModifiedWorking303Pattern(idx) || hasUnsavedWorkingMelody(idx)) {
    LOG_PRINTF("[PAIR] refuse voice=%d reason=save\n", idx);
    return PairPlayResult::SaveFirst;
  }
  if (goQueued_[idx]) {
    LOG_PRINTF("[PAIR] refuse voice=%d reason=goqueued\n", idx);
    return PairPlayResult::GoQueued;
  }
  // Slot N+1 may have been written by a path that bypasses the event cache
  // (Song cell, phrase generator, slot reuse): publish both slots first.
  for (int offset = 0; offset < 2; ++offset) {
    if (!refreshPatternRuntimeEvents(idx, bank, slot + offset)) {
      LOG_WARN_UI("Pair play refresh failed: voice=%d bank=%d slot=%d",
                  idx, bank, slot + offset);
      LOG_PRINTF("[PAIR] refuse voice=%d reason=refresh\n", idx);
      return PairPlayResult::RefreshFailed;
    }
  }
  pairPlay_[idx].active = true;
  pairPlay_[idx].skipFlip = !playing;
  pairPlay_[idx].armed = playing;
  pairPlay_[idx].base = static_cast<uint8_t>(slot);
  pairPlay_[idx].phase = 0;
  LOG_PRINTF("[PAIR] start voice=%d base=%d playing=%d\n", idx, slot,
             playing ? 1 : 0);
  return PairPlayResult::Started;
}

void MiniAcid::cancelPairPlay(int voiceIndex, const char* reason) {
  const int idx = pairIndex(voiceIndex);
  if (!pairPlay_[idx].active) return;
  LOG_PRINTF("[PAIR] stop voice=%d reason=%s\n", idx, reason);
  pairPlay_[idx] = PairPlayState{};
  if (idx == kDxPair) {
    barrierDx_();
    latchDxPattern_();
  } else hardBarrierPatternPlayback_(idx);
}

void MiniAcid::cancelAllPairPlay(const char* reason) {
  for (int idx = 0; idx <= kDxPair; ++idx) cancelPairPlay(idx, reason);
}

bool MiniAcid::pairPlayActive(int voiceIndex) const {
  return pairPlay_[pairIndex(voiceIndex)].active;
}

bool MiniAcid::pairPlayArmed(int voiceIndex) const {
  const auto& st = pairPlay_[pairIndex(voiceIndex)];
  return st.active && st.armed;
}

int MiniAcid::pairPlayBaseSlot(int voiceIndex) const {
  const auto& st = pairPlay_[pairIndex(voiceIndex)];
  return st.active ? st.base : -1;
}

int MiniAcid::pairPlayPhase(int voiceIndex) const {
  const auto& st = pairPlay_[pairIndex(voiceIndex)];
  return st.active ? st.phase : -1;
}

void MiniAcid::toggleSongMode() { setSongMode(!songMode_); }

bool MiniAcid::loopModeEnabled() const { return sceneManager_.loopMode(); }

void MiniAcid::setLoopMode(bool enabled) { sceneManager_.setLoopMode(enabled); }

void MiniAcid::setLoopRange(int startRow, int endRow) {
  sceneManager_.setLoopRange(startRow, endRow);
}

int MiniAcid::loopStartRow() const { return sceneManager_.loopStartRow(); }

int MiniAcid::loopEndRow() const { return sceneManager_.loopEndRow(); }

int MiniAcid::songLength() const { return sceneManager_.songLength(); }
void MiniAcid::setSongLength(int length) { sceneManager_.setSongLength(length); }

int MiniAcid::currentSongPosition() const { return sceneManager_.getSongPosition(); }

int MiniAcid::songPlayheadPosition() const { return songPlayheadPosition_; }

void MiniAcid::setSongPosition(int position) {
  endLiveWindow();
  matrixPhase_ = 0;
  int pos = clampSongPosition(position);
  sceneManager_.setSongPosition(pos);
  songBarIndex_ = -1;
  if (!playing) songPlayheadPosition_ = pos;
  invalidateSongPreparedNext_();
  songLoadFailedSlot_[0] = songLoadFailedSlot_[1] = -1;
  if (songMode_) applySongPositionSelection();
}

void MiniAcid::setSongPattern(int position, SongTrack track, int16_t patternIndex) {
  sceneManager_.setSongPattern(position, track, patternIndex);
  if (activeSongSlot() == songPlaybackSlot_) {
    if (track == SongTrack::SynthA) {
      invalidateSongPreparedNext_(0, position);
      songLoadFailedSlot_[0] = -1;
    } else if (track == SongTrack::SynthB) {
      invalidateSongPreparedNext_(1, position);
      songLoadFailedSlot_[1] = -1;
    }
  }
  if (songMode_ && position == currentSongPosition() &&
      activeSongSlot() == songPlaybackSlot_) {
    applySongPositionSelection();
  }
}

void MiniAcid::clearSongPattern(int position, SongTrack track) {
  sceneManager_.clearSongPattern(position, track);
  if (activeSongSlot() == songPlaybackSlot_) {
    if (track == SongTrack::SynthA) {
      invalidateSongPreparedNext_(0, position);
      songLoadFailedSlot_[0] = -1;
    } else if (track == SongTrack::SynthB) {
      invalidateSongPreparedNext_(1, position);
      songLoadFailedSlot_[1] = -1;
    }
  }
  int pos = clampSongPosition(sceneManager_.getSongPosition());
  sceneManager_.setSongPosition(pos);
  if (songMode_ && position == pos &&
      activeSongSlot() == songPlaybackSlot_) {
    applySongPositionSelection();
  }
}

bool MiniAcid::publishMidiImport(int startPattern, int importedBars, bool toA,
                                 bool toB, bool toD, bool appendToSong) {
  // Pending audible sets outrank the scene: drop them first.
  GroovePuterRhythm::QuantizedGenerationDetail::cancelPendingGenerationActivation(*this);

  // Song rows are written to the active slot; playback reads
  // songPlaybackSlot_. Make them the same slot (existing accessor).
  if (songPlaybackSlot_ != sceneManager_.activeSongSlot()) {
    setSongPlaybackSlot(sceneManager_.activeSongSlot());
  }

  int songPosition = sceneManager_.getSongPosition();
  if (appendToSong) {
    songPosition = sceneManager_.songLength();
    const bool firstRowEmpty =
        sceneManager_.songLength() == 1 &&
        sceneManager_.songPattern(0, SongTrack::SynthA) < 0 &&
        sceneManager_.songPattern(0, SongTrack::SynthB) < 0 &&
        sceneManager_.songPattern(0, SongTrack::Drums) < 0 &&
        sceneManager_.songPattern(0, SongTrack::Voice) < 0 &&
        sceneManager_.song().positions[0].dx == 0;
    if (firstRowEmpty) songPosition = 0;
  }

  for (int i = 0; i < importedBars; ++i) {
    const int targetPosition = songPosition + i;
    const int patternIndex = startPattern + i;
    if (targetPosition >= Song::kMaxPositions || patternIndex >= kMaxPatterns) {
      break;
    }
    if (toA) setSongPattern(targetPosition, SongTrack::SynthA, patternIndex);
    else clearSongPattern(targetPosition, SongTrack::SynthA);
    if (toB) setSongPattern(targetPosition, SongTrack::SynthB, patternIndex);
    else clearSongPattern(targetPosition, SongTrack::SynthB);
    if (toD) setSongPattern(targetPosition, SongTrack::Drums, patternIndex);
    else clearSongPattern(targetPosition, SongTrack::Drums);
  }

  // Pattern mode plays the selected slot: select the imported one. The
  // selection is per resident page, so only a slot on this page can be set.
  if (startPattern >= 0 && startPattern < kMaxPatterns &&
      songPatternPage(startPattern) == currentPageIndex()) {
    const int bank = songPatternBank(startPattern);
    const int slot = songPatternIndexInBank(startPattern);
    if (toA) {
      set303BankIndex(0, bank);
      set303PatternIndex(0, static_cast<int16_t>(slot));
    }
    if (toB) {
      set303BankIndex(1, bank);
      set303PatternIndex(1, static_cast<int16_t>(slot));
    }
    if (toD) {
      setDrumBankIndex(bank);
      setDrumPatternIndex(static_cast<int16_t>(slot));
    }
  }

  return rebuildPatternRuntimeEventBank();
}

int16_t MiniAcid::songPatternAt(int position, SongTrack track) const {
  return sceneManager_.songPattern(position, track);
}

int16_t MiniAcid::songPatternAtSlot(int slot, int position, SongTrack track) const {
  return sceneManager_.songPatternAtSlot(slot, position, track);
}

const Song& MiniAcid::song() const { return sceneManager_.song(); }
int MiniAcid::activeSongSlot() const { return sceneManager_.activeSongSlot(); }
void MiniAcid::setActiveSongSlot(int slot) {
  sceneManager_.setActiveSongSlot(slot);
  // D3 separates persistent EDIT selection from runtime PLAY selection. During
  // transport, changing EDIT:A/B must never redirect the audible Song.
  if (!playing) {
    songBarIndex_ = -1;
    if (!liveMixMode_) {
      songPlaybackSlot_ = sceneManager_.activeSongSlot();
    }
    if (songMode_ && songPlaybackSlot_ == sceneManager_.activeSongSlot()) {
      applySongPositionSelection();
    }
  }
}
int MiniAcid::songPlaybackSlot() const { return songPlaybackSlot_; }
void MiniAcid::setSongPlaybackSlot(int slot) {
  if (slot < 0) slot = 0;
  if (slot > 1) slot = 1;
  if (songPlaybackSlot_ == slot) return;
  endLiveWindow();
  matrixPhase_ = 0;
  invalidateSongPreparedNext_();
  songLoadFailedSlot_[0] = songLoadFailedSlot_[1] = -1;
  songPlaybackSlot_ = slot;
  songBarIndex_ = -1;
  if (songMode_) applySongPositionSelection();
}
bool MiniAcid::liveMixModeEnabled() const { return liveMixMode_; }
void MiniAcid::setLiveMixMode(bool enabled) {
  if (liveMixMode_ == enabled) return;
  liveMixMode_ = enabled;
  songBarIndex_ = -1;
  if (!liveMixMode_ && !playing) {
    songPlaybackSlot_ = sceneManager_.activeSongSlot();
    if (songMode_) applySongPositionSelection();
  }
}
void MiniAcid::toggleLiveMixMode() { setLiveMixMode(!liveMixMode_); }
void MiniAcid::mergeSongs() { sceneManager_.mergeSongs(); }
void MiniAcid::alternateSongs() { sceneManager_.alternateSongs(); }
void MiniAcid::insertSongRow(int position) {
  sceneManager_.insertSongRow(position);
  invalidateSongPreparedNext_();
  songLoadFailedSlot_[0] = songLoadFailedSlot_[1] = -1;
}
void MiniAcid::deleteSongRow(int position) {
  sceneManager_.deleteSongRow(position);
  invalidateSongPreparedNext_();
  songLoadFailedSlot_[0] = songLoadFailedSlot_[1] = -1;
}
void MiniAcid::setSongReverse(bool reverse) { sceneManager_.setSongReverse(reverse); }
bool MiniAcid::isSongReverse() const { return sceneManager_.isSongReverse(); }
void MiniAcid::queueSongReverseToggle() {
  if (playing && songMode_) return;
  sceneManager_.setSongReverse(!sceneManager_.isSongReverse());
}
bool MiniAcid::hasPendingSongReverseToggle() const { return false; }

int16_t MiniAcid::display303PatternIndex(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  if (songMode_) {
    if ((songVoiceState_[idx] == SongVoiceState::Held &&
         activeMaterial_[idx].kind == GroovePuterMaterial::MaterialKind::Melody) ||
        songVoiceState_[idx] == SongVoiceState::Awaiting) {
      // WAIT/HOLD deliberately do not retarget CURRENT to the requested Song
      // row. Display the actual CURRENT identity, not the row/shadow slot.
      return static_cast<int16_t>(activeMaterial_[idx].slot);
    }
    int pos = clampSongPosition(sceneManager_.getSongPosition());
    int combined = sceneManager_.songPatternAtSlot(songPlaybackSlot_, pos,
                                                   idx == 0 ? SongTrack::SynthA : SongTrack::SynthB);
    return combined; // Return global ID
  }
  // Return global ID for pattern mode too
  return songPatternFromPageBankIndex(currentPageIndex(), sceneManager_.getCurrentBankIndex(idx + 1), sceneManager_.getCurrentSynthPatternIndex(idx));
}

int16_t MiniAcid::displayDrumPatternIndex() const {
  if (songMode_) {
    int pos = clampSongPosition(sceneManager_.getSongPosition());
    int combined = sceneManager_.songPatternAtSlot(songPlaybackSlot_, pos, SongTrack::Drums);
    return combined; // Return global ID
  }
  // Return global ID for pattern mode too
  return songPatternFromPageBankIndex(currentPageIndex(), sceneManager_.getCurrentBankIndex(0), sceneManager_.getCurrentDrumPatternIndex());
}

int MiniAcid::display303LocalPatternIndex(int voiceIndex) const {
  int16_t global = display303PatternIndex(voiceIndex);
  if (global < 0) return -1;
  if (songPatternPage(global) != currentPageIndex()) return -1;
  if (songPatternBank(global) != current303BankIndex(voiceIndex)) return -1;
  return songPatternIndexInBank(global);
}

uint8_t MiniAcid::reuseEngineHolders(int localSlot) const {
  uint8_t mask = 0;
  if (localSlot < 0 || localSlot >= kPatternsPerPage) return kReuseHolderCurrent;  // unknown slot: never reusable
  const int bank = localSlot / Bank<SynthPattern>::kPatterns;
  const int index = localSlot % Bank<SynthPattern>::kPatterns;
  const int global = songPatternFromPageBankIndex(currentPageIndex(), bank, index);
  for (int voice = 0; voice < NUM_303_VOICES; ++voice) {
    const bool selected = current303BankIndex(voice) == bank &&
                          display303LocalPatternIndex(voice) == index;
    if (selected) mask |= kReuseHolderCurrent;
    if (selected && !workingMaterial_[voice].empty()) mask |= kReuseHolderWorking;
    if (pendingMaterial_[voice].queued &&
        pendingMaterial_[voice].slot == static_cast<uint16_t>(global)) {
      mask |= kReuseHolderNext;
    }
  }
  if (sceneManager_.getCurrentBankIndex(2) == bank &&
      sceneManager_.getCurrentDrumPatternIndex() == index) {
    mask |= kReuseHolderCurrent;
  }
  return mask;
}

int MiniAcid::displayDrumLocalPatternIndex() const {
  int16_t global = displayDrumPatternIndex();
  if (global < 0) return -1;
  if (songPatternPage(global) != currentPageIndex()) return -1;
  if (songPatternBank(global) != currentDrumBankIndex()) return -1;
  return songPatternIndexInBank(global);
}

const Parameter& MiniAcid::synthParameter(int voiceIndex, int knobIndex) const {
  static Parameter dummyParam("dummy", "", 0, 1, 0);
  int idx = clamp303Voice(voiceIndex);
  if (synthVoices_[idx]) {
    return synthVoices_[idx]->getParameter(knobIndex);
  }
  return dummyParam;
}

uint8_t MiniAcid::synthParameterCount(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  if (synthVoices_[idx]) return synthVoices_[idx]->parameterCount();
  return 0;
}

namespace {
bool soundPresetValues(const std::string& engine, int index, float (&values)[6]) {
  if (index < 0 || index >= 3) return false;
  if (engine == "TB303") {
    const auto& p = SoundQualityPresets::tb303[index];
    const float recipe[] = {p.cutoff, p.resonance, p.envelopeAmount, p.decayMs,
                           float(p.oscillator), float(p.filter)};
    std::copy(recipe, recipe + 6, values);
    return true;
  }
  if (engine == "WAVEMORPH") {
    const auto& p = SoundQualityPresets::waveMorph[index];
    const float recipe[] = {float(p.wave), p.morph, p.sub, p.cutoff,
                           p.resonance, p.decayMs};
    std::copy(recipe, recipe + 6, values);
    return true;
  }
  return false;
}
const TB303ParamId soundPresetTbIds[] = {
    TB303ParamId::Cutoff, TB303ParamId::Resonance, TB303ParamId::EnvAmount,
    TB303ParamId::EnvDecay, TB303ParamId::Oscillator, TB303ParamId::FilterType};
}

bool MiniAcid::applySoundQualityPreset(int voiceIndex, int presetIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  const auto engine = currentSynthEngineName(voiceIndex);
  float values[6];
  if (!soundPresetValues(engine, presetIndex, values)) return false;
  for (int i = 0; i < 6; ++i) {
    if (engine == "TB303") {
      set303Parameter(soundPresetTbIds[i], values[i], voiceIndex);
    } else {
      const auto& p = synthParameter(voiceIndex, i);
      const float range = p.max() - p.min();
      synthVoices_[voiceIndex]->setParameterNormalized(i,
          range > 0 ? (values[i] - p.min()) / range : 0);
    }
    markSoundManual(voiceIndex,i);
  }
  return true;
}

int MiniAcid::soundQualityPresetIndex(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return -1;
  const auto engine = currentSynthEngineName(voiceIndex);
  for (int index = 0; index < 3; ++index) {
    float values[6];
    if (!soundPresetValues(engine, index, values)) return -1;
    bool matches = true;
    for (int i = 0; i < 6; ++i) {
      const auto& p = engine == "TB303"
          ? parameter303(soundPresetTbIds[i], voiceIndex)
          : synthParameter(voiceIndex, i);
      if (std::fabs(p.value() - values[i]) > std::max(.0001f, (p.max()-p.min())*.00001f)) {
        matches = false; break;
      }
    }
    if (matches) return index;
  }
  return -1;
}

#include "material_sound.inc"

void MiniAcid::adjustSynthParameter(int voiceIndex, int knobIndex, int steps) {
  int idx = clamp303Voice(voiceIndex);
  if (synthVoices_[idx]) {
    // We get a non-const copy or pointer if possible? 
    // No, we use setParameterNormalized.
    const Parameter& p = synthVoices_[idx]->getParameter(knobIndex);
    float val = p.value();
    float step = p.step();
    // If step is 0, we use a default 1/128 increment
    if (step <= 0.00001f) step = (p.max() - p.min()) / 128.0f;
    
    float newValue = val + step * steps;
    // Normalized calculation
    float norm = (newValue - p.min()) / (p.max() - p.min());
    if (p.max() <= p.min()) norm = 0.0f;
    synthVoices_[idx]->setParameterNormalized(knobIndex, norm);
    markSoundManual(idx,knobIndex);
  }
}

bool MiniAcid::resetSynthParameter(int voiceIndex, int knobIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES ||
      knobIndex < 0 || knobIndex >= synthParameterCount(voiceIndex)) {
    return false;
  }
  auto& voice = synthVoices_[voiceIndex];
  if (!voice) return false;
  const Parameter& parameter = voice->getParameter(knobIndex);
  float target = 0.0f;
  if (!GroovePuterLiveControl::continuousDefaultNormalized(parameter, target))
    return false;
  const float before = parameter.value();
  if (std::fabs(parameter.normalized() - target) <= 0.000001f) return false;
  voice->setParameterNormalized(knobIndex, target);
  return voice->getParameter(knobIndex).value() != before;
}

void MiniAcid::setSynthEngine(int voiceIndex, const std::string& engineName) {
  LiveLearn::state().resetPickup();
  int idx = clamp303Voice(voiceIndex);
  if (!synthVoices_[idx]) {
    synthVoices_[idx] = std::make_unique<SwappableSynthVoice>(sampleRateValue, SynthEngineType::TB303);
    synthVoices_[idx]->setMode(sceneManager_.getMode());
    const float loFiAmt = sceneManager_.currentScene().feel.lofiAmount / 100.0f;
    synthVoices_[idx]->setLoFiAmount(loFiAmt);
  }

  std::string name = engineName;
  for (auto& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  LOG_PLATFORM_DEBUG("[Synth] %d -> %s\n", idx, name.c_str());

  SynthEngineType target = SynthEngineType::TB303;
  const char* targetName = "TB303";
#if defined(GROOVEPUTER_FELUCCA_ANALOG)
  if (name.find("DUAL OSC") != std::string::npos) {
    target = SynthEngineType::FELUCCA_ANALOG;
    targetName = "DUAL OSC";
  } else
#endif
  if (name.find("WAVEMORPH") != std::string::npos ||
      name.find("WAVE MORPH") != std::string::npos) {
    target = SynthEngineType::WAVEMORPH;
    targetName = "WAVEMORPH";
  } else if (name.find("SH101") != std::string::npos ||
             name.find("SH-101") != std::string::npos ||
             name.find("MC202") != std::string::npos ||
             name.find("MC-202") != std::string::npos) {
    target = SynthEngineType::SH101;
    targetName = "SH101";
  } else if (name.find("SN76489") != std::string::npos ||
             name.find("SEGA") != std::string::npos) {
    target = SynthEngineType::SN76489;
    targetName = "SN76489";
  } else if (name.find("SID") != std::string::npos) {
    target = SynthEngineType::SID;
    targetName = "SID";
  } else if (name.find("OPL2") != std::string::npos ||
             name.find("YM3812") != std::string::npos ||
             name.find("FM") != std::string::npos) {
    target = SynthEngineType::TB303;
    targetName = "TB303";
  } else if (name.find("AY") != std::string::npos ||
             name.find("YM2149") != std::string::npos ||
             name.find("PSG") != std::string::npos) {
    target = SynthEngineType::AY;
    targetName = "AY";
  } else if (name.find("TB303") != std::string::npos ||
             name.find("303") != std::string::npos) {
    target = SynthEngineType::TB303;
    targetName = "TB303";
  }


  if (synthVoices_[idx]->engineType() == target) {
    return;
  }

  if (sounds_ && !sounds_->parts[idx].prepare(synthVoices_[idx]->engineType(),sampleRateValue)) {
    sounds_->parts[idx].error=true;
    return;
  }
  const uint8_t patternAuthorityAtEntry =
      patternOwnedMask_.load(std::memory_order_acquire);
  if ((patternAuthorityAtEntry & static_cast<uint8_t>(1u << idx)) != 0u) {
    hardBarrierPatternPlayback_(idx);
  } else if (synthVoices_[idx]) {
    synthVoices_[idx]->release();
  }
  liveNotes_[idx] = -1;
  clearLiveGlide(idx);
  ++liveInputEpoch_;

  if (!playing) {
    SynthVoiceState blankState;
    blankState.engineType = target;
    blankState.paramCount = 0;
    synthVoices_[idx]->setState(blankState);
  } else {
    synthVoices_[idx]->setEngineType(target);
  }
  synthEngineNames_[idx] = synthVoices_[idx]->getEngineName();
  sceneManager_.setSynthEngineName(idx, synthEngineNames_[idx]);

  if (TB303Voice* v303 = tb303Voice(idx)) {
    const ModeConfig& cfg = modeManager_.config();
    v303->setSubOscillator(cfg.dsp.subOscillator);
    v303->setNoiseAmount(cfg.dsp.noiseAmount);
  }
}

std::vector<std::string> MiniAcid::getAvailableDrumEngines() const {
  return {"808", "909", "606", "CR78", "KPR77", "SP12"};
}

std::vector<std::string> MiniAcid::getAvailableSynthEngines() const {
#if defined(GROOVEPUTER_FELUCCA_ANALOG)
  return {"TB303", "SID", "AY", "SH101", "SN76489", "WAVEMORPH", "DUAL OSC"};
#else
  return {"TB303", "SID", "AY", "SH101", "SN76489", "WAVEMORPH"};
#endif
}

int MiniAcid::localPitchForDisplay(int voiceIndex, int written) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return internalVoiceNote(written);
  const auto type = synthVoices_[voiceIndex].engineType();
  return LocalPitch::nearestNote(written, type == SynthEngineType::AY,
                                 type == SynthEngineType::SN76489);
}

std::string MiniAcid::currentSynthEngineName(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  if (synthVoices_[idx]) return synthVoices_[idx]->getEngineName();
  return synthEngineNames_[idx];
}


void MiniAcid::setDrumEngine(const std::string& engineName) {
  std::string name = toLowerCopy(engineName);
  std::string targetEngine;
  if (name.find("909") != std::string::npos) {
    targetEngine = "909";
  } else if (name.find("606") != std::string::npos) {
    targetEngine = "606";
  } else if (name.find("808") != std::string::npos) {
    targetEngine = "808";
  } else if (name.find("cr78") != std::string::npos) {
    targetEngine = "CR78";
  } else if (name.find("kpr77") != std::string::npos) {
    targetEngine = "KPR77";
  } else if (name.find("sp12") != std::string::npos) {
    targetEngine = "SP12";
  }
  LOG_PLATFORM_DEBUG("    - MiniAcid::setDrumEngine: setting to %s\n", name.c_str());
  if (targetEngine.empty()) {
    LOG_PRINTLN("    - MiniAcid::setDrumEngine: Unknown engine!");
    return;
  }
  if (drums && drumEngineName_ == targetEngine) {
    return;
  }

  if (targetEngine == "909") {
    drums = std::make_unique<TR909DrumSynthVoice>(sampleRateValue);
    drumEngineName_ = "909";
  } else if (targetEngine == "606") {
    drums = std::make_unique<TR606DrumSynthVoice>(sampleRateValue);
    drumEngineName_ = "606";
  } else if (targetEngine == "808") {
    drums = std::make_unique<TR808DrumSynthVoice>(sampleRateValue);
    drumEngineName_ = "808";
  } else if (targetEngine == "CR78") {
    drums = std::make_unique<CR78DrumSynthVoice>(sampleRateValue);
    drumEngineName_ = "CR78";
  } else if (targetEngine == "KPR77") {
    drums = std::make_unique<KPR77DrumSynthVoice>(sampleRateValue);
    drumEngineName_ = "KPR77";
  } else if (targetEngine == "SP12") {
    drums = std::make_unique<SP12DrumSynthVoice>(sampleRateValue);
    drumEngineName_ = "SP12";
  }
  if (drums) {
    LOG_PRINTLN("    - MiniAcid::setDrumEngine: resetting drums...");
    drums->reset();
  }
}

std::string MiniAcid::currentDrumEngineName() const {
  return drumEngineName_;
}

const MiniAcid::WaveformBuffer& MiniAcid::getWaveformBuffer() const {
#if GROOVEPUTER_ENABLE_WAVEFORM
  const auto state = waveState_.load(std::memory_order_acquire);
  if (state == WaveState::Ready) waveReadIndex_ ^= 1u;
  if (state != WaveState::Requested)
    waveState_.store(WaveState::Requested, std::memory_order_release);
  return waveformBuffers_[waveReadIndex_];
#else
  static const WaveformBuffer empty{};
  return empty;
#endif
}

void MiniAcid::toggleMute303(int voiceIndex) {
  int idx = clamp303Voice(voiceIndex);
  bool muted;
  if (idx == 0) {
    mute303 = !mute303;
    muted = mute303;
  } else {
    mute303_2 = !mute303_2;
    muted = mute303_2;
  }
  if (muted) hardBarrierPatternPlayback_(idx);
  LedManager::instance().onMuteChanged(muted, sceneManager_.currentScene().led);
}
void MiniAcid::toggleMuteKick() {
  muteKick = !muteKick;
  LedManager::instance().onMuteChanged(muteKick, sceneManager_.currentScene().led);
}
void MiniAcid::toggleMuteSnare() {
  muteSnare = !muteSnare;
  LedManager::instance().onMuteChanged(muteSnare, sceneManager_.currentScene().led);
}
void MiniAcid::toggleMuteHat() {
  muteHat = !muteHat;
  LedManager::instance().onMuteChanged(muteHat, sceneManager_.currentScene().led);
}
void MiniAcid::toggleMuteOpenHat() {
  muteOpenHat = !muteOpenHat;
  LedManager::instance().onMuteChanged(muteOpenHat, sceneManager_.currentScene().led);
}
void MiniAcid::toggleMuteMidTom() {
  muteMidTom = !muteMidTom;
  LedManager::instance().onMuteChanged(muteMidTom, sceneManager_.currentScene().led);
}
void MiniAcid::toggleMuteHighTom() {
  muteHighTom = !muteHighTom;
  LedManager::instance().onMuteChanged(muteHighTom, sceneManager_.currentScene().led);
}
void MiniAcid::toggleMuteRim() {
  muteRim = !muteRim;
  LedManager::instance().onMuteChanged(muteRim, sceneManager_.currentScene().led);
}
void MiniAcid::toggleMuteClap() {
  muteClap = !muteClap;
  LedManager::instance().onMuteChanged(muteClap, sceneManager_.currentScene().led);
}

void MiniAcid::setMute303(int voiceIndex, bool muted) {
  int idx = clamp303Voice(voiceIndex);
  if (idx == 0) mute303 = muted;
  else mute303_2 = muted;
  if (muted) hardBarrierPatternPlayback_(idx);
  LedManager::instance().onMuteChanged(muted, sceneManager_.currentScene().led);
}

bool MiniAcid::isTrackActive(int index) const {
  switch (index) {
    case 0: return !mute303;
    case 1: return !mute303_2;
    case 2: return !muteKick;
    case 3: return !muteSnare;
    case 4: return !muteHat;
    case 5: return !muteOpenHat;
    case 6: return !muteMidTom;
    case 7: return !muteHighTom;
    case 8: return !muteRim;
    case 9: return !muteClap;
    case 10: return !sceneManager_.currentScene().dx.muted;
    default: return false;
  }
}

void MiniAcid::setTrackMuted(int index, bool muted) {
  if (index < 0 || index > 10 || isTrackActive(index) != muted) return;
  switch (index) {
    case 0: toggleMute303(0); break;
    case 1: toggleMute303(1); break;
    case 2: toggleMuteKick(); break;
    case 3: toggleMuteSnare(); break;
    case 4: toggleMuteHat(); break;
    case 5: toggleMuteOpenHat(); break;
    case 6: toggleMuteMidTom(); break;
    case 7: toggleMuteHighTom(); break;
    case 8: toggleMuteRim(); break;
    case 9: toggleMuteClap(); break;
    case 10:
      sceneManager_.currentScene().dx.muted = muted;
      if (muted) barrierDx_();
      break;
  }
}

bool MiniAcid::toggleTrackMask(uint16_t mask, uint32_t auditionSession) {
  if (auditionSession && !rhythmAuditionSessionValid(auditionSession)) return false;
  uint16_t active = 0;
  for (int track = 0; track < kPulseTracks; ++track)
    if ((mask & (1u << track)) && isTrackActive(track)) active |= 1u << track;
  if (auditionSession) {
    auditionMutes_.activeBefore |= active & ~auditionMutes_.touched;
    auditionMutes_.touched |= mask;
  }
  auto& memory = auditionSession ? auditionMutes_.group : projectGroupMute_;
  const uint16_t next = memory.toggle(active, mask);
  for (int track = 0; track < kPulseTracks; ++track)
    if (mask & (1u << track)) setTrackMuted(track, !(next & (1u << track)));
  return true;
}

uint16_t MiniAcid::liveControlActiveMask() const {
  if (liveControlMask_ != kNoLiveControlMask) return liveControlMask_;
  uint16_t active = 0;
  for (int track = 0; track < kPulseTracks; ++track) {
    if (isTrackActive(track)) active |= static_cast<uint16_t>(1u << track);
  }
  return active;
}

void MiniAcid::updateLiveControlActiveMask_(uint16_t mask) {
  if (liveControlMask_ == mask) return;
  const uint16_t before = liveControlActiveMask();
  liveControlMask_ = mask;
  const uint16_t silenced = before & ~liveControlActiveMask();
  if (silenced & (1u << 10)) barrierDx_();
  for (int voice = 0; voice < NUM_303_VOICES; ++voice) {
    if (silenced & (1u << voice)) hardBarrierPatternPlayback_(voice);
  }
  for (int voice = 0; voice < NUM_DRUM_VOICES; ++voice) {
    if (silenced & (1u << (voice + 2))) retrigDrums_[voice].active = false;
  }
}

void MiniAcid::setLiveControlActiveMask(uint16_t active) {
  updateLiveControlActiveMask_(active & GroovePuterPerformance::LiveControlMix::kAll);
}

void MiniAcid::clearLiveControlActiveMask() {
  updateLiveControlActiveMask_(kNoLiveControlMask);
}

void MiniAcid::setTrackVolume(VoiceId id, float volume) {
    sceneManager_.setTrackVolume((int)id, volume);
}

float MiniAcid::getTrackVolume(VoiceId id) const {
    return sceneManager_.getTrackVolume((int)id);
}

void MiniAcid::toggleDelay303(int voiceIndex) {
  int idx = clamp303Voice(voiceIndex);
  if (idx == 0) {
    delay303Enabled = !delay303Enabled;
    delay303.setEnabled(delay303Enabled);
  } else {
    delay3032Enabled = !delay3032Enabled;
    delay3032.setEnabled(delay3032Enabled);
  }
}
void MiniAcid::toggleDistortion303(int voiceIndex) {
  int idx = clamp303Voice(voiceIndex);
  if (idx == 0) {
    distortion303Enabled = !distortion303Enabled;
    distortion303.setEnabled(distortion303Enabled);
  } else {
    distortion3032Enabled = !distortion3032Enabled;
    distortion3032.setEnabled(distortion3032Enabled);
  }
}

void MiniAcid::set303DelayEnabled(int voiceIndex, bool enabled) {
  int idx = clamp303Voice(voiceIndex);
  if (idx == 0) {
    delay303Enabled = enabled;
    delay303.setEnabled(enabled);
  } else {
    delay3032Enabled = enabled;
    delay3032.setEnabled(enabled);
  }
}

void MiniAcid::set303DistortionEnabled(int voiceIndex, bool enabled) {
  int idx = clamp303Voice(voiceIndex);
  if (idx == 0) {
    distortion303Enabled = enabled;
    distortion303.setEnabled(enabled);
  } else {
    distortion3032Enabled = enabled;
    distortion3032.setEnabled(enabled);
  }
}

void MiniAcid::setDrumPatternIndex(int16_t patternIndex) {
  sceneManager_.setCurrentDrumPatternIndex(patternIndex);
}

void MiniAcid::shiftDrumPatternIndex(int delta) {
  int current = sceneManager_.getCurrentDrumPatternIndex();
  int next = current + delta;
  if (next < 0) next = Bank<DrumPatternSet>::kPatterns - 1;
  if (next >= Bank<DrumPatternSet>::kPatterns) next = 0;
  sceneManager_.setCurrentDrumPatternIndex(next);
}

void MiniAcid::setDrumBankIndex(int bankIndex) {
  sceneManager_.setCurrentBankIndex(0, bankIndex);
}

void MiniAcid::adjust303Parameter(TB303ParamId id, int steps, int voiceIndex) {
  if (TB303Voice* v303 = tb303Voice(voiceIndex)) {
    v303->adjustParameter(id, steps);
    markSoundManual(voiceIndex,int(id));
  }
}
void MiniAcid::set303Parameter(TB303ParamId id, float value, int voiceIndex) {
  if (TB303Voice* v303 = tb303Voice(voiceIndex)) v303->setParameter(id, value);
}
void MiniAcid::set303ParameterNormalized(TB303ParamId id, float norm, int voiceIndex) {
  int idx = clamp303Voice(voiceIndex);
  if (synthVoices_[idx]) {
      synthVoices_[idx]->setParameterNormalized(static_cast<uint8_t>(id), norm);
  }
}
// A slot or bank switch re-bases an active pair on the new slot N (N+1 pairs
// with it); on the last slot there is no N+1, so the pair stops with a notice.
void MiniAcid::rebasePairPlayOnSwitch_(int idx) {
  if (!pairPlay_[idx].active) return;
  const int bank = current303BankIndex(idx);
  const int slot = sceneManager_.getCurrentSynthPatternIndex(idx);
  if (slot < 0 || slot + 1 >= Bank<SynthPattern>::kPatterns) {
    pairNoNextNotice_[idx] = true;
    cancelPairPlay(idx, "setpattern");
    return;
  }
  for (int offset = 0; offset < 2; ++offset) {
    if (!refreshPatternRuntimeEvents(idx, bank, slot + offset)) {
      LOG_PRINTF("[PAIR] refuse voice=%d reason=refresh\n", idx);
      cancelPairPlay(idx, "setpattern");
      return;
    }
  }
  pairPlay_[idx].base = static_cast<uint8_t>(slot);
  pairPlay_[idx].phase = 0;
  LOG_PRINTF("[PAIR] rebase voice=%d base=%d\n", idx, slot);
}

bool MiniAcid::consumePairNoNextNotice(int voiceIndex) {
  const int idx = clamp303Voice(voiceIndex);
  const bool had = pairNoNextNotice_[idx];
  pairNoNextNotice_[idx] = false;
  return had;
}

void MiniAcid::set303PatternIndex(int voiceIndex, int16_t patternIndex) {
  int idx = clamp303Voice(voiceIndex);
  if (auto* a = answerFor(idx)) a->invalid.store(true);
  hardBarrierPatternPlayback_(idx);
  sceneManager_.setCurrentSynthPatternIndex(idx, patternIndex);
  rebasePairPlayOnSwitch_(idx);
  if (!playing) followSound(idx);
}
void MiniAcid::shift303PatternIndex(int voiceIndex, int delta) {
  int idx = clamp303Voice(voiceIndex);
  if (auto* a = answerFor(idx)) a->invalid.store(true);
  hardBarrierPatternPlayback_(idx);
  int current = sceneManager_.getCurrentSynthPatternIndex(idx);
  int next = current + delta;
  if (next < 0) next = Bank<SynthPattern>::kPatterns - 1;
  if (next >= Bank<SynthPattern>::kPatterns) next = 0;
  sceneManager_.setCurrentSynthPatternIndex(idx, next);
  rebasePairPlayOnSwitch_(idx);
  if (!playing) followSound(idx);
}

void MiniAcid::set303BankIndex(int voiceIndex, int bankIndex) {
  int idx = clamp303Voice(voiceIndex);
  hardBarrierPatternPlayback_(idx);
  sceneManager_.setCurrentBankIndex(idx + 1, bankIndex);
  rebasePairPlayOnSwitch_(idx);
  if (!playing) followSound(idx);
}

void MiniAcid::rehydrateAcceptedMaterialForPage() {
  hydrateAcceptedMaterialAtBoot_();
}

void MiniAcid::setCurrentPage(int8_t page) {
  hardBarrierPatternPlayback_();
  if (page != currentPage_.load(std::memory_order_acquire)) clearReuseMarks();
  currentPage_.store(page, std::memory_order_release);
  if (!playing && sounds_) { followSound(0); followSound(1); }
}

void MiniAcid::requestPageSwitch(int pageIndex) {
    if (pageIndex < 0 || pageIndex >= kMaxPages) return;
    if (pageIndex == currentPageIndex() && targetPageIndex() == -1) return;
    
    setTargetPage(pageIndex);
    
    if (!approachB_Enabled_) {
        // Approach A: Synchronous (Risky in audio thread!)
        // ...
    } else {
        // Approach B: Asynchronous (Signal UI thread)
        setPageLoading(true);
    }
}
void MiniAcid::adjust303StepNote(int voiceIndex, int stepIndex, int semitoneDelta) {
  int idx = clamp303Voice(voiceIndex);
  int step = clamp303Step(stepIndex);
  SynthPattern& pattern = editSynthPattern(idx);
  int note = pattern.steps[step].note;
  
  if (note == -2) {
      if (semitoneDelta > 0) pattern.steps[step].note = -1;
      return;
  }
  if (note == -1) {
      if (semitoneDelta > 0) pattern.steps[step].note = kMin303Note;
      else if (semitoneDelta < 0) pattern.steps[step].note = -2;
      return;
  }

  note += semitoneDelta;
  if (note < kMin303Note) {
    pattern.steps[step].note = -1;
    return;
  }
  if (note > kMaxPatternNote) note = kMaxPatternNote;
  pattern.steps[step].note = static_cast<int8_t>(note);
}
void MiniAcid::adjust303StepOctave(int voiceIndex, int stepIndex, int octaveDelta) {
  adjust303StepNote(voiceIndex, stepIndex, octaveDelta * 12);
}
void MiniAcid::clear303StepNote(int voiceIndex, int stepIndex) {
  int idx = clamp303Voice(voiceIndex);
  int step = clamp303Step(stepIndex);
  SynthPattern& pattern = editSynthPattern(idx);
  pattern.steps[step].note = -1;
}
void MiniAcid::toggle303AccentStep(int voiceIndex, int stepIndex) {
  int idx = clamp303Voice(voiceIndex);
  int step = clamp303Step(stepIndex);
  SynthPattern& pattern = editSynthPattern(idx);
  pattern.steps[step].accent = !pattern.steps[step].accent;
}
void MiniAcid::toggle303SlideStep(int voiceIndex, int stepIndex) {
  int idx = clamp303Voice(voiceIndex);
  int step = clamp303Step(stepIndex);
  SynthPattern& pattern = editSynthPattern(idx);
  pattern.steps[step].slide = !pattern.steps[step].slide;
}

void MiniAcid::toggleDrumStep(int voiceIndex, int stepIndex) {
  int voice = clampDrumVoice(voiceIndex);
  int step = stepIndex;
  if (step < 0) step = 0;
  if (step >= DrumPattern::kSteps) step = DrumPattern::kSteps - 1;
  DrumPattern& pattern = editDrumPattern(voice);
  DrumStep& value = pattern.steps[step];
  value.hit = !value.hit;
  value.accent = false;
}

void MiniAcid::setDrumAccentStep(int voiceIndex, int stepIndex, bool accent) {
  int voice = clampDrumVoice(voiceIndex);
  int step = stepIndex;
  if (step < 0) step = 0;
  if (step >= DrumPattern::kSteps) step = DrumPattern::kSteps - 1;
  DrumPattern& pattern = editDrumPattern(voice);
  pattern.steps[step].accent = accent;
}

void MiniAcid::cycle303StepFx(int voiceIndex, int stepIndex) {
  using GroovePuterUndo::PatternEdit::kDefaultRetrigCount;
  using GroovePuterUndo::PatternEdit::kMaxRetrigCount;
  int idx = clamp303Voice(voiceIndex);
  int step = clamp303Step(stepIndex);
  SynthPattern& pattern = editSynthPattern(idx);
  SynthStep& value = pattern.steps[step];

  if (value.fx == static_cast<uint8_t>(StepFx::Retrig) &&
      value.fxParam >= 1 && value.fxParam <= kMaxRetrigCount) {
    value.fx = static_cast<uint8_t>(StepFx::None);
    value.fxParam = 0;
    return;
  }

  // Reverse remains valid for sampled drums, but oscillator synth playback has
  // no defined Reverse consumer. Dead/legacy synth FX states, including R0,
  // normalize to an audible bounded Retrig on the first F press.
  value.fx = static_cast<uint8_t>(StepFx::Retrig);
  value.fxParam = kDefaultRetrigCount;
}

void MiniAcid::adjust303StepFxParam(int voiceIndex, int stepIndex, int delta) {
  using GroovePuterUndo::PatternEdit::kMaxRetrigCount;
  int idx = clamp303Voice(voiceIndex);
  int step = clamp303Step(stepIndex);
  SynthPattern& pattern = editSynthPattern(idx);
  SynthStep& value = pattern.steps[step];
  if (value.fx != static_cast<uint8_t>(StepFx::Retrig)) return;

  int count = static_cast<int>(value.fxParam) + delta;
  if (count < 1) count = 1;
  if (count > kMaxRetrigCount) count = kMaxRetrigCount;
  value.fxParam = static_cast<uint8_t>(count);
}

TB303Voice* MiniAcid::tb303Voice(int voiceIndex) {
  int idx = clamp303Voice(voiceIndex);
  if (!synthVoices_[idx]) return nullptr;
  if (synthVoices_[idx]->engineType() != SynthEngineType::TB303) return nullptr;
  return static_cast<TB303Voice*>(synthVoices_[idx]->activeVoice());
}

const TB303Voice* MiniAcid::tb303Voice(int voiceIndex) const {
  int idx = clamp303Voice(voiceIndex);
  if (!synthVoices_[idx]) return nullptr;
  if (synthVoices_[idx]->engineType() != SynthEngineType::TB303) return nullptr;
  return static_cast<const TB303Voice*>(synthVoices_[idx]->activeVoice());
}

int MiniAcid::clamp303Voice(int voiceIndex) const {
  if (voiceIndex < 0) return 0;
  if (voiceIndex >= NUM_303_VOICES) return NUM_303_VOICES - 1;
  return voiceIndex;
}
int MiniAcid::clampDrumVoice(int voiceIndex) const {
  if (voiceIndex < 0) return 0;
  if (voiceIndex >= NUM_DRUM_VOICES) return NUM_DRUM_VOICES - 1;
  return voiceIndex;
}

// Helper: set up retrig/flam/roll state for a drum voice from its step FX.
// Called from advanceStep after a drum hit triggers.
void MiniAcid::setupDrumStepFx_(int voiceIdx, uint8_t fx, uint8_t fxParam, uint8_t velocity) {
  RetrigState& rs = retrigDrums_[voiceIdx];
  rs.flamGhostVelocity = 0;
  rs.rollTotal = 0;

  if (fx == DRUM_FX_RETRIG && fxParam > 0) {
    rs.countRemaining = fxParam;
    rs.interval = (int)(samplesPerStep_ / (fxParam + 1));
    if (rs.interval < 1) rs.interval = 1;
    rs.counter = rs.interval;
    rs.active = true;
  } else if (fx == DRUM_FX_FLAM) {
    // Flam: one extra hit after fxParam ticks (24 ticks per 16th step).
    int gapTicks = (fxParam > 0) ? fxParam : 2;
    if (gapTicks > 23) gapTicks = 23;
    rs.countRemaining = 1;
    rs.interval = (int)((samplesPerStep_ * gapTicks) / 24.0f);
    if (rs.interval < 1) rs.interval = 1;
    rs.counter = rs.interval;
    rs.flamGhostVelocity = (uint8_t)((int)velocity * 72 / 100);
    rs.active = true;
  } else if (fx == DRUM_FX_ROLL) {
    // Roll: subdivide current step into fxParam total hits with crescendo.
    int hitCount = fxParam;
    if (hitCount < 2) {
      rs.active = false;
      return;
    }
    if (hitCount > 12) hitCount = 12;
    rs.rollTotal = hitCount - 1;   // Base hit already played in advanceStep().
    rs.countRemaining = rs.rollTotal;
    rs.interval = (int)(samplesPerStep_ / hitCount);
    if (rs.interval < 1) rs.interval = 1;
    rs.counter = rs.interval;
    rs.active = true;
  } else {
    rs.active = false;
  }
}
int MiniAcid::clamp303Step(int stepIndex) const {
  if (stepIndex < 0) return 0;
  if (stepIndex >= SEQ_STEPS) return SEQ_STEPS - 1;
  return stepIndex;
}
const SynthPattern& MiniAcid::synthPattern(int synthIndex) const {
  int idx = clamp303Voice(synthIndex);
  return sceneManager_.getCurrentSynthPattern(idx);
}

SynthPattern& MiniAcid::editSynthPattern(int synthIndex) {
  int idx = clamp303Voice(synthIndex);
  return sceneManager_.editCurrentSynthPattern(idx);
}

const DrumPattern& MiniAcid::drumPattern(int drumVoiceIndex) const {
  int idx = clampDrumVoice(drumVoiceIndex);
  const DrumPatternSet& patternSet = sceneManager_.getCurrentDrumPattern();
  return patternSet.voices[idx];
}

DrumPattern& MiniAcid::editDrumPattern(int drumVoiceIndex) {
  int idx = clampDrumVoice(drumVoiceIndex);
  DrumPatternSet& patternSet = sceneManager_.editCurrentDrumPattern();
  return patternSet.voices[idx];
}

int MiniAcid::songPatternIndexForTrack(SongTrack track) const {
  if (!songMode_) {
    switch (track) {
    case SongTrack::SynthA:
      if (pairPlay_[0].active) return pairPlay_[0].base + pairPlay_[0].phase;
      return sceneManager_.getCurrentSynthPatternIndex(0);
    case SongTrack::SynthB:
      if (pairPlay_[1].active) return pairPlay_[1].base + pairPlay_[1].phase;
      return sceneManager_.getCurrentSynthPatternIndex(1);
    case SongTrack::Drums:
      return sceneManager_.getCurrentDrumPatternIndex();
    default:
      return -1;
    }
  }
  int pos = clampSongPosition(sceneManager_.getSongPosition());
  int combined = sceneManager_.songPatternAtSlot(songPlaybackSlot_, pos, track);
  if (combined < 0) return -1;
  return songPatternIndexInBank(combined);
}

const SynthPattern& MiniAcid::activeSynthPattern(int synthIndex) const {
  int idx = clamp303Voice(synthIndex);
  if (const SynthPattern* pending =
          GroovePuterRhythm::QuantizedGenerationDetail::pendingAudibleSynthPattern(
              *this, idx)) {
    return *pending;
  }
  SongTrack track = idx == 0 ? SongTrack::SynthA : SongTrack::SynthB;
  int pat = songPatternIndexForTrack(track);
  if (pat < 0) return kEmptySynthPattern;
  return sceneManager_.getSynthPattern(idx, pat);
}

const DrumPattern& MiniAcid::activeDrumPattern(int drumVoiceIndex) const {
  int idx = clampDrumVoice(drumVoiceIndex);
  int pat = songPatternIndexForTrack(SongTrack::Drums);
  if (const DrumPatternSet* pending =
          GroovePuterRhythm::QuantizedGenerationDetail::pendingAudibleDrumPatternSet(
              *this)) {
    return pending->voices[idx];
  }
  const DrumPatternSet& set = pat >= 0 ? sceneManager_.getDrumPatternSet(pat)
                                       : kEmptyDrumPatternSet;
  return set.voices[idx];
}

int MiniAcid::clampSongPosition(int position) const {
  int len = songMode_ ? sceneManager_.songLengthAtSlot(songPlaybackSlot_) : sceneManager_.songLength();
  if (len < 1) len = 1;
  if (position < 0) return 0;
  if (position >= len) return len - 1;
  if (position >= Song::kMaxPositions) return Song::kMaxPositions - 1;
  return position;
}

void MiniAcid::applySongPositionSelection() {
  if (!songMode_) return;
  hardBarrierPatternPlayback_();
  int pos = clampSongPosition(sceneManager_.getSongPosition());
  sceneManager_.setSongPosition(pos);
  songPlayheadPosition_ = pos;
  int patA = sceneManager_.songPatternAtSlot(songPlaybackSlot_, pos, SongTrack::SynthA);
  int patB = sceneManager_.songPatternAtSlot(songPlaybackSlot_, pos, SongTrack::SynthB);
  int patD = sceneManager_.songPatternAtSlot(songPlaybackSlot_, pos, SongTrack::Drums);
  int patV = sceneManager_.songPatternAtSlot(songPlaybackSlot_, pos, SongTrack::Voice);

  // Check for auto-paging
  int firstGlobal = -1;
  if (patA >= 0) firstGlobal = patA;
  else if (patB >= 0) firstGlobal = patB;
  else if (patD >= 0) firstGlobal = patD;

  if (firstGlobal >= 0) {
      int tPage = songPatternPage(firstGlobal);
      if (tPage != currentPageIndex()) {
          requestPageSwitch(tPage);
      }
  }

  if (playing && patV >= 0) {
    if (patV < 16) {
      speakPhrase(patV);
    } else {
      speakCustomPhrase(patV - 16);
    }
  }

  // The manual source is local to the synth editor. A new Song selection
  // follows its own cell again. Reuse a retained Melody on repeated slots.
  for (int i = 0; i < NUM_303_VOICES; ++i) {
    if (songVoiceState_[i] != SongVoiceState::ManualSteps) continue;
    songVoiceState_[i] = SongVoiceState::InSync;
    const int slot = i == 0 ? patA : patB;
    if (slot >= 0 && savedMelodySlot_[i] == slot && !workingMelodyUnsaved_(i) &&
        songCellWantsMelody_(i, pos, slot)) {
      setSequencedSource(i, SequencedSource::Phrase);
      songPhaseResetPending_[i] = true;
    }
  }
  applySongSynthRow_(0, static_cast<int16_t>(patA), pos);
  applySongSynthRow_(1, static_cast<int16_t>(patB), pos);

  if (patD < 0) {
    sceneManager_.setCurrentBankIndex(0, patternModeDrumBankIndex_);
    sceneManager_.setCurrentDrumPatternIndex(patternModeDrumPatternIndex_);
  } else {
    int bank = songPatternBank(patD);
    int pat = songPatternIndexInBank(patD);
    if (bank < 0) bank = 0;
    if (bank >= kBankCount) bank = kBankCount - 1;
    sceneManager_.setCurrentBankIndex(0, bank);
    sceneManager_.setCurrentDrumPatternIndex(pat);
  }
  publishedHarmonyGeneration_.fetch_add(1, std::memory_order_acq_rel);
  publishedHarmonySongRow_.store(static_cast<int16_t>(pos), std::memory_order_relaxed);
  publishedHarmonySongSlot_.store(static_cast<int16_t>(songPlaybackSlot_),
                                  std::memory_order_relaxed);
  publishedHarmonyPatternGlobal_.store(static_cast<int16_t>(patA),
                                      std::memory_order_relaxed);
  publishedHarmonySongMode_.store(true, std::memory_order_relaxed);
  publishedHarmonyGeneration_.fetch_add(1, std::memory_order_release);
}

HarmonyCapture MiniAcid::tryCaptureHarmonyPlaybackPosition(
    GroovePuterPerformance::HarmonyPlaybackPosition& out) const {
  out = GroovePuterPerformance::HarmonyPlaybackPosition{};
  if (!publishedHarmonySongMode_.load(std::memory_order_acquire) ||
      isPageLoading()) return HarmonyCapture::Invalid;

  for (uint8_t attempt = 0; attempt < 3; ++attempt) {
    const uint32_t before = publishedHarmonyGeneration_.load(std::memory_order_acquire);
    if (before == 0u) return HarmonyCapture::Invalid;  // never published
    if ((before & 1u) != 0u) return HarmonyCapture::Unavailable;  // writer inside
    const int16_t row = publishedHarmonySongRow_.load(std::memory_order_relaxed);
    const int16_t slot = publishedHarmonySongSlot_.load(std::memory_order_relaxed);
    const int16_t globalPattern =
        publishedHarmonyPatternGlobal_.load(std::memory_order_relaxed);
    const int16_t page = static_cast<int16_t>(currentPageIndex());
    if (row < 0 || slot < 0 || slot > 1 || globalPattern < 0 ||
        globalPattern >= kMaxGlobalPatterns ||
        songPatternPage(globalPattern) != page) return HarmonyCapture::Invalid;

    const GroovePuterMaterial::MaterialAddress address{
        0, static_cast<uint8_t>(globalPattern)};
    if (!GroovePuterMaterial::materialAddressIsResident(address, page)) return HarmonyCapture::Invalid;
    const int residentSlot = GroovePuterMaterial::residentSlotFor(address);
    const Scene& scene = sceneManager_.currentScene();
    const GroovePuterMaterial::MaterialId id =
        GroovePuterMaterial::residentId(scene, 0, residentSlot);
    if (!id.valid()) return HarmonyCapture::Invalid;
    const int bank = songPatternBank(globalPattern);
    const int index = songPatternIndexInBank(globalPattern);
    if (bank < 0 || bank >= kBankCount || index < 0 ||
        index >= Bank<SynthPattern>::kPatterns) return HarmonyCapture::Invalid;
    const auto version = GroovePuterMaterial::versionForPattern(
        scene.synthABanks[bank].patterns[index]);

    GroovePuterMidi::ProjectTransportBlockSnapshot transport{};
    if (!GroovePuterMidi::projectTransportTimeline().trySnapshot(transport))
      return HarmonyCapture::Unavailable;  // a miss is not "no transport"
    const bool haveTransport = transport.valid && transport.playing;
    const double transportSteps = haveTransport ? transport.absoluteSteps() : 0.0;
    if (!std::isfinite(transportSteps) || transportSteps < 0.0) return HarmonyCapture::Invalid;
    const uint64_t absoluteStep = haveTransport
        ? static_cast<uint64_t>(transportSteps)
        : static_cast<uint64_t>(row) * 16u;

    const uint32_t after = publishedHarmonyGeneration_.load(std::memory_order_acquire);
    if (before != after ||
        !publishedHarmonySongMode_.load(std::memory_order_acquire)) continue;

    out.activePage = page;
    out.playbackSongSlot = slot;
    out.songRow = row;
    out.activeSynthAPatternGlobal = globalPattern;
    out.activeMaterial = {address, id};
    out.activeMaterialVersion = version;
    out.publicationGeneration = before;
    out.transportEpoch = haveTransport ? transport.transportEpoch : before;
    out.absoluteStep = absoluteStep;
    return HarmonyCapture::Valid;
  }
  return HarmonyCapture::Unavailable;  // publication kept changing under us
}

void MiniAcid::publishGeneratedPatternHarmony(
    GroovePuterMaterial::GeneratedPatternHarmonyOrigin candidate) {
  generatedPatternHarmonyOrigin_ =
      GroovePuterMaterial::GeneratedPatternHarmonyOrigin{};
  if (candidate.address.voice != 0 ||
      candidate.authority != GroovePuterHarmony::HarmonicAuthority::Generic ||
      candidate.eventCount == 0 || candidate.eventCount >
          GroovePuterRhythm::kMaxHarmonicEvents) return;
  const int global = candidate.address.globalSlot;
  if (songPatternPage(global) != currentPageIndex()) return;
  const int bank = songPatternBank(global);
  const int slot = songPatternIndexInBank(global);
  if (bank < 0 || bank >= kBankCount || slot < 0 ||
      slot >= Bank<SynthPattern>::kPatterns) return;
  const Scene& scene = sceneManager_.currentScene();
  candidate.version = GroovePuterMaterial::versionForPattern(
      scene.synthABanks[bank].patterns[slot]);
  if (++generatedPatternHarmonySerial_ == 0) ++generatedPatternHarmonySerial_;
  candidate.sourceId = generatedPatternHarmonySerial_;
  // Song uses an even seqlock generation; keep Pattern keys in the odd domain.
  candidate.publicationGeneration = (generatedPatternHarmonySerial_ << 1u) | 1u;
  if (candidate.valid()) generatedPatternHarmonyOrigin_ = candidate;
}

HarmonyCapture MiniAcid::tryCapturePatternHarmonyPlaybackPosition(
    GroovePuterPerformance::PatternHarmonyPlaybackPosition& out) const {
  out = GroovePuterPerformance::PatternHarmonyPlaybackPosition{};
  if (songMode_ || isPageLoading() ||
      generatedPatternHarmonyOrigin() == nullptr ||
      GroovePuterRhythm::QuantizedGenerationDetail::pendingAudibleSynthPattern(
          *this, 0) != nullptr ||
      activeMaterial_[0].kind != GroovePuterMaterial::MaterialKind::Pattern)
    return HarmonyCapture::Invalid;
  const int global = current303GlobalSlot_(0);
  if (global < 0 || global >= kMaxGlobalPatterns ||
      songPatternPage(global) != currentPageIndex()) return HarmonyCapture::Invalid;
  const auto& origin = generatedPatternHarmonyOrigin_;
  if (origin.address.globalSlot != global) return HarmonyCapture::Invalid;
  const Scene& scene = sceneManager_.currentScene();
  const int bank = songPatternBank(global);
  const int slot = songPatternIndexInBank(global);
  const auto version = GroovePuterMaterial::versionForPattern(
      scene.synthABanks[bank].patterns[slot]);
  if (version != origin.version) return HarmonyCapture::Invalid;
  GroovePuterMidi::ProjectTransportBlockSnapshot transport{};
  if (!GroovePuterMidi::projectTransportTimeline().trySnapshot(transport))
    return HarmonyCapture::Unavailable;  // a miss is not "no transport"
  const bool playing = transport.valid && transport.playing;
  const double steps = playing ? transport.absoluteSteps() : 0.0;
  if (!std::isfinite(steps) || steps < 0.0) return HarmonyCapture::Invalid;
  out.activePage = currentPageIndex();
  out.activePatternGlobal = global;
  out.activeVersion = version;
  out.publicationGeneration = origin.publicationGeneration;
  out.transportEpoch = playing ? transport.transportEpoch
                               : origin.publicationGeneration;
  out.absoluteStep = playing ? static_cast<uint64_t>(steps) : 0;
  return HarmonyCapture::Valid;
}

bool MiniAcid::tryCaptureSongHarmonicParticipants(
    uint8_t songSlot, uint8_t startPosition, uint8_t rowCount,
    GroovePuterHarmony::SongHarmonicParticipant* out,
    uint8_t outCapacity, uint8_t& outCount) const {
  using GroovePuterHarmony::SongHarmonicParticipant;
  outCount = 0;
  if (out == nullptr || songSlot >= 2 || rowCount == 0 || rowCount > 8 ||
      static_cast<uint16_t>(startPosition) + rowCount > 128 ||
      outCapacity < rowCount * 2u) return false;

  SongHarmonicParticipant staged[GroovePuterHarmony::kMaxSongHarmonyParticipants]{};
  uint8_t count = 0;
  const int page = currentPageIndex();
  const Scene& scene = sceneManager_.currentScene();
  for (uint8_t rowOffset = 0; rowOffset < rowCount; ++rowOffset) {
    const uint8_t row = static_cast<uint8_t>(startPosition + rowOffset);
    for (uint8_t track = 0; track < 2; ++track) {
      const int pattern = songPatternAtSlot(
          songSlot, row, static_cast<SongTrack>(track));
      if (pattern < 0 || pattern >= kMaxGlobalPatterns ||
          songPatternPage(pattern) != page) return false;
      const GroovePuterMaterial::MaterialAddress address{
          track, static_cast<uint8_t>(pattern)};
      if (!GroovePuterMaterial::materialAddressIsResident(address, page))
        return false;
      const int residentSlot = GroovePuterMaterial::residentSlotFor(address);
      const GroovePuterMaterial::MaterialId id =
          GroovePuterMaterial::residentId(scene, track, residentSlot);
      const int bank = songPatternBank(pattern);
      const int index = songPatternIndexInBank(pattern);
      if (!id.valid() || bank < 0 || bank >= kBankCount || index < 0 ||
          index >= Bank<SynthPattern>::kPatterns) return false;
      const auto version = track == 0
          ? GroovePuterMaterial::versionForPattern(
                scene.synthABanks[bank].patterns[index])
          : GroovePuterMaterial::versionForPattern(
                scene.synthBBanks[bank].patterns[index]);
      if (!version.valid()) return false;
      staged[count++] = {track, row, 0, id, version};
    }
  }
  for (uint8_t i = 0; i < count; ++i) out[i] = staged[i];
  outCount = count;
  return true;
}

// REWRITTEN LOGIC
void MiniAcid::acknowledgeRehearsal() {
  if (waitingForRehearsal_) {
    waitingForRehearsal_ = false;
    rehearsalAcknowledged_ = true;
    LOG_PRINTLN("Rehearsal acknowledged, resuming playback");
  }
}

#include "song_live_launch.inc"

int MiniAcid::nextSongRowFrom_(int currentPos) const {
  int len = sceneManager_.songLengthAtSlot(songPlaybackSlot_);
  if (len < 1) len = 1;

  bool rev = sceneManager_.isSongReverseAtSlot(songPlaybackSlot_);
  bool loop = sceneManager_.loopMode();
  int loopStart = sceneManager_.loopStartRow();
  int loopEnd = sceneManager_.loopEndRow();

  if (matrixLoop_) {
    loop = true;
    loopStart = matrixWindow_.first;
    loopEnd = loopStart + matrixWindow_.count - 1;
  }

  // Clamp loop range safety
  if (loopStart < 0) loopStart = 0;
  if (loopEnd < 0) loopEnd = 0;
  if (loopStart >= len) loopStart = len - 1;
  if (loopEnd >= len) loopEnd = len - 1;
  if (loopStart > loopEnd) {
      int tmp = loopStart;
      loopStart = loopEnd;
      loopEnd = tmp;
  }

  int nextPos = currentPos;

  if (loop) {
      // Loop Mode Rules
      
      // 1. Catch-up: if current is outside loop, jump in immediately
      if (currentPos < loopStart || currentPos > loopEnd) {
          nextPos = rev ? loopEnd : loopStart;
      } else {
          // Inside loop
          if (rev) {
              nextPos--;
              if (nextPos < loopStart) nextPos = loopEnd;
          } else {
              nextPos++;
              if (nextPos > loopEnd) nextPos = loopStart;
          }
      }
  } else {
      // No Loop Mode
      if (rev) {
          nextPos--;
          if (nextPos < 0) nextPos = len - 1;
      } else {
          nextPos++;
          if (nextPos >= len) nextPos = 0;
      }
  }
  if (nextPos < 0) nextPos = 0;
  if (nextPos >= len) nextPos = len - 1;
  return nextPos;
}

bool MiniAcid::songRowIsPause_(int row) const {
  for (int t = 0; t < SongPosition::kTrackCount; ++t) {
    if (sceneManager_.songPatternAtSlot(songPlaybackSlot_, row, (SongTrack)t) == -2) {
      return true;
    }
  }
  return false;
}

int MiniAcid::songRowRequiredPage_(int row) const {
  for (SongTrack track : {SongTrack::SynthA, SongTrack::SynthB, SongTrack::Drums}) {
    const int pattern = sceneManager_.songPatternAtSlot(songPlaybackSlot_, row, track);
    if (pattern >= 0) return songPatternPage(pattern);
  }
  return -1;
}

int MiniAcid::nextSongRequiredPage() const {
  if ((!songMode_ && liveQueuedRow() < 0) || !playing || draftMask_) return -1;
  const int row = preparationSongRow();
  const int page = songRowRequiredPage_(row);
  if (liveQueuedRow() >= 0 && page >= 0 && page == currentPageIndex()) {
    for (int i=0; i<NUM_303_VOICES; ++i)
      if (songMelodySlotForRow(i,page,sceneManager_.currentScene(),row) >= 0) return page;
  }
  return page >= 0 && page != currentPageIndex() ? page : -1;
}

int MiniAcid::nextSongMelodySlot(int voice, int page, const Scene& staged) const {
  return songMelodySlotForRow(voice,page,staged,preparationSongRow());
}

int MiniAcid::songMelodySlotForRow(int voice, int page, const Scene& staged, int row) const {
  const int slot = songSynthSlotAt_(voice, row);
  if (slot < 0 || songPatternPage(slot) != page ||
      sceneManager_.songCellStepsOverrideAtSlot(songPlaybackSlot_, row, voice) ||
      GroovePuterMaterial::residentKind(staged, voice, slot % kPatternsPerPage) !=
          GroovePuterMaterial::MaterialKind::Melody) return -1;
  return slot;
}

// The prepared file belongs to the staged page until its ticket is consumed.
// Only now offer it to the normal Song activation path, respecting user NEXT.
void MiniAcid::queuePreparedSongMelody(
    int voice, int slot, const PhraseRuntime::RuntimeSynthEventBuffer& melody) {
  if (voice < 0 || voice >= NUM_303_VOICES || slot < 0 ||
      userOwnsNext_(voice) || goQueued_[voice] || workingMelodyUnsaved_(voice)) return;
  auto& pending = pendingMaterial_[voice];
  if (!pending.melody) return;
  *pending.melody = melody;
  pending.lifecycleBound = false;
  pending.preparedFor = {};
  pending.acceptedVersion = {};
  pending.slot = static_cast<uint16_t>(slot);
  pending.kind = GroovePuterMaterial::MaterialKind::Melody;
  pending.songRow = static_cast<int8_t>(preparationSongRow());
  pending.queued = true;
  songLoadFailedSlot_[voice] = -1;
}

void MiniAcid::advanceSongPlayhead() {
  // Current position (from SceneManager to be safe, though local should verify)
  int currentPos = sceneManager_.getSongPosition();
  int nextPos = nextSongRowFrom_(currentPos);

  // REHEARSAL MODE (Pause Rows)
  // Check if next row contains the pause sentinel (-2) on any track
  const bool rowIsPause = songRowIsPause_(nextPos);

  if (rowIsPause && !rehearsalAcknowledged_) {
      waitingForRehearsal_ = true;
      // DO NOT advance nextPos - stay on current row
      return;
  }
  
  const int requiredPage = songRowRequiredPage_(nextPos);
  if (requiredPage >= 0 && requiredPage != currentPageIndex() &&
      !SongPageTransition::tryCommit(*this, requiredPage)) {
    // Retry at the very next bar, even for a four- or eight-bar row.
    songBarIndex_ = normalizedSongPatternBars(sceneManager_.currentScene().feel.patternBars) - 1;
    return;
  }

  // Clear acknowledgment once we move past a pause row or hit a normal row
  rehearsalAcknowledged_ = false;
  waitingForRehearsal_ = false;

  // Update SceneManager FIRST so applySongPositionSelection sees new value
  sceneManager_.setSongPosition(nextPos);
  
  // Propagate to UI/Engine state (including playhead local var)
  applySongPositionSelection();
}

void MiniAcid::refreshSynthCaches(int synthIndex) const {
  int idx = clamp303Voice(synthIndex);
  const SynthPattern& pattern = activeSynthPattern(idx);
  for (int i = 0; i < SEQ_STEPS; ++i) {
    synthNotesCache_[idx][i] = static_cast<int8_t>(pattern.steps[i].note);
    synthAccentCache_[idx][i] = pattern.steps[i].accent;
    synthSlideCache_[idx][i] = pattern.steps[i].slide;
  }
}

void MiniAcid::refreshDrumCache(int drumVoiceIndex) const {
  int idx = clampDrumVoice(drumVoiceIndex);
  const DrumPattern& pattern = activeDrumPattern(idx);
  for (int i = 0; i < SEQ_STEPS; ++i) {
    drumHitCache_[idx][i] = pattern.steps[i].hit;
    drumAccentCache_[idx][i] = pattern.steps[i].accent && pattern.steps[i].hit;
  }
}

void MiniAcid::updateTickIncrement() {
  // Q32.32 math: inc = (ticksPerSec * 2^32) / sampleRate
  double ticksPerSec = (double)bpmValue * (double)kPPQN / 60.0;
  tickPhaseInc_ = (uint64_t)((ticksPerSec * 4294967296.0) / (double)SAMPLE_RATE);

  // Half a sixteenth, with a 50 ms floor for the Cardputer's 40 ms refresh.
  trackPulseLength_ = std::max(kPPQN / 8, static_cast<int>(std::ceil(ticksPerSec * 0.05)));

  // Legacy fallback for gate lengths and envelope durations expecting sample counts
  float effectiveSteps = 16.0f; 
  samplesPerStep_ = (float)SAMPLE_RATE * 240.0f / (bpmValue * effectiveSteps);
}

float MiniAcid::noteToFreq(int note) {
  return 440.0f * powf(2.0f, (note - 69) / 12.0f);
}

float MiniAcid::evaluateAutomationLaneAtStep_(const AutomationLane& lane, int step) const {
  if (lane.nodeCount == 0) return 0.0f;

  int minIdx = 0;
  int maxIdx = 0;
  int minStep = 16;
  int maxStep = -1;
  int prevIdx = -1;
  int nextIdx = -1;
  int prevStep = -1;
  int nextStep = 16;

  const int count = static_cast<int>(lane.nodeCount > AutomationLane::kMaxNodes ? AutomationLane::kMaxNodes : lane.nodeCount);
  for (int i = 0; i < count; ++i) {
    int s = lane.nodes[i].step;
    if (s < 0) s = 0;
    if (s > 15) s = 15;
    if (s < minStep) {
      minStep = s;
      minIdx = i;
    }
    if (s > maxStep) {
      maxStep = s;
      maxIdx = i;
    }
    if (s <= step && s > prevStep) {
      prevStep = s;
      prevIdx = i;
    }
    if (s >= step && s < nextStep) {
      nextStep = s;
      nextIdx = i;
    }
  }

  if (prevIdx < 0) {
    prevIdx = minIdx;
    prevStep = minStep;
  }
  if (nextIdx < 0) {
    nextIdx = maxIdx;
    nextStep = maxStep;
  }

  auto clamp01 = [](float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
  };

  const float prevValue = clamp01(lane.nodes[prevIdx].value);
  const float nextValue = clamp01(lane.nodes[nextIdx].value);
  if (prevIdx == nextIdx || prevStep == nextStep) return prevValue;

  float t = static_cast<float>(step - prevStep) / static_cast<float>(nextStep - prevStep);
  if (t < 0.0f) t = 0.0f;
  if (t > 1.0f) t = 1.0f;
  switch (lane.nodes[prevIdx].curveType) {
    case 1: t = t * t; break; // EaseIn
    case 2: t = 1.0f - ((1.0f - t) * (1.0f - t)); break; // EaseOut
    default: break; // Linear
  }

  return clamp01(prevValue + (nextValue - prevValue) * t);
}

void MiniAcid::applyDrumAutomationLanesForStep_(const DrumPatternSet& patternSet, int step) {
  Scene& scene = sceneManager_.currentScene();
  static const char* kEngineByLaneValue[] = {"808", "909", "606", "CR78", "KPR77", "SP12"};
  constexpr int kEngineCount = static_cast<int>(sizeof(kEngineByLaneValue) / sizeof(kEngineByLaneValue[0]));

  for (int i = 0; i < DrumPatternSet::kMaxLanes; ++i) {
    const AutomationLane& lane = patternSet.lanes[i];
    if (lane.nodeCount == 0 || lane.targetParam == DRUM_AUTOMATION_NONE) continue;

    const float value = evaluateAutomationLaneAtStep_(lane, step);
    switch (lane.targetParam) {
      case DRUM_AUTOMATION_REVERB_MIX:
        scene.drumFX.reverbMix = value;
        updateDrumReverbMix(value);
        break;
      case DRUM_AUTOMATION_COMPRESSION:
        scene.drumFX.compression = value;
        updateDrumCompression(value);
        break;
      case DRUM_AUTOMATION_TRANSIENT_ATTACK:
        scene.drumFX.transientAttack = value;
        updateDrumTransientAttack(value);
        break;
      case DRUM_AUTOMATION_ENGINE_SWITCH: {
        int engineIdx = static_cast<int>(value * static_cast<float>(kEngineCount));
        if (engineIdx < 0) engineIdx = 0;
        if (engineIdx >= kEngineCount) engineIdx = kEngineCount - 1;
        // AudioTask: never allocate a drum engine here. The UI applies the
        // request on its next frame, under the audio guard (0.9.19).
        pendingDrumEngineLane_.store(static_cast<int8_t>(engineIdx),
                                     std::memory_order_release);
        break;
      }
      default:
        break;
    }
  }
}

void MiniAcid::setDxMelodyActive(bool enable) {
  if (enable) cancelPairPlay(kDxPair, "melody");
  auto& scene = sceneManager_.currentScene();
  const auto slot = scene.dx.selected;
  if (slot >= 16 || (enable && !scene.dxMelodies.slots[slot]) ||
      scene.dxMelodyActive() == enable) return;
  if (slot + 1 == dxPlayingPattern()) barrierDx_();
  scene.dxMelodies.enabled ^= 1u << slot;
}

const Parameter* MiniAcid::dxKnob(int index) const {
  if (!dxVoice_ || index < 0 || index >= int(Scene::kDefaultDxKnobs.size())) return nullptr;
  return &dxVoice_->getParameter(static_cast<uint8_t>(index));
}

void MiniAcid::adjustDxKnob(int index, int steps) {
  const auto* knob = dxKnob(index);
  if (!knob) return;
  dxVoice_->adjustParameter(static_cast<TB303ParamId>(index), steps);
  sceneManager_.currentScene().dxKnobs[index] = knob->value();
}

void MiniAcid::resetDxKnob(int index) {
  if (!dxKnob(index)) return;
  dxVoice_->setParameter(static_cast<TB303ParamId>(index), Scene::kDefaultDxKnobs[index]);
  sceneManager_.currentScene().dxKnobs[index] = Scene::kDefaultDxKnobs[index];
}

void MiniAcid::liveDxEvent(const MusicalEvent& event) {
  if (!dxLocalEnabled_) return;
  const uint8_t owner = (event.flags & kMusicalEventLoopLane) ? 2 : 1;
  if (event.type == MusicalEventType::NoteOn && event.velocity) {
    if (owner == 2 && dxLiveOwner_ == 1) return;
    dxLiveOwner_ = owner;
    dxLocalNote_ = event.note;
    dxTailSamples_ = 0;
    dxVoice_->startNote(noteToFreq(internalVoiceNote(event.note)), false, false, event.velocity);
    return;
  }
  if (!dxLiveOwner_ || (event.type != MusicalEventType::AllNotesOff &&
      (dxLiveOwner_ != owner || dxLocalNote_ != event.note ||
       (event.type != MusicalEventType::NoteOff && event.type != MusicalEventType::NoteOn)))) return;
  dxLiveOwner_ = 0;
  dxVoice_->release();
  dxLocalNote_ = -1;
  dxTailSamples_ = static_cast<int>(sampleRateValue / 4);
}

void MiniAcid::setDxLocalEnabled(bool enabled) {
  dxLocalEnabled_ = enabled && dxVoice_ != nullptr;
  if (!dxLocalEnabled_) {
    dxLiveOwner_ = 0;
    if (dxVoice_) dxVoice_->release();
    dxLocalNote_ = -1;
    dxTailSamples_ = 0;
  }
}

void MiniAcid::barrierDx_() {
  dxLiveOwner_ = 0;
  if (dxLocalNote_ >= 0) dxVoice_->release();
  dxLocalNote_ = -1;
  dxTailSamples_ = 0;
  // Both edges of a short note may already be waiting in the output queue.
  // Cancel that generation even when the gate has expired in the audio task.
  if (patternEventQueue_) patternEventQueue_->tryPush({MusicalEventType::AllNotesOff,
      MusicalEventSource::PatternPlayer, MusicalEventTarget::Dx, 0, 0, 0});
  dxPlayback_.hardBarrier();
}

void MiniAcid::publishDx_(const PhraseRuntime::RuntimeSynthPlaybackActions& actions) {
  if (dxLocalEnabled_ && !dxLiveOwner_ && actions.count) {
    // Same top-note priority as A/B. Keep the full chord on the MIDI wire.
    const int top = dxPlayback_.topNote();
    bool restart = top != dxLocalNote_;
    for (uint8_t i=0; i<actions.count; ++i) {
      const auto& a = actions.values[i];
      if (a.type != PhraseRuntime::RuntimeSynthPlaybackActionType::Release &&
          a.event.note == top) restart = true;
    }
    if (restart && top < 0) {
      dxVoice_->release();
      dxTailSamples_ = static_cast<int>(sampleRateValue / 4);
    } else if (restart) {
      for (uint8_t i=0; i<dxPlayback_.voiceCount(); ++i) {
        const auto& v = dxPlayback_.voiceEvent(i);
        if (v.note != top) continue;
        dxVoice_->startNote(noteToFreq(internalVoiceNote(v.note)),
            (v.flags & PhraseRuntime::kEventAccent) != 0, false, v.velocity);
        dxTailSamples_ = 0;
        break;
      }
    }
    dxLocalNote_ = top;
  }
  if (!patternEventQueue_) return;
  for (uint8_t i = 0; i < actions.count; ++i) {
    const auto& action = actions.values[i];
    const auto& event = action.event;
    const bool off = action.type == PhraseRuntime::RuntimeSynthPlaybackActionType::Release;
    const int boost = (event.flags & PhraseRuntime::kEventAccent) ? kPatternMidiAccentVelocityBoost : 0;
    patternEventQueue_->tryPush({off ? MusicalEventType::NoteOff : MusicalEventType::NoteOn,
        MusicalEventSource::PatternPlayer, MusicalEventTarget::Dx, 0, event.note,
        static_cast<uint8_t>(off ? 0 : std::clamp(event.velocity + boost, 1, 127)),
        static_cast<uint8_t>((event.flags & PhraseRuntime::kEventChordVoice) ? kMusicalEventChord : 0)});
  }
}

void MiniAcid::latchDxPattern_() {
  const Scene& scene = sceneManager_.currentScene();
  uint8_t slot = scene.dx.selected + 1;
  auto& pair = pairPlay_[kDxPair];
  if (pair.active && (songMode_ || pair.base != scene.dx.selected ||
      scene.dxMelodies.active(pair.base) || scene.dxMelodies.active(pair.base + 1)))
    pair = PairPlayState{};
  if (pair.active) slot += pair.phase;
  if (songMode_) {
    const Song& song = scene.songs[songPlaybackSlot_];
    slot = songPlayheadPosition_ >= 0 && songPlayheadPosition_ < song.length
        ? song.positions[songPlayheadPosition_].dx : 0;
  }
  dxPattern_.store(slot <= 16 ? slot : 0, std::memory_order_relaxed);
}

void MiniAcid::advanceDx_(uint32_t barTick, bool auditionSolo) {
  const uint32_t now = currentTick_ * PhraseRuntime::kSubticksPerTick;
  if (dxPlayback_.hasReleaseDue(now)) publishDx_(dxPlayback_.releaseDue(now));
  if (!barTick) {
    const auto previous = dxPlayingPattern();
    latchDxPattern_();
    if (previous != dxPlayingPattern() || !currentTick_ || (songMode_ && !songBarIndex_)) {
      publishDx_(dxPlayback_.hardBarrier());
      dxOriginTick_ = currentTick_;
    }
  }
  const uint8_t slot = dxPlayingPattern();
  if (!slot || auditionSolo || draftMask_) return;
  const Scene& scene = sceneManager_.currentScene();
  if (const auto* melody = scene.dxMelodies.active(slot - 1)) {
    const uint16_t tick = dxMelodyTick(melody->lengthTicks);
    // Valid stored notes need not be sorted. Like A/B, scan at most 128.
    // A separate stream keeps the probability sequence of A/B and drums intact.
    const auto chance = [&](unsigned percent) {
      dxRandom_ = dxRandom_ * 1664525u + 1013904223u;
      return (dxRandom_ >> 16) % 100 < percent;
    };
    for (uint16_t i = 0; i < melody->count; ++i) {
      const auto& event = melody->events[i];
      if (event.startTick != tick) continue;
      trackPulseTicks_[10] = trackPulseLength_;
      if (!dxAudible() || (!patternEventQueue_ && !dxLocalEnabled_)) continue;
      if ((event.flags & PhraseRuntime::kEventGhost) && !chance(80)) continue;
      if (event.probability < 100 && !chance(event.probability)) continue;
      publishDx_(dxPlayback_.acceptChordOnset(event, now));
    }
    return;
  }
  if (barTick % 24) return;
  const auto& step = scene.dx.patterns[slot - 1].steps[barTick / 24];
  if (!step.note || step.note > 127 || !step.velocity || step.velocity > 127 ||
      !step.gate || step.gate > 24) return;
  trackPulseTicks_[10] = trackPulseLength_;
  if (!dxAudible() || (!patternEventQueue_ && !dxLocalEnabled_)) return;
  publishDx_(dxPlayback_.acceptOnset({0,
      static_cast<uint16_t>(step.gate * PhraseRuntime::kSubticksPerTick),
      step.note, step.velocity}, now));
}

void MiniAcid::clearTrackPulses_() {
  for (auto& ticks : trackPulseTicks_) ticks = 0;
  trackPulseMask_.store(0, std::memory_order_relaxed);
}

void MiniAcid::advanceTick() {
  // Dispatch every PPQN tick. processSequencerEvents() keeps logical
  // step and bar-boundary side effects on their exact boundaries.
  processSequencerEvents(currentTick_);

  // Publish all simultaneous onsets together, including swung and muted hits.
  uint16_t pulses = 0;
  for (int i = 0; i < kPulseTracks; ++i) {
    if (!trackPulseTicks_[i]) continue;
    --trackPulseTicks_[i];
    pulses |= 1u << i;
  }
  trackPulseMask_.store(pulses, std::memory_order_relaxed);
}

void MiniAcid::processSequencerEvents(uint32_t absoluteTick) {
  if (pendingLiveSwing>=0 && absoluteTick%384==0) {
    sceneManager_.currentScene().feel.swingPct=uint8_t(pendingLiveSwing);
    pendingSwingProjection.store(true,std::memory_order_release);
    pendingLiveSwing=-1;
  }
  // Rebase the sounding material only. The project clock, note lifetimes,
  // automation and all external sync continue to use absoluteTick.
  if (liveQueuedRow() >= 0) consumeLiveLaunch_(absoluteTick);
  uint32_t barTick = (absoluteTick - matrixPhase_) % 384;
  currentStepIndex = barTick / 24;

  if (songMode_ && !draftMask_ && barTick == 372 &&
      nextSongCycleBoundary(songBarIndex_, sceneManager_.currentScene().feel.patternBars).advanceRow &&
      nextSongRequiredPage() >= 0) {
    SongPageTransition::imminent.store(true, std::memory_order_release);
  }

  if (absoluteTick % 384 == 0) {
    // PAIR PLAY: flip N <-> N+1 on the bar line. The hard barrier is the same
    // guard a Song row change uses, so tied or sliding notes never stick.
    for (int synth = 0; synth <= kDxPair; ++synth) {
      PairPlayState& pair = pairPlay_[synth];
      if (!pair.active || pair.paused) continue;
      if (pair.armed) {
        // Armed start: this bar line is the pair's first bar (slot N), no flip.
        pair.armed = false;
        pair.skipFlip = false;
        LOG_PRINTF("[PAIR] sound voice=%d slot=%d\n", synth, pair.base);
        continue;
      }
      if (pair.skipFlip) {
        pair.skipFlip = false;
        continue;
      }
      pair.phase ^= 1;
      // advanceDx_ releases the previous gate when it latches the next slot.
      if (synth == kDxPair) continue;
      hardBarrierPatternPlayback_(synth);
      LOG_PRINTF("[PAIR] flip voice=%d phase=%d slot=%d events=%d\n", synth,
                 pair.phase, pair.base + pair.phase,
                 static_cast<int>(activePatternRuntimeEvents(synth).count));
    }
    // Musical bar boundary: activate queued GO requests
    for (int synth = 0; synth < NUM_303_VOICES; ++synth) {
      if (goQueued_[synth]) {
        goQueued_[synth] = false;
        if (pendingMaterial_[synth].queued &&
            pendingMaterial_[synth].lifecycleBound &&
            goQueuedGeneration_[synth] == pendingGeneration_[synth]) {
          const auto activation = activateNextMaterialAtBoundary(synth);
          if (activation == NextActivationResult::Activated && songMode_ &&
              workingMelodyUnsaved_(synth)) {
            // User GO has just published a new dirty CURRENT. In Song mode that
            // voice is held immediately, not one control-service pass later.
            // This is only the Song read-model state; Material remains the sole
            // owner of the newly activated Working Melody.
            songVoiceState_[synth] = SongVoiceState::Held;
          }
        }
      }
    }

  }

  if (barTick == 0) {
    // Keep the accepted BAR_START pending owner and Song ordering intact.
    if (genreManager_.commitPendingRecipe()) {
      regeneratePatternsWithGenre();
    }
    advanceSongBar_();
    SongPageTransition::imminent.store(false, std::memory_order_release);
    {
      using namespace GroovePuterRhythm::QuantizedGenerationDetail;
      const uint32_t session = g_auditionSession.load(std::memory_order_acquire);
      if (session && g_auditionContext.owner == this && !isPageLoading() &&
          validateAuditionContext(session, rhythmAuditionContext(*this))) {
        if (activateAuditionAtBar(session)) {
          barrierRhythmAuditionDrums_();
        }
        const bool requested = g_auditionSoloRequested.load(std::memory_order_acquire);
        const bool active = g_auditionSoloActive.load(std::memory_order_acquire);
        if (active != requested && (!requested ||
            (audibleAuditionDrums(session) && liveNotes_[0] < 0 && liveNotes_[1] < 0))) {
          if (requested) {
            hardBarrierPatternPlayback_();
            retrigA_ = {};
            retrigB_ = {};
          }
          g_auditionSoloActive.store(requested, std::memory_order_release);
        }
      }
    }
    if (songMode_ && songBarIndex_ == 0) {
      // First bar of a Song row. A Melody the row just switched to starts here.
      songRowStartTick_ = absoluteTick;
      for (int synth = 0; synth < NUM_303_VOICES; ++synth) {
        if (!songPhaseResetPending_[synth]) continue;
        melodyPhaseOriginTick_[synth] = absoluteTick;
        songPhaseResetPending_[synth] = false;
      }
    }
    LedManager::instance().onBeat(currentStepIndex, sceneManager_.currentScene().led);
  } else if (barTick % 24 == 0) {
    LedManager::instance().onBeat(currentStepIndex, sceneManager_.currentScene().led);
  }

  if (sounds_) {
    followSound(0);
    followSound(1);
  }
  // P2 changes the Synth material/lifetime source, not legacy trigger/RNG
  // ordering. Keep the physical source-step scan and A -> B -> drums order.
  const uint32_t absoluteStartSubtick =
      absoluteTick * static_cast<uint32_t>(PhraseRuntime::kSubticksPerTick);
  const PhraseRuntime::RuntimePatternEventBuffer& synthAEvents =
      activePatternRuntimeEvents(0);
  const PhraseRuntime::RuntimePatternEventBuffer& synthBEvents =
      activePatternRuntimeEvents(1);
  MacroPlaybackContext macroContext{};
  macroContext.state = performanceMacroState();
  macroContext.seed = 0x47504D31u;
  if (macroContext.state.mutation != 0) {
    const auto& macroKey = sceneManager_.currentScene().generatorParams;
    macroContext.harmony.known =
        macroKey.scaleRoot >= 0 && macroKey.scaleRoot < 12 &&
        static_cast<uint8_t>(macroKey.scale) <
            GroovePuterRhythm::kScaleTypeCount;
    macroContext.harmony.root = static_cast<uint8_t>(macroKey.scaleRoot);
    macroContext.harmony.scale = static_cast<uint8_t>(macroKey.scale);
  }
  const bool macrosActive = macroContext.state.tension != 0 ||
      macroContext.state.energy != 0 || macroContext.state.space != 0 ||
      macroContext.state.mutation != 0;

  auto nextPatternEvent = [](
      const PhraseRuntime::RuntimePatternEventBuffer& events,
      uint16_t eventIndex, uint16_t& nextIndex)
      -> const PhraseRuntime::RuntimeSynthEvent* {
    if (eventIndex >= events.count) return nullptr;
    const auto& event = events.events[eventIndex];
    const PhraseRuntime::RuntimeSynthEvent* next = nullptr;
    for (uint16_t i = 0; i < events.count; ++i) {
      const auto& candidate = events.events[i];
      if (candidate.startTick <= event.startTick) continue;
      if (next == nullptr || candidate.startTick < next->startTick) {
        next = &candidate;
        nextIndex = i;
      }
    }
    return next;
  };
  // Validate the audition before suppressing synth onsets. Schedule and play
  // from the same pattern, including previews and pending generation.
  const DrumPatternSet* previewDrums = auditionDrums_();
  const uint32_t auditionSession =
      GroovePuterRhythm::QuantizedGenerationDetail::g_auditionSession.load(std::memory_order_acquire);
  const bool auditionSolo = rhythmAuditionSolo(auditionSession);
  advanceDx_(barTick, auditionSolo);

  // Editing the playing SONG row commits its cells immediately. Keep both
  // the old drum hits and the old lane's presence until the row boundary.
  const auto* pendingSong = songMode_
      ? GroovePuterRhythm::LiveSongArrangementDetail::pendingSongMetadata(*this)
      : nullptr;
  const DrumPatternSet* pendingDrums = previewDrums;
  if (!pendingDrums && pendingSong) pendingDrums =
      GroovePuterRhythm::LiveSongArrangementDetail::pendingAudibleSongDrumPatternSet(*this);
  if (!pendingDrums) pendingDrums =
      GroovePuterRhythm::QuantizedGenerationDetail::pendingAudibleDrumPatternSet(*this);
  const DrumPatternSet& dSet = pendingDrums
      ? *pendingDrums : sceneManager_.getCurrentDrumPattern();
  const auto& feel = sceneManager_.currentScene().feel;
  const int swingPct = GroovePuterRhythm::QuantizedGenerationDetail::audibleGenerationSwingPct(
      *this, feel.swingPct);
  const GroovePuterDsp::DrumTiming timing(dSet.groove, swingPct, feel.swingMask);
  // start() schedules the first downbeat at absolute tick 384 (bar one).
  const uint32_t barNumber = (absoluteTick - matrixPhase_) / 384u;
  const bool drumsActive = pendingSong
      ? (pendingSong->audibleTrackMask & (1u << 2)) != 0
      : songPatternIndexForTrack(SongTrack::Drums) >= 0;

  int nominalStep = barTick / 24;
  for (int sIdx = nominalStep - 1; sIdx <= nominalStep + 1; ++sIdx) {
    int s = (sIdx + 16) % 16;

    // PHRASE addresses onsets in phrase-relative time and resolves once per
    // tick, at the nominal step, so the per-step A -> B -> drums draw order is
    // untouched. PATTERN keeps its bar-local source-step scan verbatim.
    if (auditionSolo || (songMode_ && songVoiceState_[0] == SongVoiceState::Awaiting)) {
      // Deliberately silent while Song waits for the requested material.
    } else if (!draftMask_ && activeMaterial_[0].kind ==
               GroovePuterMaterial::MaterialKind::Melody) {
      if (s == nominalStep) {
        triggerPhraseOnsets_(0, absoluteTick, absoluteStartSubtick,
                             macrosActive ? &macroContext : nullptr);
      }
    } else if (const PhraseRuntime::RuntimeSynthEvent* eventA =
                   synthAEvents.eventForSourceStep(static_cast<uint8_t>(s));
               eventA != nullptr && eventA->startTick == barTick) {
      const uint16_t eventIndex = static_cast<uint16_t>(eventA - synthAEvents.events);
      uint16_t nextIndex = 0;
      const auto* nextEvent = macrosActive && macroContext.state.tension != 0
          ? nextPatternEvent(synthAEvents, eventIndex, nextIndex) : nullptr;
      triggerSynthStep_(0, *eventA, absoluteStartSubtick, false,
                        macrosActive ? &macroContext : nullptr, eventIndex,
                        nextEvent, nextIndex);
    }
    if (auditionSolo || (songMode_ && songVoiceState_[1] == SongVoiceState::Awaiting)) {
      // Deliberately silent while Song waits for the requested material.
    } else if (!draftMask_ && activeMaterial_[1].kind ==
               GroovePuterMaterial::MaterialKind::Melody) {
      if (s == nominalStep) {
        triggerPhraseOnsets_(1, absoluteTick, absoluteStartSubtick,
                             macrosActive ? &macroContext : nullptr);
      }
    } else if (const PhraseRuntime::RuntimeSynthEvent* eventB =
                   synthBEvents.eventForSourceStep(static_cast<uint8_t>(s));
               eventB != nullptr && eventB->startTick == barTick) {
      const uint16_t eventIndex = static_cast<uint16_t>(eventB - synthBEvents.events);
      uint16_t nextIndex = 0;
      const auto* nextEvent = macrosActive && macroContext.state.tension != 0
          ? nextPatternEvent(synthBEvents, eventIndex, nextIndex) : nullptr;
      triggerSynthStep_(1, *eventB, absoluteStartSubtick, false,
                        macrosActive ? &macroContext : nullptr, eventIndex,
                        nextEvent, nextIndex);
    }

    if (!drumsActive) continue;
    // Automation follows the grid once per step, even when all hits are early.
    if (s == nominalStep && barTick % 24 == 0) {
      applyDrumAutomationLanesForStep_(previewDrums && !draftMask_
          ? sceneManager_.getCurrentDrumPattern() : dSet, s);
    }
    for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
      const DrumStep& step = dSet.voices[v].steps[s];
      if (step.hit && timing.tick(step, v, s, barNumber) == barTick) {
        triggerDrumVoice_(v, step);
      }
    }
  }
}



// AudioTask stays on one core. Reading CCOUNT avoids thousands of timer
// calls per block. The desktop build does not emulate hardware stage timings.
static inline uint32_t renderCycles() {
#if defined(ESP32) || defined(ESP_PLATFORM)
  return esp_cpu_get_cycle_count();
#else
  return 0;
#endif
}

static inline uint32_t jobTimeUs() {
#if defined(ESP32) || defined(ESP_PLATFORM)
  return static_cast<uint32_t>(esp_timer_get_time());
#else
  return 0;
#endif
}

bool MiniAcid::dualAvailable() const {
  return drumWorker_ && drumWorker_->ready();
}

bool MiniAcid::setRenderMode(RenderMode mode) {
  if (isPlaying() || (mode == RenderMode::Dual && !dualAvailable())) return false;
  renderMode_.store(mode, std::memory_order_relaxed);
  return true;
}

// A job owns only the drum kit and its private effects until join. All
// sequencer actions, triggers, MIDI timestamps and sampler starts stay on
// AudioTask. No triggers or mix changes occur inside the submitted span.
struct MiniAcid::DrumBatch {
  MiniAcid& engine;
  PatternPublishingDrumVoice& drums;
  const float* trackVolumes;
  bool playbackMuteKick, playbackMuteSnare, playbackMuteHat, playbackMuteOpenHat;
  bool playbackMuteMidTom, playbackMuteHighTom, playbackMuteRim, playbackMuteClap;
  size_t count = 0;
  DspTiming::JobTimes times{};

  template<bool detailed>
  inline __attribute__((always_inline)) float dry(DspTiming::Cycles& cycles) {
    float drumsMix = 0.0f;
    // Engine-wide drum state must not depend on any individual mute.
    drums->beginSample();
    if constexpr (detailed) cycles.finish(DspTiming::Drums, renderCycles());
    if (!playbackMuteKick) {
      drumsMix += drums->processKick() * trackVolumes[(int)VoiceId::DrumKick];
      if constexpr (detailed) cycles.finish(DspTiming::Kick, renderCycles());
    }
    if (!playbackMuteSnare) {
      drumsMix += drums->processSnare() * trackVolumes[(int)VoiceId::DrumSnare];
      if constexpr (detailed) cycles.finish(DspTiming::Snare, renderCycles());
    }
    if (!playbackMuteHat) {
      drumsMix += drums->processHat() * trackVolumes[(int)VoiceId::DrumHatC];
      if constexpr (detailed) cycles.finish(DspTiming::ClosedHat, renderCycles());
    }
    if (!playbackMuteOpenHat) {
      drumsMix += drums->processOpenHat() * trackVolumes[(int)VoiceId::DrumHatO];
      if constexpr (detailed) cycles.finish(DspTiming::OpenHat, renderCycles());
    }
    if (!playbackMuteMidTom) {
      drumsMix += drums->processMidTom() * trackVolumes[(int)VoiceId::DrumTomM];
      if constexpr (detailed) cycles.finish(DspTiming::MidTom, renderCycles());
    }
    if (!playbackMuteHighTom) {
      drumsMix += drums->processPerc2() * trackVolumes[(int)VoiceId::DrumTomH];
      if constexpr (detailed) cycles.finish(DspTiming::HighTom, renderCycles());
    }
    if (!playbackMuteRim) {
      drumsMix += drums->processRim() * trackVolumes[(int)VoiceId::DrumRim];
      if constexpr (detailed) cycles.finish(DspTiming::Rim, renderCycles());
    }
    if (!playbackMuteClap) {
      drumsMix += drums->processClap() * trackVolumes[(int)VoiceId::DrumClap];
      if constexpr (detailed) cycles.finish(DspTiming::Clap, renderCycles());
    }
    return drumsMix;
  }

  inline float bus(float drumsMix) {
    drumsMix *= 0.60f * engine.liveDrumLevel;
    // DC blocker: y[n] = x[n] - x[n-1] + 0.995 * y[n-1]
    engine.dcBlockOut_ = drumsMix - engine.dcBlockPrev_ + 0.995f * engine.dcBlockOut_;
    engine.dcBlockPrev_ = drumsMix;
    drumsMix = engine.dcBlockOut_;

    // Drum Bus Processing
    drumsMix = engine.drumTransientShaper.process(drumsMix);
    drumsMix = engine.drumCompressor.process(drumsMix);
    drumsMix = engine.drumReverb.process(drumsMix);

    drumsMix = softLimit(drumsMix);
    return drumsMix;
  }

  static void render(void* context) {
    auto& batch = *static_cast<DrumBatch*>(context);
    batch.times.started = jobTimeUs();
    DspTiming::Cycles unused{};
    float* const frames = batch.engine.drumFrames_;
    // The bus owns only its filter/dynamics/reverb state. Run it in place
    // before returning this event-free span. No per-sample timing probes.
    for (size_t i = 0; i < batch.count; ++i) frames[i] = batch.dry<false>(unused);
    batch.times.voicesDone = jobTimeUs();
    for (size_t i = 0; i < batch.count; ++i) frames[i] = batch.bus(frames[i]);
    batch.times.finished = jobTimeUs();
  }
};

void MiniAcid::generateAudioBuffer(int16_t *buffer, size_t numSamples) {
  if (!buffer || numSamples == 0) return;

  const RenderMode mode = renderMode();
  perfStats.blockMode = mode;
  perfStats.jobTotals = {};
  perfStats.renderParts[DspTiming::ParallelFrames] = 0;
  // Test Tone Mode (Hardware diagnostic)
  if (testToneEnabled_) {
    for (size_t i = 0; i < numSamples; ++i) {
      testTonePhase_ += 440.0f / sampleRateValue;
      if (testTonePhase_ >= 1.0f) testTonePhase_ -= 1.0f;
      float val = sinf(2.0f * 3.14159265f * testTonePhase_) * 0.707f;
      // 1-bit triangular dither for test tone
      val += outputDither(ditherState_);
      if (val > 1.0f) val = 1.0f;
      if (val < -1.0f) val = -1.0f;
      buffer[i] = static_cast<int16_t>(val * 32767.0f);
    }
    captureAudioObservation_(buffer, numSamples);
    return;
  }

  updateTickIncrement();
  delay303.setBpm(bpmValue);
  delay3032.setBpm(bpmValue);

#if GROOVEPUTER_ENABLE_TAPE
  // Update tape controls only on change (avoids per-buffer control overhead spikes).
  const TapeState& tapeState = sceneManager_.currentScene().tape;
  const bool macroChanged =
      (tapeState.macro.wow != lastTapeMacro_.wow) ||
      (tapeState.macro.age != lastTapeMacro_.age) ||
      (tapeState.macro.sat != lastTapeMacro_.sat) ||
      (tapeState.macro.tone != lastTapeMacro_.tone) ||
      (tapeState.macro.crush != lastTapeMacro_.crush);
  const bool minimalChanged =
      (tapeState.space != lastTapeSpace_) ||
      (tapeState.movement != lastTapeMovement_) ||
      (tapeState.groove != lastTapeGroove_);
  const bool looperModeChanged = (tapeState.mode != lastTapeMode_);
  const bool looperSpeedChanged = (tapeState.speed != lastTapeSpeed_);
  const bool looperVolChanged = fabsf(tapeState.looperVolume - lastTapeLooperVolume_) > 0.0005f;

  if (!tapeControlCached_ || macroChanged) {
    tapeFX->applyMacro(tapeState.macro);
    lastTapeMacro_ = tapeState.macro;
  }
  if (!tapeControlCached_ || minimalChanged) {
    tapeFX->applyMinimalParams(tapeState.space, tapeState.movement, tapeState.groove);
    lastTapeSpace_ = tapeState.space;
    lastTapeMovement_ = tapeState.movement;
    lastTapeGroove_ = tapeState.groove;
  }
  if (!tapeControlCached_ || looperModeChanged) {
    tapeLooper->setMode(tapeState.mode);
    lastTapeMode_ = tapeState.mode;
  }
  if (!tapeControlCached_ || looperSpeedChanged) {
    tapeLooper->setSpeed(tapeState.speed);
    lastTapeSpeed_ = tapeState.speed;
  }
  if (!tapeControlCached_ || looperVolChanged) {
    tapeLooper->setVolume(tapeState.looperVolume);
    lastTapeLooperVolume_ = tapeState.looperVolume;
  }
  tapeControlCached_ = true;
#endif

#if GROOVEPUTER_ENABLE_SAMPLER
  const bool hasSampleStore = (sampleStore != nullptr);
#endif

  // Cache immutable-per-buffer flags
  const bool playbackMute303 = playbackTrackMuted_(0, mute303);
  const bool playbackMute303_2 = playbackTrackMuted_(1, mute303_2);
  const bool playbackMuteKick = playbackTrackMuted_(2, muteKick);
  const bool playbackMuteSnare = playbackTrackMuted_(3, muteSnare);
  const bool playbackMuteHat = playbackTrackMuted_(4, muteHat);
  const bool playbackMuteOpenHat = playbackTrackMuted_(5, muteOpenHat);
  const bool playbackMuteMidTom = playbackTrackMuted_(6, muteMidTom);
  const bool playbackMuteHighTom = playbackTrackMuted_(7, muteHighTom);
  const bool playbackMuteRim = playbackTrackMuted_(8, muteRim);
  const bool playbackMuteClap = playbackTrackMuted_(9, muteClap);
  // Muted lanes skip their render calls. Discard the new cymbal's long
  // tail at the block boundary so it cannot restart on unmute.
  if (playbackMuteHighTom) drums->stopPerc2Cymbal();

  const float* trackVolumes = sceneManager_.currentScene().trackVolumes;
#if GROOVEPUTER_ENABLE_TAPE
  const bool looperActive = (tapeState.mode != TapeMode::Stop);
  const bool tapeFxEnabled = tapeState.fxEnabled;
#endif
  AudioDiagnostics& diag = AudioDiagnostics::instance();
  const bool diagEnabled = diag.isEnabled();

#if GROOVEPUTER_ENABLE_TAPE
  // FX safety guard: if previous callback was near/over budget, reduce FX wet path
  // first (Tape/Looper) to avoid audible underruns, then recover gradually.
  const float cpuLoad = perfStats.cpuAudioPctIdeal;
  const uint32_t underrunsNow = perfStats.audioUnderruns;
  const bool underrunAdvanced = (underrunsNow != lastUnderrunCount_);
  lastUnderrunCount_ = underrunsNow;
  const bool hardOverload = underrunAdvanced || (cpuLoad > 99.0f);
  const bool nearOverload = (cpuLoad > 92.0f);
  if (hardOverload) {
    fxSafetyMix_ -= 0.20f;
    fxSafetyHold_ = 80; // hold ~80 buffers before full recovery
  } else if (nearOverload) {
    fxSafetyMix_ -= 0.06f;
    fxSafetyHold_ = 40;
  } else {
    if (fxSafetyHold_ > 0) {
      fxSafetyHold_--;
    } else {
      fxSafetyMix_ += 0.01f;
    }
  }
  if (fxSafetyMix_ < 0.35f) fxSafetyMix_ = 0.35f;
  if (fxSafetyMix_ > 1.0f) fxSafetyMix_ = 1.0f;

#endif
  DrumBatch batch{*this, drums, trackVolumes, playbackMuteKick, playbackMuteSnare,
                  playbackMuteHat, playbackMuteOpenHat, playbackMuteMidTom,
                  playbackMuteHighTom, playbackMuteRim, playbackMuteClap};
  const bool dual = mode == RenderMode::Dual && dualAvailable();
  size_t nextSpan = 0;
  size_t pending = 0;
  uint32_t parallelFrames = 0;
  DspTiming::Cycles cycles{};
  bool haveDrumRetrig = false;
  uint32_t lastSubtick = 0;

  for (size_t i = 0; i < numSamples; ++i) {
    if (playing) {
      tickPhaseAccum_ += tickPhaseInc_;
      const bool tickDue = tickPhaseAccum_ >= 0x100000000ULL;
      if (tickDue) {
        uint32_t ticksToAdvance = (uint32_t)(tickPhaseAccum_ >> 32);
        tickPhaseAccum_ &= 0xFFFFFFFFULL;
        
        while (ticksToAdvance--) {
          ++currentTick_;
          advanceTick();
        }
      }
      // New drum repeats can only start at a step. Existing counters still
      // run at sample resolution, including repeats carried into this block.
      if (i == 0 || tickDue) {
        haveDrumRetrig = false;
        for (const auto& repeat : retrigDrums_) haveDrumRetrig |= repeat.active;
      }
      const uint32_t absoluteSubtick = currentAbsoluteSubtick_();
      if (i == 0 || absoluteSubtick != lastSubtick) {
        lastSubtick = absoluteSubtick;
        for (int synth = 0; synth < NUM_303_VOICES; ++synth) {
          auto& state = patternPlaybackState_[synth];
          if (state.hasReleaseDue(absoluteSubtick)) {
            consumePatternPlaybackActions_(synth, state.releaseDue(absoluteSubtick));
          }
        }
      }
    }

    float sample303 = 0.0f;

    // Retrig Logic. Legacy sample counters keep only timing authority;
    // RuntimeSynthPlaybackState owns the logical Release/Start decision and
    // the common consumer fans it to both internal synth and Pattern MIDI.
    if (playing && retrigA_.active) {
      if (--retrigA_.counter <= 0 && retrigA_.countRemaining > 0) {
        consumePatternPlaybackActions_(
            0, patternPlaybackState_[0].acceptRetrigger(patternRetrigEvent_[0]));
        retrigA_.counter = retrigA_.interval;
        retrigA_.countRemaining--;
        if (retrigA_.countRemaining <= 0) retrigA_.active = false;
      }
    }
    if (playing && retrigB_.active) {
      if (--retrigB_.counter <= 0 && retrigB_.countRemaining > 0) {
        consumePatternPlaybackActions_(
            1, patternPlaybackState_[1].acceptRetrigger(patternRetrigEvent_[1]));
        retrigB_.counter = retrigB_.interval;
        retrigB_.countRemaining--;
        if (retrigB_.countRemaining <= 0) retrigB_.active = false;
      }
    }
    if (playing && haveDrumRetrig && currentStepIndex >= 0)
    for (int v = 0; v < NUM_DRUM_VOICES; ++v) {
        if (retrigDrums_[v].active) {
             if (--retrigDrums_[v].counter <= 0 && retrigDrums_[v].countRemaining > 0) {
                 const DrumPatternSet* preview = auditionDrums_();
                 const DrumPattern& pattern = preview ? preview->voices[v] : activeDrumPattern(v);
                 const DrumStep& step = pattern.steps[currentStepIndex];
                 bool accent = step.accent;
                 uint8_t trigVelocity = step.velocity;

                 // FLAM: a single lighter secondary hit.
                 if (retrigDrums_[v].flamGhostVelocity > 0 && retrigDrums_[v].rollTotal == 0) {
                     trigVelocity = retrigDrums_[v].flamGhostVelocity;
                 }

                 // ROLL: crescendo across scheduled retrigs.
                 if (retrigDrums_[v].rollTotal > 0) {
                     const int total = retrigDrums_[v].rollTotal;
                     const int done = total - retrigDrums_[v].countRemaining; // 0..total-1
                     const float t = (total <= 1) ? 1.0f : (float)done / (float)(total - 1);
                     const int startV = std::max(1, (int)step.velocity * 60 / 100);
                     const int endV = std::min(127, (int)step.velocity + 20);
                     int vel = startV + (int)((endV - startV) * t + 0.5f);
                     if (vel < 1) vel = 1;
                     if (vel > 127) vel = 127;
                     trigVelocity = (uint8_t)vel;
                 }

                 switch(v) {
                     case kDrumKickVoice: if (!playbackMuteKick) { drums->triggerKick(accent, trigVelocity);
#if GROOVEPUTER_ENABLE_SAMPLER
if(sampleStore) samplerTrack->triggerPad(0, accent?1.0f:0.6f, *sampleStore, step.fx == (uint8_t)StepFx::Reverse);
#endif
 } break;
                     case kDrumSnareVoice: if (!playbackMuteSnare) { drums->triggerSnare(accent, trigVelocity);
#if GROOVEPUTER_ENABLE_SAMPLER
if(sampleStore) samplerTrack->triggerPad(1, accent?1.0f:0.6f, *sampleStore, step.fx == (uint8_t)StepFx::Reverse);
#endif
 } break;
                     case kDrumHatVoice: if (!playbackMuteHat) { drums->triggerHat(accent, trigVelocity);
#if GROOVEPUTER_ENABLE_SAMPLER
if(sampleStore) samplerTrack->triggerPad(2, accent?1.0f:0.6f, *sampleStore, step.fx == (uint8_t)StepFx::Reverse);
#endif
 } break;
                     case kDrumOpenHatVoice: if (!playbackMuteOpenHat) { drums->triggerOpenHat(accent, trigVelocity);
#if GROOVEPUTER_ENABLE_SAMPLER
if(sampleStore) samplerTrack->triggerPad(3, accent?1.0f:0.6f, *sampleStore, step.fx == (uint8_t)StepFx::Reverse);
#endif
 } break;
                     case kDrumMidTomVoice: if (!playbackMuteMidTom) { drums->triggerMidTom(accent, trigVelocity);
#if GROOVEPUTER_ENABLE_SAMPLER
if(sampleStore) samplerTrack->triggerPad(4, accent?1.0f:0.6f, *sampleStore, step.fx == (uint8_t)StepFx::Reverse);
#endif
 } break;
                     case kDrumHighTomVoice: if (!playbackMuteHighTom) { drums->triggerPerc2(retrigDrums_[v].cymbal, accent, trigVelocity);
#if GROOVEPUTER_ENABLE_SAMPLER
if(sampleStore) samplerTrack->triggerPad(5, accent?1.0f:0.6f, *sampleStore, step.fx == (uint8_t)StepFx::Reverse);
#endif
 } break;
                     case kDrumRimVoice: if (!playbackMuteRim) { drums->triggerRim(accent, trigVelocity);
#if GROOVEPUTER_ENABLE_SAMPLER
if(sampleStore) samplerTrack->triggerPad(6, accent?1.0f:0.6f, *sampleStore, step.fx == (uint8_t)StepFx::Reverse);
#endif
 } break;
                     case kDrumClapVoice: if (!playbackMuteClap) { drums->triggerClap(accent, trigVelocity);
#if GROOVEPUTER_ENABLE_SAMPLER
if(sampleStore) samplerTrack->triggerPad(7, accent?1.0f:0.6f, *sampleStore, step.fx == (uint8_t)StepFx::Reverse);
#endif
 } break;
                 }
                 retrigDrums_[v].counter = retrigDrums_[v].interval;
                 retrigDrums_[v].countRemaining--;
                 if (retrigDrums_[v].countRemaining <= 0) retrigDrums_[v].active = false;
             }
        }
    }

    if (dual && playing && i == nextSpan) {
      size_t count = DrumSpan::beforeTick(numSamples - i, tickPhaseAccum_, tickPhaseInc_);
      if (haveDrumRetrig) {
        for (const auto& repeat : retrigDrums_) {
          if (repeat.active) count = DrumSpan::beforeRepeat(count, repeat.counter);
        }
      }
      nextSpan = i + count;
      if (count >= DrumSpan::kMinJob) {
        batch.count = count;
        // Only a rejected job is safe to render inline. Never retry or
        // reclaim an accepted job while CPU0 still owns the drum state.
        batch.times.submitted = jobTimeUs();
        if (drumWorker_->submit(DrumBatch::render, &batch)) pending = count;
      }
    }

    cycles.start(renderCycles());
    // Synth voices are instruments as well as sequencer voices. Their envelopes
    // must be rendered while transport is stopped so live NoteOn/NoteOff reaches
    // the audio output and release tails can complete naturally.
    if (!playbackMute303 && synthVoices_[0]) {
      float v = synthVoices_[0]->process() * 0.5f;
      v = distortion303.process(v);
      v *= trackVolumes[(int)VoiceId::SynthA];
      sample303 += delay303.process(v);
    } else delay303.process(0.0f);
    cycles.finish(DspTiming::SynthA, renderCycles());
    if (!playbackMute303_2 && synthVoices_[1]) {
      float v = synthVoices_[1]->process() * 0.5f;
      v = distortion3032.process(v);
      v *= trackVolumes[(int)VoiceId::SynthB];
      sample303 += delay3032.process(v);
    } else delay3032.process(0.0f);
    cycles.finish(DspTiming::SynthB, renderCycles());
    if (dxLocalNote_ >= 0 || dxTailSamples_ > 0) {
      sample303 += dxVoice_->process() * 0.35f;
      if (dxTailSamples_ > 0) --dxTailSamples_;
    }
    cycles.finish(DspTiming::Dx, renderCycles());

    const bool parallel = pending != 0;
    if (parallel) {
      synthFrames_[batch.count - pending] = sample303;
      if (--pending) continue;
      const uint32_t waitStart = cycles.last;
      const auto joinStart = jobTimeUs();
      drumWorker_->join();
      const auto joined = jobTimeUs();
      cycles.finish(DspTiming::Drums, renderCycles());
      cycles.elapsed[DspTiming::JoinWait] += cycles.last - waitStart;
      perfStats.jobTotals.add(batch.times, joinStart, joined, currentStepIndex + 1);
      parallelFrames += batch.count;
    }

    // Finish this span in sample order before the next tick or drum hit.
    // The sampler, vocal, tape, master filter and dither have one owner.
    const size_t frames = parallel ? batch.count : 1;
    for (size_t j = 0; j < frames; ++j) {
      float sample = 0.0f;
      float drumsMix = 0.0f;
      float samplerSample = 0.0f;
      if (parallel) sample303 = synthFrames_[j];
      // The stopped transport still monitors a locally triggered one-shot.
      if (playing || liveDrumFrames_) {
        if (!playing) --liveDrumFrames_;
        if (parallel) {
          drumsMix = drumFrames_[j];
        } else {
          const float dry = mode == RenderMode::Detail ? batch.dry<true>(cycles)
                                                      : batch.dry<false>(cycles);
          if (mode != RenderMode::Detail) cycles.finish(DspTiming::Drums, renderCycles());
          drumsMix = batch.bus(dry);
        }
        sample += drumsMix;
      }
      sample += sample303;
      cycles.finish(DspTiming::Effects, renderCycles());

#if GROOVEPUTER_ENABLE_SAMPLER
      if (hasSampleStore) {
        // Tick/retrig dispatch above can start a sampler voice at this exact
        // frame. Render only after those triggers so the WAV stays aligned with
        // the built-in drum instead of slipping by one 512-frame audio block.
        samplerTrack->processFrame(samplerSample, *sampleStore);
        sample += samplerSample;
      }
#endif
      float vocalSample = 0.0f;
      if (!voiceTrackMuted_ && vocalSynth_.isActive()) {
        vocalSample = voiceCompressor_.process(vocalSynth_.process());
      }
      sample += vocalSample;
      cycles.finish(DspTiming::Other, renderCycles());

      if (diagEnabled) {
#if GROOVEPUTER_ENABLE_TAPE
        diag.trackSource(sample303, drumsMix, samplerSample, 0.0f, vocalSample, tapeLooper->getPeak(), 0.0f);
#else
        diag.trackSource(sample303, drumsMix, samplerSample, 0.0f, vocalSample, 0.0f, 0.0f);
#endif
      }
#if GROOVEPUTER_ENABLE_TAPE
      if (looperActive) {
        float loopSample = 0.0f;
        tapeLooper->process(sample, &loopSample);
        if (tapeLooper->hasLoop() && tapeState.mode == TapeMode::Play) {
          // Crossfade live↔loop to prevent dissonant doubling.
          // loopSample already has looperVolume baked in.
          float lv = std::min(tapeState.looperVolume, 1.0f);
          sample = sample * (1.0f - lv) + loopSample;
        } else {
          sample += loopSample * fxSafetyMix_;
        }
      }
      if (tapeFxEnabled) {
        float wet = tapeFX->process(sample);
        sample = sample + (wet - sample) * fxSafetyMix_;
      }

#endif
      sample *= 0.65f;
      masterOutputLpState_ += masterOutputLpAlpha_ * (sample - masterOutputLpState_);
      sample = masterOutputLpState_;
      float dcIn = sample;
      float dcOut = dcIn - dcBlockX1_ + 0.995f * dcBlockY1_;
      dcBlockX1_ = dcIn; dcBlockY1_ = dcOut;
      float preLimiter = dcOut;
      float limited = softLimit(dcOut);
      float vol = params[static_cast<int>(MiniAcidParamId::MainVolume)].value();
      if (vol < 0.0f) vol = 0.0f;
      if (vol > 1.8f) vol = 1.8f;
      float finalSample = softLimit(limited * vol);
      finalSample += outputDither(ditherState_);
      if (finalSample > 1.0f) finalSample = 1.0f;
      if (finalSample < -1.0f) finalSample = -1.0f;
      if (diagEnabled) diag.accumulate(preLimiter, limited);
      buffer[i + 1 - frames + j] = (int16_t)(finalSample * 32767.0f);
      cycles.finish(DspTiming::Effects, renderCycles());
    }
  }

#if defined(ESP32) || defined(ESP_PLATFORM)
  perfStats.renderParts = cycles.microseconds(esp_rom_get_cpu_ticks_per_us());
#endif
  perfStats.renderParts[DspTiming::CoreDrums] = perfStats.jobTotals.voices + perfStats.jobTotals.fx;
  perfStats.renderParts[DspTiming::ParallelFrames] = parallelFrames;

#if GROOVEPUTER_ENABLE_TAPE
  // Tape looper can change mode internally (e.g. REC->PLAY, safety DUB->PLAY).
  // Mirror it back into scene state so UI/state remain consistent.
  if (tapeState.mode != tapeLooper->mode()) {
    sceneManager_.currentScene().tape.mode = tapeLooper->mode();
    lastTapeMode_ = tapeLooper->mode();
  }

#endif
  captureAudioObservation_(buffer, numSamples);
  if (diagEnabled) diag.flushIfReady(millis());
}

void MiniAcid::captureAudioObservation_(const int16_t* buffer, size_t count) {
  uint16_t peak = 0;
  for (size_t i = 0; i < count; ++i) {
    const int32_t value = buffer[i];
    const uint16_t magnitude = static_cast<uint16_t>(value < 0 ? -value : value);
    if (magnitude > peak) peak = magnitude;
  }
  lastAudioPeak_.store(peak, std::memory_order_relaxed);
#if GROOVEPUTER_ENABLE_WAVEFORM
  if (waveState_.load(std::memory_order_acquire) == WaveState::Requested) {
    auto& wave = waveformBuffers_[waveReadIndex_ ^ 1u];
    constexpr size_t points = WaveformBuffer::kPoints;
    const size_t n = std::min(count, static_cast<size_t>(AUDIO_BUFFER_SAMPLES));
    wave.count = std::min(n, points);
    if (n <= points) {
      memcpy(wave.data, buffer, n * sizeof(int16_t));
    } else if (n == 4 * points) {
      // Fixed stride for the regular Cardputer block.
      for (size_t i = 0; i < points; ++i) {
        const int16_t* p = buffer + 4 * i;
        wave.data[i] = (p[0] + p[1] + p[2] + p[3]) / 4;
      }
    } else {
      // Adjacent buckets cover the entire block, including a partial tail.
      size_t begin = 0;
      for (size_t i = 0; i < points; ++i) {
        const size_t end = (i + 1) * n / points;
        int32_t sum = 0;
        for (size_t j = begin; j < end; ++j) sum += buffer[j];
        wave.data[i] = sum / static_cast<int32_t>(end - begin);
        begin = end;
      }
    }
    waveState_.store(WaveState::Ready, std::memory_order_release);
  }
#endif
}

void MiniAcid::randomize303Pattern(int voiceIndex) {
  if (!GroovePuterState::legacyGenerationAllowed()) return;
  int idx = clamp303Voice(voiceIndex);
  hardBarrierPatternPlayback_(idx);
  // Use the complete compiled genre profile. GrooveRecipe is a compact legacy
  // view and cannot represent pitch, articulation or microtiming parameters.
  const GenerativeParams& genreParams =
      genreManager_.getCompiledGenerativeParams();
  auto behavior = genreManager_.getBehavior();
  if (genreManager_.generativeMode() == GenerativeMode::Reggae) {
    // Reggae split: bass anchors downbeats, lead handles offbeat movement.
    if (idx == 0) {
      behavior.stepMask = 0x1111;
      behavior.motifLength = 2;
      behavior.avoidClusters = true;
      behavior.forceOctaveJump = false;
    } else {
      behavior.stepMask = 0xAAAA;
      behavior.motifLength = 4;
      behavior.avoidClusters = false;
      behavior.forceOctaveJump = false;
    }
  }
  modeManager_.generatePattern(editSynthPattern(idx), bpmValue, genreParams, behavior, idx);
}

void MiniAcid::setParameter(MiniAcidParamId id, float value) {
  if (id == MiniAcidParamId::MainVolume) masterBeforeLearn_ = -1.f;
  params[static_cast<int>(id)].setValue(value);
  
  // Update real-time DSP parameters for voice
  if (id == MiniAcidParamId::VoicePitch) vocalSynth_.setPitch(value);
  else if (id == MiniAcidParamId::VoiceSpeed) vocalSynth_.setSpeed(value);
  else if (id == MiniAcidParamId::VoiceRobotness) vocalSynth_.setRobotness(value);
  else if (id == MiniAcidParamId::VoiceVolume) vocalSynth_.setVolume(value);
}

void MiniAcid::adjustParameter(MiniAcidParamId id, int steps) {
  params[static_cast<int>(id)].addSteps(steps);
  setParameter(id, params[static_cast<int>(id)].value());
}

void MiniAcid::randomizeDrumPattern() {
  if (!GroovePuterState::legacyGenerationAllowed()) return;
  const GenerativeParams& genreParams =
      genreManager_.getCompiledGenerativeParams();
  const auto behavior = genreManager_.getBehavior();
  modeManager_.generateDrumPattern(
      sceneManager_.editCurrentDrumPattern(), genreParams, behavior);
}

void MiniAcid::randomizeDrumVoice(int voiceIndex) {
  if (!GroovePuterState::legacyGenerationAllowed()) return;
  int idx = clampDrumVoice(voiceIndex);
  const GenerativeParams& genreParams =
      genreManager_.getCompiledGenerativeParams();
  const auto behavior = genreManager_.getBehavior();
  modeManager_.generateDrumVoice(
      sceneManager_.editCurrentDrumPattern().voices[idx], idx,
      genreParams, behavior);
}

// Helper to clear a step for REST
void MiniAcid::clear303Step(int stepIndex, int synthIndex) {
    if (synthIndex < 0 || synthIndex > 1) return;
    SynthPattern& pattern = sceneManager_.editCurrentSynthPattern(synthIndex);
    if (stepIndex >= 0 && stepIndex < SynthPattern::kSteps) {
        pattern.steps[stepIndex].note = -1;  // REST
        pattern.steps[stepIndex].slide = false;
        pattern.steps[stepIndex].accent = false;
        pattern.steps[stepIndex].ghost = false;
        pattern.steps[stepIndex].probability = 100;
        pattern.steps[stepIndex].fx = 0;
        pattern.steps[stepIndex].fxParam = 0;
    }
}

void MiniAcid::randomizeDrumPatternChaos() {
  if (!GroovePuterState::legacyGenerationAllowed()) return;
  const GenerativeParams& genreParams =
      genreManager_.getCompiledGenerativeParams();

  // Scramble structural placement while retaining bounded genre parameters.
  DrumPatternSet& patternSet = sceneManager_.editCurrentDrumPattern();
  for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
      // Use random behavior for each voice for "chaos"
      GenreBehavior chaosBehavior;
      chaosBehavior.stepMask = (uint16_t)(rand() % 0xFFFF);
      chaosBehavior.motifLength = (uint16_t)(1 + (rand() % 8));
      chaosBehavior.useMotif = (rand() % 100 < 50);
      chaosBehavior.avoidClusters = (rand() % 100 < 50);
      chaosBehavior.allowChromatic = true;
      chaosBehavior.forceOctaveJump = true;
      
      modeManager_.generateDrumVoice(patternSet.voices[v], v, genreParams, chaosBehavior);
  }
}

void MiniAcid::regeneratePatternsWithGenre() {
  if (!GroovePuterState::legacyGenerationAllowed()) return;
  // NOTE: applyTexture is NOT called here - it's applied separately by UI on texture change
  // This prevents double-application which would cause delta-bias drift
  syncGrooveModeToGenre();

  AtlasRuntimeMetadata atlasMetadata{};
  if (AtlasRuntime::applyRecipe(
          genreManager_.recipe(), 0,
          editSynthPattern(0), editSynthPattern(1),
          sceneManager_.editCurrentDrumPattern(), &atlasMetadata)) {
    // GF2-I1/I2: this is a material owner only. Tempo belongs to the
    // generation request that resolved it from the profile corridor, and
    // swing belongs to the musician's FEEL settings. Atlas BPM and swing stay
    // readable provenance for diagnostics and corpus review.
    LOG_PLATFORM_DEBUG("  - Atlas recipe applied: %s %s bpm=%u swing=%u\n",
              atlasMetadata.displayName, atlasMetadata.slotId,
              static_cast<unsigned>(atlasMetadata.bpm),
              static_cast<unsigned>(atlasMetadata.swingPercent));
    return;
  }

  const GenerativeParams& genreParams =
      genreManager_.getCompiledGenerativeParams();
  const auto behavior = genreManager_.getBehavior();

  // Regenerate synth patterns using the complete compiled genre profile.
  // Voice 0 = bass (low, repetitive), Voice 1 = lead/arp (high, melodic)
  auto bassBehavior = behavior;
  auto leadBehavior = behavior;
  if (genreManager_.generativeMode() == GenerativeMode::Reggae) {
    // Bass breathes on downbeats, skank/lead stays offbeat.
    bassBehavior.stepMask = 0x1111;
    bassBehavior.motifLength = 2;
    bassBehavior.avoidClusters = true;
    bassBehavior.forceOctaveJump = false;

    leadBehavior.stepMask = 0xAAAA;
    leadBehavior.motifLength = 4;
    leadBehavior.avoidClusters = false;
    leadBehavior.forceOctaveJump = false;
  }
  modeManager_.generatePattern(
      editSynthPattern(0), bpmValue, genreParams, bassBehavior, 0); // Bass
  modeManager_.generatePattern(
      editSynthPattern(1), bpmValue, genreParams, leadBehavior, 1); // Lead

  // Regenerate drum pattern
  modeManager_.generateDrumPattern(
      sceneManager_.editCurrentDrumPattern(), genreParams, behavior);
}

void MiniAcid::syncGrooveModeToGenre() {
  const GrooveboxMode linkedMode =
      GenreManager::grooveboxModeForRecipe(
          genreManager_.recipe(), genreManager_.generativeMode());
  if (sceneManager_.getMode() != linkedMode) {
    LOG_PLATFORM_DEBUG("  - MiniAcid::syncGrooveModeToGenre: mode realigned to genre (%d)\n",
              static_cast<int>(linkedMode));
  }
  setGrooveboxMode(linkedMode);
}

void MiniAcid::toggleAudioDiag() {
  bool enabled = !AudioDiagnostics::instance().isEnabled();
  AudioDiagnostics::instance().enable(enabled);
  Serial.printf("[DIAG] Audio diagnostics %s\n", enabled ? "ENABLED" : "DISABLED");
}

void MiniAcid::setGrooveboxMode(GrooveboxMode mode) {
  sceneManager_.setMode(mode);
  modeManager_.setModeLocal(mode);
  syncModeToVoices();
}

void MiniAcid::activateCommittedGrooveboxModeRuntime(GrooveboxMode mode) {
  // SceneManager already contains the committed mode. ACTIVATE only publishes
  // the matching DSP/runtime state and therefore owns no persistence revision.
  modeManager_.setModeLocal(mode);
  syncModeToVoices();
}

void MiniAcid::syncModeToVoices() {
  GrooveboxMode mode = sceneManager_.getMode();
  const ModeConfig& cfg = modeManager_.config();
  
  if (synthVoices_[0]) {
    synthVoices_[0]->setMode(mode);
    if (TB303Voice* v303 = tb303Voice(0)) {
      v303->setSubOscillator(cfg.dsp.subOscillator);
      v303->setNoiseAmount(cfg.dsp.noiseAmount);
    }
  }
  
  if (synthVoices_[1]) {
    synthVoices_[1]->setMode(mode);
    if (TB303Voice* v303 = tb303Voice(1)) {
      v303->setSubOscillator(cfg.dsp.subOscillator);
      v303->setNoiseAmount(cfg.dsp.noiseAmount);
    }
  }
  
  if (drums) {
    drums->setLoFiMode(cfg.dsp.lofiDrums);
    drums->setLoFiAmount(0.4f);
  }
}

GrooveboxMode MiniAcid::grooveboxMode() const {
  return sceneManager_.getMode();
}

void MiniAcid::toggleGrooveboxMode() {
  modeManager_.toggle();
}

void MiniAcid::setGrooveFlavor(int flavor) {
  sceneManager_.setGrooveFlavor(flavor);
  const int flv = sceneManager_.getGrooveFlavor();
  modeManager_.setFlavorLocal(flv);

  // Flavor selection is metadata-only. Sound mutation belongs to explicit
  // Genre MATERIALIZE/APPLY and must not be hidden behind Project settings.
}

int MiniAcid::grooveFlavor() const {
  return sceneManager_.getGrooveFlavor();
}

void MiniAcid::shiftGrooveFlavor(int delta) {
  int flavor = sceneManager_.getGrooveFlavor() + delta;
  while (flavor < 0) flavor += 5;
  while (flavor >= 5) flavor -= 5;
  setGrooveFlavor(flavor);
}

std::string MiniAcid::currentSceneName() const {
  if (!sceneStorage_) return {};
  return sceneStorage_->getCurrentSceneName();
}

bool MiniAcid::sceneNameTaken(const std::string& name) const {
  if (!sceneStorage_) return true;  // fail closed: no storage, no New
  return sceneStorage_->sceneNameTaken(name);
}

std::vector<std::string> MiniAcid::availableSceneNames() const {
  if (!sceneStorage_) return {};
  std::vector<std::string> names = sceneStorage_->getAvailableSceneNames();
  std::sort(names.begin(), names.end());
  names.erase(std::unique(names.begin(), names.end()), names.end());
  return names;
}

namespace {
bool prepareLoadedMelodies(const Scene& scene, uint8_t slotA, uint8_t slotB,
    PhraseRuntime::RuntimeSynthEventBuffer (&prepared)[2]) {
  const uint8_t slots[] = {slotA, slotB};
  for (uint8_t voice = 0; voice < 2; ++voice) {
    if (scene.materialSlots[voice][slots[voice]].kind !=
        GroovePuterMaterial::MaterialKind::Melody) continue;
    const GroovePuterMaterial::MaterialAddress address{voice, slots[voice]};
    if (!MelodyPromotion::loadMaterial(MelodyPromotion::defaultFileSystem(),
          PatternPagingService::currentProjectName(), address, prepared[voice])) return false;
  }
  return true;
}
}

bool MiniAcid::loadSceneByName(const std::string& name) {
  if (!sceneStorage_) {
    Serial.println("[LoadScene] ERROR: sceneStorage_ is null");
    return false;
  }
  
  GP_MARK(SceneLoad, 1);
  Serial.printf("[LoadScene] Starting load for: %s\n", name.c_str());
  // Do not auto-save here: filesystem writes can stall UX/audio path on constrained devices.
  // Scene persistence is explicit via Save/Save As.
  std::string previousName = sceneStorage_->getCurrentSceneName();
  
  GP_MARK(SceneLoad, 2);
  if (!sceneStorage_->beginSceneLoad(name)) {
    Serial.printf("[LoadScene] Failed to select scene: %s\n", name.c_str());
    return false;
  }

  PhraseRuntime::RuntimeSynthEventBuffer prepared[2]{};
  const SceneSynthPreparation prepare = [&](const Scene& candidate, uint8_t a, uint8_t b) {
    return prepareLoadedMelodies(candidate, a, b, prepared);
  };
  bool recoveredAuto = false;
  bool loaded = false;
  if (sceneStorage_->hasSceneAuto()) {
    GP_MARK(SceneLoad, 3);
    recoveredAuto = sceneStorage_->readSceneAuto(sceneManager_, prepare, true);
    loaded = recoveredAuto;
  }
  if (!loaded) {
    GP_MARK(SceneLoad, 4);
    loaded = sceneStorage_->readScene(sceneManager_, prepare, true);
  }
  Serial.printf("[LoadScene] loaded=%d recovery=%d\n",
                loaded ? 1 : 0, recoveredAuto ? 1 : 0);
  // String-based fallback REMOVED - causes OOM on DRAM-only devices
  
  if (!loaded) {
    Serial.printf("[LoadScene] FAILED - reverting to: %s\n", previousName.c_str());
    sceneStorage_->restoreSceneSelection(previousName);
    return false;
  }
  savedProjectAvailable_ = true;
  lastSceneLoadRecoveredAutosave_ = recoveredAuto;
  // Invalidate session origin only after a successful replacement.
  clearGeneratedSynthAOrigin();
  clearGeneratedPatternHarmony();
  clearGeneratedPhraseRecipe();
  clearReuseMarks();

  GroovePuterRhythm::QuantizedGenerationDetail::cancelPendingGenerationActivation(*this);
  invalidateSessionNextForProjectChange();
  hardBarrierPatternPlayback_();
  // JSON stores project state, while page files own material kinds/identities
  // and Melody files own the full event timeline. Restore the same layers as
  // cold boot, and discard session buffers from the preceding project first.
  resetWorkingMaterialForProjectChange_();
  songMode_ = false;
  setCurrentPage(0);
  hydrateAcceptedMaterialAtBoot_(prepared);
  GP_MARK(SceneLoad, 5);
  Serial.println("[LoadScene] Applying scene state...");
  applySceneStateFromManager();
  const int residentPage = PatternPagingService::activePageIndex();
  GP_MARK(SceneLoad, 6);
  if (!rebuildPatternRuntimeEventBank() ||
      patternRuntimeBank_.pageIdentity() != residentPage) {
    patternRuntimeBank_.invalidatePageIdentity();
    Serial.println("[LoadScene] runtime Pattern bank publication failed");
    return false;
  }
  setCurrentPage(static_cast<int8_t>(residentPage));
  GP_MARK(SceneLoad, 7);
  Serial.println("[LoadScene] SUCCESS");
  return true;
}

bool MiniAcid::saveSceneAs(const std::string& name) {
  if (!sceneStorage_ || draftMask_ || name.empty()) return false;
  const std::string previousName = sceneStorage_->getCurrentSceneName();
  if (name == previousName) return saveSceneToStorage();
  GP_MARK(SceneSave, 1);
  // Select in RAM only. Opening an existing name here used to publish the
  // boot pointer even before its pages had been copied.
  sceneStorage_->restoreSceneSelection(name);
  const std::string targetName = sceneStorage_->getCurrentSceneName();
  if (SceneStorage::sameSceneName(previousName, targetName)) {
    sceneStorage_->restoreSceneSelection(previousName);
    return false;
  }
  GP_MARK(SceneSave, 2);
  syncSceneStateToManager();
  if (PatternPagingService::saveProject(*sceneStorage_, sceneManager_, currentPageIndex(), previousName)) {
    savedProjectAvailable_ = true;
    lastSceneLoadRecoveredAutosave_ = false;
    GP_MARK(SceneSave, 4);
    return true;
  }
  if (!sceneStorage_->setCurrentSceneName(previousName)) {
    sceneStorage_->restoreSceneSelection(previousName);
  }
  return false;
}

MiniAcid::NewProjectResult MiniAcid::createBlankProject(const std::string& name) {
  if (!sceneStorage_ || draftMask_) return NewProjectResult::SaveFailed;
  if (!PatternPagingService::finishPendingCopy(*sceneStorage_)) return NewProjectResult::SaveFailed;
  if (sceneNameTaken(name)) return NewProjectResult::NameTaken;

  const std::string previousName = sceneStorage_->getCurrentSceneName();
  // This selection is for the synchronous write. It publishes neither the
  // boot pointer nor a resident page and does not run legacy page migration.
  sceneStorage_->restoreSceneSelection(name);
  SceneManager candidate = SceneManager::prepareBlankScene();
  const bool pageSaved = PatternPagingService::saveInitialProjectPage(candidate.currentScene());
  if (!pageSaved || !sceneStorage_->writeScene(candidate)) {
    // A failed page write owns no published page to remove.
    if (pageSaved) PatternPagingService::discardInitialProjectPage();
    sceneStorage_->restoreSceneSelection(previousName);
    return NewProjectResult::SaveFailed;
  }

  GroovePuterRhythm::QuantizedGenerationDetail::cancelPendingGenerationActivation(*this);
  sceneStorage_->recordRecovery(nullptr);
  activateBlankProject_(std::move(candidate));
  return NewProjectResult::Created;
}

void MiniAcid::activateBlankProject_(SceneManager&& candidate) {
  invalidateSessionNextForProjectChange();
  hardBarrierPatternPlayback_();
  resetWorkingMaterialForProjectChange_();
  clearGeneratedSynthAOrigin();
  clearGeneratedPatternHarmony();
  clearGeneratedPhraseRecipe();
  clearReuseMarks();
  sceneManager_.publishBlankScene(std::move(candidate));
#if defined(ARDUINO) || !GROOVEPUTER_ENABLE_SAMPLER
  GroovePuterSampler::clearSceneSampleReferences();
#endif
  PatternPagingService::resetLoadedPageIndex();
  patternRuntimeBank_.clear();
  patternRuntimeBank_.publishPageIdentity(0);
  setCurrentPage(0);
  applySceneStateFromManager();
  savedProjectAvailable_ = true;
  lastSceneLoadRecoveredAutosave_ = false;
}

bool MiniAcid::createNewSceneWithName(const std::string& name) {
  if (!sceneStorage_ || draftMask_) return false;
  const std::string previousName = sceneStorage_->getCurrentSceneName();
  if (name != previousName) return createBlankProject(name) == NewProjectResult::Created;

  SceneManager candidate = SceneManager::prepareBlankScene();
  if (!PatternPagingService::replaceWithBlank(*sceneStorage_, candidate)) return false;
  GroovePuterRhythm::QuantizedGenerationDetail::cancelPendingGenerationActivation(*this);
  activateBlankProject_(std::move(candidate));
  return true;
}

void MiniAcid::loadSceneFromStorage() {
  GroovePuterRhythm::QuantizedGenerationDetail::cancelPendingGenerationActivation(*this);
  clearGeneratedSynthAOrigin();  // D1-B: see loadSceneByName
  clearGeneratedPatternHarmony();
  clearGeneratedPhraseRecipe();
  clearReuseMarks();
  savedProjectAvailable_ = false;
  lastSceneLoadRecoveredAutosave_ = false;
  PhraseRuntime::RuntimeSynthEventBuffer prepared[2]{};
  const SceneSynthPreparation prepare = [&](const Scene& candidate, uint8_t a, uint8_t b) {
    return prepareLoadedMelodies(candidate, a, b, prepared);
  };
  if (sceneStorage_) {
    if (sceneStorage_->hasSceneAuto() &&
        sceneStorage_->readSceneAuto(sceneManager_, prepare)) {
      lastSceneLoadRecoveredAutosave_ = true;
      LOG_PRINTLN("  - loadSceneFromStorage: recovered autosave");
      hydrateAcceptedMaterialAtBoot_(prepared);
      return;
    }
    if (sceneStorage_->readScene(sceneManager_, prepare)) {
      savedProjectAvailable_ = true;
      hydrateAcceptedMaterialAtBoot_(prepared);
      return;
    }
    sceneStorage_->onBootReadFailed();
    LOG_PRINTLN("  - loadSceneFromStorage: No readable project, opening empty workspace");
  }
  // The demo arrangement is an explicit fixture only. A missing scene
  // starts in Pattern mode with the same state as PROJECT > NEW.
  sceneManager_.publishBlankScene(SceneManager::prepareBlankScene());
#if !GROOVEPUTER_ENABLE_SAMPLER
  GroovePuterSampler::clearSceneSampleReferences();
#endif
  if (sceneStorage_ && sceneStorage_->recoveryBlocked()) {
    PatternPagingService::blockProjectAccess();
    return;
  }
  PatternPagingService::loadPage(0, sceneManager_.currentScene());
  hydrateAcceptedMaterialAtBoot_();
}

void MiniAcid::resetWorkingMaterialForProjectChange_() {
  if (answer_) answer_->invalid.store(true);
  for (int voice = 0; voice < NUM_303_VOICES; ++voice) {
    workingMaterial_[voice].clear();
    savedMelodySlot_[voice] = -1;
    savedMelodyVersion_[voice] = {};
    songVoiceState_[voice] = SongVoiceState::InSync;
    songVoiceSlot_[voice] = -1;
    songLoadFailedSlot_[voice] = -1;
    activeMaterial_[voice] = {};
    melodyPhaseOriginTick_[voice] = 0;
    makePhraseSourceBasis_[voice] = {};
    developmentLineage_[voice] = {};
    hasSourceAnchorSnapshot_[voice] = false;
    hasSourceAnchorUndoSnapshot_[voice] = false;
    dropRuntimePhraseReceiptFor_(voice);
  }
}

void MiniAcid::hydrateAcceptedMaterialAtBoot_(
    const PhraseRuntime::RuntimeSynthEventBuffer* prepared) {
  const std::string& proj = PatternPagingService::currentProjectName();
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    makePhraseSourceBasis_[idx] = {};
    const int bank = current303BankIndex(idx);
    const int pattern = display303LocalPatternIndex(idx);
    if (bank < 0 || bank >= kBankCount || pattern < 0 ||
        pattern >= Bank<SynthPattern>::kPatterns) {
      continue;
    }
    const int slot = bank * Bank<SynthPattern>::kPatterns + pattern;
    // The descriptor is indexed by resident slot; the Melody on SD by the
    // page-aware global slot. They are equal only on page 0.
    const int globalSlot = current303GlobalSlot_(idx);
    if (globalSlot < 0) continue;
    const auto kind = sceneManager_.currentScene().materialSlots[idx][slot].kind;
    publishActiveMaterial(idx, static_cast<uint16_t>(globalSlot), kind);
    if (kind == GroovePuterMaterial::MaterialKind::Melody) {
      // A page switch re-enters here with the previous page's Melody still held:
      // drop it, so a missing file reads as no data, not as the old page's tune.
      workingMaterial_[idx].clear();
      setSequencedSource(idx, SequencedSource::Phrase);
      if (prepared) {
        workingMaterial_[idx].storeMelody(prepared[idx]);
        recordSavedMelody_(idx, globalSlot, prepared[idx]);
        continue;
      }
      PhraseRuntime::RuntimeSynthEventBuffer loaded{};
      const GroovePuterMaterial::MaterialAddress addr{
          static_cast<uint8_t>(idx),
          static_cast<uint8_t>(globalSlot)
      };
      if (MelodyPromotion::loadMaterial(MelodyPromotion::defaultFileSystem(),
                                        proj, addr, loaded)) {
        workingMaterial_[idx].storeMelody(loaded);
        recordSavedMelody_(idx, globalSlot, loaded);
      }
    } else {
      setSequencedSource(idx, SequencedSource::Pattern);
      workingMaterial_[idx].clear();
    }
  }
}


bool MiniAcid::saveSceneToStorage() {
  // Resident draft slots are private to GENRE until SONG placement.
  if (draftMask_ || !sceneStorage_) return false;
  syncSceneStateToManager();
#ifdef ARDUINO
  Serial.printf("[SamplerScene] save layer=%d\n",
                sceneManager_.currentScene().samplerEnabled ? 1 : 0);
#endif
  // An older page file wins over JSON on restart. Persist its canonical banks
  // and material descriptors in the same explicit Save operation.
  GP_MARK(SceneSave, 3);
  if (!PatternPagingService::saveProject(*sceneStorage_, sceneManager_, currentPageIndex(),
                                         sceneStorage_->getCurrentSceneName())) return false;
  savedProjectAvailable_ = true;
  lastSceneLoadRecoveredAutosave_ = false;
  return true;
}

bool MiniAcid::autoSaveSceneRecovery() {
  if (draftMask_ || !sceneStorage_ || playing) return false;
  if (auditionMutes_.touched) return false;
  syncSceneStateToManager();
  // A resident page takes precedence over JSON on boot. Commit both or keep
  // the previous pair, including when power fails between the two writes.
  return PatternPagingService::saveProject(
      *sceneStorage_, sceneManager_, currentPageIndex(), sceneStorage_->getCurrentSceneName(),
      PatternPagingService::SaveKind::Recovery);
}

float MiniAcid::mainVolume() const {
  return params[static_cast<int>(MiniAcidParamId::MainVolume)].value();
}

void MiniAcid::setDeviceMasterVolume(float value) {
  masterBeforeLearn_ = -1.f;
  params[static_cast<int>(MiniAcidParamId::MainVolume)].setValue(value);
  deviceMasterVolumeOverride_ = true;
}

void MiniAcid::applySceneStateFromManager() {
  projectGroupMute_ = {};
  auditionMutes_ = {};
  if (playing) publishPatternAllNotesOff_();
  sounds_.reset();
  lastLiveHz_[0] = lastLiveHz_[1] = 0;
  endLiveWindow();
  matrixPhase_ = 0;
  auto& learn = LiveLearn::state();
  FxBank::ramp.left=0;
  KnobMotion::recorder().load(sceneManager_.currentScene().knobMotion);
  pendingSwingProjection.store(false);
  liveDrumLevel=1.f;
  pendingLiveSwing=-1;
  learn.setBank(sceneManager_.currentScene().learnBank,false);
  const auto profile = sceneManager_.currentScene().learnProfile;
  if (profile == 255) learn.disconnect();
  else learn.selectProjectProfile(profile);
  for (auto& basis : makePhraseSourceBasis_) basis = {};
  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: Start");
  
  modeManager_.setModeLocal(sceneManager_.getMode());
  modeManager_.setFlavorLocal(sceneManager_.getGrooveFlavor());
  syncModeToVoices();
  setBpm(sceneManager_.getBpm());
  
  // Scene volume remains codec-compatible, but a device-session override
  // wins after boot so loading another project cannot change speaker level.
  if (!deviceMasterVolumeOverride_) {
    masterBeforeLearn_ = -1.f;
    const float sceneVolume = sceneManager_.currentScene().masterVolume;
    params[static_cast<int>(MiniAcidParamId::MainVolume)].setValue(sceneVolume);
  }
  // Fixed master safety LPF: keep this independent from scene/UI state.
  setMasterOutputHighCutHz(kMasterHighCutHz);
  const std::string& drumEngineName = sceneManager_.getDrumEngineName();
  if (!drumEngineName.empty()) {
    LOG_PLATFORM_DEBUG("  - MiniAcid::applySceneStateFromManager: setting drum engine to %s\n", drumEngineName.c_str());
    setDrumEngine(drumEngineName);
  }

  for (int i = 0; i < 2; ++i) {
    const std::string& sname = sceneManager_.getSynthEngineName(i);
    if (!sname.empty()) {
      setSynthEngine(i, sname);
    }
  }

  mute303 = sceneManager_.getSynthMute(0);
  mute303_2 = sceneManager_.getSynthMute(1);

  muteKick = sceneManager_.getDrumMute(kDrumKickVoice);
  muteSnare = sceneManager_.getDrumMute(kDrumSnareVoice);
  muteHat = sceneManager_.getDrumMute(kDrumHatVoice);
  muteOpenHat = sceneManager_.getDrumMute(kDrumOpenHatVoice);
  muteMidTom = sceneManager_.getDrumMute(kDrumMidTomVoice);
  muteHighTom = sceneManager_.getDrumMute(kDrumHighTomVoice);
  muteRim = sceneManager_.getDrumMute(kDrumRimVoice);
  muteClap = sceneManager_.getDrumMute(kDrumClapVoice);
  distortion303Enabled = sceneManager_.getSynthDistortionEnabled(0);
  distortion3032Enabled = sceneManager_.getSynthDistortionEnabled(1);
  delay303Enabled = sceneManager_.getSynthDelayEnabled(0);
  delay3032Enabled = sceneManager_.getSynthDelayEnabled(1);

  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: setting voice params...");
  if (dxVoice_) {
    const auto& knobs = sceneManager_.currentScene().dxKnobs;
    for (size_t i = 0; i < knobs.size(); ++i) {
      dxVoice_->setParameter(static_cast<TB303ParamId>(i), knobs[i]);
    }
  }
  auto clamp01 = [](float v) -> float {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
  };

  if (sceneManager_.hasVersionedSynthState()) {
    for (int idx = 0; idx < 2; ++idx) {
      const PersistedSynthPatch& patch = sceneManager_.getSynthPatch(idx);
      setSynthEngine(idx, patch.engineName);
      if (!synthVoices_[idx]) continue;
      SynthVoiceState runtimeState = synthVoices_[idx]->getState();
      runtimeState.paramCount = std::min<uint8_t>(
          patch.paramCount, PersistedSynthPatch::kMaxParams);
      for (uint8_t p = 0; p < runtimeState.paramCount; ++p) {
        runtimeState.params[p] = clamp01(patch.params[p]);
      }
      synthVoices_[idx]->setState(runtimeState);
      synthEngineNames_[idx] = synthVoices_[idx]->getEngineName();
      sceneManager_.setSynthEngineName(idx, synthEngineNames_[idx]);
    }
  } else {
    // Legacy compatibility. TB303 raw values keep their historical units.
    // Non-TB engines with no legacy synthParams stay at engine-native defaults.
    for (int idx = 0; idx < 2; ++idx) {
      const SynthParameters& sp = sceneManager_.getSynthParameters(idx);
      if (TB303Voice* v303 = tb303Voice(idx)) {
        if (sceneManager_.legacySynthParametersPresent(idx)) {
          v303->setParameter(TB303ParamId::Cutoff, sp.cutoff);
          v303->setParameter(TB303ParamId::Resonance, sp.resonance);
          v303->setParameter(TB303ParamId::EnvAmount, sp.envAmount);
          v303->setParameter(TB303ParamId::EnvDecay, sp.envDecay);
          v303->setParameter(TB303ParamId::Oscillator, static_cast<float>(sp.oscType));
        }
        continue;
      }
      if (!sceneManager_.legacySynthParametersPresent(idx) || !synthVoices_[idx]) {
        continue;
      }
      // Historical non-TB scenes used these legacy field names as normalized
      // slots 0..3 and oscType/100 as slot 4. Preserve that decode-only path.
      const uint8_t count = synthVoices_[idx]->parameterCount();
      if (count > 0) synthVoices_[idx]->setParameterNormalized(0, clamp01(sp.cutoff));
      if (count > 1) synthVoices_[idx]->setParameterNormalized(1, clamp01(sp.resonance));
      if (count > 2) synthVoices_[idx]->setParameterNormalized(2, clamp01(sp.envAmount));
      if (count > 3) synthVoices_[idx]->setParameterNormalized(3, clamp01(sp.envDecay));
      if (count > 4) synthVoices_[idx]->setParameterNormalized(
          4, clamp01(static_cast<float>(sp.oscType) / 100.0f));
    }
  }
  
  
  distortion303.setEnabled(distortion303Enabled);
  distortion3032.setEnabled(distortion3032Enabled);
  delay303.setEnabled(delay303Enabled);
  delay3032.setEnabled(delay3032Enabled);
  
  const DrumFX& dfx = sceneManager_.currentScene().drumFX;
  updateDrumCompression(dfx.compression);
  updateDrumTransientAttack(dfx.transientAttack);
  updateDrumTransientSustain(dfx.transientSustain);
  updateDrumReverbMix(dfx.reverbMix);
  updateDrumReverbDecay(dfx.reverbDecay);

  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: syncing patterns...");
  patternModeDrumPatternIndex_ = sceneManager_.getCurrentDrumPatternIndex();
  patternModeSynthPatternIndex_[0] = sceneManager_.getCurrentSynthPatternIndex(0);
  patternModeSynthPatternIndex_[1] = sceneManager_.getCurrentSynthPatternIndex(1);
  songMode_ = sceneManager_.songMode();
  songPlaybackSlot_ = sceneManager_.activeSongSlot();
  liveMixMode_ = false;
  songPlayheadPosition_ = clampSongPosition(sceneManager_.getSongPosition());
  songBarIndex_ = -1;
  if (songMode_) {
    applySongPositionSelection();
  } else {
    publishedHarmonyGeneration_.fetch_add(1, std::memory_order_acq_rel);
    publishedHarmonySongMode_.store(false, std::memory_order_relaxed);
    publishedHarmonySongRow_.store(-1, std::memory_order_relaxed);
    publishedHarmonySongSlot_.store(-1, std::memory_order_relaxed);
    publishedHarmonyPatternGlobal_.store(-1, std::memory_order_relaxed);
    publishedHarmonyGeneration_.fetch_add(1, std::memory_order_release);
  }

#if GROOVEPUTER_ENABLE_SAMPLER
  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: syncing Sampler...");
  // Sync Sampler
  samplerTrack->setEnabled(sceneManager_.currentScene().samplerEnabled);
#ifdef ARDUINO
  Serial.printf("[SamplerScene] apply layer=%d\n",
                samplerTrack->isEnabled() ? 1 : 0);
#endif
  for (int i = 0; i < 16; ++i) {
    const auto& s = sceneManager_.currentScene().samplerPads[i];
    auto& p = samplerTrack->pad(i);
    p.id.value = s.sampleId;
    p.volume = s.volume;
    p.pitch = s.pitch;
    p.startFrame = s.startFrame;
    p.endFrame = s.endFrame;
    p.chokeGroup = s.chokeGroup;
    p.reverse = s.reverse;
    p.loop = s.loop;
    if (p.id.value != 0 && sampleStore) sampleStore->preload(p.id);
  }

#endif
#if GROOVEPUTER_ENABLE_TAPE
  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: syncing Tape...");
  // Sync Tape - uses dirty flag so this is safe to call
  const auto& t = sceneManager_.currentScene().tape;
  if (tapeFX) tapeFX->applyMacro(t.macro);
  if (tapeLooper) {
    tapeLooper->setMode(t.mode);
    tapeLooper->setSpeed(t.speed);
    tapeLooper->setVolume(t.looperVolume);
  }

#endif
  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: syncing Voice...");
  const auto& v = sceneManager_.currentScene().vocal;
  params[static_cast<int>(MiniAcidParamId::VoicePitch)].setValue(v.pitch);
  params[static_cast<int>(MiniAcidParamId::VoiceSpeed)].setValue(v.speed);
  params[static_cast<int>(MiniAcidParamId::VoiceRobotness)].setValue(v.robotness);
  params[static_cast<int>(MiniAcidParamId::VoiceVolume)].setValue(v.volume);

  vocalSynth_.setPitch(v.pitch);
  vocalSynth_.setSpeed(v.speed);
  vocalSynth_.setRobotness(v.robotness);
  vocalSynth_.setVolume(v.volume);

  for (int i = 0; i < Scene::kMaxCustomPhrases; ++i) {
    vocalSynth_.setCustomPhrase(i, sceneManager_.currentScene().customPhrases[i]);
  }
  
  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: restore genre metadata...");
  // Restore genre metadata. Normal Scene Load must not project genre sound over
  // the explicitly restored synth patch.
  const auto& gs = sceneManager_.currentScene().genre;
  genreManager_.setGenerativeMode(static_cast<GenerativeMode>(gs.generativeMode));
  genreManager_.setRecipe(gs.recipe);
  genreManager_.setMorphTarget(gs.morphTarget);
  genreManager_.setMorphAmount(gs.morphAmount);
  syncGrooveModeToGenre();

  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: applyFeelTiming...");
  applyFeelTimingFromScene_();

  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: applyFeelTexture...");
  applyTextureFromScene_();
  
  soundLoadError_ = !loadSoundBank(sceneManager_.currentScene().soundBank);
  LOG_PRINTLN("  - MiniAcid::applySceneStateFromManager: Done");
}

void MiniAcid::applyTextureFromScene_() {
  Scene& sc = sceneManager_.currentScene();
  const FeelSettings& f = sc.feel;

  // --- LoFi ---
  const float lofiAmt = f.lofiEnabled ? (static_cast<float>(f.lofiAmount) / 100.0f) : 0.0f;
  if (synthVoices_[0]) synthVoices_[0]->setLoFiAmount(lofiAmt);
  if (synthVoices_[1]) synthVoices_[1]->setLoFiAmount(lofiAmt);
  if (drums) {
    drums->setLoFiMode(f.lofiEnabled);
    drums->setLoFiAmount(lofiAmt);
  }

  // --- Drive ---
  const float driveAmtNorm = f.driveEnabled ? (static_cast<float>(f.driveAmount) / 100.0f) : 0.0f;
  const bool driveOn = f.driveEnabled && driveAmtNorm > 0.001f;
  const float macroDriveVal = 0.1f + driveAmtNorm * 9.9f; // TubeDistortion clamps 0.1..10
  const float perVoiceFallbackDrive = 8.0f;               // Default audible DST drive

  // Important: per-voice DST (TB303 page) and FEEL Drive share the same processor.
  // If FEEL Drive is OFF we must keep an audible drive for DST=ON, otherwise
  // drive=0.1 attenuates the signal and sounds like "no sound".
  const bool voiceDistA = distortion303Enabled;
  const bool voiceDistB = distortion3032Enabled;
  const bool distAOn = driveOn || voiceDistA;
  const bool distBOn = driveOn || voiceDistB;

  const float driveA = driveOn ? macroDriveVal : (voiceDistA ? perVoiceFallbackDrive : 0.1f);
  const float driveB = driveOn ? macroDriveVal : (voiceDistB ? perVoiceFallbackDrive : 0.1f);

  distortion303.setDrive(driveA);
  distortion3032.setDrive(driveB);
  distortion303.setEnabled(distAOn);
  distortion3032.setEnabled(distBOn);

  // --- Tape ---
  // FEEL/TEXTURE controls FX enable. Keep looper mode intact while enabled
  // so Tape page REC/PLAY workflow is not interrupted.
  sc.tape.fxEnabled = f.tapeEnabled;
  if (!f.tapeEnabled) {
    sc.tape.mode = TapeMode::Stop;
  }
}

void MiniAcid::applyFeelTimingFromScene_() {
  updateTickIncrement();
  tickPhaseAccum_ = 0;
}

void MiniAcid::syncSceneStateToManager() {
  if (!GroovePuterRhythm::QuantizedGenerationDetail::hasPendingFullGenerationActivation(*this)) {
    sceneManager_.setBpm(projectBpmValue);
  }
  sceneManager_.setDrumEngineName(drumEngineName_);
  sceneManager_.setSynthEngineName(0, currentSynthEngineName(0));
  sceneManager_.setSynthEngineName(1, currentSynthEngineName(1));
  
  // Save master volume to scene
  sceneManager_.currentScene().masterVolume = persistedMasterVolume();
  sceneManager_.currentScene().knobMotion=KnobMotion::recorder().take.encode();
  sceneManager_.currentScene().learnBank = LiveLearn::state().bank();
  if (!soundLoadError_) sceneManager_.currentScene().soundBank = saveSoundBank();
  sceneManager_.currentScene().learnProfile = LiveLearn::state().profileId();
  sceneManager_.currentScene().genre.generativeMode = static_cast<uint8_t>(genreManager_.generativeMode());
  sceneManager_.currentScene().genre.recipe = static_cast<uint8_t>(genreManager_.recipe());
  sceneManager_.currentScene().genre.morphTarget = static_cast<uint8_t>(genreManager_.morphTarget());
  sceneManager_.currentScene().genre.morphAmount = genreManager_.morphAmount();
  
  sceneManager_.setSynthMute(0, mute303);
  sceneManager_.setSynthMute(1, mute303_2);

  sceneManager_.setDrumMute(kDrumKickVoice, muteKick);
  sceneManager_.setDrumMute(kDrumSnareVoice, muteSnare);
  sceneManager_.setDrumMute(kDrumHatVoice, muteHat);
  sceneManager_.setDrumMute(kDrumOpenHatVoice, muteOpenHat);
  sceneManager_.setDrumMute(kDrumMidTomVoice, muteMidTom);
  sceneManager_.setDrumMute(kDrumHighTomVoice, muteHighTom);
  sceneManager_.setDrumMute(kDrumRimVoice, muteRim);
  sceneManager_.setDrumMute(kDrumClapVoice, muteClap);
  sceneManager_.setSynthDistortionEnabled(0, distortion303Enabled);
  sceneManager_.setSynthDistortionEnabled(1, distortion3032Enabled);
  sceneManager_.setSynthDelayEnabled(0, delay303Enabled);
  sceneManager_.setSynthDelayEnabled(1, delay3032Enabled);
  sceneManager_.setSongMode(songMode_);
  int songPosToStore = songMode_ ? songPlayheadPosition_ : sceneManager_.getSongPosition();
  sceneManager_.setSongPosition(clampSongPosition(songPosToStore));

  for (int idx = 0; idx < 2; ++idx) {
    PersistedSynthPatch patch;
    patch.engineName = currentSynthEngineName(idx);
    if (synthVoices_[idx]) {
      SynthVoiceState runtimeState = synthVoices_[idx]->getState();
      if (soundMode(idx)==SoundMode::Live) {
        const auto& part=sounds_->parts[idx];
        if (part.base.engineType == runtimeState.engineType && part.overrides)
          runtimeState=part.base;
      }
      patch.paramCount = std::min<uint8_t>(
          runtimeState.paramCount, PersistedSynthPatch::kMaxParams);
      for (uint8_t p = 0; p < patch.paramCount; ++p) {
        float value = runtimeState.params[p];
        if (value < 0.0f) value = 0.0f;
        if (value > 1.0f) value = 1.0f;
        patch.params[p] = value;
      }
    }
    sceneManager_.setSynthPatch(idx, patch);
    sceneManager_.setLegacySynthParametersPresent(idx, false);
  }

#if GROOVEPUTER_ENABLE_SAMPLER
  // SamplerPage edits the realtime pad objects. Explicit Save must mirror
  // those values into the resident Scene before the Scene writer converts the
  // compact runtime SampleId to its authoritative stable SampleRef.
  if (samplerTrack) {
    sceneManager_.currentScene().samplerEnabled = samplerTrack->isEnabled();
    for (int i = 0; i < 16; ++i) {
      const auto& runtimePad = samplerTrack->pad(i);
      auto& scenePad = sceneManager_.currentScene().samplerPads[i];
      scenePad.sampleId = runtimePad.id.value;
      scenePad.volume = runtimePad.volume;
      scenePad.pitch = runtimePad.pitch;
      scenePad.startFrame = runtimePad.startFrame;
      scenePad.endFrame = runtimePad.endFrame;
      scenePad.chokeGroup = runtimePad.chokeGroup;
      scenePad.reverse = runtimePad.reverse;
      scenePad.loop = runtimePad.loop;
    }
  }

#endif
  // Save voice parameters to scene
  auto& v = sceneManager_.currentScene().vocal;
  v.pitch = params[static_cast<int>(MiniAcidParamId::VoicePitch)].value();
  v.speed = params[static_cast<int>(MiniAcidParamId::VoiceSpeed)].value();
  v.robotness = params[static_cast<int>(MiniAcidParamId::VoiceRobotness)].value();
  v.volume = params[static_cast<int>(MiniAcidParamId::VoiceVolume)].value();

  // Sync Voice Custom Phrases back to scene
  for (int i = 0; i < Scene::kMaxCustomPhrases; ++i) {
    std::strncpy(sceneManager_.currentScene().customPhrases[i], vocalSynth_.getCustomPhrase(i), Scene::kMaxPhraseLength - 1);
    sceneManager_.currentScene().customPhrases[i][Scene::kMaxPhraseLength - 1] = '\0';
  }
}



int dorian_intervals[7] = {0, 2, 3, 5, 7, 9, 10};
int phrygian_intervals[7] = {0, 1, 3, 5, 7, 8, 10};

void PatternGenerator::generateRandom303Pattern(SynthPattern& pattern) {
  int rootNote = 26;

  for (int i = 0; i < SynthPattern::kSteps; ++i) {
    int r = rand() % 10;
    if (r < 7) {
      pattern.steps[i].note = rootNote + dorian_intervals[rand() % 7] + 12 * (rand() % 3);
    } else {
      pattern.steps[i].note = -1; // 30% chance of rest
    }

    // Random accent (30% chance)
    pattern.steps[i].accent = (rand() % 100) < 30;

    // Random slide (20% chance)
    pattern.steps[i].slide = (rand() % 100) < 20;
  }
}

void PatternGenerator::generateRandomDrumPattern(DrumPatternSet& patternSet) {
  const int stepCount = DrumPattern::kSteps;
  const int drumVoiceCount = DrumPatternSet::kVoices;

  for (int v = 0; v < drumVoiceCount; ++v) {
    for (int i = 0; i < stepCount; ++i) {
      DrumStep& step = patternSet.voices[v].steps[i];
      step.hit = false;
      step.accent = false;
      step.setCymbal(false);
      step.setPrefersRim(false);
    }
  }

  for (int i = 0; i < stepCount; ++i) {
    if (drumVoiceCount > kDrumKickVoice) {
      if (i % 4 == 0 || (rand() % 100) < 20) {
        patternSet.voices[kDrumKickVoice].steps[i].hit = true;
      } else {
        patternSet.voices[kDrumKickVoice].steps[i].hit = false;
      }
      patternSet.voices[kDrumKickVoice].steps[i].accent =
        patternSet.voices[kDrumKickVoice].steps[i].hit && (rand() % 100) < 35;
    }

    if (drumVoiceCount > kDrumSnareVoice) {
      if (i % 4 == 2 || (rand() % 100) < 15) {
        patternSet.voices[kDrumSnareVoice].steps[i].hit = (rand() % 100) < 80;
      } else {
        patternSet.voices[kDrumSnareVoice].steps[i].hit = false;
      }
      patternSet.voices[kDrumSnareVoice].steps[i].accent =
        patternSet.voices[kDrumSnareVoice].steps[i].hit && (rand() % 100) < 30;
    }

    bool hatVal = false;
    if (drumVoiceCount > kDrumHatVoice) {
      if ((rand() % 100) < 90) {
        hatVal = (rand() % 100) < 80;
      } else {
        hatVal = false;
      }
      patternSet.voices[kDrumHatVoice].steps[i].hit = hatVal;
      patternSet.voices[kDrumHatVoice].steps[i].accent = hatVal && (rand() % 100) < 20;
    }

    bool openVal = false;
    if (drumVoiceCount > kDrumOpenHatVoice) {
      openVal = (i % 4 == 3 && (rand() % 100) < 65) || ((rand() % 100) < 20 && hatVal);
      patternSet.voices[kDrumOpenHatVoice].steps[i].hit = openVal;
      patternSet.voices[kDrumOpenHatVoice].steps[i].accent = openVal && (rand() % 100) < 25;
      if (openVal && drumVoiceCount > kDrumHatVoice) {
        patternSet.voices[kDrumHatVoice].steps[i].hit = false;
        patternSet.voices[kDrumHatVoice].steps[i].accent = false;
      }
    }

    if (drumVoiceCount > kDrumMidTomVoice) {
      bool midTom = (i % 8 == 4 && (rand() % 100) < 75) || ((rand() % 100) < 8);
      patternSet.voices[kDrumMidTomVoice].steps[i].hit = midTom;
      patternSet.voices[kDrumMidTomVoice].steps[i].accent = midTom && (rand() % 100) < 35;
    }

    if (drumVoiceCount > kDrumHighTomVoice) {
      bool highTom = (i % 8 == 6 && (rand() % 100) < 70) || ((rand() % 100) < 6);
      patternSet.voices[kDrumHighTomVoice].steps[i].hit = highTom;
      patternSet.voices[kDrumHighTomVoice].steps[i].accent = highTom && (rand() % 100) < 35;
    }

    if (drumVoiceCount > kDrumRimVoice) {
      bool rim = (i % 4 == 1 && (rand() % 100) < 25);
      patternSet.voices[kDrumRimVoice].steps[i].hit = rim;
      patternSet.voices[kDrumRimVoice].steps[i].accent = rim && (rand() % 100) < 30;
    }

    if (drumVoiceCount > kDrumClapVoice) {
      bool clap = false;
      if (i % 4 == 2) {
        clap = (rand() % 100) < 80;
      } else {
        clap = (rand() % 100) < 5;
      }
      patternSet.voices[kDrumClapVoice].steps[i].hit = clap;
    }
  }
}

void MiniAcid::setTestTone(bool enabled) {
  testToneEnabled_ = enabled;
  if (!enabled) {
    testTonePhase_ = 0.0f;
  }
}

// ════════════════════════════════════════════════════════════════════════════
// Vocal Synth Implementation
// ════════════════════════════════════════════════════════════════════════════

// Built-in phrases for quick announcements
static const char* const BUILTIN_PHRASES[] = {
    "Acid",           // 0
    "Techno",         // 1
    "Minimal",        // 2
    "Pattern One",    // 3
    "Pattern Two",    // 4
    "Ready",          // 5
    "Go",             // 6
    "Stop",           // 7
    "Recording",      // 8
    "Saved",          // 9
    "Error",          // 10
    "BPM",            // 11
    "Play",           // 12
    "Mute",           // 13
    "Welcome",        // 14
    "Goodbye",        // 15
};
static const int NUM_BUILTIN_PHRASES = sizeof(BUILTIN_PHRASES) / sizeof(BUILTIN_PHRASES[0]);

void MiniAcid::speak(const char* text) {
    vocalSynth_.speak(text);
}

void MiniAcid::speakPhrase(int phraseIndex) {
    if (phraseIndex >= 0 && phraseIndex < NUM_BUILTIN_PHRASES) {
        vocalSynth_.speak(BUILTIN_PHRASES[phraseIndex]);
    }
}

void MiniAcid::speakCustomPhrase(int index) {
    vocalSynth_.speakCustomPhrase(index);
}

void MiniAcid::stopSpeaking() {
    vocalSynth_.stop();
    voiceCache_.stopPlayback();
}

bool MiniAcid::speakCached(const char* text) {
    // Try to play from cache first
    if (voiceCache_.isInitialized() && voiceCache_.startPlayback(text)) {
        Serial.printf("[VoiceCache] Playing from cache: %s\n", text);
        return true;
    }
    
    // Fallback to live synthesis
    vocalSynth_.speak(text);
    return false;
}


void MiniAcid::toggleVoiceTrackMute() {
    voiceTrackMuted_ = !voiceTrackMuted_;
}

void MiniAcid::setVoiceTrackMute(bool muted) {
    voiceTrackMuted_ = muted;
}

/*
void MiniAcid::toggleAudioDiag() {
  bool enabled = AudioDiagnostics::instance().isEnabled();
  AudioDiagnostics::instance().enable(!enabled);
}
  */

bool MiniAcid::renderProjectToWav(const std::string& filename, std::function<void(float)> progressCallback) {
  if (filename.empty()) return false;
  
  // 1. Stop Audio
  bool wasPlaying = isPlaying();
  stop();

  // 2. Open File
  if (SD.exists(filename.c_str())) {
      SD.remove(filename.c_str());
  }
  File file = SD.open(filename.c_str(), FILE_WRITE);
  if (!file) {
      if (wasPlaying) start();
      return false;
  }

  // 3. Setup Render Parameters
  // Determine duration
  int totalSteps = 0;
  if (songModeEnabled()) {
      totalSteps = songLength() * SEQ_STEPS;
      // Reset to start of song
      setSongPosition(0);
      songPlayheadPosition_ = 0;
  } else {
      // Pattern Mode: Render 4 bars (4 patterns) = 64 steps
      totalSteps = 64; 
      // Reset to step 0
      set303PatternIndex(0, current303PatternIndex(0));
      set303PatternIndex(1, current303PatternIndex(1));
      setDrumPatternIndex(currentDrumPatternIndex());
  }
  
  if (totalSteps <= 0) totalSteps = 64; // Fallback

  // Reset Engine State for rendering
  currentStepIndex = 0;
  tickPhaseAccum_ = 0;
  currentTick_ = 0;
  
  // 4. Write WAV Header placeholder
  WavHeader header;
  header.sample_rate = (uint32_t)sampleRateValue;
  header.channels = 1; // Mono output from generateAudioBuffer? CHECK
  // generateAudioBuffer fills int16 buffer. Assuming Mono.
  // Actually MiniAcid output is generally Mono unless platform specific.
  // We write Mono.
  header.byterate = header.sample_rate * 1 * 2; // Mono, 16-bit
  header.block_align = 2; // 1 * 16/8
  header.overall_size = 0; // Update later
  header.data_size = 0;    // Update later
  
  file.write((const uint8_t*)&header, sizeof(WavHeader));
  
  // 5. Render Loop
  const int kRenderBlockSize = 512;
  int16_t buffer[kRenderBlockSize];
  
  // Approximate total samples
  // samples per beat = (SR * 60) / BPM.
  // samples per step (1/16th) = samples per beat / 4.
  // So samplesPerStep = (SR * 60) / (BPM * 4).
  float samplesPerStepAvg = (sampleRateValue * 60.0f) / (bpmValue * 4.0f);
  int expectedTotalSamples = (int)(totalSteps * samplesPerStepAvg);
  
  int currentSampleCount = 0;
  
  // We need to simulate playback.
  playing = true; // Force playing flag for generateAudioBuffer
  
  // Hack: Reset internal counters
  tickPhaseAccum_ = 0;
  currentTick_ = 0;
  
  uint32_t bytesWritten = 0;
  // Render the duration derived from the song's step count and current tempo.
  
  while (currentSampleCount < expectedTotalSamples) {
      // Render a block
      generateAudioBuffer(buffer, kRenderBlockSize);
      
      // Mono write
      // Note: FILE system on ESP32 is sometimes slow.
      file.write((const uint8_t*)buffer, kRenderBlockSize * sizeof(int16_t));
      bytesWritten += kRenderBlockSize * sizeof(int16_t);
      currentSampleCount += kRenderBlockSize;
      
      if (progressCallback && (currentSampleCount % (44100/2) == 0)) {
          progressCallback((float)currentSampleCount / (float)expectedTotalSamples);
          #if defined(ARDUINO)
          vTaskDelay(1); // Yield to keep callback responsive / WDT happy
          #else
          delay(1);
          #endif
      }
  }
  
  stop(); // Stop internal playing flag
  if (wasPlaying) playing = true; // Restore playing state logical? No, wait for start()
  
  // 6. Update Header
  header.data_size = bytesWritten;
  header.overall_size = bytesWritten + sizeof(WavHeader) - 8;
  file.seek(0);
  file.write((const uint8_t*)&header, sizeof(WavHeader));
  file.close();

  // 7. Cleanup
  if (wasPlaying) start();
  
  return true;
}

void MiniAcid::rotatePattern(int voiceIndex, int steps) {
    if (steps == 0) return;
    
    int idx = clamp303Voice(voiceIndex);
    SynthPattern& pattern = editSynthPattern(idx);
    
    // Normalize steps to range [0, kSteps)
    int shift = steps % SynthPattern::kSteps;
    if (shift < 0) shift += SynthPattern::kSteps;
    
    // Standard rotation: std::rotate(begin, middle, end)
    // To rotate RIGHT by K:
    // middle = end - K
    
    auto& s = pattern.steps;
    std::rotate(std::begin(s), std::end(s) - shift, std::end(s));
    
    // Also rotate slides/accents in the cache? 
    // Wait, the cache is rebuilt from pattern.steps in refreshSynthCaches.
    // So modifying pattern.steps is sufficient.
}

void MiniAcid::updateDrumCompression(float value) {
  drumCompressor.setAmount(value);
  bool on = (value > 0.01f);
  drumCompressor.setEnabled(on);
}

void MiniAcid::updateDrumTransientAttack(float value) {
  drumTransientShaper.setAttackAmount(value);
}

void MiniAcid::updateDrumTransientSustain(float value) {
  drumTransientShaper.setSustainAmount(value);
}

void MiniAcid::updateDrumReverbMix(float value) {
  drumReverb.setMix(value);
}

bool MiniAcid::preparePatternRuntimeEventBank(
    PhraseRuntime::RuntimePatternEventBank& candidate, int page,
    const Scene& sourceScene) const {
  if (page < 0 || page >= kMaxPages) return false;
  const Scene& scene = sceneManager_.currentScene();
  const auto recipe = genreManager_.getGrooveRecipe();
  const int swingPct = std::clamp(
      static_cast<int>(scene.feel.swingPct), 50, 75);

  for (uint8_t synth = 0; synth < NUM_303_VOICES; ++synth) {
    PhraseRuntime::PatternProjectionSettings settings{};
    settings.synthIndex = synth;
    settings.gateLengthRatio = recipe.gateLengthRatio;
    settings.swingPercent = static_cast<uint8_t>(swingPct);
    const VoiceId voice = synth == 0 ? VoiceId::SynthA : VoiceId::SynthB;
    settings.swingEnabled =
        (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;

    for (uint8_t bank = 0; bank < kBankCount; ++bank) {
      for (uint8_t pattern = 0;
           pattern < Bank<SynthPattern>::kPatterns;
           ++pattern) {
        const SynthPattern& source = synth == 0
            ? sourceScene.synthABanks[bank].patterns[pattern]
            : sourceScene.synthBBanks[bank].patterns[pattern];
        if (candidate.refresh(synth, bank, pattern, source, settings) !=
            PhraseRuntime::PatternBankRefreshStatus::Ready) {
          return false;
        }
      }
    }
  }

  return candidate.publishPageIdentity(page);
}

void MiniAcid::publishPatternRuntimeEventBank(
    const PhraseRuntime::RuntimePatternEventBank& candidate) {
  patternRuntimeBank_ = candidate;
}

bool MiniAcid::rebuildPatternRuntimeEventBank() {
  PhraseRuntime::RuntimePatternEventBank candidate{};
  if (!preparePatternRuntimeEventBank(candidate, PatternPagingService::activePageIndex(),
                                      sceneManager_.currentScene())) return false;
  publishPatternRuntimeEventBank(candidate);
  return true;
}

bool MiniAcid::refreshPatternRuntimeEvents(int synthIndex,
                                           int bankIndex,
                                           int patternIndex) {
  if (synthIndex < 0 || synthIndex >= NUM_303_VOICES ||
      bankIndex < 0 || bankIndex >= kBankCount ||
      patternIndex < 0 || patternIndex >= Bank<SynthPattern>::kPatterns) {
    return false;
  }

  const int residentPage = PatternPagingService::activePageIndex();
  if (residentPage != currentPageIndex() ||
      patternRuntimeBank_.pageIdentity() != residentPage) {
    return false;
  }

  const Scene& scene = sceneManager_.currentScene();
  const auto recipe = genreManager_.getGrooveRecipe();
  PhraseRuntime::PatternProjectionSettings settings{};
  settings.synthIndex = static_cast<uint8_t>(synthIndex);
  settings.gateLengthRatio = recipe.gateLengthRatio;
  settings.swingPercent = static_cast<uint8_t>(std::clamp(
      static_cast<int>(scene.feel.swingPct), 50, 75));
  const VoiceId voice = synthIndex == 0 ? VoiceId::SynthA : VoiceId::SynthB;
  settings.swingEnabled =
      (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;

  const SynthPattern& source = synthIndex == 0
      ? scene.synthABanks[bankIndex].patterns[patternIndex]
      : scene.synthBBanks[bankIndex].patterns[patternIndex];
  return patternRuntimeBank_.refresh(
             static_cast<uint8_t>(synthIndex),
             static_cast<uint8_t>(bankIndex),
             static_cast<uint8_t>(patternIndex),
             source,
             settings) == PhraseRuntime::PatternBankRefreshStatus::Ready;
}

bool MiniAcid::preparePatternRuntimeEvents(
    int synthIndex, const SynthPattern& pattern,
    PhraseRuntime::RuntimePatternEventBuffer& destination) const {
  if (synthIndex < 0 || synthIndex >= NUM_303_VOICES ||
      PatternPagingService::activePageIndex() != currentPageIndex() ||
      patternRuntimeBank_.pageIdentity() != currentPageIndex()) return false;
  const Scene& scene = sceneManager_.currentScene();
  const auto recipe = genreManager_.getGrooveRecipe();
  PhraseRuntime::PatternProjectionSettings settings{};
  settings.synthIndex = static_cast<uint8_t>(synthIndex);
  settings.gateLengthRatio = recipe.gateLengthRatio;
  settings.swingPercent = static_cast<uint8_t>(std::clamp(
      static_cast<int>(scene.feel.swingPct), 50, 75));
  const VoiceId voice = synthIndex == 0 ? VoiceId::SynthA : VoiceId::SynthB;
  settings.swingEnabled =
      (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;
  return patternRuntimeBank_.prepare(static_cast<uint8_t>(synthIndex), pattern,
                                     settings, destination) ==
         PhraseRuntime::PatternBankRefreshStatus::Ready;
}

bool MiniAcid::publishPreparedPatternRuntimeEvents(
    int synthIndex, int bankIndex, int patternIndex,
    const PhraseRuntime::RuntimePatternEventBuffer& candidate) {
  if (PatternPagingService::activePageIndex() != currentPageIndex() ||
      patternRuntimeBank_.pageIdentity() != currentPageIndex() ||
      synthIndex < 0 || synthIndex >= NUM_303_VOICES || bankIndex < 0 ||
      bankIndex >= kBankCount || patternIndex < 0 ||
      patternIndex >= Bank<SynthPattern>::kPatterns) return false;
  return patternRuntimeBank_.publishPrepared(
      static_cast<uint8_t>(synthIndex), static_cast<uint8_t>(bankIndex),
      static_cast<uint8_t>(patternIndex), candidate);
}

bool MiniAcid::canPublishPreparedPatternRuntimeEvents(
    int synthIndex, int bankIndex, int patternIndex) const {
  return PatternPagingService::activePageIndex() == currentPageIndex() &&
      patternRuntimeBank_.pageIdentity() == currentPageIndex() &&
      synthIndex >= 0 && synthIndex < NUM_303_VOICES && bankIndex >= 0 &&
      bankIndex < kBankCount && patternIndex >= 0 &&
      patternIndex < Bank<SynthPattern>::kPatterns;
}

const PhraseRuntime::RuntimePatternEventBuffer&
MiniAcid::activePatternRuntimeEvents(int synthIndex) const {
  if (draftMask_ && synthIndex >= 0 && synthIndex < NUM_303_VOICES) {
    const int slot = draftFirst_ + draftBar_;
    return patternRuntimeBank_.selectForPage(currentPageIndex(), synthIndex,
        slot / Bank<SynthPattern>::kPatterns, slot % Bank<SynthPattern>::kPatterns);
  }
  if (synthIndex < 0 || synthIndex >= NUM_303_VOICES) {
    return patternRuntimeBank_.empty();
  }
  if (const PhraseRuntime::RuntimePatternEventBuffer* pending =
          GroovePuterRhythm::QuantizedGenerationDetail::pendingAudibleSynthRuntime(
              *this, synthIndex)) {
    return *pending;
  }
  // Keep the accepted SONG/PATTERN source gate. In SONG mode an empty synth
  // track is authoritative silence; it must not fall back to the Scene's
  // current PATTERN-mode index merely because that resident slot exists.
  const SongTrack track = synthIndex == 0 ? SongTrack::SynthA : SongTrack::SynthB;
  const int patternIndex = songPatternIndexForTrack(track);
  if (patternIndex < 0) return patternRuntimeBank_.empty();
  const int bankIndex = current303BankIndex(synthIndex);
  if (bankIndex < 0 || bankIndex >= kBankCount ||
      patternIndex >= Bank<SynthPattern>::kPatterns) {
    return patternRuntimeBank_.empty();
  }
  return patternRuntimeBank_.selectForPage(
      currentPageIndex(),
      static_cast<uint8_t>(synthIndex),
      static_cast<uint8_t>(bankIndex),
      static_cast<uint8_t>(patternIndex));
}

void MiniAcid::updateDrumReverbDecay(float value) {
  drumReverb.setDecay(value);
}

void MiniAcid::hardBarrierPatternPlayback_(int synthIdx) {
  const auto actions = patternPlaybackState_[synthIdx].hardBarrier();
  consumePatternPlaybackActions_(synthIdx, actions);
}

void MiniAcid::hardBarrierPatternPlayback_() {
  barrierDx_();
  for (int synth = 0; synth < NUM_303_VOICES; ++synth) {
    hardBarrierPatternPlayback_(synth);
  }
}

void MiniAcid::barrierPatternRuntimeSourceTransition() {
  hardBarrierPatternPlayback_();
}

void MiniAcid::cleanupLiveNotesForTransportBarrier_(
    uint8_t patternAuthorityAtEntry) {
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    const uint8_t targetMask = static_cast<uint8_t>(1u << idx);
    const bool patternOwnedBackendAtEntry =
        (patternAuthorityAtEntry & targetMask) != 0u;
    if (!patternOwnedBackendAtEntry && liveNotes_[idx] >= 0 &&
        synthVoices_[idx]) {
      synthVoices_[idx]->release();
    }
    liveNotes_[idx] = -1;
    clearLiveGlide(idx);
  }
}

void MiniAcid::consumePatternPlaybackActions_(
    int synthIdx,
    const PhraseRuntime::RuntimeSynthPlaybackActions& actions, Answer* preview) {
  // Capture before enqueue: an intervening panic must only make us more
  // conservative, never validate a queued note from an obsolete generation.
  const MusicalEventQueue* queue = patternEventQueue_;
  const uint32_t generation = preview && queue ? queue->generationFor(
      synthIdx == 0 ? MusicalEventTarget::SynthA : MusicalEventTarget::SynthB) : 0;
  bool internal = false;
  bool issued = false;
  const int idx = clamp303Voice(synthIdx);
  // The state has already applied this batch: topAfter is what sounds now.
  const int topAfter = patternPlaybackState_[idx].topNote();
  bool chordActions = false;
  bool monoStart = false;
  bool topRestarted = false;
  for (uint8_t i = 0; i < actions.count; ++i) {
    const PhraseRuntime::RuntimeSynthPlaybackAction& action = actions.values[i];
    const PhraseRuntime::RuntimeSynthEvent& event = action.event;
    const bool accent = (event.flags & PhraseRuntime::kEventAccent) != 0;
    const bool slide = (event.flags & PhraseRuntime::kEventSlide) != 0;

    // Chord voices: each note goes to MIDI on its own; the monophonic internal
    // synth is moved to the top note once the whole batch is translated.
    if ((event.flags & PhraseRuntime::kEventChordVoice) != 0) {
      chordActions = true;
      if (translateChordVoiceAction_(idx, action, issued) &&
          static_cast<int>(event.note) == topAfter) {
        topRestarted = true;
      }
      continue;
    }
    if (action.type == PhraseRuntime::RuntimeSynthPlaybackActionType::Start) {
      monoStart = true;
    }

    // RuntimeSynthPlaybackState owns the logical replacement as Release ->
    // Start. TB303's accepted legacy slide, however, is legato only while the
    // internal gate remains high. Translate a slide replacement without an
    // internal gate-off while still closing/reopening external MIDI ownership.
    const bool slideReplacement =
        action.type == PhraseRuntime::RuntimeSynthPlaybackActionType::Release &&
        i + 1u < actions.count &&
        actions.values[i + 1u].type ==
            PhraseRuntime::RuntimeSynthPlaybackActionType::Start &&
        (actions.values[i + 1u].event.flags & PhraseRuntime::kEventSlide) != 0;
    const bool skipInternalRelease = slideReplacement;

    switch (action.type) {
      case PhraseRuntime::RuntimeSynthPlaybackActionType::Release:
        if (!skipInternalRelease && synthVoices_[idx]) {
          synthVoices_[idx]->release();
        }
        publishPatternNoteOff_(idx);
        break;

      case PhraseRuntime::RuntimeSynthPlaybackActionType::Start:
        if (synthVoices_[idx]) {
          internal |= synthVoices_[idx]->startNote(
              noteToFreq(internalVoiceNote(event.note)), accent, slide,
              event.velocity);
        }
        issued |= publishPatternNoteOn_(idx, event.note, event.velocity, accent, slide);
        LedManager::instance().onVoiceTriggered(
            idx == 0 ? VoiceId::SynthA : VoiceId::SynthB,
            sceneManager_.currentScene().led);
        break;

      case PhraseRuntime::RuntimeSynthPlaybackActionType::Retrigger:
        if (synthVoices_[idx]) synthVoices_[idx]->release();
        publishPatternNoteOff_(idx);
        if (synthVoices_[idx]) {
          synthVoices_[idx]->startNote(
              noteToFreq(internalVoiceNote(event.note)), accent, slide,
              event.velocity);
        }
        publishPatternNoteOn_(idx, event.note, event.velocity, accent, slide);
        LedManager::instance().onVoiceTriggered(
            idx == 0 ? VoiceId::SynthA : VoiceId::SynthB,
            sceneManager_.currentScene().led);
        break;

      default:
        break;
    }
  }

  if (chordActions && monoStart) {
    // A one-note onset ended the chord and already took the internal synth.
    chordInternalNote_[idx] = -1;
  } else if (chordActions) {
    internal |= followChordWithInternalVoice_(idx, topRestarted);
  }
  if (preview && (internal || issued)) {
    if (internal) preview->localHeard.store(preview->sounding, std::memory_order_release);
    if (issued) preview->midiGeneration.store(generation, std::memory_order_release);
    preview->heard.store(preview->sounding, std::memory_order_release);
  }
}

// One chord-voice action on the MIDI wire. Returns true when it (re)started
// the note, so the internal synth can re-attack if that note is the top one.
bool MiniAcid::translateChordVoiceAction_(
    int synthIdx, const PhraseRuntime::RuntimeSynthPlaybackAction& action, bool& issued) {
  const int idx = clamp303Voice(synthIdx);
  const PhraseRuntime::RuntimeSynthEvent& event = action.event;
  const bool accent = (event.flags & PhraseRuntime::kEventAccent) != 0;
  if (action.type == PhraseRuntime::RuntimeSynthPlaybackActionType::Release) {
    publishChordNoteOff_(idx, event.note);
    return false;
  }
  if (action.type == PhraseRuntime::RuntimeSynthPlaybackActionType::Retrigger) {
    publishChordNoteOff_(idx, event.note);
  }
  issued |= publishChordNoteOn_(idx, event.note, event.velocity, accent);
  LedManager::instance().onVoiceTriggered(
      idx == 0 ? VoiceId::SynthA : VoiceId::SynthB,
      sceneManager_.currentScene().led);
  return true;
}

bool MiniAcid::followChordWithInternalVoice_(int synthIdx, bool topRestarted) {
  const int idx = clamp303Voice(synthIdx);
  const auto& state = patternPlaybackState_[idx];
  const int top = state.topNote();
  if (top < 0) {
    if (chordInternalNote_[idx] >= 0 && synthVoices_[idx]) {
      synthVoices_[idx]->release();
    }
    chordInternalNote_[idx] = -1;
    const uint8_t clearMask =
        static_cast<uint8_t>(~static_cast<uint8_t>(1u << idx));
    patternOwnedMask_.fetch_and(clearMask, std::memory_order_release);
    return false;
  }
  if (top == chordInternalNote_[idx] && !topRestarted) return false;
  bool issued = false;
  for (uint8_t v = 0; v < state.voiceCount(); ++v) {
    const auto& voice = state.voiceEvent(v);
    if (static_cast<int>(voice.note) != top) continue;
    if (synthVoices_[idx]) {
      issued = synthVoices_[idx]->startNote(
          noteToFreq(internalVoiceNote(voice.note)),
          (voice.flags & PhraseRuntime::kEventAccent) != 0, false,
          voice.velocity);
    }
    break;
  }
  chordInternalNote_[idx] = static_cast<int16_t>(top);
  return issued;
}

bool MiniAcid::publishChordNoteOn_(int synthIdx, uint8_t note,
                                   uint8_t velocity, bool accent) {
  const int idx = clamp303Voice(synthIdx);
  patternOwnedMask_.fetch_or(
      static_cast<uint8_t>(1u << idx), std::memory_order_release);
  if (!patternEventQueue_) return false;
  const int wireVelocity = static_cast<int>(velocity) +
      (accent ? kPatternMidiAccentVelocityBoost : 0);
  return patternEventQueue_->tryPush(MusicalEvent{
      MusicalEventType::NoteOn,
      MusicalEventSource::PatternPlayer,
      idx == 0 ? MusicalEventTarget::SynthA : MusicalEventTarget::SynthB,
      0,
      note,
      static_cast<uint8_t>(std::clamp(wireVelocity, 1, 127)),
      kMusicalEventChord,
  });
}

void MiniAcid::publishChordNoteOff_(int synthIdx, uint8_t note) {
  const int idx = clamp303Voice(synthIdx);
  if (!patternEventQueue_) return;
  // A failed critical enqueue records a target-scoped panic in the queue.
  patternEventQueue_->tryPush(MusicalEvent{
      MusicalEventType::NoteOff,
      MusicalEventSource::PatternPlayer,
      idx == 0 ? MusicalEventTarget::SynthA : MusicalEventTarget::SynthB,
      0,
      note,
      0,
      kMusicalEventChord,
  });
}

uint32_t MiniAcid::currentAbsoluteSubtick_() const {
  const uint32_t fractionalSubtick = static_cast<uint32_t>(
      (tickPhaseAccum_ & 0xFFFFFFFFULL) >> 28);
  return currentTick_ * static_cast<uint32_t>(PhraseRuntime::kSubticksPerTick) +
         fractionalSubtick;
}

const PhraseRuntime::RuntimeSynthEventBuffer* MiniAcid::retainedWorkingMelody_(
    int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return nullptr;
  const int idx = clamp303Voice(voiceIndex);
  const auto* melody = workingMaterial_[idx].melodyIfHeld();
  if (melody == nullptr) return nullptr;
  if (!RuntimePhraseEdit::validate(*melody)) return nullptr;
  return melody;
}

const PhraseRuntime::RuntimeSynthEventBuffer* MiniAcid::readableWorkingMelody_(
    int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return nullptr;
  const int idx = clamp303Voice(voiceIndex);
  if (activeMaterial_[idx].kind != GroovePuterMaterial::MaterialKind::Melody) {
    return nullptr;
  }
  return retainedWorkingMelody_(idx);
}

bool MiniAcid::Answer::ready() const {
  if (invalid.load() || heard.load(std::memory_order_acquire) != version) return false;
  if (localHeard.load(std::memory_order_acquire) == version) return true;
  const MusicalEventQueue* queue = owner->patternEventQueue_;
  const auto target = voice == 0 ? MusicalEventTarget::SynthA : MusicalEventTarget::SynthB;
  return queue && queue->generationFor(target) == midiGeneration.load(std::memory_order_acquire) &&
      GroovePuterOutput::allowsMidi(target, GroovePuterOutput::SourceClass::Pattern);
}

bool MiniAcid::answerConflict_(int v) const {
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  return songMode_ || draftMask_ || isPageLoading() || liveQueuedRow() >= 0 ||
      GroovePuterMidi::externalClockOwnsTransport() || acceptedMelodyAudition_ ||
      hasPendingMaterial(v) || isGoQueued(v) || pairPlay_[v].armed ||
      (pairPlay_[v].active && !pairPlay_[v].paused) ||
      g_auditionSession.load(std::memory_order_acquire) || pendingAudibleActivation(*this);
}

bool MiniAcid::answerMuted(int v) const {
  return playbackTrackMuted_(v, v == 0 ? mute303 : mute303_2);
}

const char* MiniAcid::beginAnswer(int v) {
  using namespace MelodyAnswer;
  if (v < 0 || v >= NUM_303_VOICES || answer_ || answerConflict_(v))
    return "ANSWER: CHECK CLOCK / NEXT";
  const auto* src = readableWorkingMelody_(v);
  if (!src || !src->count) return "WRITE BAR 1 FIRST";
  constexpr unsigned bar = PhraseRuntime::kTicksPerBar;
  if (src->lengthTicks != bar && src->lengthTicks != 2 * bar) return "NEED 1 OR 2 BARS";
  if (!RuntimePhraseEdit::validate(*src)) return "CHECK MELODY";
  for (unsigned i = 0; i < src->count; ++i) {
    const auto& e = src->events[i];
    if (e.startTick >= bar) return "BAR 2 OCCUPIED";
    if (e.durationSubticks > (bar - e.startTick) * PhraseRuntime::kSubticksPerTick)
      return "NOTE CROSSES BAR 2";
  }
  if (src->count * 2 > PhraseRuntime::kMaxSynthEvents) return "ANSWER > 128 NOTES";

  std::unique_ptr<Answer> a(new (std::nothrow) Answer);
  if (!a) return "NO MEMORY";
  const auto& name = PatternPagingService::currentProjectName();
  if (name.size() >= sizeof(a->project) || synthEngineNames_[v].size() >= sizeof(a->engine))
    return "CHECK PROJECT NAME";
  std::strcpy(a->project, name.c_str());
  std::strcpy(a->engine, synthEngineNames_[v].c_str());
  a->voice = v;
  a->owner = this;
  a->slot = current303GlobalSlot_(v);
  a->activeSlot = activeMaterial_[v].slot;
  a->drum = currentDrumPatternIndex();
  a->drumBank = currentDrumBankIndex();
  a->length = src->lengthTicks;
  a->generation = SceneManager::replaceGeneration();
  const auto& scene = sceneManager_.currentScene();
  a->root = scene.generatorParams.scaleRoot;
  a->scale = scene.generatorParams.scale;
  a->swing = scene.feel.swingPct;
  a->mask = scene.feel.swingMask;
  const auto& drums = sceneManager_.getCurrentDrumPattern();
  a->groove = drums.groove;
  std::memcpy(a->drums, drums.voices, sizeof(a->drums));
  for (unsigned i = 0; i < src->count; ++i)
    if (src->events[i].probability) a->silent = false;

  // Scratch becomes published storage. Never allocate another copy for Enter.
  for (unsigned dir = 0; dir < 3; ++dir) {
    std::unique_ptr<Buffer> out(new (std::nothrow) Buffer);
    if (!out) return "NO MEMORY";
    if (!prepare(*src, drums, ProjectKey::pitchClass(a->root),
                 static_cast<ProjectKey::ScaleTypeValue>(a->scale), 17,
                 static_cast<Direction>(dir), *out, a->swing, a->mask) ||
        !RuntimePhraseEdit::validate(*out))
      return "CHECK MELODY / KEY";
    bool duplicate = false;
    for (unsigned i = 0; i < a->count; ++i)
      if (RuntimePhraseEdit::same(*out, *a->choices[i])) duplicate = true;
    if (!duplicate) {
      a->direction[a->count] = dir;
      a->choices[a->count++] = std::move(out);
    }
  }
  a->temporary = !playing;
  a->session = ++answerSession_;
  if (a->temporary) start();
  a->origin = currentTick_ < bar ? bar :
      currentTick_ - phraseRelativeTick_(v, currentTick_, a->length);
  answer_ = std::move(a);
  return nullptr;
}

bool MiniAcid::answerCurrent(int v) const {
  auto* a = answerFor(v);
  if (!a || a->invalid.load() || !playing || answerConflict_(v) ||
      a->generation != SceneManager::replaceGeneration() ||
      a->slot != current303GlobalSlot_(v) || a->activeSlot != activeMaterial_[v].slot ||
      a->drum != currentDrumPatternIndex() || a->drumBank != currentDrumBankIndex() ||
      PatternPagingService::currentProjectName() != a->project ||
      synthEngineNames_[v] != a->engine) return false;
  const auto& scene = sceneManager_.currentScene();
  const auto& d = sceneManager_.getCurrentDrumPattern();
  const auto* src = readableWorkingMelody_(v);
  if (!src || src->lengthTicks != a->length || src->count * 2 != a->choices[0]->count ||
      a->root != scene.generatorParams.scaleRoot || a->scale != scene.generatorParams.scale ||
      a->swing != scene.feel.swingPct || a->mask != scene.feel.swingMask ||
      a->groove.swing != d.groove.swing || a->groove.humanize != d.groove.humanize ||
      std::memcmp(a->drums, d.voices, sizeof(a->drums))) return false;
  for (unsigned i = 0; i < src->count; ++i) {
    const auto& before = a->choices[0]->events[i];
    const auto& now = src->events[i];
    if (now.startTick != before.startTick ||
        !RuntimePhraseEdit::sameEventExceptStart(now, before)) return false;
  }
  return true;
}

void MiniAcid::finishAnswer(int v, bool accepted) {
  if (!answerFor(v)) return;
  auto a = std::move(answer_);
  if (accepted) melodyPhaseOriginTick_[v] = a->origin;
  if (a->temporary && playing && !GroovePuterMidi::externalClockOwnsTransport()) stop();
  else if (!accepted && playing && a->active >= 0 &&
           (currentTick_ - a->origin) % 768u >= 384u)
    hardBarrierPatternPlayback_(v);
}

const PhraseRuntime::RuntimeSynthEventBuffer* MiniAcid::playbackMelody_(
    int voiceIndex) const {
  if (acceptedMelodyAuditionActive(voiceIndex)) return acceptedMelodyAudition_.get();
  return readableWorkingMelody_(voiceIndex);
}

uint16_t MiniAcid::phraseRelativeTick_(int voiceIndex, uint32_t absoluteTick,
                                      uint16_t lengthTicks) const {
  if (lengthTicks == 0) return 0;
  const uint32_t origin = melodyPhaseOriginTick_[clamp303Voice(voiceIndex)];
  const uint32_t elapsed =
      absoluteTick >= origin ? absoluteTick - origin : absoluteTick;
  return static_cast<uint16_t>(elapsed % lengthTicks);
}

void MiniAcid::triggerPhraseOnsets_(int voiceIndex, uint32_t absoluteTick,
                                    uint32_t absoluteStartSubtick,
                                    const MacroPlaybackContext* macroContext) {
  const auto* phrase = playbackMelody_(voiceIndex);
  if (phrase == nullptr || phrase->lengthTicks == 0) return;
  uint16_t phraseTick = phraseRelativeTick_(voiceIndex, absoluteTick, phrase->lengthTicks);
  auto* a = answerFor(voiceIndex);
  if (a && !a->invalid.load() && absoluteTick >= a->origin) {
    const uint16_t tick = (absoluteTick - a->origin) % 768u;
    if (tick == 384) {
      a->active = a->selected;
      a->sounding = a->version;
    }
    if (tick >= 384 && a->active >= 0) {
      phraseTick = tick;
      phrase = a->choices[a->active].get();
    }
  }
  const PhraseRuntime::RuntimeSynthEvent* nextEvent = nullptr;
  uint16_t nextEventIndex = 0;
  if (macroContext != nullptr && macroContext->state.tension != 0) {
    for (uint16_t i = 0; i < phrase->count; ++i) {
      const auto& candidate = phrase->events[i];
      if (candidate.startTick <= phraseTick) continue;
      if (nextEvent == nullptr || candidate.startTick < nextEvent->startTick) {
        nextEvent = &candidate;
        nextEventIndex = i;
      }
    }
  }
  const bool chord = RuntimePhraseEdit::hasOverlappingNotes(*phrase);
  // A chord plays every onset in event order; monophonic phrases pick the
  // first match. Resolve the playback buffer only once for the entire tick.
  for (uint16_t i = 0; i < phrase->count; ++i) {
    if (phrase->events[i].startTick == phraseTick) {
      triggerSynthStep_(voiceIndex, phrase->events[i], absoluteStartSubtick,
                        chord, macroContext, i, nextEvent, nextEventIndex,
                        phrase->lengthTicks);
      if (!chord) break;
    }
  }
}

void MiniAcid::triggerSynthStep_(
    int synthIdx,
    const PhraseRuntime::RuntimeSynthEvent& event,
    uint32_t absoluteStartSubtick,
    bool chordVoice,
    const MacroPlaybackContext* macroContext,
    uint16_t eventIndex,
    const PhraseRuntime::RuntimeSynthEvent* nextEvent,
    uint16_t nextEventIndex,
    uint16_t lengthTicks) {
  const int songPattern = songPatternIndexForTrack(
      synthIdx == 0 ? SongTrack::SynthA : SongTrack::SynthB);
  if (songPattern < 0) return;
  if (songMode_ && songVoiceState_[synthIdx] == SongVoiceState::Awaiting) return;
  if (playbackTrackMuted_(synthIdx, synthIdx == 0 ? mute303 : mute303_2)) {
    // Show programmed rhythm without rolling probability for a silent voice.
    if (event.probability) trackPulseTicks_[synthIdx] = trackPulseLength_;
    return;
  }

  PhraseRuntime::RuntimeSynthEvent transformedEvent{};
  const PhraseRuntime::RuntimeSynthEvent* playableEvent = &event;
  if (macroContext != nullptr) {
    const uint32_t seed = macroContext->seed ^
        (static_cast<uint32_t>(synthIdx) * 0x9E3779B9u);
    if (GroovePuterPerformance::Macros::transformEvent(
            event, nextEvent, eventIndex, nextEventIndex, lengthTicks,
            macroContext->state, macroContext->harmony, seed,
            transformedEvent) == GroovePuterPerformance::Macros::ApplyResult::Ready) {
      playableEvent = &transformedEvent;
    }
  }
  const PhraseRuntime::RuntimeSynthEvent& playbackEvent = *playableEvent;

  // Preserve legacy RNG consumption exactly: ghost first, probability only
  // after ghost accepts. Projection is deterministic and never consumes RNG.
  const bool ghost = (playbackEvent.flags & PhraseRuntime::kEventGhost) != 0;
  if (ghost && (rand() % 100 >= 80)) return;
  if (playbackEvent.probability < 100 &&
      (rand() % 100 >= playbackEvent.probability)) return;
  trackPulseTicks_[synthIdx] = trackPulseLength_;

  const auto actions = chordVoice
          ? patternPlaybackState_[synthIdx].acceptChordOnset(
                playbackEvent, absoluteStartSubtick)
          : patternPlaybackState_[synthIdx].acceptOnset(playbackEvent,
                                                         absoluteStartSubtick);
  auto* a = answerFor(synthIdx);
  const bool response = a && a->active >= 0 && !a->invalid.load() && event.startTick >= 384 &&
      &event == &a->choices[a->active]->events[eventIndex];
  consumePatternPlaybackActions_(synthIdx, actions, response ? a : nullptr);

  RetrigState& retrig = synthIdx == 0 ? retrigA_ : retrigB_;
  retrig.active = false;
  patternRetrigEvent_[synthIdx] = playbackEvent;
  if (playbackEvent.fx == static_cast<uint8_t>(StepFx::Retrig) &&
      playbackEvent.fxParam > 0) {
    // Legacy projects could persist the old 0..255 parameter range. Execution
    // follows the new bounded musician-facing contract even before the user
    // edits that step.
    const int retrigCount = static_cast<int>(
        GroovePuterUndo::PatternEdit::clampRetrigCount(event.fxParam));
    retrig.countRemaining = retrigCount;

    // Rn means N audible retriggers of this onset. RuntimeSynthPlaybackState
    // correctly refuses to retrigger a note after its gate has released, so
    // schedule the requested repeats inside the event's actual gate instead of
    // across the whole 16th-step. Cap long/tied events to one physical step:
    // step FX belongs to this step, not to the following one.
    constexpr uint32_t kSubticksPerStep =
        24u * static_cast<uint32_t>(PhraseRuntime::kSubticksPerTick);
    const uint32_t gateSubticks = std::max<uint32_t>(
        1u, std::min<uint32_t>(playbackEvent.durationSubticks, kSubticksPerStep));
    const float gateFraction =
        static_cast<float>(gateSubticks) / static_cast<float>(kSubticksPerStep);
    const int retrigSpanSamples =
        std::max(1, static_cast<int>(samplesPerStep_ * gateFraction));
    retrig.interval =
        std::max(1, retrigSpanSamples / (retrigCount + 1));
    retrig.counter = retrig.interval;
    retrig.active = true;
  }
}

void MiniAcid::triggerDrumVoice_(int voiceIdx, const DrumStep& step) {
  bool muted = false;
  switch(voiceIdx) {
      case kDrumKickVoice: muted = playbackTrackMuted_(2, muteKick); break;
      case kDrumSnareVoice: muted = playbackTrackMuted_(3, muteSnare); break;
      case kDrumHatVoice: muted = playbackTrackMuted_(4, muteHat); break;
      case kDrumOpenHatVoice: muted = playbackTrackMuted_(5, muteOpenHat); break;
      case kDrumMidTomVoice: muted = playbackTrackMuted_(6, muteMidTom); break;
      case kDrumHighTomVoice: muted = playbackTrackMuted_(7, muteHighTom); break;
      case kDrumRimVoice: muted = playbackTrackMuted_(8, muteRim); break;
      case kDrumClapVoice: muted = playbackTrackMuted_(9, muteClap); break;
  }

  if (muted) {
    if (step.probability) trackPulseTicks_[NUM_303_VOICES + voiceIdx] = trackPulseLength_;
    return;
  }
  if (step.probability < 100 && (rand() % 100 >= step.probability)) return;
  trackPulseTicks_[NUM_303_VOICES + voiceIdx] = trackPulseLength_;

  bool accent = step.accent;
#if GROOVEPUTER_ENABLE_SAMPLER
  bool rev = (step.fx == (uint8_t)StepFx::Reverse);
#endif
  
  switch(voiceIdx) {
    case kDrumKickVoice: 
        drums->triggerKick(accent, (uint8_t)step.velocity);
#if GROOVEPUTER_ENABLE_SAMPLER
        if (sampleStore) samplerTrack->triggerPad(0, accent ? 1.0f : 0.6f, *sampleStore, rev);
#endif
        LedManager::instance().onVoiceTriggered(VoiceId::DrumKick, sceneManager_.currentScene().led);
        break;
    case kDrumSnareVoice:
        drums->triggerSnare(accent, (uint8_t)step.velocity);
#if GROOVEPUTER_ENABLE_SAMPLER
        if (sampleStore) samplerTrack->triggerPad(1, accent ? 1.0f : 0.6f, *sampleStore, rev);
#endif
        LedManager::instance().onVoiceTriggered(VoiceId::DrumSnare, sceneManager_.currentScene().led);
        break;
    case kDrumHatVoice:
        drums->triggerHat(accent, (uint8_t)step.velocity);
#if GROOVEPUTER_ENABLE_SAMPLER
        if (sampleStore) samplerTrack->triggerPad(2, accent ? 1.0f : 0.6f, *sampleStore, rev);
#endif
        LedManager::instance().onVoiceTriggered(VoiceId::DrumHatC, sceneManager_.currentScene().led);
        break;
    case kDrumOpenHatVoice:
        drums->triggerOpenHat(accent, (uint8_t)step.velocity);
#if GROOVEPUTER_ENABLE_SAMPLER
        if (sampleStore) samplerTrack->triggerPad(3, accent ? 1.0f : 0.6f, *sampleStore, rev);
#endif
        LedManager::instance().onVoiceTriggered(VoiceId::DrumHatO, sceneManager_.currentScene().led);
        break;
    case kDrumMidTomVoice:
        drums->triggerMidTom(accent, (uint8_t)step.velocity);
#if GROOVEPUTER_ENABLE_SAMPLER
        if (sampleStore) samplerTrack->triggerPad(4, accent ? 1.0f : 0.6f, *sampleStore, rev);
#endif
        LedManager::instance().onVoiceTriggered(VoiceId::DrumTomM, sceneManager_.currentScene().led);
        break;
    case kDrumHighTomVoice:
        retrigDrums_[voiceIdx].cymbal = step.isCymbal();
        drums->triggerPerc2(step.isCymbal(), accent, (uint8_t)step.velocity);
#if GROOVEPUTER_ENABLE_SAMPLER
        if (sampleStore) samplerTrack->triggerPad(5, accent ? 1.0f : 0.6f, *sampleStore, rev);
#endif
        LedManager::instance().onVoiceTriggered(VoiceId::DrumTomH, sceneManager_.currentScene().led);
        break;
    case kDrumRimVoice:
        drums->triggerRim(accent, (uint8_t)step.velocity);
#if GROOVEPUTER_ENABLE_SAMPLER
        if (sampleStore) samplerTrack->triggerPad(6, accent ? 1.0f : 0.6f, *sampleStore, rev);
#endif
        LedManager::instance().onVoiceTriggered(VoiceId::DrumRim, sceneManager_.currentScene().led);
        break;
    case kDrumClapVoice:
        drums->triggerClap(accent, (uint8_t)step.velocity);
#if GROOVEPUTER_ENABLE_SAMPLER
        if (sampleStore) samplerTrack->triggerPad(7, accent ? 1.0f : 0.6f, *sampleStore, rev);
#endif
        LedManager::instance().onVoiceTriggered(VoiceId::DrumClap, sceneManager_.currentScene().led);
        break;
  }
  
  if (step.fx != (uint8_t)StepFx::Reverse) {
      setupDrumStepFx_(voiceIdx, step.fx, step.fxParam, (uint8_t)step.velocity);
  } else {
      retrigDrums_[voiceIdx].active = false;
  }
}

void MiniAcid::advanceSongBar_() {
  if (draftMask_) {
    if (songBarIndex_ >= 0) {
      int next = draftBar_;
      for (int n = 0; n < 4; ++n) {
        next = (next + 1) % 4;
        if (draftMask_ & (1u << next)) break;
      }
      draftBar_ = next;
    }
    songBarIndex_ = 0;
    return;
  }
  const SongCycleBoundary boundary = nextSongCycleBoundary(
      songBarIndex_, sceneManager_.currentScene().feel.patternBars);
  songBarIndex_ = boundary.barIndex;

  if (boundary.advanceRow) {
    cyclePulseCounter_ = cyclePulseCounter_ + 1;
    if (songMode_) {
      advanceSongPlayhead();
    }
  }
}

// P3: Bounded Phrase Source

void MiniAcid::selectStepsForEditing(int voiceIndex) {
  const int idx = clamp303Voice(voiceIndex);
  if (songMode_ && songVoiceState_[idx] == SongVoiceState::InSync &&
      currentSequencedSource(idx) == SequencedSource::Phrase &&
      !workingMelodyUnsaved_(idx)) {
    songVoiceState_[idx] = SongVoiceState::ManualSteps;
  }
  setSequencedSource(idx, SequencedSource::Pattern);
}

void MiniAcid::setSequencedSource(int voiceIndex, SequencedSource source) {
  const int voice = clamp303Voice(voiceIndex);
  if (source == SequencedSource::Phrase) {
    if (retainedWorkingMelody_(voice) == nullptr) return;
    if (songVoiceState_[voice] == SongVoiceState::ManualSteps)
      songVoiceState_[voice] = SongVoiceState::InSync;
  }
  const GroovePuterMaterial::MaterialKind nextKind =
      source == SequencedSource::Phrase
          ? GroovePuterMaterial::MaterialKind::Melody
          : GroovePuterMaterial::MaterialKind::Pattern;
  if (activeMaterial_[voice].kind == nextKind) return;
  if (auto* a = answerFor(voice)) a->invalid.store(true);
  if (acceptedMelodyAuditionActive(voice))
    acceptedMelodyAuditionVoice_.store(-1, std::memory_order_release);
  hardBarrierPatternPlayback_(voice);
  activeMaterial_[voice].kind = nextKind;
  PairPlayState& pair = pairPlay_[voice];
  if (nextKind == GroovePuterMaterial::MaterialKind::Pattern && pair.paused) {
    // Back on STEPS: the pair resumes from slot N, with the same start rules
    // as togglePairPlay (bar line armed while playing, no flip while stopped).
    pair.paused = false;
    pair.phase = 0;
    pair.skipFlip = !playing;
    pair.armed = playing;
    LOG_PRINTF("[PAIR] resume voice=%d slot=%d\n", voice, pair.base);
  }
}

MiniAcid::SequencedSource MiniAcid::currentSequencedSource(int voiceIndex) const {
  return activeMaterial_[clamp303Voice(voiceIndex)].kind ==
                 GroovePuterMaterial::MaterialKind::Melody
             ? SequencedSource::Phrase
             : SequencedSource::Pattern;
}

bool MiniAcid::initPendingMaterial() {
  for (int voice = 0; voice < NUM_303_VOICES; ++voice) {
    if (pendingMaterial_[voice].melody != nullptr) continue;
    pendingMaterial_[voice].melody =
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer();
    if (pendingMaterial_[voice].melody == nullptr) return false;
  }
  if (!sourceAnchorSnapshot_) {
    sourceAnchorSnapshot_.reset(
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer[NUM_303_VOICES]);
  }
  if (!sourceAnchorUndoSnapshot_) {
    sourceAnchorUndoSnapshot_.reset(
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer[NUM_303_VOICES]);
  }
  return sourceAnchorMemoryReady_();
}

bool MiniAcid::pendingMaterialReady() const {
  for (int voice = 0; voice < NUM_303_VOICES; ++voice) {
    if (pendingMaterial_[voice].melody == nullptr) return false;
  }
  return true;
}

bool MiniAcid::sourceAnchorMemoryReady_() const {
  return sourceAnchorSnapshot_ != nullptr && sourceAnchorUndoSnapshot_ != nullptr;
}

const void* MiniAcid::pendingMaterialAddress(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return nullptr;
  return pendingMaterial_[voiceIndex].melody;
}

bool MiniAcid::hasPendingMaterial(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  return pendingMaterial_[voiceIndex].queued &&
         pendingMaterial_[voiceIndex].songRow < 0;
}

MiniAcid::CurrentNextState MiniAcid::classifyCurrentForNext_(
    int voiceIndex, GroovePuterMaterial::MaterialReference& reference,
    GroovePuterMaterial::MaterialVersionToken& acceptedVersion) const {
  using GroovePuterMaterial::MaterialKind;

  reference = {};
  acceptedVersion = {};
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return CurrentNextState::UnsupportedCurrentState;
  }

  const int idx = clamp303Voice(voiceIndex);
  if (!current303MaterialReference_(idx, reference)) {
    return CurrentNextState::UnsupportedCurrentState;
  }

  const Scene& scene = sceneManager_.currentScene();
  const int residentSlot = GroovePuterMaterial::residentSlotFor(reference.address);
  if (GroovePuterMaterial::residentKind(scene, idx, residentSlot) !=
      MaterialKind::Pattern) {
    // Accepted Melody requires filesystem resolution to prove canonical bytes.
    // FS2A deliberately performs no SD I/O in the NEXT lifecycle gate.
    return CurrentNextState::UnsupportedCurrentState;
  }

  const int bank = current303BankIndex(idx);
  const int pattern = display303LocalPatternIndex(idx);
  if (bank < 0 || bank >= kBankCount || pattern < 0 ||
      pattern >= Bank<SynthPattern>::kPatterns) {
    return CurrentNextState::UnsupportedCurrentState;
  }

  const SynthPattern& accepted = idx == 0
      ? scene.synthABanks[bank].patterns[pattern]
      : scene.synthBBanks[bank].patterns[pattern];
  acceptedVersion = GroovePuterMaterial::versionForPattern(accepted);

  const auto& working = workingMaterial_[idx];
  if (working.empty()) return CurrentNextState::CleanAcceptedPattern;
  if (working.holdsMelody()) return CurrentNextState::DirtyCurrent;
  if (!working.patternMatches(reference)) {
    // Retained Working that cannot be proven to belong to CURRENT is not safe
    // to overwrite. Fail closed instead of guessing from address alone.
    return CurrentNextState::UnsupportedCurrentState;
  }
  if (GroovePuterMaterial::versionForPattern(working.pattern()) !=
      acceptedVersion) {
    return CurrentNextState::DirtyCurrent;
  }
  return CurrentNextState::CleanAcceptedPattern;
}

MiniAcid::PreparationBasis MiniAcid::captureCurrentPreparationBasis(
    int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return PreparationBasis{};
  }
  const int idx = clamp303Voice(voiceIndex);
  GroovePuterMaterial::MaterialReference reference{};
  if (!current303MaterialReference_(idx, reference)) {
    return PreparationBasis{};
  }

  const auto& working = workingMaterial_[idx];
  if (working.holdsMelody()) {
    const auto* melody = working.melodyIfHeld();
    if (melody == nullptr || !RuntimePhraseEdit::validate(*melody)) {
      return PreparationBasis{};
    }
    return {reference, GroovePuterMaterial::MaterialKind::Melody,
            GroovePuterMaterial::versionForMelody(*melody)};
  }

  if (working.holdsPattern()) {
    if (!working.patternMatches(reference)) {
      return PreparationBasis{};
    }
    return {reference, GroovePuterMaterial::MaterialKind::Pattern,
            GroovePuterMaterial::versionForPattern(working.pattern())};
  }

  // working is empty: CURRENT is the accepted Pattern
  const Scene& scene = sceneManager_.currentScene();
  const int residentSlot =
      GroovePuterMaterial::residentSlotFor(reference.address);
  if (GroovePuterMaterial::residentKind(scene, idx, residentSlot) !=
      GroovePuterMaterial::MaterialKind::Pattern) {
    return PreparationBasis{};
  }

  const int bank = current303BankIndex(idx);
  const int pattern = display303LocalPatternIndex(idx);
  if (bank < 0 || bank >= kBankCount || pattern < 0 ||
      pattern >= Bank<SynthPattern>::kPatterns) {
    return PreparationBasis{};
  }

  const SynthPattern& accepted = idx == 0
      ? scene.synthABanks[bank].patterns[pattern]
      : scene.synthBBanks[bank].patterns[pattern];
  return {reference, GroovePuterMaterial::MaterialKind::Pattern,
          GroovePuterMaterial::versionForPattern(accepted)};
}

MiniAcid::NextPrepareResult MiniAcid::prepareNextMelody(
    int voiceIndex,
    const PhraseRuntime::RuntimeSynthEventBuffer& melody,
    const PreparationBasis& basis,
    GroovePuterMaterial::IdeaClassification classification) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return NextPrepareResult::InvalidVoice;
  }
  if (!RuntimePhraseEdit::validate(melody)) {
    return NextPrepareResult::InvalidCandidate;
  }
  // The NEXT buffer is reserved for the Song when its next row brings this
  // voice a different Melody; a user candidate there would be overwritten.
  if (songNeedsNext_(voiceIndex)) {
    return NextPrepareResult::UnsupportedCurrentState;
  }

  PendingMaterial& pending = pendingMaterial_[voiceIndex];
  if (pending.melody == nullptr) {
    return NextPrepareResult::PendingUnavailable;
  }

  const PreparationBasis actualBasis =
      captureCurrentPreparationBasis(voiceIndex);
  if (!actualBasis.valid()) {
    return NextPrepareResult::UnsupportedCurrentState;
  }
  if (!basis.valid() || actualBasis != basis) {
    return NextPrepareResult::StalePreparationBasis;
  }

  const bool replacingLifecycleCandidate =
      pending.queued && pending.lifecycleBound;

  // stagePendingMaterial validates/copies before publishing queued metadata, so
  // causal metadata is replaced only after the new payload is fully staged.
  if (!stagePendingMaterial(
          voiceIndex,
          static_cast<uint16_t>(actualBasis.reference.address.globalSlot),
          GroovePuterMaterial::MaterialKind::Melody, &melody)) {
    return NextPrepareResult::PendingUnavailable;
  }

  pendingGeneration_[voiceIndex]++;
  if (goQueued_[voiceIndex] && goQueuedGeneration_[voiceIndex] != pendingGeneration_[voiceIndex]) {
    goQueued_[voiceIndex] = false;
  }

  pending.preparedFor = actualBasis.reference;
  pending.basisKind = actualBasis.kind;
  pending.acceptedVersion = actualBasis.version;
  pending.ideaClassification = classification;
  pending.lifecycleBound = true;
  return replacingLifecycleCandidate ? NextPrepareResult::Replaced
                                     : NextPrepareResult::Prepared;
}

bool MiniAcid::cancelNextMaterial(int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  const int idx = clamp303Voice(voiceIndex);
  cancelGoQueue(idx);
  pendingGeneration_[idx]++;
  PendingMaterial& pending = pendingMaterial_[idx];
  if (!pending.queued || !pending.lifecycleBound) return false;

  pending.queued = false;
  pending.lifecycleBound = false;
  stepVariation_[idx] = {};
  pending.preparedFor = {};
  pending.basisKind = GroovePuterMaterial::MaterialKind::Pattern;
  pending.acceptedVersion = {};
  pending.ideaClassification = GroovePuterMaterial::IdeaClassification::Unknown;
  return true;
}

bool MiniAcid::acquireWorkingMelodySource(
    int voiceIndex,
    PhraseRuntime::RuntimeSynthEventBuffer& outBuffer) const {
  return acquireWorkingMelodySourceImpl_(voiceIndex, outBuffer, nullptr);
}

bool MiniAcid::acquireWorkingMelodySourceImpl_(
    int voiceIndex,
    PhraseRuntime::RuntimeSynthEventBuffer& outBuffer,
    uint8_t (*sourceSteps)[SynthPattern::kSteps]) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  const int idx = clamp303Voice(voiceIndex);

  // If working holds Melody, use it directly without reinterpreting union
  if (workingMaterial_[idx].holdsMelody()) {
    const auto* melody = workingMaterial_[idx].melodyIfHeld();
    if (melody != nullptr && RuntimePhraseEdit::validate(*melody) && melody->count > 0) {
      outBuffer = *melody;
      return true;
    }
    return false;
  }

  // Project the same CURRENT as captureCurrentPreparationBasis. The audible
  // pair can be on N+1 while the selected slot and its edits still belong to N.
  const SynthPattern* pattern = currentWorking303Pattern(idx);
  if (!pattern) {
    const int slot = display303LocalPatternIndex(idx);
    if (slot < 0 || slot >= Bank<SynthPattern>::kPatterns) return false;
    pattern = &sceneManager_.getSynthPattern(idx, slot);
  }
  // G may already have committed new steps while the old take still plays
  // until BAR_START. Never bind those old notes to the new Pattern version.
  if (const auto* audible =
          GroovePuterRhythm::QuantizedGenerationDetail::pendingAudibleSynthPattern(*this, idx)) {
    if (GroovePuterMaterial::versionForPattern(*audible) !=
        GroovePuterMaterial::versionForPattern(*pattern)) return false;
  }
  const Scene& scene = sceneManager_.currentScene();
  const auto recipe = genreManager_.getGrooveRecipe();
  int swingPct = static_cast<int>(scene.feel.swingPct);
  if (swingPct < 50) swingPct = 50;
  if (swingPct > 75) swingPct = 75;

  PhraseRuntime::PatternProjectionSettings settings{};
  settings.synthIndex = static_cast<uint8_t>(idx);
  settings.gateLengthRatio = recipe.gateLengthRatio;
  settings.swingPercent = static_cast<uint8_t>(swingPct);
  const VoiceId voice = idx == 0 ? VoiceId::SynthA : VoiceId::SynthB;
  settings.swingEnabled =
      (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;

  const PhraseRuntime::PatternProjectionStatus projection =
      sourceSteps != nullptr
          ? PhraseRuntime::projectPatternToRuntimeEventsWithSourceSteps(
                *pattern, settings, outBuffer, *sourceSteps)
          : PhraseRuntime::projectPatternToRuntimeEvents(
                *pattern, settings, outBuffer);
  if (projection != PhraseRuntime::PatternProjectionStatus::Ready) {
    return false;
  }

  const uint32_t phraseEndSubtick =
      static_cast<uint32_t>(outBuffer.lengthTicks) *
      PhraseRuntime::kSubticksPerTick;
  for (uint16_t i = 0; i < outBuffer.count; ++i) {
    auto& event = outBuffer.events[i];
    const uint32_t startSubtick =
        static_cast<uint32_t>(event.startTick) *
        PhraseRuntime::kSubticksPerTick;
    if (startSubtick >= phraseEndSubtick) {
      return false;
    }
    const uint32_t maxDuration = phraseEndSubtick - startSubtick;
    if (event.durationSubticks > maxDuration) {
      event.durationSubticks = static_cast<uint16_t>(maxDuration);
    }
  }

  return RuntimePhraseEdit::validate(outBuffer) && outBuffer.count > 0;
}

MiniAcid::StepVariationContext MiniAcid::stepVariationContext_(int idx) const {
  const Scene& scene = sceneManager_.currentScene();
  const auto& key = scene.generatorParams;
  const auto& genre = scene.genre;
  const VoiceId voice = idx == 0 ? VoiceId::SynthA : VoiceId::SynthB;
  const bool swung = (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;
  return {ProjectKey::pitchClass(key.scaleRoot), static_cast<uint8_t>(key.scale),
          static_cast<uint8_t>(genreManager_.generativeMode()), genre.recipe,
          genre.morphTarget, genre.morphAmount,
          static_cast<uint8_t>(swung ? scene.feel.swingPct : 50)};
}

bool MiniAcid::nextSourceMatches_(int idx) const {
  const auto& pending = pendingMaterial_[idx];
  // A retained Melody still has a valid version after switching to STEPS.
  // Neither ENTER nor a previously armed GO should publish over that switch.
  const auto& variation = stepVariation_[idx];
  return activeMaterial_[idx].kind == pending.basisKind &&
         (!variation.kind || variation.context == stepVariationContext_(idx));
}

MiniAcid::GoRequestResult MiniAcid::requestGoNextMaterial(int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return GoRequestResult::InvalidVoice;
  }
  const int idx = clamp303Voice(voiceIndex);
  if (!pendingMaterial_[idx].queued || !pendingMaterial_[idx].lifecycleBound) {
    return GoRequestResult::NoPendingMaterial;
  }

  const PendingMaterial& pending = pendingMaterial_[idx];
  const PreparationBasis currentBasis = captureCurrentPreparationBasis(idx);
  const PreparationBasis preparedBasis{
      pending.preparedFor, pending.basisKind, pending.acceptedVersion};
  // NEXT may have been prepared while Song was on material that did not need
  // the shared buffer, then become stale after a later Pattern transition.
  // Refuse GO before arming the bar-boundary promise; keep NEXT intact so the
  // user gets the existing visible GO: FAILED outcome instead of a silent
  // boundary-time rejection.
  if (!currentBasis.valid() || currentBasis != preparedBasis || !nextSourceMatches_(idx)) {
    return GoRequestResult::Failed;
  }

  if (!playing) {
    const auto res = activateNextMaterialAtBoundary(idx);
    return (res == NextActivationResult::Activated)
        ? GoRequestResult::ActivatedImmediately
        : GoRequestResult::Failed;
  }
  cancelPairPlay(idx, "goqueued");
  goQueued_[idx] = true;
  goQueuedGeneration_[idx] = pendingGeneration_[idx];
  return GoRequestResult::Queued;
}

bool MiniAcid::isGoQueued(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  return goQueued_[clamp303Voice(voiceIndex)];
}

void MiniAcid::cancelGoQueue(int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return;
  goQueued_[clamp303Voice(voiceIndex)] = false;
}

namespace {
// Compare the audible pitches at the local oscillator limits.
bool sameStepSound(const MelodyBarVary::Buffer& a, const MelodyBarVary::Buffer& b) {
  if (a.count != b.count || a.lengthTicks != b.lengthTicks) return false;
  for (uint16_t i = 0; i < a.count; ++i) {
    auto lhs = a.events[i];
    auto rhs = b.events[i];
    lhs.note = MiniAcid::internalVoiceNote(lhs.note);
    rhs.note = MiniAcid::internalVoiceNote(rhs.note);
    if (lhs.startTick != rhs.startTick || !RuntimePhraseEdit::sameEventExceptStart(lhs, rhs)) {
      return false;
    }
  }
  return true;
}
}  // namespace

MiniAcid::NextPrepareResult MiniAcid::developStepVariation(
    int idx, const char*& name) {
  name = nullptr;
  if (!GroovePuterState::legacyGenerationAllowed()) return NextPrepareResult::UnsupportedCurrentState;
  namespace Vary = MelodyBarVary;
  namespace Dev = GroovePuterDevelopment;
  if (idx < 0 || idx >= NUM_303_VOICES) return NextPrepareResult::InvalidVoice;
  if (!sourceAnchorMemoryReady_()) return NextPrepareResult::PendingUnavailable;
  const auto basis = captureCurrentPreparationBasis(idx);
  if (!basis.valid() || basis.kind != GroovePuterMaterial::MaterialKind::Pattern ||
      currentSequencedSource(idx) != SequencedSource::Pattern || songNeedsNext_(idx)) {
    return NextPrepareResult::UnsupportedCurrentState;
  }
  const auto context = stepVariationContext_(idx);
  Vary::Buffer source{};
  if (!acquireWorkingMelodySource(idx, source)) {
    return NextPrepareResult::UnsupportedCurrentState;
  }

  auto& pending = pendingMaterial_[idx];
  const PreparationBasis previous{
      pending.preparedFor, pending.basisKind, pending.acceptedVersion};
  const auto& variation = stepVariation_[idx];
  const bool cycling = pending.queued && pending.lifecycleBound && variation.kind &&
                       previous == basis && variation.context == context;
  constexpr uint8_t octaveUp = Vary::kVariants;
  constexpr uint8_t octaveDown = octaveUp + 1;
  constexpr uint8_t order[] = {
      Vary::Answer, Vary::ShiftEarlier, Vary::ShiftLater,
      Vary::ShiftEarlierTwo, Vary::ShiftLaterTwo, Vary::Sequence,
      Vary::Syncopate, Vary::Contour, Vary::Retrograde,
      Vary::Staccato, Vary::Legato, Vary::Octave, octaveUp, octaveDown};
  constexpr size_t count = sizeof(order) / sizeof(order[0]);
  size_t start = 0;
  if (cycling) {
    while (start < count && order[start] != variation.kind) ++start;
    start = (start + 1) % count;
  }

  const bool anchored = hasSourceAnchorSnapshot_[idx] &&
                        developmentLineage_[idx].sourceAnchorBasis.valid();
  const auto* anchor = anchored ? &sourceAnchorSnapshot_[idx] : &source;
  for (size_t offset = 0; offset < count; ++offset) {
    const uint8_t kind = order[(start + offset) % count];
    Dev::DevelopmentRequest request{};
    request.rootKey = context.root;
    request.scaleType = context.scale;
    request.genreId = context.genre;
    Dev::DevelopmentEvidence evidence{};
    Vary::Buffer candidate{};
    if (kind >= octaveUp) {
      request.octaveShift = kind == octaveUp ? 1 : -1;
      // A wrapped REVOICE can move some notes in the opposite direction.
      bool fits = true;
      for (uint16_t i = 0; i < source.count; ++i) {
        const int note = source.events[i].note + 12 * request.octaveShift;
        if (note < 24 || note > 84) fits = false;
      }
      if (!fits) continue;
      Dev::transformRevoice(source, request, candidate, evidence);
    } else {
      request.transformation = Dev::TransformationKind::None;
      Vary::varyBarInto(
          candidate, source, 0, kind, context.root, context.scale,
          context.genre == static_cast<uint8_t>(GenerativeMode::FunkSoul));
      for (uint16_t i = 0; i < source.count; ++i) {
        const auto& a = source.events[i];
        const auto& b = candidate.events[i];
        evidence.harmony.pitchesChanged |= a.note != b.note;
        evidence.rhythm.onsetsChanged |= a.startTick != b.startTick;
        evidence.bass.articulationChanged |=
            a.flags != b.flags || a.durationSubticks != b.durationSubticks;
      }
    }
    if (!RuntimePhraseEdit::validate(candidate) || sameStepSound(candidate, source) ||
        (cycling && sameStepSound(candidate, *pending.melody))) continue;
    const auto classification = Dev::evaluateClassificationAndG4(
        source, candidate, evidence, request, anchor);
    if (Dev::evaluateDisposition(classification) != Dev::DevelopmentDisposition::Publish) {
      continue;
    }
    if (!(context == stepVariationContext_(idx)) ||
        currentSequencedSource(idx) != SequencedSource::Pattern) {
      return NextPrepareResult::StalePreparationBasis;
    }
    const auto result = prepareNextMelody(idx, candidate, basis, classification.idea);
    if (result == NextPrepareResult::Prepared || result == NextPrepareResult::Replaced) {
      if (!anchored) {
        sourceAnchorSnapshot_[idx] = source;
        hasSourceAnchorSnapshot_[idx] = true;
      }
      stepVariation_[idx] = {kind, context};
      name = kind == octaveUp ? "REVOICE UP"
           : kind == octaveDown ? "REVOICE DOWN" : Vary::name(kind);
    }
    return result;
  }
  return NextPrepareResult::InvalidCandidate;
}

MiniAcid::NextPrepareResult MiniAcid::developWorkingMaterial(
    int voiceIndex,
    const GroovePuterDevelopment::DevelopmentRequest& request,
    GroovePuterDevelopment::DevelopmentResult* outResult,
    GroovePuterDevelopmentSemantic::DevelopmentSemanticObservation* semanticOut) {
  if (!GroovePuterState::legacyGenerationAllowed()) return NextPrepareResult::UnsupportedCurrentState;
  if (semanticOut != nullptr) {
    *semanticOut = GroovePuterDevelopmentSemantic::DevelopmentSemanticObservation{};
  }
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return NextPrepareResult::InvalidVoice;
  }
  const int idx = clamp303Voice(voiceIndex);

  if (!sourceAnchorMemoryReady_()) {
    if (outResult != nullptr) {
      *outResult = {};
      outResult->classification.failureReason = "MATERIAL MEMORY UNAVAILABLE";
    }
    return NextPrepareResult::PendingUnavailable;
  }

  PhraseRuntime::RuntimeSynthEventBuffer sourceBuffer{};
  uint8_t sourceSteps[SynthPattern::kSteps];
  for (uint8_t& step : sourceSteps) step = 0xFFu;
  if (!acquireWorkingMelodySourceImpl_(
          idx, sourceBuffer, semanticOut != nullptr ? &sourceSteps : nullptr)) {
    return NextPrepareResult::UnsupportedCurrentState;
  }

  const PreparationBasis basis = captureCurrentPreparationBasis(idx);
  if (!basis.valid()) {
    return NextPrepareResult::UnsupportedCurrentState;
  }

  if (!hasSourceAnchorSnapshot_[idx]) {
    sourceAnchorSnapshot_[idx] = sourceBuffer;
    hasSourceAnchorSnapshot_[idx] = true;
  }

  const auto* anchorPtr = hasSourceAnchorSnapshot_[idx] ? &sourceAnchorSnapshot_[idx] : nullptr;
  const auto dev = GroovePuterDevelopment::developCandidate(sourceBuffer, request, anchorPtr);
  if (outResult != nullptr) {
    *outResult = dev;
  }
  if (!dev.success) {
    return NextPrepareResult::InvalidCandidate;
  }

  // D1-C: independent, read-only semantic observation. It runs before
  // prepareNextMelody() purely because both consume the same inputs; nothing
  // computed here is read by the publication path below.
  if (semanticOut != nullptr) {
    observeP0Preservation_(idx, basis, sourceBuffer, sourceSteps,
                           /*haveSourceSteps=*/true, dev, request, *semanticOut);
  }

  return prepareNextMelody(
      idx, dev.candidate, basis, dev.classification.idea);
}

void MiniAcid::observeP0Preservation_(
    int idx,
    const PreparationBasis& basis,
    const PhraseRuntime::RuntimeSynthEventBuffer& source,
    const uint8_t (&sourceSteps)[SynthPattern::kSteps],
    bool haveSourceSteps,
    const GroovePuterDevelopment::DevelopmentResult& dev,
    const GroovePuterDevelopment::DevelopmentRequest& request,
    GroovePuterDevelopmentSemantic::DevelopmentSemanticObservation& out) const {
  namespace Sem = GroovePuterDevelopmentSemantic;
  out = Sem::DevelopmentSemanticObservation{};

  // Binding preconditions. Anything outside the first-hop P0 scope stays
  // unavailable (lineage UNKNOWN) -- never a heuristic fallback.
  const Sem::P0PreservationAssessment none{};
  const GroovePuterMaterial::GeneratedSynthABarOrigin* origin = nullptr;
  bool bound = haveSourceSteps && idx == 0 && basis.valid() &&
               basis.kind == GroovePuterMaterial::MaterialKind::Pattern &&
               basis.reference.address.voice == 0 &&
               !workingMaterial_[idx].holdsMelody();
  if (bound) {
    origin = findGeneratedSynthAOrigin(basis.reference);
    GroovePuterMaterial::MaterialReference resident{};
    bound = origin != nullptr && current303MaterialReference_(idx, resident) &&
            resident.id == basis.reference.id &&
            resident.address == basis.reference.address;
  }

  if (!bound) {
    out.facts = Sem::adaptP0Preservation(source, dev.candidate, dev.evidence, request, none);
    return;
  }

  out.preservation =
      Sem::evaluateP0Preservation(*origin, source, sourceSteps, dev.candidate);
  out.available = true;
  // Exact-version difference is evidence ("changed since origin"), never a gate.
  out.currentChangedSinceOrigin = basis.version != origin->originPatternVersion;
  out.facts = Sem::adaptP0Preservation(
      source, dev.candidate, dev.evidence, request, out.preservation);
}

MiniAcid::NextPrepareResult MiniAcid::growWorkingMaterial(
    int voiceIndex,
    uint8_t targetBars,
    GroovePuterDevelopment::GrowthMode mode,
    const GroovePuterDevelopment::DevelopmentRequest& request,
    GroovePuterDevelopment::DevelopmentResult* outResult) {
  // REPEAT only copies the supplied phrase, including its event timing.
  if (mode != GroovePuterDevelopment::GrowthMode::Repeat &&
      !GroovePuterState::legacyGenerationAllowed()) return NextPrepareResult::UnsupportedCurrentState;
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return NextPrepareResult::InvalidVoice;
  }
  const int idx = clamp303Voice(voiceIndex);

  PhraseRuntime::RuntimeSynthEventBuffer sourceBuffer{};
  if (!acquireWorkingMelodySource(idx, sourceBuffer)) {
    return NextPrepareResult::UnsupportedCurrentState;
  }

  const PreparationBasis basis = captureCurrentPreparationBasis(idx);
  if (!basis.valid()) {
    return NextPrepareResult::UnsupportedCurrentState;
  }

  const auto dev = GroovePuterDevelopment::growMaterial(
      sourceBuffer, targetBars, mode, request);
  if (outResult != nullptr) {
    *outResult = dev;
  }
  if (!dev.success) {
    return NextPrepareResult::InvalidCandidate;
  }

  return prepareNextMelody(
      idx, dev.candidate, basis, dev.classification.idea);
}

MiniAcid::PreparationBasis MiniAcid::sourceAnchor(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return {};
  const int idx = clamp303Voice(voiceIndex);
  if (developmentLineage_[idx].sourceAnchorBasis.valid()) {
    return developmentLineage_[idx].sourceAnchorBasis;
  }
  return captureCurrentPreparationBasis(idx);
}

MiniAcid::PreparationBasis MiniAcid::predecessor(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return {};
  const int idx = clamp303Voice(voiceIndex);
  if (developmentLineage_[idx].predecessorBasis.valid()) {
    return developmentLineage_[idx].predecessorBasis;
  }
  return captureCurrentPreparationBasis(idx);
}

const PhraseRuntime::RuntimeSynthEventBuffer* MiniAcid::sourceAnchorSnapshot(
    int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return nullptr;
  if (!sourceAnchorMemoryReady_()) return nullptr;
  const int idx = clamp303Voice(voiceIndex);
  return hasSourceAnchorSnapshot_[idx] ? &sourceAnchorSnapshot_[idx] : nullptr;
}

MiniAcid::NextActivationResult MiniAcid::activateNextMaterialAtBoundary(
    int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return NextActivationResult::InvalidVoice;
  }

  const int idx = clamp303Voice(voiceIndex);
  PendingMaterial& pending = pendingMaterial_[idx];
  if (!pending.queued) return NextActivationResult::NoPending;
  if (!pending.lifecycleBound) return NextActivationResult::UnboundPending;

  const PreparationBasis currentBasis =
      captureCurrentPreparationBasis(idx);
  if (!currentBasis.valid()) {
    return NextActivationResult::UnsupportedCurrentState;
  }

  if (currentBasis.reference.address != pending.preparedFor.address ||
      currentBasis.reference.id != pending.preparedFor.id) {
    return NextActivationResult::RejectedReferenceMismatch;
  }

  if (currentBasis.kind != pending.basisKind ||
      currentBasis.version != pending.acceptedVersion || !nextSourceMatches_(idx)) {
    return NextActivationResult::RejectedCanonicalChanged;
  }

  if (pending.kind != GroovePuterMaterial::MaterialKind::Melody ||
      pending.melody == nullptr) {
    return NextActivationResult::UnboundPending;
  }
  if (!sourceAnchorMemoryReady_()) {
    return NextActivationResult::UnboundPending;
  }

  // Session lifecycle single-slot Undo receipt.
  GroovePuterUndo::RuntimePhraseUndoPayload receipt{};
  receipt.voiceIndex = static_cast<uint8_t>(idx);
  receipt.source = static_cast<uint8_t>(currentSequencedSource(idx));
  receipt.reference = currentBasis.reference;

  if (workingMaterial_[idx].holdsMelody()) {
    receipt.representation = 1;
    receipt.before = workingMaterial_[idx].melody();
    receipt.wasDirty = true;
  } else {
    receipt.representation = 0;
    receipt.wasDirty = workingMaterial_[idx].holdsPattern();
    if (receipt.wasDirty) {
      receipt.patternBefore = workingMaterial_[idx].pattern();
    } else {
      const int bank = current303BankIndex(idx);
      const int pattern = display303LocalPatternIndex(idx);
      const Scene& scene = sceneManager_.currentScene();
      receipt.patternBefore = idx == 0 ? scene.synthABanks[bank].patterns[pattern]
                                       : scene.synthBBanks[bank].patterns[pattern];
    }
    receipt.before.lengthTicks = PhraseRuntime::kTicksPerBar;
    receipt.before.count = 0;
  }

  receipt.lineageBefore = developmentLineage_[idx];
  receipt.hadSourceAnchorSnapshot = hasSourceAnchorSnapshot_[idx];

  const PreparationBasis preparedBasis{
      pending.preparedFor, pending.basisKind, pending.acceptedVersion};
  const auto classification = pending.ideaClassification;

  bool committed = false;
  auto& undo = GroovePuterUndo::undoOwner();
  const bool published = undo.commitRuntimePrepared(
      GroovePuterUndo::UndoKind::RuntimePhrase, receipt, [&]() {
        if (!activatePendingMaterialForVoice_(idx)) {
          return;
        }

        // Lineage tracking:
        developmentLineage_[idx].predecessorBasis = preparedBasis;
        if (classification == GroovePuterMaterial::IdeaClassification::NewIdea) {
          developmentLineage_[idx].sourceAnchorBasis =
              captureCurrentPreparationBasis(idx);
          sourceAnchorUndoSnapshot_[idx] = sourceAnchorSnapshot_[idx];
          hasSourceAnchorUndoSnapshot_[idx] = hasSourceAnchorSnapshot_[idx];
          sourceAnchorSnapshot_[idx] = *pending.melody;
          hasSourceAnchorSnapshot_[idx] = true;
        } else {
          if (!developmentLineage_[idx].sourceAnchorBasis.valid()) {
            developmentLineage_[idx].sourceAnchorBasis = preparedBasis;
          }
          if (!hasSourceAnchorSnapshot_[idx] && pending.melody != nullptr) {
            sourceAnchorSnapshot_[idx] = *pending.melody;
            hasSourceAnchorSnapshot_[idx] = true;
          }
        }
        committed = true;
      });

  if (!published || !committed) {
    return NextActivationResult::UnboundPending;
  }
  return NextActivationResult::Activated;
}

MiniAcid::DiscardResult MiniAcid::discardCurrentMaterial(int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return DiscardResult::InvalidVoice;
  }
  const int idx = clamp303Voice(voiceIndex);

  // A slot whose ACCEPTED truth is a Melody restores that Melody from SD. The
  // NEXT classifier deliberately does no SD I/O and cannot resolve it.
  if (isMelodySlot(idx, current303BankIndex(idx), display303LocalPatternIndex(idx))) {
    return discardToAcceptedMelody_(idx);
  }

  GroovePuterMaterial::MaterialReference reference{};
  GroovePuterMaterial::MaterialVersionToken acceptedVersion{};
  CurrentNextState state = CurrentNextState::UnsupportedCurrentState;
  const auto& source = makePhraseSourceBasis_[idx];
  if (source.valid && workingMaterial_[idx].holdsMelody()) {
    // MAKE PHRASE's Melody is bound to its original Pattern, including legacy
    // slots whose MaterialId has not yet been allocated. Never DISCARD into a
    // different selected slot or a changed accepted Pattern.
    const int page = currentPageIndex();
    const int bank = current303BankIndex(idx);
    const int pattern = display303LocalPatternIndex(idx);
    if (page < 0 || page >= kMaxPages || bank < 0 || bank >= kBankCount ||
        pattern < 0 || pattern >= Bank<SynthPattern>::kPatterns ||
        patternRuntimeBank_.pageIdentity() != page) {
      return DiscardResult::UnsupportedCurrentState;
    }
    const int globalSlot = songPatternFromPageBankIndex(page, bank, pattern);
    if (globalSlot < 0 || globalSlot >= kMaxGlobalPatterns ||
        globalSlot > 0xff || source.address.voice != idx ||
        source.address.globalSlot != globalSlot) {
      return DiscardResult::UnsupportedCurrentState;
    }
    const Scene& scene = sceneManager_.currentScene();
    const int residentSlot = bank * Bank<SynthPattern>::kPatterns + pattern;
    const auto& descriptor = scene.materialSlots[idx][residentSlot];
    const SynthPattern& accepted = idx == 0
        ? scene.synthABanks[bank].patterns[pattern]
        : scene.synthBBanks[bank].patterns[pattern];
    if (descriptor.kind != GroovePuterMaterial::MaterialKind::Pattern ||
        descriptor.id != source.id ||
        GroovePuterMaterial::versionForPattern(accepted) !=
            source.acceptedVersion) {
      return DiscardResult::UnsupportedCurrentState;
    }
    reference = {source.address, source.id};
    acceptedVersion = source.acceptedVersion;
    state = source.id.valid()
        ? classifyCurrentForNext_(idx, reference, acceptedVersion)
        : CurrentNextState::DirtyCurrent;
  } else {
    state = classifyCurrentForNext_(idx, reference, acceptedVersion);
  }
  if (state == CurrentNextState::UnsupportedCurrentState) {
    return DiscardResult::UnsupportedCurrentState;
  }

  // A genuinely clean Pattern already projects ACCEPTED directly. Keep this
  // path a strict no-op, including NEXT and runtime state.
  if (state == CurrentNextState::CleanAcceptedPattern &&
      workingMaterial_[idx].empty() &&
      activeMaterial_[idx].kind == GroovePuterMaterial::MaterialKind::Pattern) {
    return DiscardResult::AlreadyClean;
  }

  const int page = currentPageIndex();
  const int bank = current303BankIndex(idx);
  const int pattern = display303LocalPatternIndex(idx);
  if (patternRuntimeBank_.pageIdentity() != page || bank < 0 ||
      bank >= kBankCount || pattern < 0 ||
      pattern >= Bank<SynthPattern>::kPatterns) {
    return DiscardResult::UnsupportedCurrentState;
  }

  const Scene& scene = sceneManager_.currentScene();
  const SynthPattern& accepted =
      idx == 0 ? scene.synthABanks[bank].patterns[pattern]
               : scene.synthBBanks[bank].patterns[pattern];
  if (GroovePuterMaterial::versionForPattern(accepted) != acceptedVersion) {
    // The canonical basis must remain the exact one proven by the classifier.
    return DiscardResult::UnsupportedCurrentState;
  }

  const auto recipe = genreManager_.getGrooveRecipe();
  int swingPct = static_cast<int>(scene.feel.swingPct);
  if (swingPct < 50) swingPct = 50;
  if (swingPct > 75) swingPct = 75;

  PhraseRuntime::PatternProjectionSettings settings{};
  settings.synthIndex = static_cast<uint8_t>(idx);
  settings.gateLengthRatio = recipe.gateLengthRatio;
  settings.swingPercent = static_cast<uint8_t>(swingPct);
  const VoiceId voice = idx == 0 ? VoiceId::SynthA : VoiceId::SynthB;
  settings.swingEnabled =
      (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;

  // Refresh is prepare-then-publish internally. Do the only fallible audible
  // operation before clearing Working or changing source ownership.
  if (patternRuntimeBank_.refresh(
          static_cast<uint8_t>(idx), static_cast<uint8_t>(bank),
          static_cast<uint8_t>(pattern), accepted, settings) !=
      PhraseRuntime::PatternBankRefreshStatus::Ready) {
    return DiscardResult::UnsupportedCurrentState;
  }

  setSequencedSource(idx, SequencedSource::Pattern);
  publishActiveMaterial(
      idx, static_cast<uint16_t>(reference.address.globalSlot),
      GroovePuterMaterial::MaterialKind::Pattern);
  workingMaterial_[idx].clear();
  makePhraseSourceBasis_[idx] = {};
  developmentLineage_[idx] = {};
  hasSourceAnchorSnapshot_[idx] = false;
  hasSourceAnchorUndoSnapshot_[idx] = false;
  cancelGoQueue(idx);
  return DiscardResult::Discarded;
}

MiniAcid::DiscardResult MiniAcid::discardToAcceptedMelody_(int voiceIndex) {
  const int idx = clamp303Voice(voiceIndex);
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> accepted(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!accepted || !loadCurrentSlotMelody(idx, *accepted)) {
    return DiscardResult::UnsupportedCurrentState;
  }

  const int globalSlot = current303GlobalSlot_(idx);
  const auto* working = workingMaterial_[idx].melodyIfHeld();
  if (working != nullptr &&
      activeMaterial_[idx].kind == GroovePuterMaterial::MaterialKind::Melody &&
      GroovePuterMaterial::versionForMelody(*working) ==
          GroovePuterMaterial::versionForMelody(*accepted)) {
    recordSavedMelody_(idx, globalSlot, *accepted);
    return DiscardResult::AlreadyClean;
  }

  workingMaterial_[idx].storeMelody(*accepted);
  publishActiveMaterial(idx, static_cast<uint16_t>(globalSlot),
                        GroovePuterMaterial::MaterialKind::Melody);
  setSequencedSource(idx, SequencedSource::Phrase);
  recordSavedMelody_(idx, globalSlot, *accepted);
  developmentLineage_[idx] = {};
  hasSourceAnchorSnapshot_[idx] = false;
  hasSourceAnchorUndoSnapshot_[idx] = false;
  cancelGoQueue(idx);
  return DiscardResult::Discarded;
}

MiniAcid::MaterialLengthResult MiniAcid::setMaterialLength(
    int voiceIndex, uint8_t targetBars) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return MaterialLengthResult::InvalidVoice;
  }
  const int idx = clamp303Voice(voiceIndex);

  if (targetBars != 1 && targetBars != 2 && targetBars != 4 && targetBars != 8) {
    return MaterialLengthResult::InvalidLength;
  }

  GroovePuterMaterial::MaterialReference reference{};
  GroovePuterMaterial::MaterialVersionToken acceptedVersion{};
  const CurrentNextState state =
      classifyCurrentForNext_(idx, reference, acceptedVersion);
  if (state == CurrentNextState::UnsupportedCurrentState) {
    return MaterialLengthResult::UnsupportedCurrentState;
  }

  const int page = currentPageIndex();
  const int bank = current303BankIndex(idx);
  const int pattern = display303LocalPatternIndex(idx);
  if (patternRuntimeBank_.pageIdentity() != page || bank < 0 ||
      bank >= kBankCount || pattern < 0 ||
      pattern >= Bank<SynthPattern>::kPatterns) {
    return MaterialLengthResult::UnsupportedCurrentState;
  }

  const Scene& scene = sceneManager_.currentScene();
  const SynthPattern& accepted =
      idx == 0 ? scene.synthABanks[bank].patterns[pattern]
               : scene.synthBBanks[bank].patterns[pattern];
  if (GroovePuterMaterial::versionForPattern(accepted) != acceptedVersion) {
    return MaterialLengthResult::UnsupportedCurrentState;
  }

  const bool isMelody =
      workingMaterial_[idx].holdsMelody() ||
      activeMaterial_[idx].kind == GroovePuterMaterial::MaterialKind::Melody;
  const uint8_t currentBars = isMelody
      ? static_cast<uint8_t>(
            workingMaterial_[idx].melody().lengthTicks / PhraseRuntime::kTicksPerBar)
      : 1;

  if (targetBars == currentBars) {
    return MaterialLengthResult::Unchanged;
  }

  GroovePuterUndo::RuntimePhraseUndoPayload receipt{};
  receipt.voiceIndex = static_cast<uint8_t>(idx);
  receipt.source = static_cast<uint8_t>(currentSequencedSource(idx));
  receipt.reference = reference;
  receipt.wasDirty = (state == CurrentNextState::DirtyCurrent);

  PhraseRuntime::RuntimeSynthEventBuffer candidate{};

  if (isMelody) {
    receipt.representation = 1;
    receipt.before = workingMaterial_[idx].melody();
    candidate = workingMaterial_[idx].melody();

    const auto editResult = RuntimePhraseEdit::setLengthBars(candidate, targetBars);
    if (editResult == RuntimePhraseEdit::LengthEditResult::NoChange) {
      return MaterialLengthResult::Unchanged;
    }
    if (editResult == RuntimePhraseEdit::LengthEditResult::Rejected) {
      if (targetBars < currentBars) {
        return MaterialLengthResult::WouldTruncate;
      }
      return MaterialLengthResult::UnsupportedCurrentState;
    }
  } else {
    // Current is Pattern (1 bar). Target is 2, 4, or 8 bars.
    receipt.representation = 0;
    receipt.patternBefore = workingMaterial_[idx].holdsPattern()
        ? workingMaterial_[idx].pattern()
        : accepted;
    receipt.before.lengthTicks = PhraseRuntime::kTicksPerBar;
    receipt.before.count = 0;

    const SynthPattern& sourcePattern = receipt.patternBefore;
    const auto recipe = genreManager_.getGrooveRecipe();
    int swingPct = static_cast<int>(scene.feel.swingPct);
    if (swingPct < 50) swingPct = 50;
    if (swingPct > 75) swingPct = 75;

    PhraseRuntime::PatternProjectionSettings settings{};
    settings.synthIndex = static_cast<uint8_t>(idx);
    settings.gateLengthRatio = recipe.gateLengthRatio;
    settings.swingPercent = static_cast<uint8_t>(swingPct);
    const VoiceId voice = idx == 0 ? VoiceId::SynthA : VoiceId::SynthB;
    settings.swingEnabled =
        (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;

    if (PhraseRuntime::projectPatternToRuntimeEvents(
            sourcePattern, settings, candidate) !=
        PhraseRuntime::PatternProjectionStatus::Ready) {
      return MaterialLengthResult::UnsupportedCurrentState;
    }

    const uint32_t phraseEndSubtick =
        static_cast<uint32_t>(candidate.lengthTicks) *
        PhraseRuntime::kSubticksPerTick;
    for (uint16_t i = 0; i < candidate.count; ++i) {
      auto& event = candidate.events[i];
      const uint32_t startSubtick =
          static_cast<uint32_t>(event.startTick) *
          PhraseRuntime::kSubticksPerTick;
      if (startSubtick >= phraseEndSubtick) {
        return MaterialLengthResult::UnsupportedCurrentState;
      }
      const uint32_t maxDuration = phraseEndSubtick - startSubtick;
      if (event.durationSubticks > maxDuration) {
        event.durationSubticks = static_cast<uint16_t>(maxDuration);
      }
    }

    if (RuntimePhraseEdit::setLengthBars(candidate, targetBars) !=
        RuntimePhraseEdit::LengthEditResult::Changed) {
      return MaterialLengthResult::UnsupportedCurrentState;
    }
  }

  if (!RuntimePhraseEdit::validate(candidate)) {
    return MaterialLengthResult::UnsupportedCurrentState;
  }

  bool committed = false;
  auto& undo = GroovePuterUndo::undoOwner();
  const bool published = undo.commitRuntimePrepared(
      GroovePuterUndo::UndoKind::RuntimePhrase, receipt, [&]() {
        workingMaterial_[idx].storeMelody(candidate);
        if (!isMelody) makePhraseSourceBasis_[idx] = {};
        setSequencedSource(idx, SequencedSource::Phrase);
        publishActiveMaterial(
            idx, static_cast<uint16_t>(reference.address.globalSlot),
            GroovePuterMaterial::MaterialKind::Melody);
        committed = true;
      });

  if (!published || !committed) {
    return MaterialLengthResult::UnsupportedCurrentState;
  }
  return MaterialLengthResult::Changed;
}

bool MiniAcid::undoMaterialWorking(int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  const int idx = clamp303Voice(voiceIndex);

  auto& owner = GroovePuterUndo::undoOwner();
  if (!owner.hasUndo() ||
      owner.kind() != GroovePuterUndo::UndoKind::RuntimePhrase) {
    return false;
  }

  GroovePuterUndo::RuntimePhraseUndoPayload receipt{};
  if (!owner.read(GroovePuterUndo::UndoKind::RuntimePhrase, receipt)) {
    return false;
  }
  if (receipt.voiceIndex != idx) {
    return false;
  }

  if (receipt.representation == 0) {
    makePhraseSourceBasis_[idx] = {};
    if (receipt.wasDirty) {
      workingMaterial_[idx].storePattern(receipt.patternBefore, receipt.reference);
    } else {
      workingMaterial_[idx].clear();
    }
    setSequencedSource(idx, static_cast<SequencedSource>(receipt.source));
    publishActiveMaterial(
        idx, static_cast<uint16_t>(receipt.reference.address.globalSlot),
        GroovePuterMaterial::MaterialKind::Pattern);

    const int page = currentPageIndex();
    const int bank = current303BankIndex(idx);
    const int pattern = display303LocalPatternIndex(idx);
    if (patternRuntimeBank_.pageIdentity() == page && bank >= 0 &&
        bank < kBankCount && pattern >= 0 &&
        pattern < Bank<SynthPattern>::kPatterns) {
      const Scene& scene = sceneManager_.currentScene();
      const SynthPattern& patternToRefresh = receipt.wasDirty
          ? receipt.patternBefore
          : (idx == 0 ? scene.synthABanks[bank].patterns[pattern]
                      : scene.synthBBanks[bank].patterns[pattern]);
      const auto recipe = genreManager_.getGrooveRecipe();
      int swingPct = static_cast<int>(scene.feel.swingPct);
      if (swingPct < 50) swingPct = 50;
      if (swingPct > 75) swingPct = 75;
      PhraseRuntime::PatternProjectionSettings settings{};
      settings.synthIndex = static_cast<uint8_t>(idx);
      settings.gateLengthRatio = recipe.gateLengthRatio;
      settings.swingPercent = static_cast<uint8_t>(swingPct);
      const VoiceId voice = idx == 0 ? VoiceId::SynthA : VoiceId::SynthB;
      settings.swingEnabled =
          (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;
      (void)patternRuntimeBank_.refresh(
          static_cast<uint8_t>(idx), static_cast<uint8_t>(bank),
          static_cast<uint8_t>(pattern), patternToRefresh, settings);
    }
  } else {
    workingMaterial_[idx].storeMelody(receipt.before);
    setSequencedSource(idx, static_cast<SequencedSource>(receipt.source));
    publishActiveMaterial(
        idx, static_cast<uint16_t>(receipt.reference.address.globalSlot),
        GroovePuterMaterial::MaterialKind::Melody);
  }

  developmentLineage_[idx] = receipt.lineageBefore;
  hasSourceAnchorSnapshot_[idx] = receipt.hadSourceAnchorSnapshot;
  if (receipt.hadSourceAnchorSnapshot) {
    sourceAnchorSnapshot_[idx] = sourceAnchorUndoSnapshot_[idx];
  }

  owner.clear();
  return true;
}

MiniAcid::AcceptResult MiniAcid::acceptMaterialWorking(int voiceIndex) {
  LOG_PLATFORM_DEBUG("[ACCEPT] voice=%d\n", voiceIndex);
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=preflight result=InvalidVoice\n");
    return AcceptResult::InvalidVoice;
  }
  const int idx = clamp303Voice(voiceIndex);

  auto& working = workingMaterial_[idx];
  const char* workingType = working.holdsPattern() ? "pattern" : (working.holdsMelody() ? "melody" : "none");
  LOG_PLATFORM_DEBUG("[ACCEPT] working=%s\n", workingType);
  const bool dirty = hasModifiedWorking303Pattern(idx) || working.holdsMelody();
  LOG_PLATFORM_DEBUG("[ACCEPT] dirty=%d\n", dirty ? 1 : 0);

  if (working.empty()) {
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=preflight result=AlreadyClean\n");
    return AcceptResult::AlreadyClean;
  }
  // Song may retarget the selected address from the audio task during a slow
  // page write. Until Song has its own prepared publication path, fail closed
  // instead of persisting one row and publishing into another.
  if (playing && songMode_) return AcceptResult::UnsupportedCurrentState;
  LOG_PLATFORM_DEBUG("[ACCEPT] stage=preflight result=OK\n");

  const int page = currentPageIndex();
  const int bank = current303BankIndex(idx);
  const int pattern = display303LocalPatternIndex(idx);
  if (patternRuntimeBank_.pageIdentity() != page || bank < 0 ||
      bank >= kBankCount || pattern < 0 ||
      pattern >= Bank<SynthPattern>::kPatterns) {
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=resolve result=PageOrBankMismatch page=%d pageIdent=%d bank=%d pat=%d\n",
              page, patternRuntimeBank_.pageIdentity(), bank, pattern);
    return AcceptResult::UnsupportedCurrentState;
  }

  const int globalSlot = songPatternFromPageBankIndex(page, bank, pattern);
  if (globalSlot < 0 || globalSlot >= kMaxGlobalPatterns || globalSlot > 0xff) {
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=resolve result=InvalidGlobalSlot\n");
    return AcceptResult::UnsupportedCurrentState;
  }

  const GroovePuterMaterial::MaterialAddress address{
      static_cast<uint8_t>(idx), static_cast<uint8_t>(globalSlot)};
  if (!GroovePuterMaterial::materialAddressIsResident(address, page)) {
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=resolve result=NotResident\n");
    return AcceptResult::UnsupportedCurrentState;
  }

  Scene& scene = sceneManager_.currentScene();
  const int residentSlot = GroovePuterMaterial::residentSlotFor(address);
  const auto existingId = GroovePuterMaterial::residentId(scene, idx, residentSlot);
  const GroovePuterMaterial::MaterialReference reference{address, existingId};
  LOG_PLATFORM_DEBUG("[ACCEPT] ref.address={voice:%u, globalSlot:%u}\n",
            reference.address.voice, reference.address.globalSlot);
  LOG_PLATFORM_DEBUG("[ACCEPT] ref.id=%u\n", reference.id.value);
  LOG_PLATFORM_DEBUG("[ACCEPT] stage=resolve result=OK\n");

  const std::string proj = PatternPagingService::currentProjectName();
  const bool liveIoWindow = playing && acceptAudioMutationGate_ != nullptr;

  // 1. If Working holds a Pattern
  if (working.holdsPattern()) {
    if (existingId.valid()) {
      if (!working.patternMatches(reference)) {
        LOG_PLATFORM_DEBUG("[ACCEPT] stage=validate result=RefMismatch\n");
        return AcceptResult::UnsupportedCurrentState;
      }
    } else {
      const auto stored = working.patternReference();
      if (stored.id.valid() ||
          (stored.address != address && stored.address.voice != 0xFF)) {
        LOG_PLATFORM_DEBUG("[ACCEPT] stage=validate result=UnassignedRefMismatch\n");
        return AcceptResult::UnsupportedCurrentState;
      }
    }

    const SynthPattern candidate = working.pattern();
    const SynthPattern& accepted = (idx == 0)
        ? scene.synthABanks[bank].patterns[pattern]
        : scene.synthBBanks[bank].patterns[pattern];
    const auto acceptedVersion = GroovePuterMaterial::versionForPattern(accepted);

    if (GroovePuterMaterial::versionForPattern(candidate) ==
        GroovePuterMaterial::versionForPattern(accepted)) {
      working.clear();
      LOG_PLATFORM_DEBUG("[ACCEPT] stage=validate result=AlreadyClean\n");
      return AcceptResult::AlreadyClean;
    }
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=validate result=OK\n");

    if (liveIoWindow && !acceptAudioMutationGate_->openControlIoWindow()) {
      return AcceptResult::UnsupportedCurrentState;
    }
    GroovePuterMaterial::MaterialId candidateId = existingId;
    if (!candidateId.valid()) {
      candidateId = PatternPagingService::allocateMaterialId();
    }
    const bool persisted = candidateId.valid() &&
        PatternPagingService::commitPageCandidate(
            page, scene, idx, bank, pattern, &candidate,
            GroovePuterMaterial::MaterialKind::Pattern, candidateId,
            !liveIoWindow);
    if (liveIoWindow && !acceptAudioMutationGate_->closeControlIoWindow()) {
      return AcceptResult::UnsupportedCurrentState;
    }
    if (!persisted) {
      LOG_PLATFORM_DEBUG("[ACCEPT] stage=page_candidate result=CommitFailed\n");
      return AcceptResult::CommitFailed;
    }
    if (liveIoWindow) {
      if (PatternPagingService::currentProjectName() != proj ||
          currentPageIndex() != page || current303BankIndex(idx) != bank ||
          display303LocalPatternIndex(idx) != pattern ||
          scene.materialSlots[idx][residentSlot].id != existingId ||
          !working.holdsPattern() ||
          GroovePuterMaterial::versionForPattern(working.pattern()) !=
              GroovePuterMaterial::versionForPattern(candidate) ||
          GroovePuterMaterial::versionForPattern(
              idx == 0 ? scene.synthABanks[bank].patterns[pattern]
                       : scene.synthBBanks[bank].patterns[pattern]) !=
              acceptedVersion) {
        return AcceptResult::UnsupportedCurrentState;
      }
      PatternPagingService::publishPageCandidateRam(
          page, scene, idx, bank, pattern, &candidate,
          GroovePuterMaterial::MaterialKind::Pattern, candidateId);
    }
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=page_candidate result=OK\n");
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=nvs_publish result=OK\n");

    const auto sourceBefore = currentSequencedSource(idx);
    working.clear();
    makePhraseSourceBasis_[idx] = {};
    developmentLineage_[idx] = {};
    setSequencedSource(idx, sourceBefore);
    publishActiveMaterial(idx, static_cast<uint16_t>(reference.address.globalSlot),
                          GroovePuterMaterial::MaterialKind::Pattern);

    const auto recipe = genreManager_.getGrooveRecipe();
    int swingPct = static_cast<int>(scene.feel.swingPct);
    if (swingPct < 50) swingPct = 50;
    if (swingPct > 75) swingPct = 75;
    PhraseRuntime::PatternProjectionSettings settings{};
    settings.synthIndex = static_cast<uint8_t>(idx);
    settings.gateLengthRatio = recipe.gateLengthRatio;
    settings.swingPercent = static_cast<uint8_t>(swingPct);
    const VoiceId voice = idx == 0 ? VoiceId::SynthA : VoiceId::SynthB;
    settings.swingEnabled = (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;
    (void)patternRuntimeBank_.refresh(static_cast<uint8_t>(idx),
                                     static_cast<uint8_t>(bank),
                                     static_cast<uint8_t>(pattern),
                                     candidate, settings);

    dropRuntimePhraseReceiptFor_(idx);

    LOG_PLATFORM_DEBUG("[ACCEPT] stage=ram_publish result=OK\n");
    return AcceptResult::Accepted;
  }

  // 2. If Working holds a Melody
  if (working.holdsMelody()) {
    const auto candidate = working.melody();
    const auto candidateVersion = GroovePuterMaterial::versionForMelody(candidate);
    if (!RuntimePhraseEdit::validate(candidate)) {
      LOG_PLATFORM_DEBUG("[ACCEPT] stage=validate result=InvalidCandidate\n");
      return AcceptResult::InvalidCandidate;
    }
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=validate result=OK\n");

    const size_t slotOffset = static_cast<size_t>(bank * Bank<SynthPattern>::kPatterns + pattern);
    const auto existingKind = scene.materialSlots[idx][slotOffset].kind;
    GroovePuterMaterial::MaterialId candidateId = scene.materialSlots[idx][slotOffset].id;
    if (liveIoWindow && !acceptAudioMutationGate_->openControlIoWindow()) {
      return AcceptResult::UnsupportedCurrentState;
    }
    if (!candidateId.valid()) {
      candidateId = PatternPagingService::allocateMaterialId();
      if (!candidateId.valid()) {
        if (liveIoWindow) acceptAudioMutationGate_->closeControlIoWindow();
        LOG_PLATFORM_DEBUG("[ACCEPT] stage=melody_payload result=AllocIdFailed\n");
        return AcceptResult::CommitFailed;
      }
    }

    uint32_t melodyGen = 0;
    auto& fs = MelodyPromotion::defaultFileSystem();
    const auto melodyErr = MelodyPromotion::commitMelodyCandidate(
        fs, proj, address, candidate, melodyGen);
    if (melodyErr != MelodyPromotion::Error::None) {
      if (liveIoWindow) acceptAudioMutationGate_->closeControlIoWindow();
      LOG_PLATFORM_DEBUG("[ACCEPT] stage=melody_payload result=CommitMelodyFailed err=%d gen=%u proj=%s\n",
                static_cast<int>(melodyErr), melodyGen, proj.c_str());
      return AcceptResult::CommitFailed;
    }
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=melody_payload result=OK gen=%u\n", melodyGen);

    if (!PatternPagingService::commitPageCandidate(
            page, scene, idx, bank, pattern, nullptr,
            GroovePuterMaterial::MaterialKind::Melody, candidateId,
            !liveIoWindow)) {
      const auto activeSlot = PatternPagingService::activePublicationSlot(page);
      const auto targetSlot = (activeSlot == GroovePuterMaterial::PublicationSlot::SlotA)
          ? GroovePuterMaterial::PublicationSlot::SlotB
          : GroovePuterMaterial::PublicationSlot::SlotA;
      fs.remove(MelodyPromotion::slotPath(proj, address, targetSlot).c_str());
      if (liveIoWindow) acceptAudioMutationGate_->closeControlIoWindow();
      LOG_PLATFORM_DEBUG("[ACCEPT] stage=page_candidate result=CommitMelodyDescriptorFailed page=%d activeSlot=%d\n",
                page, static_cast<int>(activeSlot));
      return AcceptResult::CommitFailed;
    }
    if (liveIoWindow && !acceptAudioMutationGate_->closeControlIoWindow()) {
      return AcceptResult::UnsupportedCurrentState;
    }
    if (liveIoWindow) {
      if (PatternPagingService::currentProjectName() != proj ||
          currentPageIndex() != page || current303BankIndex(idx) != bank ||
          display303LocalPatternIndex(idx) != pattern ||
          scene.materialSlots[idx][slotOffset].id != existingId ||
          scene.materialSlots[idx][slotOffset].kind != existingKind ||
          !working.holdsMelody() ||
          GroovePuterMaterial::versionForMelody(working.melody()) !=
              candidateVersion) {
        return AcceptResult::UnsupportedCurrentState;
      }
      PatternPagingService::publishPageCandidateRam(
          page, scene, idx, bank, pattern, nullptr,
          GroovePuterMaterial::MaterialKind::Melody, candidateId);
    }
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=page_candidate result=OK\n");
    LOG_PLATFORM_DEBUG("[ACCEPT] stage=nvs_publish result=OK\n");

    const auto sourceBefore = currentSequencedSource(idx);
    setSequencedSource(idx, sourceBefore);
    publishActiveMaterial(idx, static_cast<uint16_t>(reference.address.globalSlot),
                          GroovePuterMaterial::MaterialKind::Melody);
    recordSavedMelody_(idx, reference.address.globalSlot, candidate);
    makePhraseSourceBasis_[idx] = {};
    developmentLineage_[idx] = {};

    dropRuntimePhraseReceiptFor_(idx);

    LOG_PLATFORM_DEBUG("[ACCEPT] stage=ram_publish result=OK\n");
    return AcceptResult::Accepted;
  }

  LOG_PLATFORM_DEBUG("[ACCEPT] stage=validate result=UnsupportedCurrentState\n");
  return AcceptResult::UnsupportedCurrentState;
}


bool MiniAcid::stagePendingMaterial(
    int voiceIndex, uint16_t slot, GroovePuterMaterial::MaterialKind kind,
    const PhraseRuntime::RuntimeSynthEventBuffer* melody) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  PendingMaterial& pending = pendingMaterial_[voiceIndex];
  if (pending.melody == nullptr) return false;

  // A Melody request that arrives without prepared material is the failed-load
  // case. Refusing it here is what keeps a half-prepared request from ever
  // reaching a boundary; the voice simply keeps playing what it was.
  if (kind == GroovePuterMaterial::MaterialKind::Melody) {
    if (melody == nullptr) return false;
    if (!RuntimePhraseEdit::validate(*melody)) return false;
    *pending.melody = *melody;
  }
  // The lower M4 primitive has no proof that its payload was prepared
  // against the upper FS2A CURRENT identity/version. A successful raw stage
  // therefore becomes explicitly unbound; prepareNextMelody() re-binds only
  // after staging succeeds and it has captured the exact canonical basis.
  pending.lifecycleBound = false;
  pending.preparedFor = {};
  pending.acceptedVersion = {};
  pending.slot = slot;
  pending.kind = kind;
  pending.songRow = -1;
  stepVariation_[voiceIndex] = {};
  pending.queued = true;
  return true;
}

bool MiniAcid::activatePendingMaterialForVoice_(int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  PendingMaterial& pending = pendingMaterial_[voiceIndex];
  if (!pending.queued) return false;
  if (pending.kind == GroovePuterMaterial::MaterialKind::Melody &&
      pending.melody != nullptr) {
    workingMaterial_[voiceIndex].storeMelody(*pending.melody);
    makePhraseSourceBasis_[voiceIndex] = {};
    setSequencedSource(voiceIndex, SequencedSource::Phrase);
  }
  publishActiveMaterial(voiceIndex, pending.slot, pending.kind);
  pending.queued = false;
  pending.lifecycleBound = false;
  stepVariation_[voiceIndex] = {};
  return true;
}

void MiniAcid::activatePendingMaterial() {
  for (int voice = 0; voice < NUM_303_VOICES; ++voice) {
    (void)activatePendingMaterialForVoice_(voice);
  }
}

void MiniAcid::publishActiveMaterial(int voiceIndex, uint16_t slot,
                                     GroovePuterMaterial::MaterialKind kind) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return;
  if (auto* a = answerFor(voiceIndex)) {
    if (a->activeSlot != slot || kind != GroovePuterMaterial::MaterialKind::Melody)
      a->invalid.store(true);
  }
  if (acceptedMelodyAuditionActive(voiceIndex) &&
      (activeMaterial_[voiceIndex].slot != slot ||
       kind != GroovePuterMaterial::MaterialKind::Melody)) {
    acceptedMelodyAuditionVoice_.store(-1, std::memory_order_release);
  }
  activeMaterial_[voiceIndex].slot = slot;
  activeMaterial_[voiceIndex].kind = kind;
  if (!playing) followSound(voiceIndex);
}

int MiniAcid::current303GlobalSlot_(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return -1;
  const int idx = clamp303Voice(voiceIndex);
  // This is CURRENT identity, not Song/UI selection. In Song mode the display
  // may already point at a requested row that is still WAITing for ownership;
  // using it here would falsely relabel CURRENT before the material transition.
  return songPatternFromPageBankIndex(
      currentPageIndex(),
      current303BankIndex(idx),
      sceneManager_.getCurrentSynthPatternIndex(idx));
}

void MiniAcid::recordSavedMelody_(
    int voiceIndex, int globalSlot,
    const PhraseRuntime::RuntimeSynthEventBuffer& melody) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return;
  savedMelodySlot_[voiceIndex] = static_cast<int16_t>(globalSlot);
  savedMelodyVersion_[voiceIndex] = GroovePuterMaterial::versionForMelody(melody);
}

bool MiniAcid::isMelodySlot(int voiceIndex, int bankIndex,
                            int patternIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES || bankIndex < 0 ||
      bankIndex >= kBankCount || patternIndex < 0 ||
      patternIndex >= Bank<SynthPattern>::kPatterns) {
    return false;
  }
  const int residentSlot = bankIndex * Bank<SynthPattern>::kPatterns + patternIndex;
  return GroovePuterMaterial::residentKind(sceneManager_.currentScene(),
                                           clamp303Voice(voiceIndex),
                                           residentSlot) ==
         GroovePuterMaterial::MaterialKind::Melody;
}

bool MiniAcid::hasUnsavedWorkingMelody(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  const int idx = clamp303Voice(voiceIndex);
  const auto* melody = workingMaterial_[idx].melodyIfHeld();
  if (melody == nullptr) return false;
  // A Melody counts as saved only if it is byte-for-byte the one last loaded
  // from, or accepted into, the slot the voice is on right now. Anything else
  // (a fresh MAKE MELODY, an edit, a Melody carried onto another slot) is
  // unsaved and must not be dropped by a slot switch.
  return savedMelodySlot_[idx] != current303GlobalSlot_(idx) ||
         GroovePuterMaterial::versionForMelody(*melody) !=
             savedMelodyVersion_[idx];
}

MiniAcid::MelodySlotResult MiniAcid::loadSlotMelody_(
    int voiceIndex, int bankIndex, int patternIndex,
    PhraseRuntime::RuntimeSynthEventBuffer& out, bool requireIoWindow) const {
  const int idx = clamp303Voice(voiceIndex);
  if (!isMelodySlot(idx, bankIndex, patternIndex)) {
    return MelodySlotResult::NoMelody;
  }
  const int page = currentPageIndex();
  const int globalSlot = songPatternFromPageBankIndex(page, bankIndex, patternIndex);
  if (globalSlot < 0 || globalSlot > 0xff) return MelodySlotResult::Unavailable;
  const GroovePuterMaterial::MaterialAddress address{
      static_cast<uint8_t>(idx), static_cast<uint8_t>(globalSlot)};
  if (!GroovePuterMaterial::materialAddressIsResident(address, page)) {
    return MelodySlotResult::Unavailable;
  }
  // UI events run inside the audio mutation gate. Like ACCEPT, let audio keep
  // running while storage is read: the read only fills the caller's buffer,
  // and every caller publishes engine state after the window is closed. If
  // no window can be opened (nested control scope) the read still happens,
  // just with audio held.
  const bool windowOpen = (playing || requireIoWindow) &&
                          acceptAudioMutationGate_ != nullptr &&
                          acceptAudioMutationGate_->openControlIoWindow();
  if (requireIoWindow && acceptAudioMutationGate_ && !windowOpen) {
    return MelodySlotResult::Unavailable;
  }
  const bool loaded =
      MelodyPromotion::loadMaterial(MelodyPromotion::defaultFileSystem(),
                                    PatternPagingService::currentProjectName(),
                                    address, out) &&
      RuntimePhraseEdit::validate(out);
  if (windowOpen) acceptAudioMutationGate_->closeControlIoWindow();
  return loaded ? MelodySlotResult::Ready : MelodySlotResult::LoadFailed;
}

MiniAcid::MelodySlotResult MiniAcid::prepareMelodySlot(
    int voiceIndex, int bankIndex, int patternIndex,
    PhraseRuntime::RuntimeSynthEventBuffer& out) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES || bankIndex < 0 ||
      bankIndex >= kBankCount || patternIndex < 0 ||
      patternIndex >= Bank<SynthPattern>::kPatterns) {
    return MelodySlotResult::Unavailable;
  }
  const int idx = clamp303Voice(voiceIndex);
  if (current303BankIndex(idx) == bankIndex &&
      display303LocalPatternIndex(idx) == patternIndex) {
    return MelodySlotResult::AlreadyCurrent;
  }
  if (hasUnsavedWorkingMelody(idx)) return MelodySlotResult::Unsaved;
  return loadSlotMelody_(idx, bankIndex, patternIndex, out);
}

bool MiniAcid::loadCurrentSlotMelody(
    int voiceIndex, PhraseRuntime::RuntimeSynthEventBuffer& out) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  const int idx = clamp303Voice(voiceIndex);
  return loadSlotMelody_(idx, current303BankIndex(idx),
                         display303LocalPatternIndex(idx), out) ==
         MelodySlotResult::Ready;
}

MiniAcid::MelodyCompareResult MiniAcid::armAcceptedMelodyAudition(int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES ||
      isPlaying() || songMode_ || isPageLoading() || draftFirstSlot() >= 0 ||
      hasPendingMaterial(voiceIndex) || isGoQueued(voiceIndex) ||
      currentSequencedSource(voiceIndex) != SequencedSource::Phrase ||
      !hasUnsavedWorkingMelody(voiceIndex) ||
      !isMelodySlot(voiceIndex, current303BankIndex(voiceIndex),
                   display303LocalPatternIndex(voiceIndex))) {
    return MelodyCompareResult::Unavailable;
  }
  if (!acceptedMelodyAudition_) {
    acceptedMelodyAudition_.reset(
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer{});
    if (!acceptedMelodyAudition_) return MelodyCompareResult::NoMemory;
  }
  // Stopped, and still under the control guard. The immutable pointer may
  // be published only once the complete SD read and validation succeed.
  acceptedMelodyAuditionVoice_.store(-1, std::memory_order_release);
  if (loadSlotMelody_(voiceIndex, current303BankIndex(voiceIndex),
                      display303LocalPatternIndex(voiceIndex),
                      *acceptedMelodyAudition_, /*requireIoWindow=*/true) !=
      MelodySlotResult::Ready) {
    acceptedMelodyAudition_.reset();
    acceptedMelodyAuditionOwner_ = -1;
    return MelodyCompareResult::LoadFailed;
  }
  acceptedMelodyAuditionOwner_ = static_cast<int8_t>(voiceIndex);
  acceptedMelodyAuditionVoice_.store(acceptedMelodyAuditionOwner_,
                                      std::memory_order_release);
  return MelodyCompareResult::Ready;
}

bool MiniAcid::acceptedMelodyAuditionActive(int voiceIndex) const {
  return voiceIndex >= 0 &&
         acceptedMelodyAuditionVoice_.load(std::memory_order_acquire) == voiceIndex;
}

void MiniAcid::endAcceptedMelodyAudition(int voiceIndex) {
  if (voiceIndex < 0 || acceptedMelodyAuditionOwner_ != voiceIndex) return;
  if (acceptedMelodyAuditionActive(voiceIndex)) {
    acceptedMelodyAuditionVoice_.store(-1, std::memory_order_release);
    if (playing) hardBarrierPatternPlayback_(voiceIndex);
  }
  acceptedMelodyAuditionOwner_ = -1;
  acceptedMelodyAudition_.reset();
}

void MiniAcid::releaseSavedWorkingMelody_(int voiceIndex) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return;
  const int idx = clamp303Voice(voiceIndex);
  if (!workingMaterial_[idx].holdsMelody()) return;
  workingMaterial_[idx].clear();
  setSequencedSource(idx, SequencedSource::Pattern);
  savedMelodySlot_[idx] = -1;
  savedMelodyVersion_[idx] = {};
  // A Runtime Phrase receipt of the previous slot must not come back here.
  dropRuntimePhraseReceiptFor_(idx);
}

bool MiniAcid::activateMelodySlot(
    int voiceIndex, int bankIndex, int patternIndex,
    const PhraseRuntime::RuntimeSynthEventBuffer& melody) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  if (!RuntimePhraseEdit::validate(melody)) return false;
  const int idx = clamp303Voice(voiceIndex);
  if (hasUnsavedWorkingMelody(idx)) return false;

  if (current303BankIndex(idx) != bankIndex) set303BankIndex(idx, bankIndex);
  set303PatternIndex(idx, patternIndex);
  if (current303BankIndex(idx) != bankIndex ||
      display303LocalPatternIndex(idx) != patternIndex) {
    return false;
  }

  const int globalSlot = current303GlobalSlot_(idx);
  workingMaterial_[idx].storeMelody(melody);
  publishActiveMaterial(idx, static_cast<uint16_t>(globalSlot),
                        GroovePuterMaterial::MaterialKind::Melody);
  setSequencedSource(idx, SequencedSource::Phrase);
  recordSavedMelody_(idx, globalSlot, melody);
  developmentLineage_[idx] = {};
  dropRuntimePhraseReceiptFor_(idx);
  return true;
}

const MiniAcid::ActiveMaterial& MiniAcid::activeMaterial(int voiceIndex) const {
  static const ActiveMaterial kFallback{};
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return kFallback;
  return activeMaterial_[voiceIndex];
}

uint16_t MiniAcid::currentPhrasePlayTick(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return 0;
  if (auto* a = answerFor(voiceIndex))
    if (!a->invalid.load() && currentTick_ >= a->origin)
      return (currentTick_ - a->origin) % 768u;
  const auto* phrase = playbackMelody_(voiceIndex);
  return phrase ? phraseRelativeTick_(voiceIndex, currentTick_, phrase->lengthTicks) : 0;
}

bool MiniAcid::makePhrase(int voiceIndex, bool emptyMelody) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  // One-way. A voice already on Phrase keeps what it has; re-projecting would
  // silently discard every edit made since the conversion.
  if (activeMaterial_[voiceIndex].kind ==
      GroovePuterMaterial::MaterialKind::Melody) {
    return false;
  }

  const int page = currentPageIndex();
  const int bank = current303BankIndex(voiceIndex);
  const int pattern = display303LocalPatternIndex(voiceIndex);
  if (page < 0 || page >= kMaxPages || bank < 0 || bank >= kBankCount ||
      pattern < 0 || pattern >= Bank<SynthPattern>::kPatterns ||
      patternRuntimeBank_.pageIdentity() != page) {
    return false;
  }
  const int globalSlot = songPatternFromPageBankIndex(page, bank, pattern);
  if (globalSlot < 0 || globalSlot >= kMaxGlobalPatterns || globalSlot > 0xff) {
    return false;
  }
  const Scene& sourceScene = sceneManager_.currentScene();
  const int residentSlot = bank * Bank<SynthPattern>::kPatterns + pattern;
  const auto& descriptor = sourceScene.materialSlots[voiceIndex][residentSlot];
  if (descriptor.kind != GroovePuterMaterial::MaterialKind::Pattern) {
    return false;
  }
  MakePhraseSourceBasis source{};
  source.address = {static_cast<uint8_t>(voiceIndex),
                    static_cast<uint8_t>(globalSlot)};
  source.id = descriptor.id;
  source.acceptedVersion = GroovePuterMaterial::versionForPattern(
      voiceIndex == 0 ? sourceScene.synthABanks[bank].patterns[pattern]
                      : sourceScene.synthBBanks[bank].patterns[pattern]);
  source.valid = source.acceptedVersion.valid();
  if (!source.valid) return false;

  // Same projection inputs the runtime bank already uses, so converted material
  // sounds like the Pattern it came from rather than a second interpretation.
  const Scene& scene = sceneManager_.currentScene();
  const auto recipe = genreManager_.getGrooveRecipe();
  const int swingPct = std::clamp(
      static_cast<int>(scene.feel.swingPct), 50, 75);

  PhraseRuntime::PatternProjectionSettings settings{};
  settings.synthIndex = static_cast<uint8_t>(voiceIndex);
  settings.gateLengthRatio = recipe.gateLengthRatio;
  settings.swingPercent = static_cast<uint8_t>(swingPct);
  const VoiceId voice = voiceIndex == 0 ? VoiceId::SynthA : VoiceId::SynthB;
  settings.swingEnabled =
      (scene.feel.swingMask & (1u << static_cast<int>(voice))) != 0;

  // Project into a candidate first. A failed projection must leave the voice
  // exactly as it was, with neither half of the conversion committed.
  // Pair play N:N+1 makes a two-bar melody: bar 1 is slot N and bar 2 is slot
  // N+1, both read from the scene. Reading the scene rather than the sounding
  // pattern keeps the result the same whichever half of the pair is playing.
  const bool pairMelody = pairPlay_[voiceIndex].active;
  const int pairBase = pairPlay_[voiceIndex].base;
  PhraseRuntime::RuntimeSynthEventBuffer candidate{};
  if (PhraseRuntime::projectPatternToRuntimeEvents(
          pairMelody ? sceneManager_.getSynthPattern(voiceIndex, pairBase)
                     : activeSynthPattern(voiceIndex),
          settings, candidate) !=
      PhraseRuntime::PatternProjectionStatus::Ready) {
    return false;
  }
  if (pairMelody) {
    PhraseRuntime::RuntimeSynthEventBuffer second{};
    if (PhraseRuntime::projectPatternToRuntimeEvents(
            sceneManager_.getSynthPattern(voiceIndex, pairBase + 1), settings,
            second) != PhraseRuntime::PatternProjectionStatus::Ready) {
      return false;
    }
    if (static_cast<uint32_t>(candidate.count) + second.count >
        PhraseRuntime::kMaxSynthEvents) {
      return false;
    }
    for (uint16_t i = 0; i < second.count; ++i) {
      auto event = second.events[i];
      event.startTick = static_cast<uint16_t>(event.startTick +
                                              PhraseRuntime::kTicksPerBar);
      candidate.events[candidate.count++] = event;
    }
    candidate.lengthTicks = RuntimePhraseEdit::lengthTicksForBars(2);
  }

  // Pattern lifetime is cyclic: a late onset may legitimately sustain through
  // the bar boundary into step 0. A Phrase/Melody is linear, so MAKE PHRASE is
  // the ownership boundary where that cyclic tail must be bounded to the new
  // object's terminal extent. Do not change Pattern projection semantics.
  const uint32_t phraseEndSubtick =
      static_cast<uint32_t>(candidate.lengthTicks) *
      PhraseRuntime::kSubticksPerTick;
  for (uint16_t i = 0; i < candidate.count; ++i) {
    auto& event = candidate.events[i];
    const uint32_t startSubtick =
        static_cast<uint32_t>(event.startTick) *
        PhraseRuntime::kSubticksPerTick;
    if (startSubtick >= phraseEndSubtick) return false;
    const uint32_t maxDuration = phraseEndSubtick - startSubtick;
    if (event.durationSubticks > maxDuration) {
      event.durationSubticks = static_cast<uint16_t>(maxDuration);
    }
  }
  if (emptyMelody) {
    // Alt+N: an empty Melody of the same extent; the steps are not copied.
    std::memset(candidate.events, 0, sizeof(candidate.events));
    candidate.count = 0;
  }
  if (!RuntimePhraseEdit::validate(candidate)) return false;

  workingMaterial_[voiceIndex].storeMelody(candidate);
  makePhraseSourceBasis_[voiceIndex] = source;
  setSequencedSource(voiceIndex, SequencedSource::Phrase);
  if (pairMelody) {
    // The melody now carries both bars, so the pair stops flipping. It is
    // kept (paused) and resumes when the voice goes back to STEPS.
    PairPlayState& pair = pairPlay_[voiceIndex];
    pair.paused = true;
    pair.armed = false;
    pair.skipFlip = false;
    pair.phase = 0;
    LOG_PRINTF("[PAIR] pause voice=%d reason=melody\n", voiceIndex);
  }
  return true;
}

bool MiniAcid::setPhraseLength(int voiceIndex, uint8_t barCount) {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;

  auto* held = workingMaterial_[voiceIndex].melodyIfHeld();
  if (held == nullptr) return false;
  auto candidate = *held;
  const uint16_t targetTicks =
      RuntimePhraseEdit::lengthTicksForBars(barCount);
  if (targetTicks == 0) return false;
  if (targetTicks == candidate.lengthTicks) {
    return RuntimePhraseEdit::validate(candidate);
  }

  if (targetTicks > candidate.lengthTicks) {
    // Expansion may repair a note which already crosses the old end, so grant
    // the requested extent before validating the complete candidate.
    candidate.lengthTicks = targetTicks;
    if (!RuntimePhraseEdit::validate(candidate)) return false;
  } else if (RuntimePhraseEdit::setLengthBars(candidate, barCount) !=
             RuntimePhraseEdit::LengthEditResult::Changed) {
    return false;
  }

  return RuntimePhraseEdit::commit(*held, candidate);
}

PhraseRuntime::RuntimeSynthEventBuffer& MiniAcid::currentPhraseBuffer(
    int voiceIndex) {
  return workingMaterial_[clamp303Voice(voiceIndex)].melody();
}

const PhraseRuntime::RuntimeSynthEventBuffer& MiniAcid::currentPhraseBuffer(
    int voiceIndex) const {
  return workingMaterial_[clamp303Voice(voiceIndex)].melody();
}

// ---------------------------------------------------------------------------
// Unified Song slots
//
// A Song cell names a slot. What it plays is the slot's accepted material, and
// its kind is read from the slot descriptor rather than stored in the cell, so
// promoting a slot can never leave the Song with a stale type. Song owns no
// Melody of its own: it fills the voice's NEXT buffer and activates it at the
// row boundary, so CURRENT/NEXT/ACCEPT keep a single owner each.

int16_t MiniAcid::songSynthSlotAt_(int voiceIndex, int row) const {
  return static_cast<int16_t>(sceneManager_.songPatternAtSlot(
      songPlaybackSlot_, row,
      clamp303Voice(voiceIndex) == 0 ? SongTrack::SynthA : SongTrack::SynthB));
}

int MiniAcid::peekNextSongRow_() const {
  const int current = clampSongPosition(sceneManager_.getSongPosition());
  const int next = nextSongRowFrom_(current);
  if (songRowIsPause_(next) && !rehearsalAcknowledged_) return current;
  return next;
}

void MiniAcid::dropRuntimePhraseReceiptFor_(int voiceIndex) {
  // A retained Runtime Phrase receipt describes the previous slot's Melody;
  // replaying it after a slot change would write that Melody into this slot.
  using Receipt = GroovePuterUndo::RuntimePhraseUndoPayload;
  GroovePuterUndo::undoOwner().invalidateTarget<Receipt, offsetof(Receipt, voiceIndex)>(
      GroovePuterUndo::UndoKind::RuntimePhrase, static_cast<uint8_t>(voiceIndex));
}

// In Song mode the voice's slot follows the row, so "unsaved" cannot mean "not
// saved into the slot the voice is on now". It means what can actually be
// lost: a Working Melody that is not byte-equal to one stored on SD.
bool MiniAcid::workingMelodyUnsaved_(int voiceIndex) const {
  const int idx = clamp303Voice(voiceIndex);
  const auto* melody = workingMaterial_[idx].melodyIfHeld();
  if (melody == nullptr) return false;
  return savedMelodySlot_[idx] < 0 ||
         GroovePuterMaterial::versionForMelody(*melody) != savedMelodyVersion_[idx];
}

bool MiniAcid::songCellWantsMelody_(int voiceIndex, int row,
                                    int16_t globalSlot) const {
  if (globalSlot < 0) return false;
  const int idx = clamp303Voice(voiceIndex);
  if (GroovePuterMaterial::residentKind(sceneManager_.currentScene(), idx,
                                        globalSlot % kPatternsPerPage) !=
      GroovePuterMaterial::MaterialKind::Melody) {
    return false;  // a Pattern slot always plays steps
  }
  return !sceneManager_.songCellStepsOverrideAtSlot(songPlaybackSlot_, row, idx);
}

bool MiniAcid::songVoiceInSync_(int voiceIndex, int16_t globalSlot, int row) const {
  const int idx = clamp303Voice(voiceIndex);
  if (globalSlot < 0) return !workingMaterial_[idx].holdsMelody();
  if (songPatternPage(globalSlot) != currentPageIndex() ||
      current303GlobalSlot_(idx) != globalSlot) {
    return false;
  }
  if (!songCellWantsMelody_(idx, row, globalSlot)) {
    return activeMaterial_[idx].kind == GroovePuterMaterial::MaterialKind::Pattern &&
           !workingMaterial_[idx].holdsMelody();
  }
  const auto* melody = workingMaterial_[idx].melodyIfHeld();
  return melody != nullptr &&
         activeMaterial_[idx].kind == GroovePuterMaterial::MaterialKind::Melody &&
         savedMelodySlot_[idx] == globalSlot &&
         GroovePuterMaterial::versionForMelody(*melody) == savedMelodyVersion_[idx];
}

bool MiniAcid::activateSongMelody_(int voiceIndex, int16_t globalSlot) {
  const int idx = clamp303Voice(voiceIndex);
  PendingMaterial& pending = pendingMaterial_[idx];
  if (!pending.queued || pending.songRow < 0 || pending.melody == nullptr ||
      pending.kind != GroovePuterMaterial::MaterialKind::Melody ||
      pending.slot != static_cast<uint16_t>(globalSlot)) {
    return false;
  }
  if (!activatePendingMaterialForVoice_(idx)) return false;
  pending.songRow = -1;
  recordSavedMelody_(idx, globalSlot, workingMaterial_[idx].melody());
  songVoiceSlot_[idx] = globalSlot;
  developmentLineage_[idx] = {};
  dropRuntimePhraseReceiptFor_(idx);
  return true;
}

// Runs wherever the Song row is applied, including the audio thread at the row
// boundary, so it never touches storage: a Melody that is not already in NEXT
// leaves the voice Awaiting for serviceSongMaterial().
void MiniAcid::applySongSynthRow_(int voiceIndex, int16_t globalSlot, int row) {
  const int idx = clamp303Voice(voiceIndex);
  if (workingMelodyUnsaved_(idx)) {
    songVoiceState_[idx] = SongVoiceState::Held;
    return;
  }

  if (songVoiceInSync_(idx, globalSlot, row)) {
    // Keep the Song read-model anchored to the CURRENT identity even when no
    // material activation is needed. A later WAIT (for example an armed user
    // GO followed by a Song seek) must display the retained CURRENT slot, not
    // an older Song slot.
    songVoiceSlot_[idx] = globalSlot;
    songVoiceState_[idx] = SongVoiceState::InSync;
    return;
  }

  // A queued user GO has already promised this NEXT candidate the next bar
  // boundary. Song must not mutate CURRENT before that promise is settled,
  // otherwise the preparation basis becomes stale and GO is silently lost.
  if (goQueued_[idx] && userOwnsNext_(idx)) {
    songVoiceState_[idx] = SongVoiceState::Awaiting;
    silenceAwaitingSongVoice_(idx);
    return;
  }

  const int bankRegister = idx + 1;
  if (globalSlot < 0) {
    sceneManager_.setCurrentBankIndex(bankRegister, patternModeSynthBankIndex_[idx]);
    sceneManager_.setCurrentSynthPatternIndex(idx, patternModeSynthPatternIndex_[idx]);
    releaseSavedWorkingMelody_(idx);
    songVoiceSlot_[idx] = globalSlot;
    songVoiceState_[idx] = SongVoiceState::InSync;
    return;
  }

  // Do not relabel CURRENT while Song is only waiting for a different slot.
  // User NEXT remains bound to the CURRENT truth it was prepared against.
  if (songPatternPage(globalSlot) != currentPageIndex()) {
    songVoiceState_[idx] = SongVoiceState::Awaiting;
    silenceAwaitingSongVoice_(idx);
    return;
  }

  const bool wantsMelody = songCellWantsMelody_(idx, row, globalSlot);
  if (wantsMelody && userOwnsNext_(idx)) {
    songVoiceState_[idx] = SongVoiceState::Awaiting;
    silenceAwaitingSongVoice_(idx);
    return;
  }

  int bank = songPatternBank(globalSlot);
  if (bank < 0) bank = 0;
  if (bank >= kBankCount) bank = kBankCount - 1;

  if (!wantsMelody) {
    sceneManager_.setCurrentBankIndex(bankRegister, bank);
    sceneManager_.setCurrentSynthPatternIndex(idx, songPatternIndexInBank(globalSlot));
    releaseSavedWorkingMelody_(idx);
    publishActiveMaterial(idx, static_cast<uint16_t>(globalSlot),
                          GroovePuterMaterial::MaterialKind::Pattern);
    songVoiceSlot_[idx] = globalSlot;
    songVoiceState_[idx] = SongVoiceState::InSync;
    return;
  }

  if (activateSongMelody_(idx, globalSlot)) {
    sceneManager_.setCurrentBankIndex(bankRegister, bank);
    sceneManager_.setCurrentSynthPatternIndex(idx, songPatternIndexInBank(globalSlot));
    songPhaseResetPending_[idx] = true;
    songVoiceState_[idx] = SongVoiceState::InSync;
    return;
  }

  // Fail closed: no stale Pattern or previous Melody may trigger while awaiting.
  songVoiceState_[idx] = SongVoiceState::Awaiting;
  silenceAwaitingSongVoice_(idx);
}

bool MiniAcid::loadSongMelodyIntoNext_(int voiceIndex, int row, int16_t globalSlot) {
  const int idx = clamp303Voice(voiceIndex);
  PendingMaterial& pending = pendingMaterial_[idx];
  if (pending.melody == nullptr || globalSlot < 0 ||
      songPatternPage(globalSlot) != currentPageIndex()) {
    return false;
  }
  if (pending.queued && pending.songRow >= 0 &&
      pending.slot == static_cast<uint16_t>(globalSlot)) {
    pending.songRow = static_cast<int8_t>(row);
    return true;
  }
  // User NEXT is an explicit reservation of the shared buffer. Song may wait,
  // but may never erase it or disarm its queued GO.
  if (userOwnsNext_(idx) || goQueued_[idx]) return false;

  // An older Song prefetch is session-only and may be replaced by Song.
  pending.queued = false;
  pending.songRow = -1;
  pending.lifecycleBound = false;
  pending.preparedFor = {};
  pending.acceptedVersion = {};
  if (songLoadFailedSlot_[idx] == globalSlot) return false;
  if (loadSlotMelody_(idx, songPatternBank(globalSlot),
                      songPatternIndexInBank(globalSlot), *pending.melody) !=
      MelodySlotResult::Ready) {
    // Fail closed and do not retry every frame; START tries again.
    LOG_PLATFORM_DEBUG("[SONG] voice=%d slot=%d melody load FAILED\n", idx, globalSlot);
    songLoadFailedSlot_[idx] = globalSlot;
    return false;
  }
  pending.slot = static_cast<uint16_t>(globalSlot);
  pending.kind = GroovePuterMaterial::MaterialKind::Melody;
  pending.songRow = static_cast<int8_t>(row);
  pending.queued = true;
  return true;
}

bool MiniAcid::drumEngineSwitchDue() const {
  return pendingDrumEngineLane_.load(std::memory_order_acquire) >= 0;
}

void MiniAcid::applyPendingDrumEngineSwitch() {
  static const char* kEngineByLaneValue[] = {"808", "909", "606", "CR78", "KPR77", "SP12"};
  const int8_t idx = pendingDrumEngineLane_.exchange(-1, std::memory_order_acq_rel);
  if (idx < 0 || idx >= static_cast<int8_t>(sizeof(kEngineByLaneValue) /
                                            sizeof(kEngineByLaneValue[0]))) {
    return;
  }
  setDrumEngine(kEngineByLaneValue[idx]);
}

bool MiniAcid::synthEngineSwitchDue() const {
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    const bool muted = playbackTrackMuted_(idx, idx == 0 ? mute303 : mute303_2);
    if (synthVoices_[idx].switchPending() &&
        (muted || synthVoices_[idx].switchSettled())) {
      return true;
    }
  }
  return false;
}

void MiniAcid::commitSettledSynthEngineSwitches() {
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    const bool muted = playbackTrackMuted_(idx, idx == 0 ? mute303 : mute303_2);
    if (synthVoices_[idx].switchPending() &&
        (muted || synthVoices_[idx].switchSettled())) {
      synthVoices_[idx].commitSwitch();
    }
  }
}

void MiniAcid::serviceSongMaterial() {
  if (!songMode_ || isPageLoading()) return;
  const int row = clampSongPosition(sceneManager_.getSongPosition());
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    const int16_t slot = songSynthSlotAt_(idx, row);

    // 1. Catch up a voice that is not playing what the current row names: its
    //    Melody was not ready at the boundary, it was held and has since been
    //    saved or discarded, or the Song was positioned while stopped.
    // Servicing the other voice or preparing NEXT must not undo Opt.
    if (songVoiceInSync_(idx, slot, row)) {
      songVoiceState_[idx] = SongVoiceState::InSync;
    } else if (songVoiceState_[idx] != SongVoiceState::ManualSteps) {
      applySongSynthRow_(idx, slot, row);
      if (songVoiceState_[idx] == SongVoiceState::Awaiting &&
          loadSongMelodyIntoNext_(idx, row, slot) &&
          activateSongMelody_(idx, slot)) {
        // Publication changed CURRENT to this Song slot. Keep the selector
        // registers aligned with that identity as the boundary path does;
        // otherwise START can misclassify a preloaded first-row Melody as
        // out-of-sync and silence its first event.
        const int bank = std::clamp(songPatternBank(slot), 0, kBankCount - 1);
        sceneManager_.setCurrentBankIndex(idx + 1, bank);
        sceneManager_.setCurrentSynthPatternIndex(
            idx, songPatternIndexInBank(slot));
        songVoiceState_[idx] = SongVoiceState::InSync;
        // Mid-row: the Melody belongs to the row that is already running.
        if (playing && songBarIndex_ >= 0) {
          melodyPhaseOriginTick_[idx] = songRowStartTick_;
          songPhaseResetPending_[idx] = false;
        } else {
          songPhaseResetPending_[idx] = true;
        }
      }
    }

    // 2. Prepare the next row's Melody before its boundary.
    if (!playing || songVoiceState_[idx] == SongVoiceState::Held) continue;
    const int nextRow = peekNextSongRow_();
    const int16_t nextSlot = songSynthSlotAt_(idx, nextRow);
    if (nextSlot < 0 ||
        (nextSlot == slot &&
         songCellWantsMelody_(idx, nextRow, nextSlot) ==
             songCellWantsMelody_(idx, row, slot)) ||
        songPatternPage(nextSlot) != currentPageIndex() ||
        !songCellWantsMelody_(idx, nextRow, nextSlot)) {
      continue;
    }
    (void)loadSongMelodyIntoNext_(idx, nextRow, nextSlot);
  }
}

bool MiniAcid::songNeedsNext_(int voiceIndex) const {
  if (!playing || !songMode_) return false;
  const int idx = clamp303Voice(voiceIndex);
  const int row = clampSongPosition(sceneManager_.getSongPosition());
  const int16_t nextSlot = songSynthSlotAt_(idx, peekNextSongRow_());
  const int16_t curSlot = songSynthSlotAt_(idx, row);
  if (nextSlot < 0 ||
      (nextSlot == curSlot &&
       songCellWantsMelody_(idx, peekNextSongRow_(), nextSlot) ==
           songCellWantsMelody_(idx, row, curSlot)) ||
      songPatternPage(nextSlot) != currentPageIndex()) {
    return false;
  }
  return songCellWantsMelody_(idx, peekNextSongRow_(), nextSlot);
}

bool MiniAcid::songMaterialServiceDue() const {
  if (!songMode_ || isPageLoading()) return false;
  const int row = clampSongPosition(sceneManager_.getSongPosition());
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    const int16_t slot = songSynthSlotAt_(idx, row);
    if (songVoiceState_[idx] == SongVoiceState::ManualSteps) continue;
    if (songVoiceState_[idx] == SongVoiceState::Held) {
      // Nothing to do until the edit is saved or discarded.
      if (!workingMelodyUnsaved_(idx)) return true;
      continue;
    }
    if (songVoiceState_[idx] == SongVoiceState::Awaiting &&
        userOwnsNext_(idx)) {
      continue;
    }
    if (songLoadFailedSlot_[idx] == slot && slot >= 0) continue;
    if (songVoiceState_[idx] != SongVoiceState::InSync ||
        !songVoiceInSync_(idx, slot, row)) {
      return true;
    }
  }
  if (!playing) return false;
  const int nextRow = peekNextSongRow_();
  for (int idx = 0; idx < NUM_303_VOICES; ++idx) {
    const int16_t nextSlot = songSynthSlotAt_(idx, nextRow);
    const int16_t slot = songSynthSlotAt_(idx, row);
    if (nextSlot < 0 ||
        (nextSlot == slot &&
         songCellWantsMelody_(idx, nextRow, nextSlot) ==
             songCellWantsMelody_(idx, row, slot)) ||
        songPatternPage(nextSlot) != currentPageIndex()) {
      continue;
    }
    if (!songCellWantsMelody_(idx, nextRow, nextSlot)) {
      continue;
    }
    const PendingMaterial& pending = pendingMaterial_[idx];
    if (userOwnsNext_(idx)) continue;
    if (songLoadFailedSlot_[idx] == nextSlot) continue;
    if (!pending.queued || pending.songRow < 0 ||
        pending.slot != static_cast<uint16_t>(nextSlot)) {
      return true;
    }
  }
  return false;
}

bool MiniAcid::songVoiceHeld(int voiceIndex) const {
  if (!songMode_ || voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  return songVoiceState_[voiceIndex] == SongVoiceState::Held;
}

MiniAcid::SongCellMaterialKind MiniAcid::songCellMaterialKind(
    int voiceIndex, int16_t globalSlot, int row) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES || globalSlot < 0) {
    return SongCellMaterialKind::Empty;
  }
  if (songPatternPage(globalSlot) != currentPageIndex()) {
    return SongCellMaterialKind::Unknown;
  }
  const int residentSlot = globalSlot % kPatternsPerPage;
  const auto kind = GroovePuterMaterial::residentKind(
      sceneManager_.currentScene(), voiceIndex, residentSlot);
  const bool overridden = row >= 0 && sceneManager_.songCellStepsOverrideAtSlot(
      sceneManager_.activeSongSlot(), row, voiceIndex);
  return (kind == GroovePuterMaterial::MaterialKind::Melody && !overridden)
      ? SongCellMaterialKind::Melody
      : SongCellMaterialKind::Pattern;
}

MiniAcid::SongVoiceDisplayState MiniAcid::songVoiceDisplayState(
    int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) {
    return SongVoiceDisplayState::Pattern;
  }
  if (songMode_) {
    if (songVoiceState_[voiceIndex] == SongVoiceState::Held &&
        activeMaterial_[voiceIndex].kind ==
            GroovePuterMaterial::MaterialKind::Melody) {
      return SongVoiceDisplayState::Held;
    }
    if (songVoiceState_[voiceIndex] == SongVoiceState::Awaiting) {
      const int row = clampSongPosition(sceneManager_.getSongPosition());
      const int16_t slot = songSynthSlotAt_(voiceIndex, row);
      if (slot >= 0 && songLoadFailedSlot_[voiceIndex] == slot) {
        return SongVoiceDisplayState::LoadFailed;
      }
      return SongVoiceDisplayState::Awaiting;
    }
  }
  return activeMaterial_[voiceIndex].kind ==
                 GroovePuterMaterial::MaterialKind::Melody
      ? SongVoiceDisplayState::Melody
      : SongVoiceDisplayState::Pattern;
}

const PhraseRuntime::RuntimeSynthEventBuffer*
MiniAcid::activeMelodyForDisplay(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return nullptr;
  const auto state = songVoiceDisplayState(voiceIndex);
  if (state == SongVoiceDisplayState::Awaiting ||
      state == SongVoiceDisplayState::LoadFailed ||
      state == SongVoiceDisplayState::Pattern) {
    return nullptr;
  }
  return workingMaterial_[voiceIndex].melodyIfHeld();
}

bool MiniAcid::songNeedsNextBuffer(int voiceIndex) const {
  if (voiceIndex < 0 || voiceIndex >= NUM_303_VOICES) return false;
  return songNeedsNext_(voiceIndex);
}
