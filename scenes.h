#ifndef SCENES_H
#define SCENES_H

#include <array>
#include <functional>
#include <memory>
#include "scene_storage.h"
#include "dx_track.h"
#include "src/midi/song_export_map.h"
#include "src/state/fx_bank.h"
#include "src/dsp/live_glide.h"
#include "src/audio/song_live.h"


#include <stdint.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>
#include <utility>
#include "ArduinoJson-v7.4.2.h"
#include "src/dsp/mini_dsp_params.h"
#include "src/dsp/genre_manager.h"
#include "src/generation/composition/rhythm_selection_types.h"
#include "src/generation/feel/feel_types.h"
#include "src/phrase/phrase_types.h"
#include "src/phrase/phrase_persistence.h"
#include "json_evented.h"

namespace scene_json_detail {
bool encodeDxMelody(const DxMelodyBank& bank, int slot, std::string& encoded);
// smf1 is optional. Encode A, B, DX and each drum channel/note as hex bytes.
using EncodedSongExportMap = std::array<char, 2 * (3 + 2 * GroovePuterMidi::kMidiDrumVoiceCount) + 1>;
EncodedSongExportMap encodeSongExportMap(const GroovePuterMidi::SongExportMap& map);

// dx1 is a sparse integer array. Its first two fields select a pattern and
// mute state. Each following tuple is a flat step index, note, velocity, gate.
// Keep the default bank absent so untouched projects stay byte-compatible.
template <typename Emit>
bool emitDx(const DxTrack& track, Emit emit) {
  bool started = false;
  auto begin = [&]() {
    started = true;
    return track.selected < 16 && emit(track.selected) && emit(track.muted ? 1 : 0);
  };
  if ((track.selected || track.muted) && !begin()) return false;
  const DxStep rest{};
  for (int i = 0; i < 256; ++i) {
    const auto& step = track.patterns[i / 16].steps[i % 16];
    if (step.note == rest.note && step.velocity == rest.velocity && step.gate == rest.gate) continue;
    if (!started && !begin()) return false;
    if (step.note > 127 || !step.velocity || step.velocity > 127 || !step.gate || step.gate > 24 ||
        !emit(i) || !emit(step.note) || !emit(step.velocity) || !emit(step.gate)) return false;
  }
  return true;
}

inline bool writeChunk(std::string& writer, const char* data, size_t len) {
  writer.append(data, len);
  return true;
}

template <typename Writer>
auto writeChunkImpl(Writer& writer, const char* data, size_t len, int)
    -> decltype(writer.write(reinterpret_cast<const uint8_t*>(data), len), bool()) {
  size_t written = writer.write(reinterpret_cast<const uint8_t*>(data), len);
  return written == len;
}

template <typename Writer>
auto writeChunkImpl(Writer& writer, const char* data, size_t len, long)
    -> decltype(writer.write(data, len), bool()) {
  auto written = writer.write(data, len);
  return static_cast<size_t>(written) == len;
}

template <typename Writer>
auto writeChunkImpl(Writer& writer, const char* data, size_t len, ...)
    -> decltype(writer.write(static_cast<uint8_t>(0)), bool()) {
  for (size_t i = 0; i < len; ++i) {
    if (writer.write(static_cast<uint8_t>(data[i])) != 1) return false;
  }
  return true;
}

template <typename Writer>
bool writeChunk(Writer& writer, const char* data, size_t len) {
  return writeChunkImpl(writer, data, len, 0);
}
} // namespace scene_json_detail

enum DrumStepFX : uint8_t {
  DRUM_FX_NONE = 0,
  DRUM_FX_RETRIG = 1,   // existing
  DRUM_FX_REVERSE = 2,  // existing
  DRUM_FX_FLAM = 3,     // NEW: double hit, fxParam = gap in ticks
  DRUM_FX_ROLL = 4,     // NEW: rapid hits, fxParam = note count
  DRUM_FX_PITCH_UP = 5, // NEW: pitch bend up
  DRUM_FX_PITCH_DN = 6  // NEW: pitch bend down
};

struct DrumStep {
  uint8_t hit : 1 {0};
  uint8_t accent : 1 {0};
  uint8_t unused : 6 {0};

  // The low flag is reserved for Song ownership. Keep the six-byte step
  // layout of existing SD pages and use the high flag for PERC 2 only.
  static constexpr uint8_t kRimChoice = 0x10;
  static constexpr uint8_t kCymbal = 0x20;
  constexpr bool prefersRim() const { return (unused & kRimChoice) != 0; }
  constexpr void setPrefersRim(bool on) {
    unused = static_cast<uint8_t>((unused & ~kRimChoice) | (on ? kRimChoice : 0));
  }
  constexpr uint8_t toneFlags() const { return unused & (kRimChoice | kCymbal); }
  constexpr bool isCymbal() const { return (unused & kCymbal) != 0; }
  constexpr void setCymbal(bool on) {
    unused = static_cast<uint8_t>((unused & ~kCymbal) | (on ? kCymbal : 0));
  }

  uint8_t velocity = 100;
  int8_t timing = 0;
  uint8_t fx = 0;
  uint8_t fxParam = 0;
  uint8_t probability = 100;
};

static_assert(sizeof(DrumStep) == 6, "Drum step page layout changed");

struct DrumPattern {
  static constexpr int kSteps = 16;
  DrumStep steps[kSteps];
  bool isEmpty() const;
};

struct AutomationNode {
  uint8_t step = 0;        // 0-15
  float value = 0.0f;      // 0.0-1.0
  uint8_t curveType = 0;   // 0=Linear, 1=EaseIn, 2=EaseOut
};

struct AutomationLane {
  uint8_t targetParam = 255; // 255=None, 0=ReverbMix, 1=Compressor, etc.
  static constexpr int kMaxNodes = 8;
  AutomationNode nodes[kMaxNodes];
  uint8_t nodeCount = 0;
};

enum DrumAutomationTarget : uint8_t {
  DRUM_AUTOMATION_REVERB_MIX = 0,
  DRUM_AUTOMATION_COMPRESSION = 1,
  DRUM_AUTOMATION_TRANSIENT_ATTACK = 2,
  DRUM_AUTOMATION_ENGINE_SWITCH = 3,
  DRUM_AUTOMATION_NONE = 255
};

struct PatternGroove {
  float swing = -1.0f;     // -1 = use global, 0..0.66 override
  float humanize = -1.0f;  // -1 = use global, 0..1 override
};

struct DrumPatternSet {
  static constexpr int kVoices = 8;
  static constexpr int kMaxLanes = 4; // Reverb, Compression, TransientAttack, EngineSwitch
  DrumPattern voices[kVoices];
  AutomationLane lanes[kMaxLanes];
  PatternGroove groove;

  // Only edits to the timbre selection need extra JSON. The actual mid tom
  // and rim hits, including overlaps, stay in their original voice arrays.
  uint16_t rimChoiceMask() const {
    uint16_t mask = 0;
    for (int i = 0; i < DrumPattern::kSteps; ++i)
      if (voices[4].steps[i].prefersRim()) mask |= 1u << i;
    return mask;
  }
  uint16_t cymbalMask() const {
    uint16_t mask = 0;
    for (int i = 0; i < DrumPattern::kSteps; ++i)
      if (voices[5].steps[i].isCymbal()) mask |= 1u << i;
    return mask;
  }
  void setRimChoiceMask(uint16_t mask) {
    for (int i = 0; i < DrumPattern::kSteps; ++i)
      voices[4].steps[i].setPrefersRim(mask & (1u << i));
  }
  void setCymbalMask(uint16_t mask) {
    for (int i = 0; i < DrumPattern::kSteps; ++i)
      voices[5].steps[i].setCymbal(mask & (1u << i));
  }
  bool isEmpty() const;
};

struct SynthStep {
  int8_t note = -1;
  uint8_t slide : 1 {0};
  uint8_t accent : 1 {0};
  uint8_t ghost : 1 {0};
  uint8_t unused : 5 {0};
  uint8_t velocity = 100;
  int8_t timing = 0;
  uint8_t fx = 0;
  uint8_t fxParam = 0;
  uint8_t probability = 100;
};

struct SynthPattern {
  static constexpr int kSteps = 16;
  SynthStep steps[kSteps];
  bool isEmpty() const;
};

struct SynthParameters {
  // Legacy TB303-shaped decode-only state. New saves use PersistedSynthPatch.
  float cutoff = 800.0f;
  float resonance = 0.6f;
  float envAmount = 400.0f;
  float envDecay = 420.0f;
  int oscType = 0;
};

static constexpr uint8_t kSynthStateSchemaVersion = 1;
struct PersistedSynthPatch {
  static constexpr uint8_t kMaxParams = 6;
  std::string engineName = "TB303";
  float params[kMaxParams] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  uint8_t paramCount = 0;
};

enum class SongTrack : uint8_t {
  SynthA = 0,
  SynthB = 1,
  Drums = 2,
  Voice = 3,
};

struct SongPosition {
  static constexpr int kTrackCount = 4;
  int16_t patterns[kTrackCount] = {-1, -1, -1, -1};
  uint8_t dx = 0;  // 0 = silent, 1..16 = project-wide DX slot.
};

struct Song {
  static constexpr int kMaxPositions = 128;
  SongPosition positions[kMaxPositions];
  int length = 1;
  bool reverse = false;
  // Per-cell voice-source override (voice A/B, one bit per row). 0 = follow the
  // slot type; 1 = play STEPS even when the slot is a Melody. Sparse in JSON.
  uint8_t stepsOverride[2][Song::kMaxPositions / 8] = {};

  bool stepsOverrideAt(int voice, int row) const {
    if (voice < 0 || voice > 1 || row < 0 || row >= kMaxPositions) return false;
    return (stepsOverride[voice][row >> 3] >> (row & 7)) & 1;
  }
  void setStepsOverride(int voice, int row, bool on) {
    if (voice < 0 || voice > 1 || row < 0 || row >= kMaxPositions) return;
    const uint8_t mask = static_cast<uint8_t>(1u << (row & 7));
    if (on) stepsOverride[voice][row >> 3] |= mask;
    else stepsOverride[voice][row >> 3] &= static_cast<uint8_t>(~mask);
  }
  bool anyStepsOverride() const {
    for (int v = 0; v < 2; ++v)
      for (int i = 0; i < kMaxPositions / 8; ++i)
        if (stepsOverride[v][i]) return true;
    return false;
  }
  // Rows [from, kMaxPositions-1] move down by one; the freed row `at` is clear.
  void insertOverrideRow(int at) {
    for (int v = 0; v < 2; ++v) {
      for (int r = kMaxPositions - 1; r > at; --r) setStepsOverride(v, r, stepsOverrideAt(v, r - 1));
      setStepsOverride(v, at, false);
    }
  }
  // Rows above `at` move up by one; the last row is clear.
  void deleteOverrideRow(int at) {
    for (int v = 0; v < 2; ++v) {
      for (int r = at; r < kMaxPositions - 1; ++r) setStepsOverride(v, r, stepsOverrideAt(v, r + 1));
      setStepsOverride(v, kMaxPositions - 1, false);
    }
  }
};

#include "src/state/material_slot.h"

template <typename PatternType>
struct Bank {
  static constexpr int kPatterns = 8;
  PatternType patterns[kPatterns];
};

enum class LedMode : uint8_t {
  Off,
  StepTrig,
  Beat,
  MuteState
};

enum class VoiceId : uint8_t {
  SynthA,
  SynthB,
  DrumKick,
  DrumSnare,
  DrumHatC,
  DrumHatO,
  DrumTomM,
  DrumTomH,
  DrumRim,
  DrumClap,
  Count
};

using LedSource = VoiceId;

struct Rgb8 {
  uint8_t r, g, b;
};

struct LedSettings {
  LedMode mode = LedMode::Off;
  LedSource source = LedSource::SynthA;
  Rgb8 color = {255, 128, 0}; // Amber
  uint8_t brightness = 40;
  uint16_t flashMs = 40;
};

static constexpr int kBankCount = 2;
static constexpr int kPatternsPerPage = kBankCount * Bank<SynthPattern>::kPatterns; // 16
static constexpr int kMaxPages = 16;
static constexpr int kMaxPatterns = kMaxPages * kPatternsPerPage; // e.g. 16 * 16 = 256
static constexpr int kMaxGlobalPatterns = kMaxPatterns; // Alias for compatibility

inline int clampSongPatternIndex(int idx) {
  if (idx < -1) return -1;
  int max = kMaxGlobalPatterns - 1;
  if (idx > max) return max;
  return idx;
}

// Global ID Helpers
inline int songPatternPage(int globalIdx) {
  if (globalIdx < 0) return 0;
  return globalIdx / kPatternsPerPage;
}

inline int songPatternBank(int globalIdx) {
  if (globalIdx < 0) return -1;
  return (globalIdx % kPatternsPerPage) / Bank<SynthPattern>::kPatterns;
}

inline int songPatternIndexInBank(int globalIdx) {
  if (globalIdx < 0) return -1;
  return globalIdx % Bank<SynthPattern>::kPatterns;
}

inline int songPatternFromPageBankIndex(int page, int bank, int idx) {
  if (page < 0 || bank < 0 || idx < 0) return -1;
  return (page * kPatternsPerPage) + (bank * Bank<SynthPattern>::kPatterns) + idx;
}

// Legacy helper compatibility (default to page 0)
inline int songPatternFromBank(int bankIndex, int patternIndex) {
  return songPatternFromPageBankIndex(0, bankIndex, patternIndex);
}

struct SamplerPadState {
  uint32_t sampleId = 0;
  float volume = 1.0f;
  float pitch = 1.0f;
  uint32_t startFrame = 0;
  uint32_t endFrame = 0;
  uint8_t chokeGroup = 0;
  bool reverse = false;
  bool loop = false;
};

// FX Types
enum class StepFx : uint8_t { 
  None = 0, 
  Retrig = 1, 
  Reverse = 2,
  Flam = 3,      // Drum-only: fxParam = gap in ticks
  Roll = 4,      // Drum-only: fxParam = hit count
  PitchUp = 5,   // fxParam = semitones
  PitchDown = 6  // fxParam = semitones
};

// Tape mode enum for looper state machine
#include "src/dsp/tape_defs.h"

struct TapeState {
    // Mode & control
    TapeMode mode = TapeMode::Stop;
    TapePreset preset = TapePreset::Warm;
    uint8_t speed = 1;       // 0=0.5x, 1=1.0x, 2=2.0x
    bool fxEnabled = false;   // Master tape FX on/off
    
    // Macro controls (the 5 knobs)
    TapeMacro macro;
    
    // Looper volume (mix level of loop playback)
    float looperVolume = 0.55f;
    
    // Minimal extensions
    uint8_t space = 0;    // 0..100
    uint8_t movement = 0; // 0..100
    uint8_t groove = 0;   // 0..100
};

enum ScaleType {
    MINOR,
    MAJOR,
    DORIAN,
    PHRYGIAN,
    LYDIAN,
    MIXOLYDIAN,
    LOCRIAN,
    PENTATONIC_MJ,   // Major pentatonic
    PENTATONIC_MN,   // Minor pentatonic
    CHROMATIC        // All 12 notes
};

struct GeneratorParams {
    // Basic
    int minNotes = 4;
    int maxNotes = 12;
    int minOctave = 36;
    int maxOctave = 60;
    
    // Variations
    float swingAmount = 0.0f;        // 0-0.66 (0% - 66% swing)
    float velocityRange = 0.3f;      // 0-1 (variation amount)
    float ghostNoteProbability = 0.1f;// 0-1
    // GF2-I2A: the FEEL profile character only exists above roughly a third
    // of this range. At the previous 0.2 default two of the three profiles
    // were byte-identical to STRAIGHT and the third moved two events by
    // 5 ms. Measured in docs/research/GF2_I2A_FEEL_AMPLITUDE_CENSUS.tsv.
    float microTimingAmount = 0.5f;  // 0-1
    
    // Musicality
    bool preferDownbeats = false;     
    bool scaleQuantize = true;      
    int scaleRoot = 0;               // 0=C, 1=C#, etc.
    ScaleType scale = DORIAN;         
};

struct VocalSettings {
    float pitch = 120.0f;
    float speed = 1.0f;
    float robotness = 0.8f;
    float volume = 1.0f;
};

struct FeelSettings {
    uint8_t gridSteps = 16;   // 8,16,32
    uint8_t timebase = 1;     // 0=Half, 1=Normal, 2=Double
    uint8_t patternBars = 1;  // 1,2,4,8
    uint8_t swingPct = 50;    // 50..75 (MPC Style)
    uint16_t swingMask = 0xFFFF; // Bitmask of VoiceId
    uint8_t timingProfile = static_cast<uint8_t>(
        GroovePuterRhythm::FeelProfileId::Straight);
    bool lofiEnabled = false;
    uint8_t lofiAmount = 50;  // 0..100
    bool driveEnabled = false;
    uint8_t driveAmount = 70; // 0..100
    bool tapeEnabled = false;
};

struct GenreSettings {
    uint8_t generativeMode = 0;   // GenerativeMode enum value
    uint8_t recipe = 0;           // 0 = base (no subgenre recipe)
    uint8_t morphTarget = 0;      // 0 = none
    uint8_t morphAmount = 0;      // 0..255
    bool regenerateOnApply = false; // true: SOUND+PATTERN, false: SOUND ONLY (default)
    bool applyTempoOnApply = false; // true: SOUND+PATTERN+TEMPO
    uint8_t rhythmSelectionMode = static_cast<uint8_t>(
        GroovePuterRhythm::RhythmSelectionMode::Auto);
    uint16_t rhythmArchetypeId = 0; // stable ID; meaningful only in MANUAL
    uint8_t harmonicStrategy = 0; // 0 = Legacy, 1 = Graph; old projects stay Legacy
    bool harmonicAuto = false; // next-Phrase preference; source stays concrete 0/1.
                               // Decode default: new scenes get AUTO via applyNewSceneHarmony.
};

struct DrumFX {
    float compression = 0.0f;
    float transientAttack = 0.0f;
    float transientSustain = 0.0f;
    float reverbMix = 0.0f;
    float reverbDecay = 0.5f;
};

// Encoded control-side metadata is immutable between explicit saves. A
// scene snapshot shares the bytes until edited, never points inside the
// original Scene, and requires no allocation when the feature is unused.
class ScenePayload {
    std::shared_ptr<const std::string> data_;
public:
    void clear() { data_.reset(); }
    bool empty() const { return !data_; }
    const std::string& value() const {
        static const std::string none;
        return data_ ? *data_ : none;
    }
    operator const std::string&() const {return value();}
    ScenePayload& operator=(std::string s){
        if(s.empty()) clear();
        else if(s!=value())data_=std::make_shared<const std::string>(std::move(s));
        return *this;
    }
    bool operator==(const ScenePayload& other)const{return value()==other.value();}
    bool operator==(const std::string& other)const{return value()==other;}
};

struct Scene {
  DxTrack dx{};
  // Native TB303 units: cutoff, resonance, envelope amount and decay.
  // Enabling the local voice stays a device-session choice.
  static constexpr std::array<float, 4> kDefaultDxKnobs{800.f, 0.f, 400.f, 420.f};
  std::array<float, 4> dxKnobs = kDefaultDxKnobs;
  DxMelodyBank dxMelodies{};
  bool dxMelodyActive() const { return dxMelodies.active(dx.selected) != nullptr; }
  Bank<DrumPatternSet> drumBanks[kBankCount];
  Bank<SynthPattern> synthABanks[kBankCount];
  Bank<SynthPattern> synthBBanks[kBankCount];

  // M1: which representation each resident synth slot holds. Sized to the
  // resident page, because that is where the patterns it describes live -- a
  // kind must never travel separately from the material it names.
  //
  // Off-page slots read as Pattern today, which is true by construction while
  // nothing can promote a slot. M2 introduces promotion and owes the page file
  // the same field; that obligation is recorded there, not assumed away here.
  static constexpr int kMaterialVoices = 2;
  static constexpr int kMaterialSlotsPerVoice =
      kBankCount * Bank<SynthPattern>::kPatterns;   // 16
  GroovePuterMaterial::MaterialSlotDescriptor
      materialSlots[kMaterialVoices][kMaterialSlotsPerVoice]{};

  SamplerPadState samplerPads[16];
  // OFF preserves pad assignments and must survive an explicit project save.
  bool samplerEnabled = true;
  TapeState tape;
  FeelSettings feel;
  GenreSettings genre;
  DrumFX drumFX;
  FxBank::Bank liveFx{};
  Song songs[2];
  GroovePuterMidi::SongExportMap songExportMap{};
  PhraseCore::PhraseBank phraseBank;
  int activeSongSlot = 0;
  // Song row markers 1..4 (-1 = empty). Scene metadata: saved with the project,
  // not captured by Song undo.
  int16_t songMarks[4] = {-1, -1, -1, -1};
  GrooveboxMode mode = GrooveboxMode::Minimal;
  uint8_t grooveFlavor = 0;
  // PROJECT -> MIDI OUT: 0 = USB, 1 = DIN, 2 = USB+DIN (default, also for files
  // without the key). Encoding of GroovePuterMidi::MidiOutDestination.
  uint8_t midiOutDest = 2;
  ScenePayload knobMotion;
  uint8_t learnBank = 0;
  ScenePayload soundBank;
  SongLive::View liveView{};
  uint8_t learnProfile = 255; // legacy: keep device selection, SOUND bank only
  LiveGlide tbGlide[2]{};
  float masterVolume = 0.6f;  // Default volume
  GeneratorParams generatorParams; 
  VocalSettings vocal;
  
  static constexpr int kMaxCustomPhrases = 16;
  static constexpr int kMaxPhraseLength = 32;
  char customPhrases[kMaxCustomPhrases][kMaxPhraseLength];
    
  LedSettings led;

  float trackVolumes[(int)VoiceId::Count] = {
      1.0f, 1.0f, // Synth A, B
      1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f // Drums
  };
};

// Mix C: fader defaults for a NEW scene only (wipeToZero, loadDefaultScene). Synth lanes sit
// ~16 dB under the drums at 1.0/1.0; 1.5 is the fader maximum, drums at 0.45 bring the
// difference to about -8 dB. DSP gain is unchanged. This is NOT what the loaders use: a scene
// file without "trackVolumes" keeps loading at 1.0 so existing projects sound as before.
constexpr float kNewSceneSynthVolume = 1.5f;
constexpr float kNewSceneDrumVolume = 0.45f;

inline void applyNewSceneMix(Scene& scene) {
  for (int i = 0; i < (int)VoiceId::Count; ++i) {
    scene.trackVolumes[i] =
        i <= (int)VoiceId::SynthB ? kNewSceneSynthVolume : kNewSceneDrumVolume;
  }
}

// HARMONY default for a NEW or reset scene only (loadDefaultScene, wipeToZero): AUTO.
// GenreSettings() stays Legacy on purpose: "hma" is written only when true, so a saved
// file without it is a project saved as LEGACY (or before AUTO existed) and must load
// as LEGACY.
inline void applyNewSceneHarmony(Scene& scene) {
  scene.genre.harmonicAuto = true;
}

namespace GroovePuterMaterial {

// A flat comma-separated list, synth A then synth B. The scene document is
// JSON, so a scene written before this existed simply has no such key and
// decode() is handed nothing -- which is exactly the legacy case, and it
// resolves to Pattern everywhere without needing a version number.
inline bool encodeKinds(const Scene& scene, std::string& out) {
  out.clear();
  char buffer[8];
  for (int voice = 0; voice < Scene::kMaterialVoices; ++voice) {
    for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
      if (!out.empty()) out.push_back(',');
      std::snprintf(buffer, sizeof(buffer), "%d",
                    static_cast<int>(scene.materialSlots[voice][slot].kind));
      out += buffer;
    }
  }
  return true;
}

// Missing or short input leaves the remaining slots on Pattern. A value that is
// not a known kind decodes as Pattern too, rather than being stored as an
// unknown that later code would have to guess about.
inline bool decodeKinds(const char* encoded, Scene& scene) {
  for (int voice = 0; voice < Scene::kMaterialVoices; ++voice) {
    for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
      scene.materialSlots[voice][slot].kind = MaterialKind::Pattern;
    }
  }
  if (encoded == nullptr) return true;

  int index = 0;
  const char* cursor = encoded;
  while (*cursor != '\0' &&
         index < Scene::kMaterialVoices * Scene::kMaterialSlotsPerVoice) {
    char* end = nullptr;
    const long value = std::strtol(cursor, &end, 10);
    if (end == cursor) break;
    scene.materialSlots[index / Scene::kMaterialSlotsPerVoice]
                       [index % Scene::kMaterialSlotsPerVoice].kind =
        kindFromPersistedValue(static_cast<int>(value));
    ++index;
    cursor = end;
    while (*cursor == ',' || *cursor == ' ') ++cursor;
  }
  return true;
}

}  // namespace GroovePuterMaterial


// Shared transaction storage for scene parsing and pattern-page validation.
// Both operations run synchronously through the UI/boot path, and neither may
// modify the active scene until its input has been fully validated.
Scene& sceneTransactionScratch();

class SceneJsonObserver : public JsonObserver {
public:
  explicit SceneJsonObserver(Scene& scene, float defaultBpm = 100.0f);

  void onObjectStart() override;
  void onObjectEnd() override;
  void onArrayStart() override;
  void onArrayEnd() override;
  void onNumber(int value) override;
  void onNumber(double value) override;
  void onBool(bool value) override;
  void onNull() override;
  void onString(const std::string& value) override;
  void onObjectKey(const std::string& key) override;
  void onObjectValueStart() override;
  void onObjectValueEnd() override;

  bool hadError() const;
  int drumPatternIndex() const;
  int synthPatternIndex(int synthIdx) const;
  int drumBankIndex() const;
  int synthBankIndex(int synthIdx) const;
  bool drumMute(int idx) const;
  bool synthMute(int idx) const;
  bool synthDistortionEnabled(int idx) const;
  bool synthDelayEnabled(int idx) const;
  const SynthParameters& synthParameters(int synthIdx) const;
  bool legacySynthParametersPresent(int synthIdx) const;
  bool hasVersionedSynthState() const;
  const PersistedSynthPatch& synthPatch(int synthIdx) const;
  float bpm() const;
  const Song& song() const;
  bool hasSong() const;
  bool songMode() const;
  int songPosition() const;
  bool loopMode() const;
  int loopStartRow() const;
  int loopEndRow() const;
  const std::string& drumEngineName() const;
  const std::string& synthEngineName(int synthIdx) const;
  GrooveboxMode mode() const;

private:
  enum class Path {
    Root,
    DrumBanks,
    DrumBank,
    DrumPatternSet,
    DrumVoice,
    DrumLanes,
    DrumLane,
    DrumLaneNodes,
    DrumLaneNode,
    DrumGroove,
    DrumHitArray,
    DrumAccentArray,
    DrumFxArray,
    DrumFxParamArray,
    DrumProbabilityArray,
    DrumVelocityArray,
    DrumTimingArray,
    SynthABanks,
    SynthABank,
    SynthBBanks,
    SynthBBank,
    SynthPattern,
    SynthStep,
    State,
    SynthPatternIndex,
    SynthBankIndex,
    Mute,
    MuteDrums,
    MuteSynth,
    SynthDistortion,
    GeneratorParams,
    SynthDelay,
    SynthParams,
    SynthParam,
    SynthState,
    SynthStateAParams,
    SynthStateBParams,
    SamplerPads,
    SamplerPad,
    Tape,
    Feel,
    Genre,
    Led,
    LedColorArray,
    Songs,
    Song,
    SongPositions,
    SongPosition,
    DxBank,
    DxKnobs,
    DxMelodies,
    PhraseCore,
    CustomPhrases,
    CustomPhrase,
    Vocal,
    TrackVolumes,
    DrumFX,
    SynthEngines,
    Unknown,
  };

  struct Context {
    enum class Type { Object, Array };
    Type type;
    Path path;
    int index;
  };

  Path deduceArrayPath(const Context& parent) const;
  Path deduceObjectPath(const Context& parent) const;
  int currentIndexFor(Path path) const;
  bool inSynthBankA() const;
  bool inSynthBankB() const;
  void pushContext(Context::Type type, Path path);
  void popContext();
  void handlePrimitiveNumber(double value, bool isInteger);
  void handlePrimitiveBool(bool value);
  bool drumToneField() const;
  bool dxField() const;
  bool songExportMapField() const;

  static constexpr int kMaxStack = 16;
  Context stack_[kMaxStack];
  int stackSize_ = 0;
  std::string lastKey_;
  Scene& target_;
  bool error_ = false;
  int drumPatternIndex_ = 0;
  int synthPatternIndex_[2] = {0, 0};
  int drumBankIndex_ = 0;
  int synthBankIndex_[2] = {0, 0};
  bool drumMute_[DrumPatternSet::kVoices] = {false, false, false, false, false, false, false, false};
  bool synthMute_[2] = {false, false};
  bool synthDistortion_[2] = {false, false};
  bool synthDelay_[2] = {false, false};
  SynthParameters synthParameters_[2];
  bool legacySynthParametersPresent_[2] = {false, false};
  bool synthStatePresent_ = false;
  int synthStateVersion_ = 0;
  PersistedSynthPatch synthPatch_[2];
  uint8_t synthPatchValueCount_[2] = {0, 0};
  float bpm_ = 100.0f;
  int dxStep_ = -1;
  bool dxMelodiesSeen_ = false;
  bool dxSeen_ = false;
  bool dxKnobsSeen_ = false;
  bool hasSong_ = false;
  bool songMode_ = false;
  int songPosition_ = 0;
  bool loopMode_ = false;
  int loopStartRow_ = 0;
  int loopEndRow_ = 0;
  std::string drumEngineName_ = "808";
  std::string synthEngineNames_[2] = {"TB303", "TB303"};
};

class SceneManager {
public:
  SceneManager();
  void loadDefaultScene();
  void wipeToZero();
  // New uses the existing load scratch while the live scene remains intact.
  static SceneManager prepareBlankScene();
  void publishBlankScene(SceneManager&& candidate);
  bool isBlankSceneCandidate() const { return scene_ == &sceneTransactionScratch(); }
  // Bumped whenever the shared scene is replaced as a whole: PROJECT RESET/boot
  // default, new project, any successful project load. Pages that keep an
  // unapplied choice compare it to drop that choice. Wraps; 1 byte of DRAM.
  static uint8_t replaceGeneration();

  // Spotlight Paging
  int findFirstFreePattern(int startIdx, SongTrack track, int length) const;
  
  void setPage(int pageIndex);
  int currentPageIndex() const { return currentPageIndex_; }
  bool saveCurrentPage() const;
  bool loadCurrentPage();
  
  Scene& currentScene();
  const Scene& currentScene() const;

  const DrumPatternSet& getCurrentDrumPattern() const;
  DrumPatternSet& editCurrentDrumPattern();

  const SynthPattern& getCurrentSynthPattern(int synthIndex) const;
  SynthPattern& editCurrentSynthPattern(int synthIndex);
  const SynthPattern& getSynthPattern(int synthIndex, int patternIndex) const;
  SynthPattern& editSynthPattern(int synthIndex, int patternIndex);
  const DrumPatternSet& getDrumPatternSet(int patternIndex) const;
  DrumPatternSet& editDrumPatternSet(int patternIndex);

  void setCurrentDrumPatternIndex(int idx);
  void setCurrentSynthPatternIndex(int synthIdx, int idx);
  int getCurrentDrumPatternIndex() const;
  int getCurrentSynthPatternIndex(int synthIdx) const;

  void setCurrentBankIndex(int instrumentId, int bankIdx);
  int getCurrentBankIndex(int instrumentId) const;

  void setDrumStep(int voiceIdx, int step, bool hit, bool accent);
  void setSynthStep(int synthIdx, int step, int note, bool slide, bool accent);

  std::string dumpCurrentScene() const;
  bool loadScene(const std::string& json, bool restoreResidentPage = false,
                 const std::function<bool()>& acknowledge = {},
                 const SceneSynthPreparation& prepare = {});

  void setDrumMute(int voiceIdx, bool mute);
  bool getDrumMute(int voiceIdx) const;
  void setSynthMute(int synthIdx, bool mute);
  bool getSynthMute(int synthIdx) const;
  void setSynthDistortionEnabled(int synthIdx, bool enabled);
  bool getSynthDistortionEnabled(int synthIdx) const;
  void setSynthDelayEnabled(int synthIdx, bool enabled);
  bool getSynthDelayEnabled(int synthIdx) const;
  void setSynthParameters(int synthIdx, const SynthParameters& params);
  const SynthParameters& getSynthParameters(int synthIdx) const;
  void setLegacySynthParametersPresent(int synthIdx, bool present);
  bool legacySynthParametersPresent(int synthIdx) const;
  void setSynthPatch(int synthIdx, const PersistedSynthPatch& patch);
  const PersistedSynthPatch& getSynthPatch(int synthIdx) const;
  void clearVersionedSynthState();
  bool hasVersionedSynthState() const { return hasVersionedSynthState_; }
  void setDrumEngineName(const std::string& name);
  const std::string& getDrumEngineName() const;
  void setSynthEngineName(int synthIdx, const std::string& name);
  const std::string& getSynthEngineName(int synthIdx) const;
  void setMode(GrooveboxMode mode);
  GrooveboxMode getMode() const;
  void setGrooveFlavor(int flavor);
  int getGrooveFlavor() const;
  // PROJECT -> MIDI OUT. Unknown values become USB+DIN. Stores the value in the
  // scene and hands it to the MIDI dispatcher (no-op off target).
  void setMidiOutDestination(int storedValue);
  uint8_t midiOutDestination() const;
  void setBpm(float bpm);
  float getBpm() const;

  const Song& song() const;
  Song& editSong();
  void setSongPattern(int position, SongTrack track, int patternIndex);
  void clearSongPattern(int position, SongTrack track);
  int songPattern(int position, SongTrack track) const;
  int songPatternAtSlot(int slot, int position, SongTrack track) const;
  bool songCellStepsOverrideAtSlot(int slot, int position, int voice) const;
  int songLengthAtSlot(int slot) const;
  void setSongLength(int length);
  int songLength() const;
  void setSongPosition(int position);
  int getSongPosition() const;
  void setSongMode(bool enabled);
  bool songMode() const;
  void setLoopMode(bool enabled);
  bool loopMode() const;
  void setLoopRange(int startRow, int endRow);
  int loopStartRow() const;
  int loopEndRow() const;
  
  void setSongReverse(bool reverse);
  bool isSongReverse() const;
  bool isSongReverseAtSlot(int slot) const;
  void mergeSongs();
  void alternateSongs();
  
  // Song row manipulation
  void insertSongRow(int position);
  void deleteSongRow(int position);
  
  int activeSongSlot() const;
  void setActiveSongSlot(int slot);

  void setTrackVolume(int voiceIdx, float volume);
  float getTrackVolume(int voiceIdx) const;

  template <typename TWriter>
  bool writeSceneJson(TWriter&& writer) const;
  template <typename TReader>
  bool loadSceneJson(TReader&& reader);
  template <typename TReader>
  bool loadSceneEvented(TReader&& reader, bool restoreResidentPage = false,
                        const std::function<bool()>& acknowledge = {},
                 const SceneSynthPreparation& prepare = {});

  // static constexpr size_t sceneJsonCapacity();

private:
  int clampPatternIndex(int idx) const;
  int clampBankIndex(int idx) const;
  int clampSynthIndex(int idx) const;
  int clampSongPosition(int position) const;
  int clampSongLength(int length) const;
  int songTrackToIndex(SongTrack track) const;
  void trimSongLength();
  void clampLoopRange();
  void clearSongData(Song& song) const;
  bool buildSceneDocument(ArduinoJson::JsonDocument& doc) const;
  bool applySceneDocument(const ArduinoJson::JsonDocument& doc);
  bool loadSceneEventedWithReader(JsonVisitor::NextChar nextChar,
      bool restoreResidentPage, const std::function<bool()>& acknowledge,
      const SceneSynthPreparation& prepare);

  explicit SceneManager(Scene& scene) : scene_(&scene) {}
  void resetBlankSceneState();
  static void markSceneReplaced();

  Scene* scene_;
  int drumPatternIndex_ = 0;
  int synthPatternIndex_[2] = {0, 0};
  int drumBankIndex_ = 0;
  int synthBankIndex_[2] = {0, 0};
  bool drumMute_[DrumPatternSet::kVoices] = {false, false, false, false, false, false, false, false};
  bool synthMute_[2] = {false, false};
  bool synthDistortion_[2] = {false, false};
  bool synthDelay_[2] = {false, false};
  SynthParameters synthParameters_[2];
  bool legacySynthParametersPresent_[2] = {false, false};
  bool hasVersionedSynthState_ = false;
  PersistedSynthPatch synthPatch_[2];
  float bpm_ = 100.0f;
  bool songMode_ = false;
  int songPosition_ = 0;
  bool loopMode_ = false;
  int loopStartRow_ = 0;
  int loopEndRow_ = 0;
  std::string drumEngineName_ = "808";
  std::string synthEngineNames_[2] = {"TB303", "TB303"};
  GrooveboxMode mode_ = GrooveboxMode::Minimal;
  int grooveFlavor_ = 0;
  int currentPageIndex_ = 0;
};

// inline constexpr size_t SceneManager::sceneJsonCapacity() {
//   constexpr size_t drumPatternJsonSize = JSON_OBJECT_SIZE(2) + 2 * JSON_ARRAY_SIZE(DrumPattern::kSteps);
//   constexpr size_t drumPatternSetJsonSize = JSON_ARRAY_SIZE(DrumPatternSet::kVoices) +
//                                             DrumPatternSet::kVoices * drumPatternJsonSize;
//   constexpr size_t drumBankJsonSize = JSON_ARRAY_SIZE(Bank<DrumPatternSet>::kPatterns) +
//                                       Bank<DrumPatternSet>::kPatterns * drumPatternSetJsonSize;

//   constexpr size_t synthStepJsonSize = JSON_OBJECT_SIZE(3);
//   constexpr size_t synthPatternJsonSize = JSON_ARRAY_SIZE(SynthPattern::kSteps) +
//                                           SynthPattern::kSteps * synthStepJsonSize;
//   constexpr size_t synthBankJsonSize = JSON_ARRAY_SIZE(Bank<SynthPattern>::kPatterns) +
//                                        Bank<SynthPattern>::kPatterns * synthPatternJsonSize;

//   constexpr size_t stateJsonSize = JSON_OBJECT_SIZE(4) + JSON_ARRAY_SIZE(2) + JSON_ARRAY_SIZE(2);

//   return JSON_OBJECT_SIZE(4) + drumBankJsonSize + synthBankJsonSize * 2 + stateJsonSize + 64; // small headroom
// }

template <typename TWriter>
bool SceneManager::writeSceneJson(TWriter&& writer) const {
  const auto& map = scene_->songExportMap;
  if (map.assigned && !GroovePuterMidi::validSongExportMap(map)) return false;
  using WriterType = typename std::remove_reference<TWriter>::type;
  WriterType& out = writer;

  auto writeChunk = [&](const char* data, size_t len) -> bool {
    return scene_json_detail::writeChunk(out, data, len);
  };
  auto writeLiteral = [&](const char* literal) -> bool {
    return writeChunk(literal, std::strlen(literal));
  };
  auto writeChar = [&](char c) -> bool {
    return writeChunk(&c, 1);
  };
  auto writeBool = [&](bool value) -> bool {
    return writeLiteral(value ? "true" : "false");
  };
  auto writeInt = [&](int value) -> bool {
    char buffer[16];
    int written = std::snprintf(buffer, sizeof(buffer), "%d", value);
    if (written < 0 || written >= static_cast<int>(sizeof(buffer))) return false;
    return writeChunk(buffer, static_cast<size_t>(written));
  };
  auto writeUint32 = [&](uint32_t value) -> bool {
    char buffer[16];
    int written = std::snprintf(buffer, sizeof(buffer), "%u",
                                static_cast<unsigned>(value));
    if (written < 0 || written >= static_cast<int>(sizeof(buffer))) return false;
    return writeChunk(buffer, static_cast<size_t>(written));
  };
  auto writeFloat = [&](float value, bool exact = false) -> bool {
    char buffer[24];
    int written = std::snprintf(buffer, sizeof(buffer), exact ? "%.9g" : "%.6g", static_cast<double>(value));
    if (written < 0 || written >= static_cast<int>(sizeof(buffer))) return false;
    return writeChunk(buffer, static_cast<size_t>(written));
  };
  auto writeBoolArray = [&](const bool* values, int count) -> bool {
    for (int i = 0; i < count; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeBool(values[i])) return false;
    }
    return true;
  };
  auto writeString = [&](const std::string& value) -> bool {
    if (!writeChar('"')) return false;
    for (char ch : value) {
      const unsigned char byte = static_cast<unsigned char>(ch);
      switch (ch) {
        case '"': if (!writeLiteral("\\\"")) return false; break;
        case '\\': if (!writeLiteral("\\\\")) return false; break;
        case '\b': if (!writeLiteral("\\b")) return false; break;
        case '\f': if (!writeLiteral("\\f")) return false; break;
        case '\n': if (!writeLiteral("\\n")) return false; break;
        case '\r': if (!writeLiteral("\\r")) return false; break;
        case '\t': if (!writeLiteral("\\t")) return false; break;
        default:
          if (byte < 0x20) {
            char escaped[7];
            int written = std::snprintf(
                escaped, sizeof(escaped), "\\u%04x", byte);
            if (written != 6 || !writeChunk(escaped, 6)) return false;
          } else if (!writeChar(ch)) {
            return false;
          }
          break;
      }
    }
    return writeChar('"');
  };
  auto writeDrumPattern = [&](const DrumPattern& pattern) -> bool {
    if (!writeLiteral("{\"hit\":[")) return false;
    for (int i = 0; i < DrumPattern::kSteps; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeBool(pattern.steps[i].hit)) return false;
    }
    if (!writeLiteral("],\"accent\":[")) return false;
    for (int i = 0; i < DrumPattern::kSteps; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeBool(pattern.steps[i].accent)) return false;
    }
    // New FX arrays (only write if needed to save space? strict JSON usually requires consistency, but we can make them optional in parser)
    // For now, let's write them to be safe
    if (!writeLiteral("],\"vel\":[")) return false;
    for (int i = 0; i < DrumPattern::kSteps; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeInt(pattern.steps[i].velocity)) return false;
    }
    if (!writeLiteral("],\"tim\":[")) return false;
    for (int i = 0; i < DrumPattern::kSteps; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeInt(pattern.steps[i].timing)) return false;
    }
    if (!writeLiteral("],\"fx\":[")) return false;
    for (int i = 0; i < DrumPattern::kSteps; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeInt(pattern.steps[i].fx)) return false;
    }
    if (!writeLiteral("],\"fxp\":[")) return false;
    for (int i = 0; i < DrumPattern::kSteps; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeInt(pattern.steps[i].fxParam)) return false;
    }
    if (!writeLiteral("],\"prb\":[")) return false;
    for (int i = 0; i < DrumPattern::kSteps; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeInt(pattern.steps[i].probability)) return false;
    }
    return writeLiteral("]}");
  };
  auto writeAutomationLane = [&](const AutomationLane& lane) -> bool {
    if (!writeLiteral("{\"t\":")) return false;
    if (!writeInt(lane.targetParam)) return false;
    if (!writeLiteral(",\"n\":[")) return false;
    int nodeCount = lane.nodeCount;
    if (nodeCount < 0) nodeCount = 0;
    if (nodeCount > AutomationLane::kMaxNodes) nodeCount = AutomationLane::kMaxNodes;
    for (int i = 0; i < nodeCount; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeLiteral("{\"s\":")) return false;
      if (!writeInt(lane.nodes[i].step)) return false;
      if (!writeLiteral(",\"v\":")) return false;
      if (!writeFloat(lane.nodes[i].value)) return false;
      if (!writeLiteral(",\"c\":")) return false;
      if (!writeInt(lane.nodes[i].curveType)) return false;
      if (!writeChar('}')) return false;
    }
    return writeLiteral("]}");
  };
  auto writeDrumBank = [&](const Bank<DrumPatternSet>& bank) -> bool {
    if (!writeChar('[')) return false;
    for (int p = 0; p < Bank<DrumPatternSet>::kPatterns; ++p) {
      if (p > 0 && !writeChar(',')) return false;
      const DrumPatternSet& patternSet = bank.patterns[p];
      if (!writeLiteral("{\"v\":[")) return false;
      for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
        if (v > 0 && !writeChar(',')) return false;
        if (!writeDrumPattern(patternSet.voices[v])) return false;
      }
      if (!writeChar(']')) return false;

      const auto rimChoice = patternSet.rimChoiceMask();
      const auto cymbal = patternSet.cymbalMask();
      if (rimChoice && (!writeLiteral(",\"rimPref\":") || !writeInt(rimChoice))) return false;
      if (cymbal && (!writeLiteral(",\"cym\":") || !writeInt(cymbal))) return false;

      bool hasLanes = false;
      for (int l = 0; l < DrumPatternSet::kMaxLanes; ++l) {
        const AutomationLane& lane = patternSet.lanes[l];
        if (lane.targetParam != DRUM_AUTOMATION_NONE && lane.nodeCount > 0) {
          hasLanes = true;
          break;
        }
      }
      if (hasLanes) {
        if (!writeLiteral(",\"lanes\":[")) return false;
        for (int l = 0; l < DrumPatternSet::kMaxLanes; ++l) {
          if (l > 0 && !writeChar(',')) return false;
          if (!writeAutomationLane(patternSet.lanes[l])) return false;
        }
        if (!writeChar(']')) return false;
      }

      const PatternGroove& groove = patternSet.groove;
      if (groove.swing >= 0.0f || groove.humanize >= 0.0f) {
        if (!writeLiteral(",\"grv\":{")) return false;
        if (!writeLiteral("\"sw\":")) return false;
        if (!writeFloat(groove.swing)) return false;
        if (!writeLiteral(",\"hz\":")) return false;
        if (!writeFloat(groove.humanize)) return false;
        if (!writeChar('}')) return false;
      }

      if (!writeChar('}')) return false;
    }
    return writeChar(']');
  };
  auto writeDrumBanks = [&](const Bank<DrumPatternSet>* banks) -> bool {
    if (!writeChar('[')) return false;
    for (int b = 0; b < kBankCount; ++b) {
      if (b > 0 && !writeChar(',')) return false;
      if (!writeDrumBank(banks[b])) return false;
    }
    return writeChar(']');
  };
  auto writeSynthPattern = [&](const SynthPattern& pattern) -> bool {
    if (!writeChar('[')) return false;
    for (int i = 0; i < SynthPattern::kSteps; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeLiteral("{\"note\":")) return false;
      if (!writeInt(pattern.steps[i].note)) return false;
      if (!writeLiteral(",\"slide\":")) return false;
      if (!writeBool(pattern.steps[i].slide)) return false;
      if (!writeLiteral(",\"accent\":")) return false;
      if (!writeBool(pattern.steps[i].accent)) return false;
      if (!writeLiteral(",\"ghost\":")) return false;
      if (!writeBool(pattern.steps[i].ghost)) return false;
      if (!writeLiteral(",\"vel\":")) return false;
      if (!writeInt(pattern.steps[i].velocity)) return false;
      if (!writeLiteral(",\"tim\":")) return false;
      if (!writeInt(pattern.steps[i].timing)) return false;
      if (!writeLiteral(",\"fx\":")) return false;
      if (!writeInt(pattern.steps[i].fx)) return false;
      if (!writeLiteral(",\"fxp\":")) return false;
      if (!writeInt(pattern.steps[i].fxParam)) return false;
      if (!writeLiteral(",\"prb\":")) return false;
      if (!writeInt(pattern.steps[i].probability)) return false;
      if (!writeChar('}')) return false;
    }
    return writeChar(']');
  };
  auto writeSynthBank = [&](const Bank<SynthPattern>& bank) -> bool {
    if (!writeChar('[')) return false;
    for (int p = 0; p < Bank<SynthPattern>::kPatterns; ++p) {
      if (p > 0 && !writeChar(',')) return false;
      if (!writeSynthPattern(bank.patterns[p])) return false;
    }
    return writeChar(']');
  };
  auto writeSynthBanks = [&](const Bank<SynthPattern>* banks) -> bool {
    if (!writeChar('[')) return false;
    for (int b = 0; b < kBankCount; ++b) {
      if (b > 0 && !writeChar(',')) return false;
      if (!writeSynthBank(banks[b])) return false;
    }
    return writeChar(']');
  };

  if (!writeChar('{')) return false;
  if (!writeLiteral("\"drumBanks\":")) return false;
  if (!writeDrumBanks(scene_->drumBanks)) return false;

  if (!writeLiteral(",\"synthABanks\":")) return false;
  if (!writeSynthBanks(scene_->synthABanks)) return false;

  if (!writeLiteral(",\"synthBBanks\":")) return false;
  if (!writeSynthBanks(scene_->synthBBanks)) return false;

  bool dxStarted = false;
  if (!scene_json_detail::emitDx(scene_->dx, [&](int value) {
        if (dxStarted ? !writeChar(',') : !writeLiteral(",\"dx1\":[")) return false;
        dxStarted = true;
        return writeInt(value);
      })) return false;
  if (dxStarted && !writeChar(']')) return false;
  if (scene_->dxKnobs != Scene::kDefaultDxKnobs) {
    if (!writeLiteral(",\"dxk1\":[")) return false;
    for (size_t i = 0; i < scene_->dxKnobs.size(); ++i) {
      if ((i && !writeChar(',')) || !writeFloat(scene_->dxKnobs[i], true)) return false;
    }
    if (!writeChar(']')) return false;
  }
  bool hasMelody = false;
  for (int slot = 0; slot < 16; ++slot) {
    if (!scene_->dxMelodies.slots[slot]) continue;
    std::string encoded;
    if (!scene_json_detail::encodeDxMelody(scene_->dxMelodies, slot, encoded) ||
        !(hasMelody ? writeChar(',') : writeLiteral(",\"dxm1\":[")) ||
        !writeString(encoded.c_str())) return false;
    hasMelody = true;
  }
  if (hasMelody && !writeChar(']')) return false;
  if (map.assigned && (!writeLiteral(",\"smf1\":\"") ||
      !writeLiteral(scene_json_detail::encodeSongExportMap(map).data()) ||
      !writeChar('"'))) return false;

  auto writeSong = [&](const Song& s) -> bool {
    if (!writeChar('{')) return false;
    int songLen = s.length;
    if (songLen < 1) songLen = 1;
    if (songLen > Song::kMaxPositions) songLen = Song::kMaxPositions;
    
    if (!writeLiteral("\"length\":")) return false;
    if (!writeInt(songLen)) return false;
    if (!writeLiteral(",\"positions\":[")) return false;
    for (int i = 0; i < songLen; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeChar('{')) return false;
      if (!writeLiteral("\"a\":")) return false;
      if (!writeInt(s.positions[i].patterns[0])) return false;
      if (!writeLiteral(",\"b\":")) return false;
      if (!writeInt(s.positions[i].patterns[1])) return false;
      if (!writeLiteral(",\"drums\":")) return false;
      if (!writeInt(s.positions[i].patterns[2])) return false;
      if (!writeLiteral(",\"voice\":")) return false;
      if (!writeInt(s.positions[i].patterns[3])) return false;
      if (s.positions[i].dx && (s.positions[i].dx > 16 ||
          !writeLiteral(",\"dx\":") || !writeInt(s.positions[i].dx))) return false;
      // Per-cell STEPS override: written only when set (older files lack them).
      if (s.stepsOverrideAt(0, i) && !writeLiteral(",\"as\":1")) return false;
      if (s.stepsOverrideAt(1, i) && !writeLiteral(",\"bs\":1")) return false;
      if (!writeChar('}')) return false;
    }
    if (!writeChar(']')) return false;
    // Add reverse flag
    if (!writeLiteral(",\"reverse\":")) return false;
    if (!writeBool(s.reverse)) return false;
    
    return writeChar('}');
  };

  if (!writeLiteral(",\"songs\":[")) return false;
  if (!writeSong(scene_->songs[0])) return false;
  if (!writeChar(',')) return false;
  if (!writeSong(scene_->songs[1])) return false;
  if (!writeChar(']')) return false;

  if (!writeLiteral(",\"state\":{")) return false;
  if (!writeLiteral("\"drumPatternIndex\":")) return false;
  if (!writeInt(drumPatternIndex_)) return false;
  if (!writeLiteral(",\"bpm\":")) return false;
  if (!writeFloat(bpm_)) return false;
  if (!writeLiteral(",\"songMode\":")) return false;
  if (!writeBool(songMode_)) return false;
  if (!writeLiteral(",\"songPosition\":")) return false;
  if (!writeInt(clampSongPosition(songPosition_))) return false;
  if (!writeLiteral(",\"activeSongSlot\":")) return false;
  if (!writeInt(scene_->activeSongSlot)) return false;
  if (!writeLiteral(",\"midiOutDest\":")) return false;
  if (!writeInt(scene_->midiOutDest)) return false;
  {
    const auto fx=scene_->liveFx.encode();
    if(!fx.empty() && (!writeLiteral(",\"fxBank1\":") || !writeString(fx)))return false;
  }
  if (!scene_->knobMotion.empty() && (!writeLiteral(",\"knobMotion\":") ||
      !writeString(scene_->knobMotion))) return false;
  if (scene_->learnBank && (!writeLiteral(",\"learnBank\":") || !writeInt(scene_->learnBank))) return false;
  if (!scene_->soundBank.empty()) {
    if (!writeLiteral(",\"soundBank\":") || !writeString(scene_->soundBank)) return false;
  }
  if (scene_->liveView.encode() != SongLive::View{}.encode()) {
    if (!writeLiteral(",\"liveView\":") || !writeInt(scene_->liveView.encode())) return false;
  }
  if (scene_->learnProfile <= 1) {
    if (!writeLiteral(",\"learnProfile\":") || !writeInt(scene_->learnProfile)) return false;
  }
  if (scene_->tbGlide[0].encode() != LiveGlide{}.encode() ||
      scene_->tbGlide[1].encode() != LiveGlide{}.encode()) {
    if (!writeLiteral(",\"tbGlide\":") || !writeInt(LiveGlide::pack(scene_->tbGlide))) return false;
  }
  static const char* const kSongMarkKeys[4] = {
      ",\"songMark0\":", ",\"songMark1\":", ",\"songMark2\":", ",\"songMark3\":"};
  for (int i = 0; i < 4; ++i) {
    if (!writeLiteral(kSongMarkKeys[i])) return false;
    if (!writeInt(scene_->songMarks[i])) return false;
  }
  if (!writeLiteral(",\"loopMode\":")) return false;
  if (!writeBool(loopMode_)) return false;
  if (!writeLiteral(",\"loopStart\":")) return false;
  if (!writeInt(loopStartRow_)) return false;
  if (!writeLiteral(",\"loopEnd\":")) return false;
  if (!writeInt(loopEndRow_)) return false;
  if (!writeLiteral(",\"synthPatternIndex\":[")) return false;
  if (!writeInt(synthPatternIndex_[0])) return false;
  if (!writeChar(',')) return false;
  if (!writeInt(synthPatternIndex_[1])) return false;
  if (!writeChar(']')) return false;
  if (!writeLiteral(",\"drumBankIndex\":")) return false;
  if (!writeInt(drumBankIndex_)) return false;
  if (!writeLiteral(",\"drumEngine\":")) return false;
  if (!writeString(drumEngineName_)) return false;
  if (!writeLiteral(",\"synthState\":{\"version\":")) return false;
  if (!writeInt(kSynthStateSchemaVersion)) return false;
  if (!writeLiteral(",\"aType\":")) return false;
  if (!writeString(synthPatch_[0].engineName)) return false;
  if (!writeLiteral(",\"aCount\":")) return false;
  if (!writeInt(synthPatch_[0].paramCount)) return false;
  if (!writeLiteral(",\"a\":[")) return false;
  for (int i = 0; i < PersistedSynthPatch::kMaxParams; ++i) {
    if (i > 0 && !writeChar(',')) return false;
    if (!writeFloat(synthPatch_[0].params[i])) return false;
  }
  if (!writeLiteral("],\"bType\":")) return false;
  if (!writeString(synthPatch_[1].engineName)) return false;
  if (!writeLiteral(",\"bCount\":")) return false;
  if (!writeInt(synthPatch_[1].paramCount)) return false;
  if (!writeLiteral(",\"b\":[")) return false;
  for (int i = 0; i < PersistedSynthPatch::kMaxParams; ++i) {
    if (i > 0 && !writeChar(',')) return false;
    if (!writeFloat(synthPatch_[1].params[i])) return false;
  }
  if (!writeLiteral("]}")) return false;
  if (!writeLiteral(",\"synthBankIndex\":[")) return false;
  if (!writeInt(synthBankIndex_[0])) return false;
  if (!writeChar(',')) return false;
  if (!writeInt(synthBankIndex_[1])) return false;
  if (!writeChar(']')) return false;
  if (!writeLiteral(",\"mute\":{")) return false;
  if (!writeLiteral("\"drums\":[")) return false;
  if (!writeBoolArray(drumMute_, DrumPatternSet::kVoices)) return false;
  if (!writeLiteral("],\"synth\":[")) return false;
  if (!writeBoolArray(synthMute_, 2)) return false;
  if (!writeChar(']')) return false;
  if (!writeChar('}')) return false;
  if (!writeLiteral(",\"synthDistortion\":[")) return false;
  if (!writeBool(synthDistortion_[0])) return false;
  if (!writeChar(',')) return false;
  if (!writeBool(synthDistortion_[1])) return false;
  if (!writeChar(']')) return false;
  if (!writeLiteral(",\"synthDelay\":[")) return false;
  if (!writeBool(synthDelay_[0])) return false;
  if (!writeChar(',')) return false;
  if (!writeBool(synthDelay_[1])) return false;
  if (!writeChar(']')) return false;
  if (!writeLiteral(",\"masterVolume\":")) return false;
  if (!writeFloat(scene_->masterVolume)) return false;

  if (!writeLiteral(",\"feel\":{\"grid\":")) return false;
  if (!writeInt(scene_->feel.gridSteps)) return false;
  if (!writeLiteral(",\"tb\":")) return false;
  if (!writeInt(scene_->feel.timebase)) return false;
  if (!writeLiteral(",\"bars\":")) return false;
  if (!writeInt(scene_->feel.patternBars)) return false;
  if (!writeLiteral(",\"swing\":")) return false;
  if (!writeInt(scene_->feel.swingPct)) return false;
  if (!writeLiteral(",\"mask\":")) return false;
  if (!writeInt(scene_->feel.swingMask)) return false;
  if (!writeLiteral(",\"profile\":")) return false;
  if (!writeInt(scene_->feel.timingProfile)) return false;
  if (!writeLiteral(",\"lofi\":")) return false;
  if (!writeBool(scene_->feel.lofiEnabled)) return false;
  if (!writeLiteral(",\"lofiAmt\":")) return false;
  if (!writeInt(scene_->feel.lofiAmount)) return false;
  if (!writeLiteral(",\"drive\":")) return false;
  if (!writeBool(scene_->feel.driveEnabled)) return false;
  if (!writeLiteral(",\"driveAmt\":")) return false;
  if (!writeInt(scene_->feel.driveAmount)) return false;
  if (!writeLiteral(",\"tape\":")) return false;
  if (!writeBool(scene_->feel.tapeEnabled)) return false;
  if (!writeChar('}')) return false;

  if (!writeLiteral(",\"genre\":{\"gen\":")) return false;
  if (!writeInt(scene_->genre.generativeMode)) return false;
  if (!writeLiteral(",\"rcp\":")) return false;
  if (!writeInt(scene_->genre.recipe)) return false;
  if (!writeLiteral(",\"mto\":")) return false;
  if (!writeInt(scene_->genre.morphTarget)) return false;
  if (!writeLiteral(",\"mam\":")) return false;
  if (!writeInt(scene_->genre.morphAmount)) return false;
  if (!writeLiteral(",\"regen\":")) return false;
  if (!writeBool(scene_->genre.regenerateOnApply)) return false;
  if (!writeLiteral(",\"tempo\":")) return false;
  if (!writeBool(scene_->genre.applyTempoOnApply)) return false;
  if (!writeLiteral(",\"rsm\":")) return false;
  if (!writeInt(scene_->genre.rhythmSelectionMode)) return false;
  if (!writeLiteral(",\"rid\":")) return false;
  if (!writeInt(scene_->genre.rhythmArchetypeId)) return false;
  if (!writeLiteral(",\"hsm\":")) return false;
  if (!writeInt(scene_->genre.harmonicStrategy)) return false;
  if (scene_->genre.harmonicAuto &&
      !writeLiteral(",\"hma\":true")) return false;
  if (!writeChar('}')) return false;

  if (!writeLiteral(",\"generatorParams\":{\"minNotes\":")) return false;
  if (!writeInt(scene_->generatorParams.minNotes)) return false;
  if (!writeLiteral(",\"maxNotes\":")) return false;
  if (!writeInt(scene_->generatorParams.maxNotes)) return false;
  if (!writeLiteral(",\"minOctave\":")) return false;
  if (!writeInt(scene_->generatorParams.minOctave)) return false;
  if (!writeLiteral(",\"maxOctave\":")) return false;
  if (!writeInt(scene_->generatorParams.maxOctave)) return false;
  if (!writeLiteral(",\"swingAmount\":")) return false;
  if (!writeFloat(scene_->generatorParams.swingAmount)) return false;
  if (!writeLiteral(",\"velocityRange\":")) return false;
  if (!writeFloat(scene_->generatorParams.velocityRange)) return false;
  if (!writeLiteral(",\"ghostNoteProbability\":")) return false;
  if (!writeFloat(scene_->generatorParams.ghostNoteProbability)) return false;
  if (!writeLiteral(",\"microTimingAmount\":")) return false;
  if (!writeFloat(scene_->generatorParams.microTimingAmount)) return false;
  if (!writeLiteral(",\"preferDownbeats\":")) return false;
  if (!writeBool(scene_->generatorParams.preferDownbeats)) return false;
  if (!writeLiteral(",\"scaleQuantize\":")) return false;
  if (!writeBool(scene_->generatorParams.scaleQuantize)) return false;
  if (!writeLiteral(",\"scaleRoot\":")) return false;
  if (!writeInt(scene_->generatorParams.scaleRoot)) return false;
  if (!writeLiteral(",\"scale\":")) return false;
  if (!writeInt(static_cast<int>(scene_->generatorParams.scale))) return false;
  if (!writeChar('}')) return false;

  if (!writeLiteral(",\"trackVolumes\":[")) return false;
  for (int i = 0; i < (int)VoiceId::Count; ++i) {
    if (i > 0 && !writeChar(',')) return false;
    if (!writeFloat(scene_->trackVolumes[i])) return false;
  }
  if (!writeChar(']')) return false;

  if (!writeLiteral(",\"samplerPads\":[")) return false;
  for (int i = 0; i < 16; ++i) {
    if (i > 0 && !writeChar(',')) return false;
    const auto& p = scene_->samplerPads[i];
    if (!writeLiteral("{\"id\":")) return false;
    // A runtime SampleId uses all 32 bits. Signed output makes high IDs
    // negative, which the sampler stable-ref filter correctly rejects.
    if (!writeUint32(p.sampleId)) return false;
    if (!writeLiteral(",\"vol\":")) return false;
    if (!writeFloat(p.volume)) return false;
    if (!writeLiteral(",\"pch\":")) return false;
    if (!writeFloat(p.pitch)) return false;
    if (!writeLiteral(",\"str\":")) return false;
    if (!writeInt(p.startFrame)) return false;
    if (!writeLiteral(",\"end\":")) return false;
    if (!writeInt(p.endFrame)) return false;
    if (!writeLiteral(",\"chk\":")) return false;
    if (!writeInt(p.chokeGroup)) return false;
    if (!writeLiteral(",\"rev\":")) return false;
    if (!writeBool(p.reverse)) return false;
    if (!writeLiteral(",\"lop\":")) return false;
    if (!writeBool(p.loop)) return false;
    if (!writeChar('}')) return false;
  }
  if (!writeChar(']')) return false;
  if (!writeLiteral(",\"samplerEnabled\":")) return false;
  if (!writeBool(scene_->samplerEnabled)) return false;
  // Serial.print(".");

  if (!writeLiteral(",\"tape\":{\"mode\":")) return false;
  if (!writeInt(static_cast<int>(scene_->tape.mode))) return false;
  if (!writeLiteral(",\"preset\":")) return false;
  if (!writeInt(static_cast<int>(scene_->tape.preset))) return false;
  if (!writeLiteral(",\"speed\":")) return false;
  if (!writeInt(scene_->tape.speed)) return false;
  if (!writeLiteral(",\"fxEnabled\":")) return false;
  if (!writeBool(scene_->tape.fxEnabled)) return false;
  if (!writeLiteral(",\"wow\":")) return false;
  if (!writeInt(scene_->tape.macro.wow)) return false;
  if (!writeLiteral(",\"age\":")) return false;
  if (!writeInt(scene_->tape.macro.age)) return false;
  if (!writeLiteral(",\"sat\":")) return false;
  if (!writeInt(scene_->tape.macro.sat)) return false;
  if (!writeLiteral(",\"tone\":")) return false;
  if (!writeInt(scene_->tape.macro.tone)) return false;
  if (!writeLiteral(",\"crush\":")) return false;
  if (!writeInt(scene_->tape.macro.crush)) return false;
  if (!writeLiteral(",\"vol\":")) return false;
  if (!writeFloat(scene_->tape.looperVolume)) return false;
  if (!writeLiteral(",\"space\":")) return false;
  if (!writeInt(scene_->tape.space)) return false;
  if (!writeLiteral(",\"movement\":")) return false;
  if (!writeInt(scene_->tape.movement)) return false;
  if (!writeLiteral(",\"groove\":")) return false;
  if (!writeInt(scene_->tape.groove)) return false;
  if (!writeLiteral("},\"led\":{\"mode\":")) return false;
  if (!writeInt(static_cast<int>(scene_->led.mode))) return false;
  if (!writeLiteral(",\"src\":")) return false;
  if (!writeInt(static_cast<int>(scene_->led.source))) return false;
  if (!writeLiteral(",\"clr\":[")) return false;
  if (!writeInt(scene_->led.color.r)) return false;
  if (!writeChar(',')) return false;
  if (!writeInt(scene_->led.color.g)) return false;
  if (!writeChar(',')) return false;
  if (!writeInt(scene_->led.color.b)) return false;
  if (!writeLiteral("],\"bri\":")) return false;
  if (!writeInt(scene_->led.brightness)) return false;
  if (!writeLiteral(",\"fls\":")) return false;
  if (!writeInt(scene_->led.flashMs)) return false;
  if (!writeChar('}')) return false;  // Close led object
  // Serial.print(".");
  
  if (!writeLiteral(",\"vocal\":{\"pch\":")) return false;
  if (!writeFloat(scene_->vocal.pitch)) return false;
  if (!writeLiteral(",\"spd\":")) return false;
  if (!writeFloat(scene_->vocal.speed)) return false;
  if (!writeLiteral(",\"rob\":")) return false;
  if (!writeFloat(scene_->vocal.robotness)) return false;
  if (!writeLiteral(",\"vol\":")) return false;
  if (!writeFloat(scene_->vocal.volume)) return false;
  if (!writeChar('}')) return false;  // Close vocal object
  
  if (!writeLiteral(",\"mode\":")) return false;
  if (!writeInt(static_cast<int>(this->mode_))) return false;
  if (!writeLiteral(",\"flv\":")) return false;
  if (!writeInt(grooveFlavor_)) return false;

  if (!writeLiteral(",\"drumFX\":{\"comp\":")) return false;
  if (!writeFloat(scene_->drumFX.compression)) return false;
  if (!writeLiteral(",\"tAtt\":")) return false;
  if (!writeFloat(scene_->drumFX.transientAttack)) return false;
  if (!writeLiteral(",\"tSus\":")) return false;
  if (!writeFloat(scene_->drumFX.transientSustain)) return false;
  if (!writeLiteral(",\"rMix\":")) return false;
  if (!writeFloat(scene_->drumFX.reverbMix)) return false;
  if (!writeLiteral(",\"rDec\":")) return false;
  if (!writeFloat(scene_->drumFX.reverbDecay)) return false;
  if (!writeChar('}')) return false;

  if (!writeLiteral(",\"phraseCore\":[")) return false;
  for (int i = 0; i < PhraseCore::kPersistValueCount; ++i) {
    if (i > 0 && !writeChar(',')) return false;
    if (!writeInt(PhraseCore::persistentValueAt(scene_->phraseBank, i))) return false;
  }
  if (!writeChar(']')) return false;

  // M1: which representation each resident synth slot holds. A scene written
  // before this existed simply lacks the key and decodes as all Pattern.
  if (!writeLiteral(",\"matKind\":\"")) return false;
  {
    std::string kinds;
    GroovePuterMaterial::encodeKinds(*scene_, kinds);
    if (!writeLiteral(kinds.c_str())) return false;
  }
  if (!writeLiteral("\"")) return false;

  if (!writeLiteral(",\"customPhrases\":[")) return false;
  for (int i = 0; i < Scene::kMaxCustomPhrases; ++i) {
      if (i > 0 && !writeChar(',')) return false;
      if (!writeString(scene_->customPhrases[i])) return false;
  }
  if (!writeChar(']')) return false;
  
  bool finalOk = writeLiteral("}}");  // Close state and root
  // if (finalOk) Serial.println(" Done.");
  // else Serial.println(" FAILED at final literal.");
  return finalOk;
}

template <typename TReader>
bool SceneManager::loadSceneJson(TReader&& reader) {
  ArduinoJson::JsonDocument doc;
  auto error = ArduinoJson::deserializeJson(doc, std::forward<TReader>(reader));
  if (error) return false;
  return applySceneDocument(doc);
}

template <typename TReader>
bool SceneManager::loadSceneEvented(TReader&& reader, bool restoreResidentPage,
                                    const std::function<bool()>& acknowledge,
                                    const SceneSynthPreparation& prepare) {
  JsonVisitor::NextChar nextChar = [&reader]() -> int { 
    return reader.read();
  };
  return loadSceneEventedWithReader(nextChar, restoreResidentPage, acknowledge, prepare);
}
#endif // SCENES_H
