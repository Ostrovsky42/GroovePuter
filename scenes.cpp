#include "ArduinoJson-v7.4.2.h"
#include "scenes.h"
#include "src/debug_log.h"
#include "src/audio/pattern_paging.h"
#include "src/audio/pattern_placement.h"
#include "src/storage/data_root.h"
#include "src/phrase/phrase_core.h"
#include "src/state/generated_phrase_product_state.h"
#include "src/state/melody_promotion.h"
#include "src/state/undo_owner.h"
#include "src/midi/midi_out_destination.h"
#include "src/platform/cardputer_usb_midi_service.h"
#ifdef ARDUINO
#include <SD.h>
#endif

#include <memory>
#include <algorithm>

scene_json_detail::EncodedSongExportMap scene_json_detail::encodeSongExportMap(
    const GroovePuterMidi::SongExportMap& map) {
  EncodedSongExportMap encoded{};
  size_t index = 0;
  auto put = [&](uint8_t value) {
    constexpr char digits[] = "0123456789ABCDEF";
    encoded[index++] = digits[value >> 4];
    encoded[index++] = digits[value & 15];
  };
  put(map.synthAChannel);
  put(map.synthBChannel);
  put(map.dxChannel);
  for (const auto& drum : map.drums) {
    put(drum.channel);
    put(drum.note);
  }
  return encoded;
}

// dxm1 is a sparse array of MelodyStore records, prefixed with slot and
// source. Encode one at a time so the streaming writer never stages a bank.
bool scene_json_detail::encodeDxMelody(const DxMelodyBank& bank, int slot, std::string& out) {
  std::vector<uint8_t> bytes;
  if (!MelodyStore::encode(*bank.slots[slot], bytes)) return false;
  constexpr char digits[] = "0123456789ABCDEF";
  out.clear();
  out.reserve(2 + 2 * bytes.size());
  out += digits[slot];
  out += bank.active(slot) ? '1' : '0';
  for (uint8_t b : bytes) {
    out += digits[b >> 4];
    out += digits[b & 15];
  }
  return true;
}

namespace {
int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool decodeDxMelody(const char* data, size_t size, DxMelodyBank& bank) {
  if (!data || size < 2 || size % 2 || size > 2 + 2 * MelodyStore::kMaximumEncodedBytes)
    return false;
  const int slot = hexDigit(data[0]);
  if (slot < 0 || bank.slots[slot] || (data[1] != '0' && data[1] != '1')) return false;
  std::vector<uint8_t> bytes;
  bytes.reserve(size / 2 - 1);
  for (size_t i = 2; i < size; i += 2) {
    const int high = hexDigit(data[i]), low = hexDigit(data[i+1]);
    if (high < 0 || low < 0) return false;
    bytes.push_back(static_cast<uint8_t>(high * 16 + low));
  }
  auto& melody = bank.slots[slot];
  melody.reset(new (std::nothrow) MelodyStore::Buffer());
  if (!melody || !MelodyStore::decode(bytes.data(), bytes.size(), *melody)) return false;
  if (data[1] == '1') bank.enabled |= 1u << slot;
  return true;
}

bool decodeSongExportMap(const char* data, size_t size, GroovePuterMidi::SongExportMap& map) {
  if (map.assigned || !data || size + 1 != scene_json_detail::EncodedSongExportMap{}.size())
    return false;
  auto get = [&](uint8_t& value) {
    const int high = hexDigit(*data++);
    const int low = hexDigit(*data++);
    if (high < 0 || low < 0) return false;
    value = static_cast<uint8_t>(16 * high + low);
    return true;
  };
  if (!get(map.synthAChannel) || !get(map.synthBChannel) || !get(map.dxChannel)) return false;
  for (auto& drum : map.drums) {
    if (!get(drum.channel) || !get(drum.note)) return false;
  }
  map.assigned = true;
  return GroovePuterMidi::validSongExportMap(map);
}

int clampIndex(int value, int maxExclusive) {
  if (value < 0) return 0;
  if (value >= maxExclusive) return maxExclusive - 1;
  return value;
}

uint8_t clampProbability(int value) {
  if (value < 0) return 0;
  if (value > 100) return 100;
  return static_cast<uint8_t>(value);
}

int valueToInt(ArduinoJson::JsonVariantConst value, int defaultValue) {
  if (value.is<int>()) {
    return value.as<int>();
  }
  return defaultValue;
}

float valueToFloat(ArduinoJson::JsonVariantConst value, float defaultValue) {
  if (value.is<float>() || value.is<int>()) {
    return value.as<float>();
  }
  return defaultValue;
}

bool isStableSynthEngineName(const std::string& name) {
#if defined(GROOVEPUTER_FELUCCA_ANALOG)
  if (name == "DUAL OSC") return true;
#endif
  return name == "TB303" || name == "SID" || name == "AY" ||
         name == "SH101" || name == "SN76489" || name == "WAVEMORPH";
}

void clearDrumPattern(DrumPattern& pattern) {
  for (int i = 0; i < DrumPattern::kSteps; ++i) {
    pattern.steps[i].setCymbal(false);
    pattern.steps[i].setPrefersRim(false);
    pattern.steps[i].hit = false;
    pattern.steps[i].accent = false;
    pattern.steps[i].velocity = 100;
    pattern.steps[i].timing = 0;
    pattern.steps[i].probability = 100;
    pattern.steps[i].fx = 0;
    pattern.steps[i].fxParam = 0;
  }
}


void clearDrumSet(DrumPatternSet& pattern) {
  for (auto& voice : pattern.voices) clearDrumPattern(voice);
  for (auto& lane : pattern.lanes) lane = AutomationLane{};
  pattern.groove = PatternGroove{};
}

void clearSynthPattern(SynthPattern& pattern) {
  for (int i = 0; i < SynthPattern::kSteps; ++i) {
    pattern.steps[i].note = -1;
    pattern.steps[i].slide = false;
    pattern.steps[i].accent = false;
    pattern.steps[i].ghost = false;
    pattern.steps[i].velocity = 100;
    pattern.steps[i].timing = 0;
    pattern.steps[i].probability = 100;
    pattern.steps[i].fx = 0;
    pattern.steps[i].fxParam = 0;
  }
}


void clearSong(Song& song) {
  for (auto& position : song.positions) position = SongPosition{};
  song.length = 1;
  song.reverse = false;
  std::memset(song.stepsOverride, 0, sizeof(song.stepsOverride));
}

// Decode straight into the existing transaction scratch, never the playing
// bank. Ascending unique indices make a damaged tuple fail unambiguously.
bool decodeDxValue(DxTrack& dx, int& step, int index, int value) {
  if (value < 0) return false;
  if (index == 0) {
    if (value > 15) return false;
    dx.selected = static_cast<uint8_t>(value);
  } else if (index == 1) {
    if (value > 1) return false;
    dx.muted = value != 0;
  } else if ((index - 2) % 4 == 0) {
    if (value > 255 || value <= step) return false;
    step = value;
  } else {
    if (step < 0 || value > 127) return false;
    auto& event = dx.patterns[step / 16].steps[step % 16];
    switch ((index - 2) % 4) {
      case 1: event.note = static_cast<uint8_t>(value); break;
      case 2:
        if (value == 0) return false;
        event.velocity = static_cast<uint8_t>(value);
        break;
      case 3:
        if (value == 0 || value > 24) return false;
        event.gate = static_cast<uint8_t>(value);
        break;
    }
  }
  return true;
}

// The project stores the four controls in native units so editing and
// reloading a patch never quantizes it to MIDI resolution.
bool decodeDxKnob(Scene& scene, size_t index, double value) {
  constexpr float low[] = {60.f, 0.f, 0.f, 20.f};
  constexpr float high[] = {2500.f, 0.85f, 2000.f, 2200.f};
  if (index >= scene.dxKnobs.size() || !(value >= 0 && value <= 2500)) return false;
  const float raw = static_cast<float>(value);
  if (raw < low[index] || raw > high[index]) return false;
  scene.dxKnobs[index] = raw;
  return true;
}

bool completeDxValues(int count) {
  return count >= 2 && (count - 2) % 4 == 0;
}

void clearCustomPhrases(Scene& scene) {
  for (int i = 0; i < Scene::kMaxCustomPhrases; ++i) {
    scene.customPhrases[i][0] = '\0';
  }
}

void clearSceneData(Scene& scene) {
  scene.dx = DxTrack{};
  scene.dxKnobs = Scene::kDefaultDxKnobs;
  scene.dxMelodies = {};
  scene.songExportMap = {};
  for (int b = 0; b < kBankCount; ++b) {
    for (int p = 0; p < Bank<DrumPatternSet>::kPatterns; ++p) {
      clearDrumSet(scene.drumBanks[b].patterns[p]);
    }
    for (int p = 0; p < Bank<SynthPattern>::kPatterns; ++p) {
      clearSynthPattern(scene.synthABanks[b].patterns[p]);
      clearSynthPattern(scene.synthBBanks[b].patterns[p]);
    }
  }
  for (int i = 0; i < 2; ++i) {
    clearSong(scene.songs[i]);
  }
  clearCustomPhrases(scene);
  PhraseCore::reset(scene.phraseBank);
  for (auto& pad : scene.samplerPads) pad = SamplerPadState();
  scene.samplerEnabled = true;
  for (float& volume : scene.trackVolumes) volume = 1.0f;
  scene.liveFx={};
  scene.knobMotion.clear();
  scene.learnBank=0;
  scene.soundBank.clear();
  scene.liveView = {};
  scene.learnProfile = 255;
  for (auto& glide : scene.tbGlide) glide = {};
  scene.masterVolume = 0.6f;
  scene.generatorParams = GeneratorParams();
  scene.led = LedSettings();
  scene.tape = TapeState();
  scene.feel = FeelSettings();
  scene.genre = GenreSettings();
  scene.vocal = VocalSettings();
  scene.drumFX = DrumFX();
  scene.activeSongSlot = 0;
  for (int16_t& mark : scene.songMarks) mark = -1;
  scene.mode = GrooveboxMode::Minimal;
  scene.grooveFlavor = 0;
  scene.midiOutDest = static_cast<uint8_t>(GroovePuterMidi::kDefaultMidiOutDestination);
}

void serializeDrumPattern(const DrumPattern& pattern, ArduinoJson::JsonObject obj) {
  ArduinoJson::JsonArray hit = obj["hit"].to<ArduinoJson::JsonArray>();
  ArduinoJson::JsonArray accent = obj["accent"].to<ArduinoJson::JsonArray>();
  ArduinoJson::JsonArray velocity = obj["vel"].to<ArduinoJson::JsonArray>();
  ArduinoJson::JsonArray timing = obj["tim"].to<ArduinoJson::JsonArray>();
  ArduinoJson::JsonArray fx = obj["fx"].to<ArduinoJson::JsonArray>();
  ArduinoJson::JsonArray fxp = obj["fxp"].to<ArduinoJson::JsonArray>();
  ArduinoJson::JsonArray probability = obj["prb"].to<ArduinoJson::JsonArray>();
  for (int i = 0; i < DrumPattern::kSteps; ++i) {
    hit.add(pattern.steps[i].hit != 0);
    accent.add(pattern.steps[i].accent != 0);
    velocity.add(pattern.steps[i].velocity);
    timing.add(pattern.steps[i].timing);
    fx.add(pattern.steps[i].fx);
    fxp.add(pattern.steps[i].fxParam);
    probability.add(pattern.steps[i].probability);
  }
}

void serializeAutomationLane(const AutomationLane& lane, ArduinoJson::JsonObject obj) {
  obj["t"] = lane.targetParam;
  ArduinoJson::JsonArray nodes = obj["n"].to<ArduinoJson::JsonArray>();
  for (int i = 0; i < lane.nodeCount && i < AutomationLane::kMaxNodes; ++i) {
    ArduinoJson::JsonObject node = nodes.add<ArduinoJson::JsonObject>();
    node["s"] = lane.nodes[i].step;
    node["v"] = lane.nodes[i].value;
    node["c"] = lane.nodes[i].curveType;
  }
}

void serializeDrumBank(const Bank<DrumPatternSet>& bank, ArduinoJson::JsonArray patterns) {
  for (int p = 0; p < Bank<DrumPatternSet>::kPatterns; ++p) {
    ArduinoJson::JsonObject patObj = patterns.add<ArduinoJson::JsonObject>();
    ArduinoJson::JsonArray voices = patObj["v"].to<ArduinoJson::JsonArray>();
    for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
      ArduinoJson::JsonObject voice = voices.add<ArduinoJson::JsonObject>();
      serializeDrumPattern(bank.patterns[p].voices[v], voice);
    }
    const auto rimChoice = bank.patterns[p].rimChoiceMask();
    const auto cymbal = bank.patterns[p].cymbalMask();
    if (rimChoice) patObj["rimPref"] = rimChoice;
    if (cymbal) patObj["cym"] = cymbal;
    // Automation lanes — only write if any lane is active
    bool hasLanes = false;
    for (int l = 0; l < DrumPatternSet::kMaxLanes; ++l) {
      if (bank.patterns[p].lanes[l].targetParam != 255 && bank.patterns[p].lanes[l].nodeCount > 0) {
        hasLanes = true; break;
      }
    }
    if (hasLanes) {
      ArduinoJson::JsonArray lanesArr = patObj["lanes"].to<ArduinoJson::JsonArray>();
      for (int l = 0; l < DrumPatternSet::kMaxLanes; ++l) {
        ArduinoJson::JsonObject laneObj = lanesArr.add<ArduinoJson::JsonObject>();
        serializeAutomationLane(bank.patterns[p].lanes[l], laneObj);
      }
    }
    // Groove override — only write if not default (-1)
    if (bank.patterns[p].groove.swing >= 0.0f || bank.patterns[p].groove.humanize >= 0.0f) {
      ArduinoJson::JsonObject grooveObj = patObj["grv"].to<ArduinoJson::JsonObject>();
      grooveObj["sw"] = bank.patterns[p].groove.swing;
      grooveObj["hz"] = bank.patterns[p].groove.humanize;
    }
  }
}

void serializeDrumBanks(const Bank<DrumPatternSet>* banks, ArduinoJson::JsonArray banksArr) {
  for (int b = 0; b < kBankCount; ++b) {
    ArduinoJson::JsonArray patterns = banksArr.add<ArduinoJson::JsonArray>();
    serializeDrumBank(banks[b], patterns);
  }
}

void serializeSynthPattern(const SynthPattern& pattern, ArduinoJson::JsonArray steps) {
  for (int i = 0; i < SynthPattern::kSteps; ++i) {
    ArduinoJson::JsonObject step = steps.add<ArduinoJson::JsonObject>();
    step["note"] = pattern.steps[i].note;
    step["slide"] = pattern.steps[i].slide != 0;
    step["accent"] = pattern.steps[i].accent != 0;
    step["ghost"] = pattern.steps[i].ghost != 0;
    step["vel"] = pattern.steps[i].velocity;
    step["tim"] = pattern.steps[i].timing;
    step["fx"] = pattern.steps[i].fx;
    step["fxp"] = pattern.steps[i].fxParam;
    step["prb"] = pattern.steps[i].probability;
  }
}

void serializeSynthBank(const Bank<SynthPattern>& bank, ArduinoJson::JsonArray patterns) {
  for (int p = 0; p < Bank<SynthPattern>::kPatterns; ++p) {
    ArduinoJson::JsonArray steps = patterns.add<ArduinoJson::JsonArray>();
    serializeSynthPattern(bank.patterns[p], steps);
  }
}

void serializeSynthBanks(const Bank<SynthPattern>* banks, ArduinoJson::JsonArray banksArr) {
  for (int b = 0; b < kBankCount; ++b) {
    ArduinoJson::JsonArray patterns = banksArr.add<ArduinoJson::JsonArray>();
    serializeSynthBank(banks[b], patterns);
  }
}

bool deserializeBoolArray(ArduinoJson::JsonArrayConst arr, bool* dst, int expectedSize) {
  if (static_cast<int>(arr.size()) != expectedSize) return false;
  int idx = 0;
  for (ArduinoJson::JsonVariantConst value : arr) {
    if (!value.is<bool>()) return false;
    dst[idx++] = value.as<bool>();
  }
  return true;
}

bool deserializeDrumPattern(ArduinoJson::JsonVariantConst value, DrumPattern& pattern) {
  ArduinoJson::JsonObjectConst obj = value.as<ArduinoJson::JsonObjectConst>();
  if (obj.isNull()) return false;

  ArduinoJson::JsonArrayConst hit = obj["hit"].as<ArduinoJson::JsonArrayConst>();
  ArduinoJson::JsonArrayConst accent = obj["accent"].as<ArduinoJson::JsonArrayConst>();
  if (hit.isNull() || accent.isNull()) return false;

  bool hits[DrumPattern::kSteps];
  bool accents[DrumPattern::kSteps];
  if (!deserializeBoolArray(hit, hits, DrumPattern::kSteps) ||
      !deserializeBoolArray(accent, accents, DrumPattern::kSteps)) {
    return false;
  }

  auto readOptionalInts = [&](const char* key, int* output, int defaultValue) {
    for (int i = 0; i < DrumPattern::kSteps; ++i) output[i] = defaultValue;
    ArduinoJson::JsonArrayConst array = obj[key].as<ArduinoJson::JsonArrayConst>();
    if (array.isNull()) return true;
    if (static_cast<int>(array.size()) != DrumPattern::kSteps) return false;
    int index = 0;
    for (ArduinoJson::JsonVariantConst item : array) {
      if (!item.is<int>()) return false;
      output[index++] = item.as<int>();
    }
    return true;
  };

  int velocities[DrumPattern::kSteps];
  int timings[DrumPattern::kSteps];
  int effects[DrumPattern::kSteps];
  int effectParams[DrumPattern::kSteps];
  int probabilities[DrumPattern::kSteps];
  if (!readOptionalInts("vel", velocities, 100) ||
      !readOptionalInts("tim", timings, 0) ||
      !readOptionalInts("fx", effects, 0) ||
      !readOptionalInts("fxp", effectParams, 0) ||
      !readOptionalInts("prb", probabilities, 100)) {
    return false;
  }

  for (int i = 0; i < DrumPattern::kSteps; ++i) {
    int velocity = velocities[i];
    if (velocity < 0) velocity = 0;
    if (velocity > 127) velocity = 127;
    int timing = timings[i];
    if (timing < -23) timing = -23;
    if (timing > 23) timing = 23;
    int probability = probabilities[i];
    if (probability < 0) probability = 0;
    if (probability > 100) probability = 100;

    pattern.steps[i].hit = hits[i];
    pattern.steps[i].accent = accents[i];
    pattern.steps[i].velocity = static_cast<uint8_t>(velocity);
    pattern.steps[i].timing = static_cast<int8_t>(timing);
    pattern.steps[i].fx = static_cast<uint8_t>(effects[i]);
    pattern.steps[i].fxParam = static_cast<uint8_t>(effectParams[i]);
    pattern.steps[i].probability = static_cast<uint8_t>(probability);
  }
  return true;
}

bool deserializeAutomationLane(ArduinoJson::JsonObjectConst obj, AutomationLane& lane) {
  int target = valueToInt(obj["t"], DRUM_AUTOMATION_NONE);
  if (target < 0) target = 0;
  if (target > DRUM_AUTOMATION_ENGINE_SWITCH && target != DRUM_AUTOMATION_NONE) {
    target = DRUM_AUTOMATION_NONE;
  }
  lane.targetParam = static_cast<uint8_t>(target);
  lane.nodeCount = 0;
  ArduinoJson::JsonArrayConst nodes = obj["n"].as<ArduinoJson::JsonArrayConst>();
  if (!nodes.isNull()) {
    for (ArduinoJson::JsonVariantConst nVal : nodes) {
      if (lane.nodeCount >= AutomationLane::kMaxNodes) break;
      ArduinoJson::JsonObjectConst nObj = nVal.as<ArduinoJson::JsonObjectConst>();
      if (!nObj.isNull()) {
        int step = valueToInt(nObj["s"], 0);
        if (step < 0) step = 0;
        if (step > 15) step = 15;
        float value = valueToFloat(nObj["v"], 0.0f);
        if (value < 0.0f) value = 0.0f;
        if (value > 1.0f) value = 1.0f;
        int curve = valueToInt(nObj["c"], 0);
        if (curve < 0) curve = 0;
        if (curve > 2) curve = 2;
        lane.nodes[lane.nodeCount].step = static_cast<uint8_t>(step);
        lane.nodes[lane.nodeCount].value = value;
        lane.nodes[lane.nodeCount].curveType = static_cast<uint8_t>(curve);
        ++lane.nodeCount;
      }
    }
  }
  return true;
}

bool deserializeDrumPatternSet(ArduinoJson::JsonVariantConst value, DrumPatternSet& patternSet) {
  // New format: object with "v" (voices), optional "lanes", optional "grv"
  ArduinoJson::JsonObjectConst obj = value.as<ArduinoJson::JsonObjectConst>();
  if (!obj.isNull() && !obj["v"].isNull()) {
    ArduinoJson::JsonArrayConst voices = obj["v"].as<ArduinoJson::JsonArrayConst>();
    if (voices.isNull() || static_cast<int>(voices.size()) != DrumPatternSet::kVoices) return false;
    int v = 0;
    for (ArduinoJson::JsonVariantConst voice : voices) {
      if (!deserializeDrumPattern(voice, patternSet.voices[v])) return false;
      ++v;
    }
    if ((obj["rimPref"].is<ArduinoJson::JsonVariantConst>() && !obj["rimPref"].is<uint16_t>()) ||
        (obj["cym"].is<ArduinoJson::JsonVariantConst>() && !obj["cym"].is<uint16_t>())) return false;
    patternSet.setRimChoiceMask(obj["rimPref"] | 0);
    patternSet.setCymbalMask(obj["cym"] | 0);
    // Optional: automation lanes
    ArduinoJson::JsonArrayConst lanesArr = obj["lanes"].as<ArduinoJson::JsonArrayConst>();
    if (!lanesArr.isNull()) {
      int l = 0;
      for (ArduinoJson::JsonVariantConst lVal : lanesArr) {
        if (l >= DrumPatternSet::kMaxLanes) break;
        ArduinoJson::JsonObjectConst lObj = lVal.as<ArduinoJson::JsonObjectConst>();
        if (!lObj.isNull()) deserializeAutomationLane(lObj, patternSet.lanes[l]);
        ++l;
      }
    }
    // Optional: groove override
    ArduinoJson::JsonObjectConst grvObj = obj["grv"].as<ArduinoJson::JsonObjectConst>();
    if (!grvObj.isNull()) {
      float swing = valueToFloat(grvObj["sw"], -1.0f);
      float humanize = valueToFloat(grvObj["hz"], -1.0f);
      if (swing >= 0.0f) {
        if (swing > 0.66f) swing = 0.66f;
      } else {
        swing = -1.0f;
      }
      if (humanize >= 0.0f) {
        if (humanize > 1.0f) humanize = 1.0f;
      } else {
        humanize = -1.0f;
      }
      patternSet.groove.swing = swing;
      patternSet.groove.humanize = humanize;
    }
    return true;
  }
  // Legacy format: flat array of voices
  ArduinoJson::JsonArrayConst voices = value.as<ArduinoJson::JsonArrayConst>();
  if (voices.isNull() || static_cast<int>(voices.size()) != DrumPatternSet::kVoices) return false;
  int v = 0;
  for (ArduinoJson::JsonVariantConst voice : voices) {
    if (!deserializeDrumPattern(voice, patternSet.voices[v])) return false;
    ++v;
  }
  return true;
}

bool deserializeDrumBank(ArduinoJson::JsonVariantConst value, Bank<DrumPatternSet>& bank) {
  ArduinoJson::JsonArrayConst patterns = value.as<ArduinoJson::JsonArrayConst>();
  if (patterns.isNull() || static_cast<int>(patterns.size()) != Bank<DrumPatternSet>::kPatterns) return false;
  int p = 0;
  for (ArduinoJson::JsonVariantConst pattern : patterns) {
    if (!deserializeDrumPatternSet(pattern, bank.patterns[p])) return false;
    ++p;
  }
  return true;
}

bool deserializeDrumBanks(ArduinoJson::JsonVariantConst value, Bank<DrumPatternSet>* banks) {
  ArduinoJson::JsonArrayConst banksArr = value.as<ArduinoJson::JsonArrayConst>();
  if (banksArr.isNull()) return false;
  if (static_cast<int>(banksArr.size()) == Bank<DrumPatternSet>::kPatterns) {
    return deserializeDrumBank(value, banks[0]);
  }
  if (static_cast<int>(banksArr.size()) != kBankCount) return false;
  int b = 0;
  for (ArduinoJson::JsonVariantConst bankVal : banksArr) {
    if (!deserializeDrumBank(bankVal, banks[b])) return false;
    ++b;
  }
  return true;
}

bool deserializeSynthPattern(ArduinoJson::JsonVariantConst value, SynthPattern& pattern) {
  ArduinoJson::JsonArrayConst steps = value.as<ArduinoJson::JsonArrayConst>();
  if (steps.isNull() || static_cast<int>(steps.size()) != SynthPattern::kSteps) {
    return false;
  }

  int index = 0;
  for (ArduinoJson::JsonVariantConst stepValue : steps) {
    ArduinoJson::JsonObjectConst obj = stepValue.as<ArduinoJson::JsonObjectConst>();
    if (obj.isNull() || !obj["note"].is<int>() ||
        !obj["slide"].is<bool>() || !obj["accent"].is<bool>()) {
      return false;
    }

    int note = obj["note"].as<int>();
    if (note < -2) note = -2;
    if (note > 127) note = 127;
    int velocity = valueToInt(obj["vel"], 100);
    if (velocity < 0) velocity = 0;
    if (velocity > 127) velocity = 127;
    int timing = valueToInt(obj["tim"], 0);
    if (timing < -23) timing = -23;
    if (timing > 23) timing = 23;
    int probability = valueToInt(obj["prb"], 100);
    if (probability < 0) probability = 0;
    if (probability > 100) probability = 100;

    SynthStep& step = pattern.steps[index++];
    step.note = static_cast<int8_t>(note);
    step.slide = obj["slide"].as<bool>();
    step.accent = obj["accent"].as<bool>();
    step.ghost = obj["ghost"].is<bool>() ? obj["ghost"].as<bool>() : false;
    step.velocity = static_cast<uint8_t>(velocity);
    step.timing = static_cast<int8_t>(timing);
    step.fx = static_cast<uint8_t>(valueToInt(obj["fx"], 0));
    step.fxParam = static_cast<uint8_t>(valueToInt(obj["fxp"], 0));
    step.probability = static_cast<uint8_t>(probability);
  }
  return true;
}

bool deserializeSynthBank(ArduinoJson::JsonVariantConst value, Bank<SynthPattern>& bank) {
  ArduinoJson::JsonArrayConst patterns = value.as<ArduinoJson::JsonArrayConst>();
  if (patterns.isNull() || static_cast<int>(patterns.size()) != Bank<SynthPattern>::kPatterns) return false;
  int p = 0;
  for (ArduinoJson::JsonVariantConst pattern : patterns) {
    if (!deserializeSynthPattern(pattern, bank.patterns[p])) return false;
    ++p;
  }
  return true;
}

bool deserializeSynthBanks(ArduinoJson::JsonVariantConst value, Bank<SynthPattern>* banks) {
  ArduinoJson::JsonArrayConst banksArr = value.as<ArduinoJson::JsonArrayConst>();
  if (banksArr.isNull()) return false;
  if (static_cast<int>(banksArr.size()) == Bank<SynthPattern>::kPatterns) {
    return deserializeSynthBank(value, banks[0]);
  }
  if (static_cast<int>(banksArr.size()) != kBankCount) return false;
  int b = 0;
  for (ArduinoJson::JsonVariantConst bankVal : banksArr) {
    if (!deserializeSynthBank(bankVal, banks[b])) return false;
    ++b;
  }
  return true;
}

bool deserializeSynthParameters(ArduinoJson::JsonVariantConst value, SynthParameters& params) {
  ArduinoJson::JsonObjectConst obj = value.as<ArduinoJson::JsonObjectConst>();
  if (obj.isNull()) return false;

  auto cutoff = obj["cutoff"];
  auto resonance = obj["resonance"];
  auto envAmount = obj["envAmount"];
  auto envDecay = obj["envDecay"];
  auto oscType = obj["oscType"];

  if (!cutoff.isNull()) {
    if (!cutoff.is<float>() && !cutoff.is<int>()) return false;
    params.cutoff = valueToFloat(cutoff, params.cutoff);
  }
  if (!resonance.isNull()) {
    if (!resonance.is<float>() && !resonance.is<int>()) return false;
    params.resonance = valueToFloat(resonance, params.resonance);
  }
  if (!envAmount.isNull()) {
    if (!envAmount.is<float>() && !envAmount.is<int>()) return false;
    params.envAmount = valueToFloat(envAmount, params.envAmount);
  }
  if (!envDecay.isNull()) {
    if (!envDecay.is<float>() && !envDecay.is<int>()) return false;
    params.envDecay = valueToFloat(envDecay, params.envDecay);
  }
  if (!oscType.isNull()) {
    if (!oscType.is<int>()) return false;
    params.oscType = oscType.as<int>();
  }

  return true;
}

void serializeGeneratorParams(const GeneratorParams& params, ArduinoJson::JsonObject obj) {
  obj["minNotes"] = params.minNotes;
  obj["maxNotes"] = params.maxNotes;
  obj["minOctave"] = params.minOctave;
  obj["maxOctave"] = params.maxOctave;
  obj["swingAmount"] = params.swingAmount;
  obj["velocityRange"] = params.velocityRange;
  obj["ghostNoteProbability"] = params.ghostNoteProbability;
  obj["microTimingAmount"] = params.microTimingAmount;
  obj["preferDownbeats"] = params.preferDownbeats;
  obj["scaleQuantize"] = params.scaleQuantize;
  obj["scaleRoot"] = params.scaleRoot;
  obj["scale"] = static_cast<int>(params.scale);
}

bool deserializeGeneratorParams(ArduinoJson::JsonObjectConst obj, GeneratorParams& params) {
  if (obj.isNull()) return false;
  params.minNotes = valueToInt(obj["minNotes"], params.minNotes);
  params.maxNotes = valueToInt(obj["maxNotes"], params.maxNotes);
  params.minOctave = valueToInt(obj["minOctave"], params.minOctave);
  params.maxOctave = valueToInt(obj["maxOctave"], params.maxOctave);
  params.swingAmount = valueToFloat(obj["swingAmount"], params.swingAmount);
  params.velocityRange = valueToFloat(obj["velocityRange"], params.velocityRange);
  params.ghostNoteProbability = valueToFloat(obj["ghostNoteProbability"], params.ghostNoteProbability);
  params.microTimingAmount = valueToFloat(obj["microTimingAmount"], params.microTimingAmount);
  if (obj["preferDownbeats"].is<bool>()) params.preferDownbeats = obj["preferDownbeats"].as<bool>();
  if (obj["scaleQuantize"].is<bool>()) params.scaleQuantize = obj["scaleQuantize"].as<bool>();
  params.scaleRoot = valueToInt(obj["scaleRoot"], params.scaleRoot);
  params.scale = static_cast<ScaleType>(valueToInt(obj["scale"], static_cast<int>(params.scale)));
  return true;
}

void serializeLedSettings(const LedSettings& led, ArduinoJson::JsonObject obj) {
  obj["mode"] = static_cast<int>(led.mode);
  obj["src"] = static_cast<int>(led.source);
  ArduinoJson::JsonArray clr = obj["clr"].to<ArduinoJson::JsonArray>();
  clr.add(led.color.r);
  clr.add(led.color.g);
  clr.add(led.color.b);
  obj["bri"] = led.brightness;
  obj["fls"] = led.flashMs;
}

bool deserializeLedSettings(ArduinoJson::JsonObjectConst obj, LedSettings& led) {
  if (obj.isNull()) return false;
  led.mode = static_cast<LedMode>(valueToInt(obj["mode"], static_cast<int>(led.mode)));
  led.source = static_cast<LedSource>(valueToInt(obj["src"], static_cast<int>(led.source)));
  ArduinoJson::JsonArrayConst clr = obj["clr"].as<ArduinoJson::JsonArrayConst>();
  if (!clr.isNull() && clr.size() >= 3) {
    led.color.r = clr[0].as<uint8_t>();
    led.color.g = clr[1].as<uint8_t>();
    led.color.b = clr[2].as<uint8_t>();
  }
  led.brightness = static_cast<uint8_t>(valueToInt(obj["bri"], led.brightness));
  led.flashMs = static_cast<uint16_t>(valueToInt(obj["fls"], led.flashMs));
  return true;
}

}

bool DrumPattern::isEmpty() const {
  for (int i = 0; i < kSteps; ++i) {
    if (steps[i].hit) return false;
  }
  return true;
}

bool DrumPatternSet::isEmpty() const {
  for (int i = 0; i < kVoices; ++i) {
    if (!voices[i].isEmpty()) return false;
  }
  return true;
}

bool SynthPattern::isEmpty() const {
  for (int i = 0; i < kSteps; ++i) {
    if (steps[i].note >= 0) return false;
  }
  return true;
}

SceneJsonObserver::SceneJsonObserver(Scene& scene, float defaultBpm)
    : target_(scene), bpm_(defaultBpm) {
  for (int i = 0; i < (int)VoiceId::Count; ++i) {
    target_.trackVolumes[i] = 1.0f;
  }
}

bool SceneJsonObserver::drumToneField() const {
  return stackSize_ && stack_[stackSize_ - 1].path == Path::DrumPatternSet &&
         stack_[stackSize_ - 1].type == Context::Type::Object &&
         (lastKey_ == "cym" || lastKey_ == "rimPref");
}

bool SceneJsonObserver::dxField() const {
  if (!stackSize_) return false;
  const auto path = stack_[stackSize_ - 1].path;
  return path == Path::DxBank || path == Path::DxMelodies || path == Path::DxKnobs ||
         (path == Path::Root && (lastKey_ == "dx1" || lastKey_ == "dxm1" || lastKey_ == "dxk1")) ||
         (path == Path::SongPosition && lastKey_ == "dx");
}

bool SceneJsonObserver::songExportMapField() const {
  return stackSize_ == 1 && stack_[0].path == Path::Root && lastKey_ == "smf1";
}

SceneJsonObserver::Path SceneJsonObserver::deduceArrayPath(const Context& parent) const {
  switch (parent.path) {
  case Path::DrumBanks:
    return Path::DrumBank;
  case Path::DrumBank:
    return Path::DrumPatternSet;
  case Path::DrumLanes:
    return Path::DrumLane;
  case Path::DrumLaneNodes:
    return Path::DrumLaneNode;
  case Path::SynthABanks:
    return Path::SynthABank;
  case Path::SynthABank:
    return Path::SynthPattern;
  case Path::SynthBBanks:
    return Path::SynthBBank;
  case Path::SynthBBank:
    return Path::SynthPattern;
  case Path::SynthParams:
    return Path::SynthParam;
  case Path::SynthDistortion:
    return Path::SynthDistortion;
  case Path::SynthDelay:
    return Path::SynthDelay;
  case Path::SamplerPads:
    return Path::SamplerPad;
  case Path::Song:
    return Path::SongPosition;
  case Path::Songs:
    return Path::Song;
  case Path::Root:
    return Path::CustomPhrase;
  default:
    return Path::Unknown;
  }
}

SceneJsonObserver::Path SceneJsonObserver::deduceObjectPath(const Context& parent) const {
  switch (parent.path) {
  case Path::DrumBank:
    return Path::DrumPatternSet;
  case Path::DrumPatternSet:
    return Path::DrumVoice;
  case Path::DrumLanes:
    return Path::DrumLane;
  case Path::DrumLaneNodes:
    return Path::DrumLaneNode;
  case Path::SynthPattern:
    return Path::SynthStep;
  case Path::SynthParams:
    return Path::SynthParam;
  case Path::Songs:
    return Path::Song;
  case Path::SongPositions:
    return Path::SongPosition;
  case Path::SamplerPads:
    return Path::SamplerPad;
  default:
    return Path::Unknown;
  }
}

int SceneJsonObserver::currentIndexFor(Path path) const {
  for (int i = stackSize_ - 1; i >= 0; --i) {
    if (stack_[i].path == path && stack_[i].type == Context::Type::Array) {
      return stack_[i].index;
    }
  }
  return -1;
}

bool SceneJsonObserver::inSynthBankA() const {
  for (int i = stackSize_ - 1; i >= 0; --i) {
    if (stack_[i].path == Path::SynthABanks || stack_[i].path == Path::SynthABank) return true;
    if (stack_[i].path == Path::SynthBBanks || stack_[i].path == Path::SynthBBank) return false;
  }
  return true;
}

bool SceneJsonObserver::inSynthBankB() const {
  for (int i = stackSize_ - 1; i >= 0; --i) {
    if (stack_[i].path == Path::SynthBBanks || stack_[i].path == Path::SynthBBank) return true;
    if (stack_[i].path == Path::SynthABanks || stack_[i].path == Path::SynthABank) return false;
  }
  return false;
}

void SceneJsonObserver::pushContext(Context::Type type, Path path) {
  if (stackSize_ >= kMaxStack) {
    error_ = true;
    return;
  }
  stack_[stackSize_++] = Context{type, path, 0};
}

void SceneJsonObserver::popContext() {
  if (stackSize_ == 0) {
    error_ = true;
    return;
  }
  --stackSize_;
}

void SceneJsonObserver::onObjectStart() {
  if (error_) return;
  if (dxField() || songExportMapField() || drumToneField()) { error_ = true; return; }
  Path path = Path::Unknown;
  if (stackSize_ == 0) {
    path = Path::Root;
  } else {
    const Context& parent = stack_[stackSize_ - 1];
    if (parent.type == Context::Type::Array) {
      path = deduceObjectPath(parent);
    } else if (parent.path == Path::Root || parent.path == Path::State) {
      if (lastKey_ == "state") path = Path::State;
      else if (lastKey_ == "song") {
         // Legacy 'song' object -> maps to songs[0] by default logic (index 0)
         path = Path::Song; 
      }
      else if (lastKey_ == "tape") path = Path::Tape;
      else if (lastKey_ == "feel") path = Path::Feel;
      else if (lastKey_ == "genre") path = Path::Genre;
      else if (lastKey_ == "synthState") path = Path::SynthState;
      else if (lastKey_ == "led") path = Path::Led;
      else if (lastKey_ == "generatorParams") path = Path::GeneratorParams;
      else if (lastKey_ == "vocal") path = Path::Vocal;
      else if (lastKey_ == "mute") path = Path::Mute;
      else if (lastKey_ == "drumFX") path = Path::DrumFX;
    } else if (parent.path == Path::Led && lastKey_ == "vocal") {
      path = Path::Vocal;  // vocal is nested inside led in current format
    } else if (parent.path == Path::Led && lastKey_ == "samplerPads") {
      path = Path::SamplerPads; // samplerPads can be inside led in some versions
    } else if (parent.path == Path::Songs) {
      path = Path::Song;
    } else if (parent.path == Path::DrumPatternSet && lastKey_ == "grv") {
      path = Path::DrumGroove;
    }
  }
  pushContext(Context::Type::Object, path);
  if (path == Path::SynthState) {
    synthStatePresent_ = true;
    synthStateVersion_ = 0;
    synthPatch_[0] = PersistedSynthPatch();
    synthPatch_[1] = PersistedSynthPatch();
    synthPatchValueCount_[0] = 0;
    synthPatchValueCount_[1] = 0;
  }
  if (path == Path::Unknown) {
    Serial.printf("[Parser] WARNING: Unknown object path, lastKey='%s', parent_path=%d, stackSize=%d (skipping)\n", 
                  lastKey_.c_str(), stackSize_ > 1 ? static_cast<int>(stack_[stackSize_-2].path) : -1, stackSize_);
    // Don't set error_ = true, just skip this unknown object
  }
}

void SceneJsonObserver::onObjectEnd() {
  if (error_) return;
  if (stackSize_ > 0 && stack_[stackSize_ - 1].path == Path::SynthState) {
    const bool valid =
        synthStateVersion_ == kSynthStateSchemaVersion &&
        isStableSynthEngineName(synthPatch_[0].engineName) &&
        isStableSynthEngineName(synthPatch_[1].engineName) &&
        synthPatch_[0].paramCount <= PersistedSynthPatch::kMaxParams &&
        synthPatch_[1].paramCount <= PersistedSynthPatch::kMaxParams &&
        synthPatchValueCount_[0] == PersistedSynthPatch::kMaxParams &&
        synthPatchValueCount_[1] == PersistedSynthPatch::kMaxParams;
    if (!valid) {
      error_ = true;
      return;
    }
  }
  popContext();
}

void SceneJsonObserver::onArrayStart() {
  if (error_) return;
  if (songExportMapField() || drumToneField()) { error_ = true; return; }
  if (dxField()) {
    if (stack_[stackSize_ - 1].path == Path::Root && lastKey_ == "dxk1") {
      if (dxKnobsSeen_) { error_ = true; return; }
      dxKnobsSeen_ = true;
      pushContext(Context::Type::Array, Path::DxKnobs);
      return;
    }
    if (stack_[stackSize_ - 1].path == Path::Root && lastKey_ == "dxm1") {
      if (dxMelodiesSeen_) { error_ = true; return; }
      dxMelodiesSeen_ = true;
      pushContext(Context::Type::Array, Path::DxMelodies);
      return;
    }
    if (stack_[stackSize_ - 1].path != Path::Root || dxSeen_) {
      error_ = true;
      return;
    }
    dxSeen_ = true;
    pushContext(Context::Type::Array, Path::DxBank);
    return;
  }
  Path path = Path::Unknown;
  if (stackSize_ > 0) {
    const Context& parent = stack_[stackSize_ - 1];
    if (parent.type == Context::Type::Object) {
      if (parent.path == Path::Root || parent.path == Path::State) {
        if (lastKey_ == "drumBanks") path = Path::DrumBanks;
        else if (lastKey_ == "synthABanks") path = Path::SynthABanks;
        else if (lastKey_ == "synthBBanks") path = Path::SynthBBanks;
        else if (lastKey_ == "songs") path = Path::Songs;
        else if (lastKey_ == "samplerPads") path = Path::SamplerPads;
        else if (lastKey_ == "phraseCore") {
          path = Path::PhraseCore;
          PhraseCore::beginPersistentDecode(target_.phraseBank);
        }
        else if (lastKey_ == "customPhrases") path = Path::CustomPhrases;
        else if (lastKey_ == "synthPatternIndex") path = Path::SynthPatternIndex;
        else if (lastKey_ == "synthBankIndex") path = Path::SynthBankIndex;
        else if (lastKey_ == "synthEngines") path = Path::SynthEngines;
        else if (lastKey_ == "synthDistortion") path = Path::SynthDistortion;
        else if (lastKey_ == "synthDelay") path = Path::SynthDelay;
        else if (lastKey_ == "synthParams") path = Path::SynthParams;
        else if (lastKey_ == "trackVolumes") path = Path::TrackVolumes;
        else if (lastKey_ == "bpm") path = Path::Unknown;
      } else if (parent.path == Path::Song) {
        if (lastKey_ == "positions") path = Path::SongPositions;
      } else if (parent.path == Path::Songs) {
        // Should not happen for array of objects? 
        // Songs is array of Song objects. 
      } else if (parent.path == Path::Led) {
        if (lastKey_ == "clr") {
            path = Path::LedColorArray;
        }
        else if (lastKey_ == "customPhrases") path = Path::CustomPhrases;
      } else if (parent.path == Path::DrumPatternSet) {
        if (lastKey_ == "v") path = Path::DrumPatternSet;
        else if (lastKey_ == "lanes") path = Path::DrumLanes;
      } else if (parent.path == Path::DrumLane) {
        if (lastKey_ == "n") path = Path::DrumLaneNodes;
      } else if (parent.path == Path::DrumVoice) {
        if (lastKey_ == "hit") path = Path::DrumHitArray;
        else if (lastKey_ == "accent") path = Path::DrumAccentArray;
        else if (lastKey_ == "prb") path = Path::DrumProbabilityArray;
        else if (lastKey_ == "vel") path = Path::DrumVelocityArray;
        else if (lastKey_ == "tim") path = Path::DrumTimingArray;
        else if (lastKey_ == "fx") path = Path::DrumFxArray;
        else if (lastKey_ == "fxp") path = Path::DrumFxParamArray;
      } else if (parent.path == Path::Mute) {
        if (lastKey_ == "drums") path = Path::MuteDrums;
        else if (lastKey_ == "synth") path = Path::MuteSynth;
      } else if (parent.path == Path::SynthState) {
        if (lastKey_ == "a") path = Path::SynthStateAParams;
        else if (lastKey_ == "b") path = Path::SynthStateBParams;
      }
    } else if (parent.type == Context::Type::Array) {
      path = deduceArrayPath(parent);
    }
  }
  pushContext(Context::Type::Array, path);
  if (path == Path::Unknown) {
    Serial.printf("[Parser] WARNING: Unknown array path, lastKey='%s', parent_path=%d, stackSize=%d (skipping)\n", 
                  lastKey_.c_str(), stackSize_ > 1 ? static_cast<int>(stack_[stackSize_-2].path) : -1, stackSize_);
    // Don't set error_ = true, just skip this unknown array
  }
}


void SceneJsonObserver::onArrayEnd() {
  if (error_) return;
  if (stackSize_ && stack_[stackSize_ - 1].path == Path::DxKnobs &&
      stack_[stackSize_ - 1].index != int(target_.dxKnobs.size())) {
    error_ = true;
    return;
  }
  if (stackSize_ && stack_[stackSize_ - 1].path == Path::DxBank &&
      !completeDxValues(stack_[stackSize_ - 1].index)) {
    error_ = true;
    return;
  }
  if (stackSize_ > 0 && stack_[stackSize_ - 1].path == Path::PhraseCore) {
    PhraseCore::sanitize(target_.phraseBank);
  }
  popContext();
}

void SceneJsonObserver::handlePrimitiveNumber(double value, bool isInteger) {
  if (error_ || stackSize_ == 0) return;
  if (songExportMapField()) { error_ = true; return; }
  Path path = stack_[stackSize_ - 1].path;
  if (drumToneField()) {
    const int bank = std::max(0, currentIndexFor(Path::DrumBanks));
    const int pattern = currentIndexFor(Path::DrumBank);
    if (!isInteger || value < 0 || value > UINT16_MAX || bank >= kBankCount ||
        pattern < 0 || pattern >= Bank<DrumPatternSet>::kPatterns) {
      error_ = true;
      return;
    }
    auto& set = target_.drumBanks[bank].patterns[pattern];
    if (lastKey_ == "cym") set.setCymbalMask(static_cast<uint16_t>(value));
    else set.setRimChoiceMask(static_cast<uint16_t>(value));
    return;
  }
  if (path == Path::DxKnobs) {
    error_ = !decodeDxKnob(target_, stack_[stackSize_ - 1].index, value);
    return;
  }
  if (dxField()) {
    if (!isInteger || value < 0 || value > 255) { error_ = true; return; }
    if (path == Path::DxBank) {
      error_ = !decodeDxValue(target_.dx, dxStep_, stack_[stackSize_ - 1].index,
                              static_cast<int>(value));
    } else if (path == Path::SongPosition) {
      const int row = currentIndexFor(Path::SongPositions);
      const int slot = std::max(0, currentIndexFor(Path::Songs));
      if (slot > 1 || row < 0 || row >= Song::kMaxPositions || value > 16) {
        error_ = true;
        return;
      }
      auto& song = target_.songs[slot];
      song.positions[row].dx = static_cast<uint8_t>(value);
      song.length = std::max(song.length, row + 1);
      hasSong_ = true;
    } else {
      error_ = true;
    }
    return;
  }
  if (path == Path::SynthState) {
    const int ivalue = static_cast<int>(value);
    if (lastKey_ == "version") synthStateVersion_ = ivalue;
    else if (lastKey_ == "aCount") {
      if (ivalue < 0 || ivalue > PersistedSynthPatch::kMaxParams) { error_ = true; return; }
      synthPatch_[0].paramCount = static_cast<uint8_t>(ivalue);
    } else if (lastKey_ == "bCount") {
      if (ivalue < 0 || ivalue > PersistedSynthPatch::kMaxParams) { error_ = true; return; }
      synthPatch_[1].paramCount = static_cast<uint8_t>(ivalue);
    }
    return;
  }
  if (path == Path::SynthStateAParams || path == Path::SynthStateBParams) {
    const int voice = path == Path::SynthStateAParams ? 0 : 1;
    const int index = stack_[stackSize_ - 1].index;
    if (index < 0 || index >= PersistedSynthPatch::kMaxParams || value < 0.0 || value > 1.0) {
      error_ = true;
      return;
    }
    synthPatch_[voice].params[index] = static_cast<float>(value);
    synthPatchValueCount_[voice] = static_cast<uint8_t>(index + 1);
    return;
  }
  if (path == Path::PhraseCore) {
    const int index = stack_[stackSize_ - 1].index;
    if (!PhraseCore::applyPersistentValue(
            target_.phraseBank, index, static_cast<int32_t>(value))) {
      error_ = true;
    }
    return;
  }
  if (path == Path::Song) {
    if (lastKey_ == "length") {
      // Determine which song slot we are in
      int songIdx = 0;
      if (stackSize_ >= 2 && stack_[stackSize_-2].path == Path::Songs) {
          songIdx = stack_[stackSize_-2].index;
      }
      if (songIdx < 0) songIdx = 0; 
      if (songIdx > 1) songIdx = 1;

      int len = static_cast<int>(value);
      if (len < 1) len = 1;
      if (len > Song::kMaxPositions) len = Song::kMaxPositions;
      target_.songs[songIdx].length = len;
    }
    return;
  }
  if (path == Path::Feel) {
    int v = static_cast<int>(value);
    if (lastKey_ == "grid") {
      if (v != 8 && v != 16 && v != 32) v = 16;
      target_.feel.gridSteps = static_cast<uint8_t>(v);
    } else if (lastKey_ == "tb") {
      if (v < 0) v = 0;
      if (v > 2) v = 2;
      target_.feel.timebase = static_cast<uint8_t>(v);
    } else if (lastKey_ == "bars") {
      if (v != 1 && v != 2 && v != 4 && v != 8) v = 1;
      target_.feel.patternBars = static_cast<uint8_t>(v);
    } else if (lastKey_ == "swing") {
      if (v < 50) v = 50;
      if (v > 75) v = 75;
      target_.feel.swingPct = static_cast<uint8_t>(v);
    } else if (lastKey_ == "mask") {
      if (v < 0) v = 0;
      if (v > 0xFFFF) v = 0xFFFF;
      target_.feel.swingMask = static_cast<uint16_t>(v);
    } else if (lastKey_ == "profile") {
      if (v < 0 ||
          v >= static_cast<int>(GroovePuterRhythm::FeelProfileId::Count)) {
        v = static_cast<int>(GroovePuterRhythm::FeelProfileId::Straight);
      }
      target_.feel.timingProfile = static_cast<uint8_t>(v);
    } else if (lastKey_ == "lofiAmt") {
      if (v < 0) v = 0;
      if (v > 100) v = 100;
      target_.feel.lofiAmount = static_cast<uint8_t>(v);
    } else if (lastKey_ == "driveAmt") {
      if (v < 0) v = 0;
      if (v > 100) v = 100;
      target_.feel.driveAmount = static_cast<uint8_t>(v);
    }
    return;
  }
  if (path == Path::Genre) {
    int v = static_cast<int>(value);
    if (lastKey_ == "gen") {
      if (v < 0) v = 0;
      if (v >= kGenerativeModeCount) v = 0;
      target_.genre.generativeMode = static_cast<uint8_t>(v);
    } else if (lastKey_ == "tex" || lastKey_ == "textureMode" ||
               lastKey_ == "amt" || lastKey_ == "textureAmount") {
      // Legacy TEXTURE values are accepted but intentionally ignored.
    } else if (lastKey_ == "rcp") {
      if (v < 0) v = 0;
      if (v > 255) v = 255;
      target_.genre.recipe = static_cast<uint8_t>(v);
    } else if (lastKey_ == "mto") {
      if (v < 0) v = 0;
      if (v > 255) v = 255;
      target_.genre.morphTarget = static_cast<uint8_t>(v);
    } else if (lastKey_ == "mam") {
      if (v < 0) v = 0;
      if (v > 255) v = 255;
      target_.genre.morphAmount = static_cast<uint8_t>(v);
    } else if (lastKey_ == "rsm") {
      target_.genre.rhythmSelectionMode =
          v == static_cast<int>(GroovePuterRhythm::RhythmSelectionMode::Manual)
              ? static_cast<uint8_t>(
                    GroovePuterRhythm::RhythmSelectionMode::Manual)
              : static_cast<uint8_t>(
                    GroovePuterRhythm::RhythmSelectionMode::Auto);
    } else if (lastKey_ == "rid") {
      if (v < 0) v = 0;
      if (v > 0xFFFF) v = 0xFFFF;
      target_.genre.rhythmArchetypeId = static_cast<uint16_t>(v);
    } else if (lastKey_ == "hsm") {
      target_.genre.harmonicStrategy = v == 1 ? 1 : 0;
    }
    return;
  }
  if (path == Path::SongPosition) {
    int posIdx = currentIndexFor(Path::SongPositions);
    if (posIdx < 0 || posIdx >= Song::kMaxPositions) return;
    int trackIdx = -1;
    if (lastKey_ == "a") trackIdx = 0;
    else if (lastKey_ == "b") trackIdx = 1;
    else if (lastKey_ == "drums") trackIdx = 2;
    else if (lastKey_ == "voice") trackIdx = 3;
    int overrideVoice = -1;
    if (lastKey_ == "as") overrideVoice = 0;
    else if (lastKey_ == "bs") overrideVoice = 1;
    if (overrideVoice >= 0) {
      int songIdx = 0;
      for (int i = stackSize_ - 1; i >= 0; --i) {
        if (stack_[i].path == Path::Songs) { songIdx = stack_[i].index; break; }
      }
      if (songIdx < 0) songIdx = 0;
      if (songIdx > 1) songIdx = 1;
      target_.songs[songIdx].setStepsOverride(overrideVoice, posIdx, value != 0);
      return;
    }
    if (trackIdx >= 0 && trackIdx < SongPosition::kTrackCount) {
      int songIdx = 0;
      // stack: ..., Songs(Array), Song(Object), SongPositions(Array), SongPosition(Object)
      // indices: ..., songIdx, -, posIdx, -
      // Wait, check stack depth for Song
      for(int i=stackSize_-1; i>=0; --i) {
          if (stack_[i].path == Path::Songs) {
              songIdx = stack_[i].index;
              break;
          }
      }
      if (songIdx < 0) songIdx = 0;
      if (songIdx > 1) songIdx = 1;

      target_.songs[songIdx].positions[posIdx].patterns[trackIdx] = clampSongPatternIndex(static_cast<int>(value));
      if (posIdx + 1 > target_.songs[songIdx].length) target_.songs[songIdx].length = posIdx + 1;
      hasSong_ = true;
    }
    return;
  }
  if (path == Path::DrumHitArray || path == Path::DrumAccentArray ||
      path == Path::MuteDrums || path == Path::MuteSynth || path == Path::SynthDistortion ||
      path == Path::SynthDelay || path == Path::LedColorArray) {
    handlePrimitiveBool(value != 0);
    return;
  }
  if (path == Path::DrumFxArray || path == Path::DrumFxParamArray ||
      path == Path::DrumProbabilityArray || path == Path::DrumVelocityArray ||
      path == Path::DrumTimingArray) {
    int bankIdx = currentIndexFor(Path::DrumBanks);
    if (bankIdx < 0) bankIdx = 0;
    int patternIdx = currentIndexFor(Path::DrumBank);
    int voiceIdx = currentIndexFor(Path::DrumPatternSet);
    int stepIdx = stack_[stackSize_ - 1].index;
    if (patternIdx >= 0 && patternIdx < Bank<DrumPatternSet>::kPatterns &&
        voiceIdx >= 0 && voiceIdx < DrumPatternSet::kVoices &&
        stepIdx >= 0 && stepIdx < DrumPattern::kSteps &&
        bankIdx >= 0 && bankIdx < kBankCount) {
      DrumStep& step = target_.drumBanks[bankIdx].patterns[patternIdx].voices[voiceIdx].steps[stepIdx];
      const int intValue = static_cast<int>(value);
      if (path == Path::DrumFxArray) {
        step.fx = static_cast<uint8_t>(intValue);
      } else if (path == Path::DrumFxParamArray) {
        step.fxParam = static_cast<uint8_t>(intValue);
      } else if (path == Path::DrumProbabilityArray) {
        step.probability = clampProbability(intValue);
      } else if (path == Path::DrumVelocityArray) {
        int velocity = intValue;
        if (velocity < 0) velocity = 0;
        if (velocity > 127) velocity = 127;
        step.velocity = static_cast<uint8_t>(velocity);
      } else {
        int timing = intValue;
        if (timing < -23) timing = -23;
        if (timing > 23) timing = 23;
        step.timing = static_cast<int8_t>(timing);
      }
    }
    return;
  }
  if (path == Path::DrumLane) {
    int bankIdx = currentIndexFor(Path::DrumBanks);
    if (bankIdx < 0) bankIdx = 0;
    int patternIdx = currentIndexFor(Path::DrumBank);
    int laneIdx = currentIndexFor(Path::DrumLanes);
    if (bankIdx < 0 || bankIdx >= kBankCount ||
        patternIdx < 0 || patternIdx >= Bank<DrumPatternSet>::kPatterns ||
        laneIdx < 0 || laneIdx >= DrumPatternSet::kMaxLanes) {
      return;
    }
    AutomationLane& lane = target_.drumBanks[bankIdx].patterns[patternIdx].lanes[laneIdx];
    if (lastKey_ == "t") {
      int target = static_cast<int>(value);
      if (target < 0) target = 0;
      if (target > DRUM_AUTOMATION_ENGINE_SWITCH && target != DRUM_AUTOMATION_NONE) {
        target = DRUM_AUTOMATION_NONE;
      }
      lane.targetParam = static_cast<uint8_t>(target);
    }
    return;
  }
  if (path == Path::DrumLaneNode) {
    int bankIdx = currentIndexFor(Path::DrumBanks);
    if (bankIdx < 0) bankIdx = 0;
    int patternIdx = currentIndexFor(Path::DrumBank);
    int laneIdx = currentIndexFor(Path::DrumLanes);
    int nodeIdx = currentIndexFor(Path::DrumLaneNodes);
    if (bankIdx < 0 || bankIdx >= kBankCount ||
        patternIdx < 0 || patternIdx >= Bank<DrumPatternSet>::kPatterns ||
        laneIdx < 0 || laneIdx >= DrumPatternSet::kMaxLanes ||
        nodeIdx < 0 || nodeIdx >= AutomationLane::kMaxNodes) {
      return;
    }
    AutomationLane& lane = target_.drumBanks[bankIdx].patterns[patternIdx].lanes[laneIdx];
    if (lane.nodeCount < static_cast<uint8_t>(nodeIdx + 1)) {
      lane.nodeCount = static_cast<uint8_t>(nodeIdx + 1);
    }
    AutomationNode& node = lane.nodes[nodeIdx];
    if (lastKey_ == "s") {
      int step = static_cast<int>(value);
      if (step < 0) step = 0;
      if (step > 15) step = 15;
      node.step = static_cast<uint8_t>(step);
    } else if (lastKey_ == "v") {
      float v = static_cast<float>(value);
      if (v < 0.0f) v = 0.0f;
      if (v > 1.0f) v = 1.0f;
      node.value = v;
    } else if (lastKey_ == "c") {
      int curve = static_cast<int>(value);
      if (curve < 0) curve = 0;
      if (curve > 2) curve = 2;
      node.curveType = static_cast<uint8_t>(curve);
    }
    return;
  }
  if (path == Path::DrumGroove) {
    int bankIdx = currentIndexFor(Path::DrumBanks);
    if (bankIdx < 0) bankIdx = 0;
    int patternIdx = currentIndexFor(Path::DrumBank);
    if (bankIdx < 0 || bankIdx >= kBankCount ||
        patternIdx < 0 || patternIdx >= Bank<DrumPatternSet>::kPatterns) {
      return;
    }
    PatternGroove& groove = target_.drumBanks[bankIdx].patterns[patternIdx].groove;
    if (lastKey_ == "sw") {
      float swing = static_cast<float>(value);
      if (swing < 0.0f) swing = -1.0f;
      if (swing > 0.66f) swing = 0.66f;
      groove.swing = swing;
    } else if (lastKey_ == "hz") {
      float humanize = static_cast<float>(value);
      if (humanize < 0.0f) humanize = -1.0f;
      if (humanize > 1.0f) humanize = 1.0f;
      groove.humanize = humanize;
    }
    return;
  }
  if (path == Path::SynthPatternIndex) {
    int idx = stack_[stackSize_ - 1].index;
    if (idx >= 0 && idx < 2) synthPatternIndex_[idx] = static_cast<int>(value);
    return;
  }
  if (path == Path::SynthBankIndex) {
    int idx = stack_[stackSize_ - 1].index;
    if (idx >= 0 && idx < 2) synthBankIndex_[idx] = static_cast<int>(value);
    return;
  }
  if (path == Path::SynthStep) {
    int stepIdx = currentIndexFor(Path::SynthPattern);
    bool useBankB = inSynthBankB();
    int bankIdx = currentIndexFor(useBankB ? Path::SynthBBanks : Path::SynthABanks);
    if (bankIdx < 0) bankIdx = 0;
    int patternIdx = currentIndexFor(useBankB ? Path::SynthBBank : Path::SynthABank);
    if (stepIdx < 0 || stepIdx >= SynthPattern::kSteps ||
        patternIdx < 0 || patternIdx >= Bank<SynthPattern>::kPatterns ||
        bankIdx < 0 || bankIdx >= kBankCount) return;
    SynthPattern& pattern = useBankB ? target_.synthBBanks[bankIdx].patterns[patternIdx]
                                     : target_.synthABanks[bankIdx].patterns[patternIdx];
    if (lastKey_ == "note") {
      pattern.steps[stepIdx].note = static_cast<int>(value);
    } else if (lastKey_ == "slide") {
      pattern.steps[stepIdx].slide = value != 0;
    } else if (lastKey_ == "accent") {
      pattern.steps[stepIdx].accent = value != 0;
    } else if (lastKey_ == "vel") {
      int velocity = static_cast<int>(value);
      if (velocity < 0) velocity = 0;
      if (velocity > 127) velocity = 127;
      pattern.steps[stepIdx].velocity = static_cast<uint8_t>(velocity);
    } else if (lastKey_ == "tim") {
      int timing = static_cast<int>(value);
      if (timing < -23) timing = -23;
      if (timing > 23) timing = 23;
      pattern.steps[stepIdx].timing = static_cast<int8_t>(timing);
    } else if (lastKey_ == "prb") {
      pattern.steps[stepIdx].probability = clampProbability(static_cast<int>(value));
    } else if (lastKey_ == "fx") {
      pattern.steps[stepIdx].fx = static_cast<uint8_t>(value);
    } else if (lastKey_ == "fxp") {
      pattern.steps[stepIdx].fxParam = static_cast<uint8_t>(value);
    }
    return;
  }
  if (path == Path::GeneratorParams) {
    if (lastKey_ == "minNotes") target_.generatorParams.minNotes = static_cast<int>(value);
    else if (lastKey_ == "maxNotes") target_.generatorParams.maxNotes = static_cast<int>(value);
    else if (lastKey_ == "minOctave") target_.generatorParams.minOctave = static_cast<int>(value);
    else if (lastKey_ == "maxOctave") target_.generatorParams.maxOctave = static_cast<int>(value);
    else if (lastKey_ == "swingAmount") target_.generatorParams.swingAmount = static_cast<float>(value);
    else if (lastKey_ == "velocityRange") target_.generatorParams.velocityRange = static_cast<float>(value);
    else if (lastKey_ == "ghostNoteProbability") target_.generatorParams.ghostNoteProbability = static_cast<float>(value);
    else if (lastKey_ == "microTimingAmount") target_.generatorParams.microTimingAmount = static_cast<float>(value);
    else if (lastKey_ == "scaleRoot") target_.generatorParams.scaleRoot = static_cast<int>(value);
    else if (lastKey_ == "scale") target_.generatorParams.scale = static_cast<ScaleType>(static_cast<int>(value));
    return;
  }
  if (path == Path::SynthParam) {
    int synthIdx = currentIndexFor(Path::SynthParams);
    if (synthIdx < 0 || synthIdx >= 2) return;
    legacySynthParametersPresent_[synthIdx] = true;
    float fval = static_cast<float>(value);
    if (lastKey_ == "cutoff") {
      synthParameters_[synthIdx].cutoff = fval;
    } else if (lastKey_ == "resonance") {
      synthParameters_[synthIdx].resonance = fval;
    } else if (lastKey_ == "envAmount") {
      synthParameters_[synthIdx].envAmount = fval;
    } else if (lastKey_ == "envDecay") {
      synthParameters_[synthIdx].envDecay = fval;
    } else if (lastKey_ == "oscType") {
      synthParameters_[synthIdx].oscType = static_cast<int>(value);
    }
    return;
  }
  if (path == Path::TrackVolumes) {
    int idx = stack_[stackSize_ - 1].index;
    if (idx >= 0 && idx < (int)VoiceId::Count) {
      target_.trackVolumes[idx] = static_cast<float>(value);
    }
    return;
  }
  if (path == Path::State) {
    if (lastKey_ == "learnBank") {
      target_.learnBank = value>=0 && value<6 ? value : 0;
      return;
    }
    if (lastKey_ == "liveView") {
      target_.liveView = SongLive::View::decode(value);
      return;
    }
    if (lastKey_ == "learnProfile") {
      target_.learnProfile = value == 1 ? 1 : 0;
      return;
    }
    if (lastKey_ == "tbGlide") {
      LiveGlide::unpack(value,target_.tbGlide);
      return;
    }
    if (lastKey_ == "midiOutDest") {
      // Only an exact known value is kept; anything else is USB+DIN. The
      // range is checked on the double first: casting an out-of-range or NaN
      // double to int is undefined behaviour.
      int stored = -1;
      if (value >= 0.0 &&
          value < static_cast<double>(GroovePuterMidi::kMidiOutDestinationCount)) {
        const int whole = static_cast<int>(value);
        if (static_cast<double>(whole) == value) stored = whole;
      }
      target_.midiOutDest = static_cast<uint8_t>(
          GroovePuterMidi::midiOutDestinationFromStored(stored));
      return;
    }
    if (lastKey_ == "bpm") {
      bpm_ = static_cast<float>(value);
      return;
    }
    if (lastKey_ == "songPosition") {
      songPosition_ = static_cast<int>(value);
      return;
    }
    if (lastKey_ == "songMode") {
      songMode_ = value != 0;
      return;
    }
    if (lastKey_ == "loopStart") {
      loopStartRow_ = static_cast<int>(value);
      return;
    }
    if (lastKey_ == "loopEnd") {
      loopEndRow_ = static_cast<int>(value);
      return;
    }
    if (lastKey_ == "masterVolume") {
      target_.masterVolume = static_cast<float>(value);
      return;
    }
    int intValue = static_cast<int>(value);
    if (lastKey_ == "drumPatternIndex") {
      drumPatternIndex_ = intValue;
    } else if (lastKey_ == "drumBankIndex") {
      drumBankIndex_ = intValue;
    } else if (lastKey_ == "synthPatternIndex") {
      synthPatternIndex_[0] = intValue;
    } else if (lastKey_ == "songMark0" || lastKey_ == "songMark1" ||
               lastKey_ == "songMark2" || lastKey_ == "songMark3") {
      const int index = lastKey_[8] - '0';
      target_.songMarks[index] = static_cast<int16_t>(
          intValue < -1 ? -1 : (intValue > 127 ? 127 : intValue));
    } else if (lastKey_ == "activeSongSlot") {
      target_.activeSongSlot = intValue;
      if (target_.activeSongSlot < 0) target_.activeSongSlot = 0;
      if (target_.activeSongSlot > 1) target_.activeSongSlot = 1;
    } else if (lastKey_ == "synthBankIndex") {
      synthBankIndex_[0] = intValue;
    }
    return;
  }
  if (path == Path::DrumFX) {
    float f = static_cast<float>(value);
    if (lastKey_ == "comp") target_.drumFX.compression = f;
    else if (lastKey_ == "tAtt") target_.drumFX.transientAttack = f;
    else if (lastKey_ == "tSus") target_.drumFX.transientSustain = f;
    else if (lastKey_ == "rMix") target_.drumFX.reverbMix = f;
    else if (lastKey_ == "rDec") target_.drumFX.reverbDecay = f;
    return;
  }
  if (path == Path::Vocal) {
    if (lastKey_ == "pch") target_.vocal.pitch = static_cast<float>(value);
    else if (lastKey_ == "spd") target_.vocal.speed = static_cast<float>(value);
    else if (lastKey_ == "rob") target_.vocal.robotness = static_cast<float>(value);
    else if (lastKey_ == "vol") target_.vocal.volume = static_cast<float>(value);
    return;
  }
  if (path == Path::SamplerPad) {
    int padIdx = currentIndexFor(Path::SamplerPads);
    if (padIdx >= 0 && padIdx < 16) {
      if (lastKey_ == "id") target_.samplerPads[padIdx].sampleId = static_cast<uint32_t>(value);
      else if (lastKey_ == "vol") target_.samplerPads[padIdx].volume = static_cast<float>(value);
      else if (lastKey_ == "pch") target_.samplerPads[padIdx].pitch = static_cast<float>(value);
      else if (lastKey_ == "str") target_.samplerPads[padIdx].startFrame = static_cast<uint32_t>(value);
      else if (lastKey_ == "end") target_.samplerPads[padIdx].endFrame = static_cast<uint32_t>(value);
      else if (lastKey_ == "chk") target_.samplerPads[padIdx].chokeGroup = static_cast<uint8_t>(value);
    }
    return;
  }
  if (path == Path::Tape) {
    if (lastKey_ == "mode") {
      int m = static_cast<int>(value);
      if (m >= 0 && m <= 3) target_.tape.mode = static_cast<TapeMode>(m);
    } else if (lastKey_ == "preset") {
      int p = static_cast<int>(value);
      if (p >= 0 && p < static_cast<int>(TapePreset::Count)) {
        target_.tape.preset = static_cast<TapePreset>(p);
      }
    } else if (lastKey_ == "speed") {
      int s = static_cast<int>(value);
      if (s >= 0 && s <= 2) target_.tape.speed = static_cast<uint8_t>(s);
    } else if (lastKey_ == "wow") {
      int v = static_cast<int>(value);
      target_.tape.macro.wow = static_cast<uint8_t>(v < 0 ? 0 : v > 100 ? 100 : v);
    } else if (lastKey_ == "age") {
      int v = static_cast<int>(value);
      target_.tape.macro.age = static_cast<uint8_t>(v < 0 ? 0 : v > 100 ? 100 : v);
    } else if (lastKey_ == "sat") {
      int v = static_cast<int>(value);
      target_.tape.macro.sat = static_cast<uint8_t>(v < 0 ? 0 : v > 100 ? 100 : v);
    } else if (lastKey_ == "tone") {
      int v = static_cast<int>(value);
      target_.tape.macro.tone = static_cast<uint8_t>(v < 0 ? 0 : v > 100 ? 100 : v);
    } else if (lastKey_ == "crush") {
      int v = static_cast<int>(value);
      target_.tape.macro.crush = static_cast<uint8_t>(v < 0 ? 0 : v > 3 ? 3 : v);
    } else if (lastKey_ == "vol") {
      target_.tape.looperVolume = static_cast<float>(value);
    } else if (lastKey_ == "space") {
      target_.tape.space = static_cast<uint8_t>(value);
    } else if (lastKey_ == "movement") {
      target_.tape.movement = static_cast<uint8_t>(value);
    } else if (lastKey_ == "groove") {
      target_.tape.groove = static_cast<uint8_t>(value);
    }
    return;
  }
  if (path == Path::LedColorArray) {
    int idx = stack_[stackSize_ - 1].index;
    if (idx == 0) target_.led.color.r = static_cast<uint8_t>(value);
    else if (idx == 1) target_.led.color.g = static_cast<uint8_t>(value);
    else if (idx == 2) target_.led.color.b = static_cast<uint8_t>(value);
    return;
  }
  if (path == Path::Led) {
    if (lastKey_ == "mode") target_.led.mode = static_cast<LedMode>(static_cast<int>(value));
    else if (lastKey_ == "src") target_.led.source = static_cast<LedSource>(static_cast<int>(value));
    else if (lastKey_ == "bri") target_.led.brightness = static_cast<uint8_t>(value);
    else if (lastKey_ == "fls") target_.led.flashMs = static_cast<uint16_t>(value);
  } else if (path == Path::Vocal) {
    if (lastKey_ == "pch") target_.vocal.pitch = value;
    else if (lastKey_ == "spd") target_.vocal.speed = value;
    else if (lastKey_ == "rob") target_.vocal.robotness = value;
    else if (lastKey_ == "vol") target_.vocal.volume = value;
  } else if (path == Path::Root) {
    if (lastKey_ == "mode") {
      int m = static_cast<int>(value);
      if (m < 0) m = 0;
      if (m > 4) m = 4;
      target_.mode = static_cast<GrooveboxMode>(m);
    } else if (lastKey_ == "flv") {
      int v = static_cast<int>(value);
      if (v < 0) v = 0;
      if (v > 4) v = 4;
      target_.grooveFlavor = static_cast<uint8_t>(v);
    }
    return;
  }
}

void SceneJsonObserver::handlePrimitiveBool(bool value) {
  if (dxField() || songExportMapField() || drumToneField()) { error_ = true; return; }
  if (error_ || stackSize_ == 0) return;
  Path path = stack_[stackSize_ - 1].path;
  // The streaming writer keeps project state in "state"; the older document
  // writer placed this value at the root. Accept both layouts.
  if ((path == Path::Root || path == Path::State) &&
      lastKey_ == "samplerEnabled") {
    target_.samplerEnabled = value;
    return;
  }
  if (path == Path::Song) {
      if (lastKey_ == "reverse") {
          int songIdx = 0;
          if (stackSize_ >= 2 && stack_[stackSize_-2].path == Path::Songs) {
              songIdx = stack_[stackSize_-2].index;
          }
          if (songIdx >= 0 && songIdx <= 1) {
              target_.songs[songIdx].reverse = value;
          }
      }
      return;
  }
  if (path == Path::Feel) {
    if (lastKey_ == "lofi") target_.feel.lofiEnabled = value;
    else if (lastKey_ == "drive") target_.feel.driveEnabled = value;
    else if (lastKey_ == "tape") target_.feel.tapeEnabled = value;
    return;
  }
  if (path == Path::Genre) {
    if (lastKey_ == "regen") target_.genre.regenerateOnApply = value;
    else if (lastKey_ == "tempo") target_.genre.applyTempoOnApply = value;
    else if (lastKey_ == "hma") target_.genre.harmonicAuto = value;
    else if (lastKey_ == "cur" || lastKey_ == "curated" ||
             lastKey_ == "sound" || lastKey_ == "snd") {
      // Legacy TEXTURE policy values are decode-only.
    }
    return;
  }
  if (path == Path::GeneratorParams) {
    if (lastKey_ == "preferDownbeats") target_.generatorParams.preferDownbeats = value;
    else if (lastKey_ == "scaleQuantize") target_.generatorParams.scaleQuantize = value;
    return;
  }
  if (path == Path::DrumHitArray || path == Path::DrumAccentArray) {
    int bankIdx = currentIndexFor(Path::DrumBanks);
    if (bankIdx < 0) bankIdx = 0;
    int patternIdx = currentIndexFor(Path::DrumBank);
    int voiceIdx = currentIndexFor(Path::DrumPatternSet);
    int stepIdx = stack_[stackSize_ - 1].index;
    if (patternIdx < 0 || patternIdx >= Bank<DrumPatternSet>::kPatterns ||
        voiceIdx < 0 || voiceIdx >= DrumPatternSet::kVoices ||
        stepIdx < 0 || stepIdx >= DrumPattern::kSteps ||
        bankIdx < 0 || bankIdx >= kBankCount) return;
    DrumStep& step = target_.drumBanks[bankIdx].patterns[patternIdx].voices[voiceIdx].steps[stepIdx];
    if (path == Path::DrumHitArray) {
      step.hit = value;
    } else {
      step.accent = value;
    }
    return;
  }

  if (path == Path::MuteDrums) {
    int muteIdx = stack_[stackSize_ - 1].index;
    if (muteIdx < 0 || muteIdx >= DrumPatternSet::kVoices) return;
    drumMute_[muteIdx] = value;
    return;
  }

  if (path == Path::MuteSynth) {
    int muteIdx = stack_[stackSize_ - 1].index;
    if (muteIdx < 0 || muteIdx >= 2) return;
    synthMute_[muteIdx] = value;
    return;
  }
  if (path == Path::SynthDistortion) {
    int idx = stack_[stackSize_ - 1].index;
    if (idx < 0 || idx >= 2) return;
    synthDistortion_[idx] = value;
    return;
  }
  if (path == Path::SynthDelay) {
    int idx = stack_[stackSize_ - 1].index;
    if (idx < 0 || idx >= 2) return;
    synthDelay_[idx] = value;
    return;
  }

  if (path == Path::SynthStep) {
    int stepIdx = currentIndexFor(Path::SynthPattern);
    bool useBankB = inSynthBankB();
    int bankIdx = currentIndexFor(useBankB ? Path::SynthBBanks : Path::SynthABanks);
    if (bankIdx < 0) bankIdx = 0;
    int patternIdx = currentIndexFor(useBankB ? Path::SynthBBank : Path::SynthABank);
    if (patternIdx < 0 || patternIdx >= Bank<SynthPattern>::kPatterns ||
        stepIdx < 0 || stepIdx >= SynthPattern::kSteps ||
        bankIdx < 0 || bankIdx >= kBankCount) return;
    SynthPattern& pattern = useBankB ? target_.synthBBanks[bankIdx].patterns[patternIdx]
                                     : target_.synthABanks[bankIdx].patterns[patternIdx];
    if (lastKey_ == "slide") {
      pattern.steps[stepIdx].slide = value;
    } else if (lastKey_ == "accent") {
      pattern.steps[stepIdx].accent = value;
    } else if (lastKey_ == "ghost") {
      pattern.steps[stepIdx].ghost = value;
    }
    return;
  }

  if (path == Path::State && lastKey_ == "songMode") {
    songMode_ = value;
  } else if (path == Path::State && lastKey_ == "loopMode") {
    loopMode_ = value;
  }

  if (path == Path::SamplerPad) {
    int padIdx = currentIndexFor(Path::SamplerPads);
    if (padIdx >= 0 && padIdx < 16) {
      if (lastKey_ == "rev") target_.samplerPads[padIdx].reverse = value;
      else if (lastKey_ == "lop") target_.samplerPads[padIdx].loop = value;
    }
  }
}

void SceneJsonObserver::onNumber(int value) { handlePrimitiveNumber(static_cast<double>(value), true); }

void SceneJsonObserver::onNumber(double value) { handlePrimitiveNumber(value, false); }

void SceneJsonObserver::onBool(bool value) { handlePrimitiveBool(value); }

void SceneJsonObserver::onNull() { if (dxField() || songExportMapField() || drumToneField()) error_ = true; }

void SceneJsonObserver::onString(const std::string& value) {
  if (error_ || stackSize_ == 0) return;
  if (stack_[stackSize_ - 1].path == Path::DxMelodies) {
    error_ = !decodeDxMelody(value.data(), value.size(), target_.dxMelodies);
    return;
  }
  if (dxField() || drumToneField()) { error_ = true; return; }
  if (songExportMapField()) {
    error_ = !decodeSongExportMap(value.data(), value.size(), target_.songExportMap);
    return;
  }
  const Context& context = stack_[stackSize_ - 1];
  if (context.type == Context::Type::Object) {
    // Handle object keys that expect string values
    if (context.path == Path::State && lastKey_ == "fxBank1") {
      target_.liveFx.decode(value);
    } else if (context.path == Path::State && lastKey_ == "knobMotion") {
      if(value.size()<=2060) target_.knobMotion=value;
    } else if (context.path == Path::State && lastKey_ == "soundBank") {
      if (value.size() <= 8192) target_.soundBank = value;
    } else if (context.path == Path::State && lastKey_ == "drumEngine") {
      drumEngineName_ = value;
    } else if (context.path == Path::SynthState && lastKey_ == "aType") {
      synthPatch_[0].engineName = value;
    } else if (context.path == Path::SynthState && lastKey_ == "bType") {
      synthPatch_[1].engineName = value;
    } else if (context.path == Path::CustomPhrase) {
      int idx = context.index; // This index would be from a parent array, if CustomPhrase was an array of objects
      if (idx >= 0 && idx < Scene::kMaxCustomPhrases) {
        std::strncpy(target_.customPhrases[idx], value.c_str(), Scene::kMaxPhraseLength - 1);
        target_.customPhrases[idx][Scene::kMaxPhraseLength - 1] = '\0';
      }
    }
  } else if (context.type == Context::Type::Array) {
    // Handle array elements that expect string values
    if (context.path == Path::CustomPhrases) { // This is the array of custom phrases
      int idx = context.index;
      if (idx >= 0 && idx < Scene::kMaxCustomPhrases) {
        std::strncpy(target_.customPhrases[idx], value.c_str(), Scene::kMaxPhraseLength - 1);
        target_.customPhrases[idx][Scene::kMaxPhraseLength - 1] = '\0';
      }
    } else if (context.path == Path::SynthEngines) {
      int idx = context.index;
      if (idx >= 0 && idx < 2) {
        synthEngineNames_[idx] = value;
      }
    }
  }
}

void SceneJsonObserver::onObjectKey(const std::string& key) { lastKey_ = key; }

void SceneJsonObserver::onObjectValueStart() {}

void SceneJsonObserver::onObjectValueEnd() {
  if (error_) return;
  if (stackSize_ > 0 && stack_[stackSize_ - 1].type == Context::Type::Array) {
    ++stack_[stackSize_ - 1].index;
  }
}

bool SceneJsonObserver::hadError() const { return error_; }

int SceneJsonObserver::drumPatternIndex() const { return drumPatternIndex_; }

int SceneJsonObserver::synthPatternIndex(int synthIdx) const {
  int idx = synthIdx < 0 ? 0 : synthIdx > 1 ? 1 : synthIdx;
  return synthPatternIndex_[idx];
}

int SceneJsonObserver::drumBankIndex() const { return drumBankIndex_; }

int SceneJsonObserver::synthBankIndex(int synthIdx) const {
  int idx = synthIdx < 0 ? 0 : synthIdx > 1 ? 1 : synthIdx;
  return synthBankIndex_[idx];
}

bool SceneJsonObserver::drumMute(int idx) const {
  if (idx < 0) return drumMute_[0];
  if (idx >= DrumPatternSet::kVoices) return drumMute_[DrumPatternSet::kVoices - 1];
  return drumMute_[idx];
}

bool SceneJsonObserver::synthMute(int idx) const {
  int clamped = idx < 0 ? 0 : idx > 1 ? 1 : idx;
  return synthMute_[clamped];
}

bool SceneJsonObserver::synthDistortionEnabled(int idx) const {
  int clamped = idx < 0 ? 0 : idx > 1 ? 1 : idx;
  return synthDistortion_[clamped];
}

bool SceneJsonObserver::synthDelayEnabled(int idx) const {
  int clamped = idx < 0 ? 0 : idx > 1 ? 1 : idx;
  return synthDelay_[clamped];
}

const SynthParameters& SceneJsonObserver::synthParameters(int synthIdx) const {
  int clamped = synthIdx < 0 ? 0 : synthIdx > 1 ? 1 : synthIdx;
  return synthParameters_[clamped];
}

bool SceneJsonObserver::legacySynthParametersPresent(int synthIdx) const {
  int clamped = synthIdx < 0 ? 0 : synthIdx > 1 ? 1 : synthIdx;
  return legacySynthParametersPresent_[clamped];
}

bool SceneJsonObserver::hasVersionedSynthState() const {
  return synthStatePresent_ && !error_;
}

const PersistedSynthPatch& SceneJsonObserver::synthPatch(int synthIdx) const {
  int clamped = synthIdx < 0 ? 0 : synthIdx > 1 ? 1 : synthIdx;
  return synthPatch_[clamped];
}

float SceneJsonObserver::bpm() const { return bpm_; }

const Song& SceneJsonObserver::song() const { return target_.songs[0]; }

bool SceneJsonObserver::hasSong() const { return hasSong_; }

bool SceneJsonObserver::songMode() const { return songMode_; }

int SceneJsonObserver::songPosition() const { return songPosition_; }

bool SceneJsonObserver::loopMode() const { return loopMode_; }

int SceneJsonObserver::loopStartRow() const { return loopStartRow_; }

int SceneJsonObserver::loopEndRow() const { return loopEndRow_; }

const std::string& SceneJsonObserver::drumEngineName() const { return drumEngineName_; }
const std::string& SceneJsonObserver::synthEngineName(int synthIdx) const {
  int idx = synthIdx < 0 ? 0 : synthIdx > 1 ? 1 : synthIdx;
  return synthEngineNames_[idx];
}

GrooveboxMode SceneJsonObserver::mode() const { return target_.mode; }

// Main processing scene (static to avoid heap fragmentation)
static Scene g_mainScene;
static uint8_t g_sceneReplaceGeneration = 0;

uint8_t SceneManager::replaceGeneration() { return g_sceneReplaceGeneration; }
void SceneManager::markSceneReplaced() {
  ++g_sceneReplaceGeneration;
  GroovePuterUndo::undoOwner().clear();
}

SceneManager::SceneManager() : scene_(&g_mainScene) {
  PatternPagingService::ensureDirectory();
}

void SceneManager::loadDefaultScene() {
  markSceneReplaced();
  scene_->dx = DxTrack{};
  scene_->dxKnobs = Scene::kDefaultDxKnobs;
  scene_->songExportMap = {};
  drumPatternIndex_ = 0;
  drumBankIndex_ = 0;
  synthPatternIndex_[0] = 0;
  synthPatternIndex_[1] = 0;
  synthBankIndex_[0] = 0;
  synthBankIndex_[1] = 0;
  for (int i = 0; i < DrumPatternSet::kVoices; ++i) drumMute_[i] = false;
  synthMute_[0] = false;
  synthMute_[1] = false;
  synthDistortion_[0] = false;
  synthDistortion_[1] = false;
  synthDelay_[0] = false;
  synthDelay_[1] = false;
  synthParameters_[0] = SynthParameters();
  synthParameters_[1] = SynthParameters();
  legacySynthParametersPresent_[0] = false;
  legacySynthParametersPresent_[1] = false;
  clearVersionedSynthState();
  drumEngineName_ = "808";
  synthEngineNames_[0] = "TB303";
  synthEngineNames_[1] = "TB303";
  setBpm(70.0f);
  songMode_ = true;
  loopMode_ = true;
  loopStartRow_ = 0;
  loopEndRow_ = 7;
  mode_ = GrooveboxMode::Minimal;
  grooveFlavor_ = 0;
  currentPageIndex_ = 0;
  scene_->grooveFlavor = 0;
  setMidiOutDestination(static_cast<int>(GroovePuterMidi::kDefaultMidiOutDestination));
  applyNewSceneMix(*scene_);  // mix C, new scenes only (loaders keep 1.0)
  applyNewSceneHarmony(*scene_);  // HARMONY AUTO, new scenes only (loaders keep the file)
  scene_->activeSongSlot = 0;
  for (int16_t& mark : scene_->songMarks) mark = -1;
  PhraseCore::reset(scene_->phraseBank);
  for (int i = 0; i < 2; ++i) {
      clearSongData(scene_->songs[i]);
      scene_->songs[i].length = 1;
      scene_->songs[i].positions[0].patterns[0] = 0;
      scene_->songs[i].positions[0].patterns[1] = 0;
      scene_->songs[i].positions[0].patterns[2] = 0;
      scene_->songs[i].positions[0].patterns[3] = -1;
      scene_->songs[i].reverse = false;
  }

  for (int voice = 0; voice < Scene::kMaterialVoices; ++voice) {
    for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
      scene_->materialSlots[voice][slot] = GroovePuterMaterial::MaterialSlotDescriptor{};
    }
  }

  for (int b = 0; b < kBankCount; ++b) {
    for (int i = 0; i < Bank<DrumPatternSet>::kPatterns; ++i) {
      for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
        clearDrumPattern(scene_->drumBanks[b].patterns[i].voices[v]);
      }
    }
    for (int i = 0; i < Bank<SynthPattern>::kPatterns; ++i) {
      clearSynthPattern(scene_->synthABanks[b].patterns[i]);
      clearSynthPattern(scene_->synthBBanks[b].patterns[i]);
    }
  }

  bool kick[DrumPattern::kSteps] = {true,  true,  false, true,  false, true,
                                    true,  false, true,  false, false, false,
                                    true,  false, false, false};

  bool snare[DrumPattern::kSteps] = {false, false, false, false, false, true,
                                     false, false, false, false, false, false,
                                     false, false, false, false};

  bool hat[DrumPattern::kSteps] = {true, false, true, false, true, false, true, false,
                                   true, false, true, false, true, false, true, false};

  bool openHat[DrumPattern::kSteps] = {false, false, false, true,  false, false, false, false,
                                       false, false, false, true,  false, false, false, false};

  bool midTom[DrumPattern::kSteps] = {false, false, false, false, true,  false, false, false,
                                      false, false, false, false, true,  false, false, false};

  bool highTom[DrumPattern::kSteps] = {false, false, false, false, false, false, true,  false,
                                       false, false, false, false, false, false, true,  false};

  bool rim[DrumPattern::kSteps] = {false, false, false, false, false, true,  false, false,
                                   false, false, false, false, false, true,  false, false};

  bool clap[DrumPattern::kSteps] = {false, false, false, false, false, false, false, false,
                                    false, false, false, false, true,  false, false, false};

  // Pattern 0: Intro (A-1)
  auto& introA = scene_->synthABanks[0].patterns[0];
  auto& introB = scene_->synthBBanks[0].patterns[0];
  for (int i = 0; i < 16; ++i) { introA.steps[i].accent = false; introB.steps[i].note = -1; }
  introA.steps[0].note = 64;  // E4
  introA.steps[1].note = 64;  // E4
  introA.steps[3].note = 64;  // E4
  introA.steps[5].note = 60;  // C4
  introA.steps[6].note = 64;  // E4
  introA.steps[8].note = 67;  // G4
  introA.steps[8].accent = true;
  introA.steps[12].note = 55; // G3
  introB.steps[0].note = 52;  // E3
  introB.steps[1].note = 52;
  introB.steps[3].note = 52;
  introB.steps[5].note = 48;  // C3
  introB.steps[6].note = 52;
  introB.steps[8].note = 43;  // G2
  introB.steps[12].note = 31; // G1

  // Pattern 1: Main Theme Part A (A-2 / B-2)
  auto& themeA_1 = scene_->synthABanks[0].patterns[1];
  auto& themeB_1 = scene_->synthBBanks[0].patterns[1];
  int8_t notesA1[16] = {60, -1, 55, -1, 52, -1, 57, -1, 59, -1, 58, 57, -1, 55, 64, 67};
  for (int i = 0; i < 16; ++i) {
      themeA_1.steps[i].note = notesA1[i];
      themeA_1.steps[i].accent = (notesA1[i] != -1);
      // Bass for A-1 (C-G-C-G hits)
      if (i == 0 || i == 8) themeB_1.steps[i].note = 48; // C2
      else if (i == 4 || i == 12) themeB_1.steps[i].note = 43; // G1
      else themeB_1.steps[i].note = -1;
  }

  // Pattern 2: Main Theme Part B (A-3 / B-3)
  auto& themeA_2 = scene_->synthABanks[0].patterns[2];
  auto& themeB_2 = scene_->synthBBanks[0].patterns[2];
  int8_t notesA2[16] = {69, -1, 65, 67, -1, 64, -1, 60, 62, 59, -1, -1, -1, -1, -1, -1};
  for (int i = 0; i < 16; ++i) {
      themeA_2.steps[i].note = notesA2[i];
      themeA_2.steps[i].accent = (notesA2[i] != -1);
      // Bass for A-2 (F-C-G)
      if (i == 0) themeB_2.steps[i].note = 41; // F1
      else if (i == 4) themeB_2.steps[i].note = 48; // C2
      else if (i == 8) themeB_2.steps[i].note = 43; // G1
      else themeB_2.steps[i].note = -1;
  }

  // Pattern 3: Ending/Trill (A-4 / B-4)
  auto& themeA_3 = scene_->synthABanks[0].patterns[3];
  auto& themeB_3 = scene_->synthBBanks[0].patterns[3];
  int8_t notesA3[16] = {-1, 67, 66, 65, 63, -1, 64, -1, 56, 57, 60, -1, 57, 60, 62, -1};
  for (int i = 0; i < 16; ++i) {
      themeA_3.steps[i].note = notesA3[i];
      themeA_3.steps[i].accent = (notesA3[i] != -1);
      if (i % 4 == 0) themeB_3.steps[i].note = 36; // C1
      else themeB_3.steps[i].note = -1;
  }

  // Patterns 4..7: variations/copies so full A-1..A-8 and B-1..B-8 are usable.
  scene_->synthABanks[0].patterns[4] = scene_->synthABanks[0].patterns[0];
  scene_->synthABanks[0].patterns[5] = scene_->synthABanks[0].patterns[1];
  scene_->synthABanks[0].patterns[6] = scene_->synthABanks[0].patterns[2];
  scene_->synthABanks[0].patterns[7] = scene_->synthABanks[0].patterns[3];
  scene_->synthBBanks[0].patterns[4] = scene_->synthBBanks[0].patterns[0];
  scene_->synthBBanks[0].patterns[5] = scene_->synthBBanks[0].patterns[1];
  scene_->synthBBanks[0].patterns[6] = scene_->synthBBanks[0].patterns[2];
  scene_->synthBBanks[0].patterns[7] = scene_->synthBBanks[0].patterns[3];

  // Tiny variation for second half so cycle feels longer than a strict copy.
  scene_->synthABanks[0].patterns[4].steps[8].accent = true;
  scene_->synthABanks[0].patterns[5].steps[15].accent = true;
  scene_->synthABanks[0].patterns[6].steps[0].accent = true;
  scene_->synthABanks[0].patterns[7].steps[14].accent = true;

  // Song Sequence
  scene_->songs[0].length = 8;
  for (int p = 0; p < 8; ++p) {
    scene_->songs[0].positions[p].patterns[0] = p; // Synth A (Tracks A-1..A-8)
    scene_->songs[0].positions[p].patterns[1] = p; // Synth B (Tracks B-1..B-8)
    scene_->songs[0].positions[p].patterns[2] = 0; // Drums (DR-1 always)
    scene_->songs[0].positions[p].patterns[3] = -1; // VO off
  }

  for (int i = 0; i < DrumPattern::kSteps; ++i) {
    bool hatVal = hat[i];
    if (openHat[i]) {
      hatVal = false;
    }
    scene_->drumBanks[0].patterns[0].voices[0].steps[i].hit = kick[i];
    scene_->drumBanks[0].patterns[0].voices[0].steps[i].accent = kick[i];

    scene_->drumBanks[0].patterns[0].voices[1].steps[i].hit = snare[i];
    scene_->drumBanks[0].patterns[0].voices[1].steps[i].accent = snare[i];

    scene_->drumBanks[0].patterns[0].voices[2].steps[i].hit = hatVal;
    scene_->drumBanks[0].patterns[0].voices[2].steps[i].accent = hatVal;

    scene_->drumBanks[0].patterns[0].voices[3].steps[i].hit = openHat[i];
    scene_->drumBanks[0].patterns[0].voices[3].steps[i].accent = openHat[i];

    scene_->drumBanks[0].patterns[0].voices[4].steps[i].hit = midTom[i];
    scene_->drumBanks[0].patterns[0].voices[4].steps[i].accent = midTom[i];

    scene_->drumBanks[0].patterns[0].voices[5].steps[i].hit = highTom[i];
    scene_->drumBanks[0].patterns[0].voices[5].steps[i].accent = highTom[i];

    scene_->drumBanks[0].patterns[0].voices[6].steps[i].hit = rim[i];
    scene_->drumBanks[0].patterns[0].voices[6].steps[i].accent = rim[i];

    scene_->drumBanks[0].patterns[0].voices[7].steps[i].hit = clap[i];
    scene_->drumBanks[0].patterns[0].voices[7].steps[i].accent = clap[i];
  }
}

SceneManager SceneManager::prepareBlankScene() {
  Scene& scene = sceneTransactionScratch();
  clearSceneData(scene);
  SceneManager candidate(scene);
  candidate.resetBlankSceneState();
  // A zero-count versioned patch applies the engine defaults on load.
  candidate.hasVersionedSynthState_ = true;
  return candidate;
}

void SceneManager::publishBlankScene(SceneManager&& candidate) {
  *scene_ = *candidate.scene_;
  candidate.scene_ = scene_;
  *this = std::move(candidate);
  markSceneReplaced();
  setMidiOutDestination(scene_->midiOutDest);
}

void SceneManager::resetBlankSceneState() {
  scene_->dx = DxTrack{};
  scene_->dxKnobs = Scene::kDefaultDxKnobs;
  scene_->songExportMap = {};
  // New/Clear starts with no Melody payloads. Clear their descriptors
  // and identities as well, so the saved blank page has no dangling material.
  for (int voice = 0; voice < Scene::kMaterialVoices; ++voice) {
    for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
      scene_->materialSlots[voice][slot] = GroovePuterMaterial::MaterialSlotDescriptor{};
    }
  }
  drumPatternIndex_ = 0;
  drumBankIndex_ = 0;
  synthPatternIndex_[0] = 0;
  synthPatternIndex_[1] = 0;
  synthBankIndex_[0] = 0;
  synthBankIndex_[1] = 0;
  for (int i = 0; i < DrumPatternSet::kVoices; ++i) drumMute_[i] = false;
  synthMute_[0] = false;
  synthMute_[1] = false;
  synthDistortion_[0] = false;
  synthDistortion_[1] = false;
  synthDelay_[0] = false;
  synthDelay_[1] = false;
  synthParameters_[0] = SynthParameters();
  synthParameters_[1] = SynthParameters();
  legacySynthParametersPresent_[0] = false;
  legacySynthParametersPresent_[1] = false;
  clearVersionedSynthState();
  drumEngineName_ = "808";
  synthEngineNames_[0] = "TB303";
  synthEngineNames_[1] = "TB303";
  setBpm(120.0f); // Standard techno start
  songMode_ = false;
  loopMode_ = false;
  loopStartRow_ = 0;
  loopEndRow_ = 0;
  mode_ = GrooveboxMode::Minimal;
  grooveFlavor_ = 0;
  currentPageIndex_ = 0;
  scene_->grooveFlavor = 0;
  scene_->liveFx={};
  scene_->knobMotion.clear();
  scene_->learnBank=0;
  scene_->soundBank.clear();
  scene_->liveView = {};
  scene_->learnProfile = 255;
  for (auto& glide : scene_->tbGlide) glide = {};
  scene_->midiOutDest = static_cast<uint8_t>(GroovePuterMidi::kDefaultMidiOutDestination);
  applyNewSceneMix(*scene_);  // mix C, new scenes only (loaders keep 1.0)
  applyNewSceneHarmony(*scene_);  // HARMONY AUTO, new scenes only (loaders keep the file)
  scene_->activeSongSlot = 0;
  for (int16_t& mark : scene_->songMarks) mark = -1;
  PhraseCore::reset(scene_->phraseBank);
  for (int i = 0; i < 2; ++i) {
      clearSongData(scene_->songs[i]);
      scene_->songs[i].length = 1;
      scene_->songs[i].positions[0].patterns[3] = -1;
      scene_->songs[i].reverse = false;
  }
}

void SceneManager::wipeToZero() {
  markSceneReplaced();
  resetBlankSceneState();
  setMidiOutDestination(scene_->midiOutDest);
  for (int b = 0; b < kBankCount; ++b) {
    for (int i = 0; i < Bank<DrumPatternSet>::kPatterns; ++i) {
      clearDrumSet(scene_->drumBanks[b].patterns[i]);
    }
    for (int i = 0; i < Bank<SynthPattern>::kPatterns; ++i) {
      clearSynthPattern(scene_->synthABanks[b].patterns[i]);
      clearSynthPattern(scene_->synthBBanks[b].patterns[i]);
    }
  }
}

Scene& SceneManager::currentScene() { return *scene_; }

int SceneManager::findFirstFreePattern(int startIdx, SongTrack track, int length) const {
  int first = -1;
  PatternPlacement::inspect(*this, startIdx, length,
                            SongPatternMaterializer::maskForTrack(track), true, first);
  return first;
}

void SceneManager::setPage(int pageIndex) {
  if (pageIndex < 0 || pageIndex >= kMaxPages) return;
  if (pageIndex == currentPageIndex_ || !scene_) return;

  const int previousPage = currentPageIndex_;
  if (!PatternPagingService::savePage(previousPage, *scene_)) return;

  if (PatternPagingService::pageExists(pageIndex)) {
    if (!PatternPagingService::loadPage(pageIndex, *scene_)) return;
  } else {
    PatternPagingService::initializeEmptyPage(*scene_);
    if (!PatternPagingService::savePage(pageIndex, *scene_)) {
      PatternPagingService::loadPage(previousPage, *scene_);
      return;
    }
  }
  currentPageIndex_ = pageIndex;
}

bool SceneManager::saveCurrentPage() const {
  if (!scene_) return false;
  return PatternPagingService::savePage(currentPageIndex_, *scene_);
}

bool SceneManager::loadCurrentPage() {
  if (!scene_) return false;
  return PatternPagingService::loadPage(currentPageIndex_, *scene_);
}

const Scene& SceneManager::currentScene() const { return *scene_; }

const DrumPatternSet& SceneManager::getCurrentDrumPattern() const {
  int bank = clampBankIndex(drumBankIndex_);
  return scene_->drumBanks[bank].patterns[clampPatternIndex(drumPatternIndex_)];
}

DrumPatternSet& SceneManager::editCurrentDrumPattern() {
  int bank = clampBankIndex(drumBankIndex_);
  return scene_->drumBanks[bank].patterns[clampPatternIndex(drumPatternIndex_)];
}

const SynthPattern& SceneManager::getCurrentSynthPattern(int synthIndex) const {
  int idx = clampSynthIndex(synthIndex);
  int patternIndex = clampPatternIndex(synthPatternIndex_[idx]);
  int bank = clampBankIndex(synthBankIndex_[idx]);
  if (idx == 0) {
    return scene_->synthABanks[bank].patterns[patternIndex];
  }
  return scene_->synthBBanks[bank].patterns[patternIndex];
}

SynthPattern& SceneManager::editCurrentSynthPattern(int synthIndex) {
  int idx = clampSynthIndex(synthIndex);
  int patternIndex = clampPatternIndex(synthPatternIndex_[idx]);
  int bank = clampBankIndex(synthBankIndex_[idx]);
  if (idx == 0) {
    return scene_->synthABanks[bank].patterns[patternIndex];
  }
  return scene_->synthBBanks[bank].patterns[patternIndex];
}

const SynthPattern& SceneManager::getSynthPattern(int synthIndex, int patternIndex) const {
  int idx = clampSynthIndex(synthIndex);
  int pat = clampPatternIndex(patternIndex);
  int bank = clampBankIndex(synthBankIndex_[idx]);
  if (idx == 0) {
    return scene_->synthABanks[bank].patterns[pat];
  }
  return scene_->synthBBanks[bank].patterns[pat];
}

SynthPattern& SceneManager::editSynthPattern(int synthIndex, int patternIndex) {
  int idx = clampSynthIndex(synthIndex);
  int pat = clampPatternIndex(patternIndex);
  int bank = clampBankIndex(synthBankIndex_[idx]);
  if (idx == 0) {
    return scene_->synthABanks[bank].patterns[pat];
  }
  return scene_->synthBBanks[bank].patterns[pat];
}

const DrumPatternSet& SceneManager::getDrumPatternSet(int patternIndex) const {
  int pat = clampPatternIndex(patternIndex);
  int bank = clampBankIndex(drumBankIndex_);
  return scene_->drumBanks[bank].patterns[pat];
}

DrumPatternSet& SceneManager::editDrumPatternSet(int patternIndex) {
  int pat = clampPatternIndex(patternIndex);
  int bank = clampBankIndex(drumBankIndex_);
  return scene_->drumBanks[bank].patterns[pat];
}

void SceneManager::setCurrentDrumPatternIndex(int idx) {
  drumPatternIndex_ = clampPatternIndex(idx);
}

void SceneManager::setCurrentSynthPatternIndex(int synthIdx, int idx) {
  int clampedSynth = clampSynthIndex(synthIdx);
  synthPatternIndex_[clampedSynth] = clampPatternIndex(idx);
}

int SceneManager::getCurrentDrumPatternIndex() const { return drumPatternIndex_; }

int SceneManager::getCurrentSynthPatternIndex(int synthIdx) const {
  int clampedSynth = clampSynthIndex(synthIdx);
  return synthPatternIndex_[clampedSynth];
}

void SceneManager::setDrumMute(int voiceIdx, bool mute) {
  int clampedVoice = clampIndex(voiceIdx, DrumPatternSet::kVoices);
  drumMute_[clampedVoice] = mute;
}

bool SceneManager::getDrumMute(int voiceIdx) const {
  int clampedVoice = clampIndex(voiceIdx, DrumPatternSet::kVoices);
  return drumMute_[clampedVoice];
}

void SceneManager::setSynthMute(int synthIdx, bool mute) {
  int clampedSynth = clampSynthIndex(synthIdx);
  synthMute_[clampedSynth] = mute;
}

bool SceneManager::getSynthMute(int synthIdx) const {
  int clampedSynth = clampSynthIndex(synthIdx);
  return synthMute_[clampedSynth];
}

void SceneManager::setSynthDistortionEnabled(int synthIdx, bool enabled) {
  int clampedSynth = clampSynthIndex(synthIdx);
  synthDistortion_[clampedSynth] = enabled;
}

bool SceneManager::getSynthDistortionEnabled(int synthIdx) const {
  int clampedSynth = clampSynthIndex(synthIdx);
  return synthDistortion_[clampedSynth];
}

void SceneManager::setSynthDelayEnabled(int synthIdx, bool enabled) {
  int clampedSynth = clampSynthIndex(synthIdx);
  synthDelay_[clampedSynth] = enabled;
}

bool SceneManager::getSynthDelayEnabled(int synthIdx) const {
  int clampedSynth = clampSynthIndex(synthIdx);
  return synthDelay_[clampedSynth];
}

void SceneManager::setSynthParameters(int synthIdx, const SynthParameters& params) {
  int clampedSynth = clampSynthIndex(synthIdx);
  synthParameters_[clampedSynth] = params;
}

const SynthParameters& SceneManager::getSynthParameters(int synthIdx) const {
  int clampedSynth = clampSynthIndex(synthIdx);
  return synthParameters_[clampedSynth];
}

void SceneManager::setLegacySynthParametersPresent(int synthIdx, bool present) {
  legacySynthParametersPresent_[clampSynthIndex(synthIdx)] = present;
}

bool SceneManager::legacySynthParametersPresent(int synthIdx) const {
  return legacySynthParametersPresent_[clampSynthIndex(synthIdx)];
}

void SceneManager::setSynthPatch(int synthIdx, const PersistedSynthPatch& patch) {
  const int idx = clampSynthIndex(synthIdx);
  synthPatch_[idx] = patch;
  if (synthPatch_[idx].paramCount > PersistedSynthPatch::kMaxParams) {
    synthPatch_[idx].paramCount = PersistedSynthPatch::kMaxParams;
  }
  hasVersionedSynthState_ = true;
}

const PersistedSynthPatch& SceneManager::getSynthPatch(int synthIdx) const {
  return synthPatch_[clampSynthIndex(synthIdx)];
}

void SceneManager::clearVersionedSynthState() {
  hasVersionedSynthState_ = false;
  synthPatch_[0] = PersistedSynthPatch();
  synthPatch_[1] = PersistedSynthPatch();
}

void SceneManager::setDrumEngineName(const std::string& name) { drumEngineName_ = name; }

const std::string& SceneManager::getDrumEngineName() const { return drumEngineName_; }

void SceneManager::setSynthEngineName(int synthIdx, const std::string& name) {
  int idx = clampSynthIndex(synthIdx);
  synthEngineNames_[idx] = name;
}

const std::string& SceneManager::getSynthEngineName(int synthIdx) const {
  int idx = clampSynthIndex(synthIdx);
  return synthEngineNames_[idx];
}

void SceneManager::setMode(GrooveboxMode mode) {
  int m = static_cast<int>(mode);
  if (m < 0) m = 0;
  if (m > 4) m = 4;
  mode = static_cast<GrooveboxMode>(m);
  mode_ = mode;
  scene_->mode = mode;
}

GrooveboxMode SceneManager::getMode() const {
  return mode_;
}

void SceneManager::setMidiOutDestination(int storedValue) {
  scene_->midiOutDest = static_cast<uint8_t>(
      GroovePuterMidi::midiOutDestinationFromStored(storedValue));
  requestCardputerMidiOutDestination(scene_->midiOutDest);
}

uint8_t SceneManager::midiOutDestination() const {
  return scene_->midiOutDest;
}

void SceneManager::setGrooveFlavor(int flavor) {
  if (flavor < 0) flavor = 0;
  if (flavor > 4) flavor = 4;
  grooveFlavor_ = flavor;
  scene_->grooveFlavor = static_cast<uint8_t>(flavor);
}

int SceneManager::getGrooveFlavor() const {
  return grooveFlavor_;
}


void SceneManager::setBpm(float bpm) {
  if (bpm < 10.0f) bpm = 10.0f;
  if (bpm > 250.0f) bpm = 250.0f;
  bpm_ = bpm;
}

float SceneManager::getBpm() const { return bpm_; }

const Song& SceneManager::song() const { return scene_->songs[scene_->activeSongSlot]; }
Song& SceneManager::editSong() { return scene_->songs[scene_->activeSongSlot]; }

int SceneManager::activeSongSlot() const { return scene_->activeSongSlot; }
void SceneManager::setActiveSongSlot(int slot) {
  if (slot < 0) slot = 0;
  if (slot > 1) slot = 1;
  scene_->activeSongSlot = slot;
}

void SceneManager::setSongPattern(int position, SongTrack track, int patternIndex) {
  int pos = position;
  if (pos < 0) pos = 0;
  if (pos >= Song::kMaxPositions) pos = Song::kMaxPositions - 1;
  int trackIdx = songTrackToIndex(track);
  if (trackIdx < 0 || trackIdx >= SongPosition::kTrackCount) return;
  Song& s = scene_->songs[scene_->activeSongSlot];

  if (pos >= s.length) {
    s.length = clampSongLength(pos + 1);
  }

  const int16_t newPattern = clampSongPatternIndex(patternIndex);
  if (trackIdx < 2 && s.positions[pos].patterns[trackIdx] != newPattern) {
    s.setStepsOverride(trackIdx, pos, false);  // a new slot starts following its type
  }
  s.positions[pos].patterns[trackIdx] = newPattern;
  // NOTE: Do NOT clamp `position` by current song length here.
  // It breaks multi-row write/fill when length==1 by collapsing writes to row 0.
  // Also do NOT call trimSongLength() here.
  // It was erasing the length we just set because it scans backwards
  // and can shrink past positions with only partial track data.
}

void SceneManager::clearSongPattern(int position, SongTrack track) {
  int pos = position;
  if (pos < 0) pos = 0;
  if (pos >= Song::kMaxPositions) pos = Song::kMaxPositions - 1;
  int trackIdx = songTrackToIndex(track);
  if (trackIdx < 0 || trackIdx >= SongPosition::kTrackCount) return;
  scene_->songs[scene_->activeSongSlot].positions[pos].patterns[trackIdx] = -1;
  if (trackIdx < 2) scene_->songs[scene_->activeSongSlot].setStepsOverride(trackIdx, pos, false);
  // Trim length only when saving, not on every edit
}

int SceneManager::songPattern(int position, SongTrack track) const {
  if (position < 0 || position >= Song::kMaxPositions) return -1;
  int trackIdx = songTrackToIndex(track);
  if (trackIdx < 0 || trackIdx >= SongPosition::kTrackCount) return -1;
  if (position >= scene_->songs[scene_->activeSongSlot].length) return -1;
  return clampSongPatternIndex(scene_->songs[scene_->activeSongSlot].positions[position].patterns[trackIdx]);
}

int SceneManager::songPatternAtSlot(int slot, int position, SongTrack track) const {
  if (slot < 0 || slot > 1) return -1;
  if (position < 0 || position >= Song::kMaxPositions) return -1;
  int trackIdx = songTrackToIndex(track);
  if (trackIdx < 0 || trackIdx >= SongPosition::kTrackCount) return -1;
  const Song& s = scene_->songs[slot];
  if (position >= s.length) return -1;
  return clampSongPatternIndex(s.positions[position].patterns[trackIdx]);
}

bool SceneManager::songCellStepsOverrideAtSlot(int slot, int position, int voice) const {
  if (slot < 0 || slot > 1) return false;
  if (position < 0 || position >= scene_->songs[slot].length) return false;
  return scene_->songs[slot].stepsOverrideAt(voice, position);
}

int SceneManager::songLengthAtSlot(int slot) const {
  if (slot < 0) slot = 0;
  if (slot > 1) slot = 1;
  int len = scene_->songs[slot].length;
  if (len < 1) len = 1;
  if (len > Song::kMaxPositions) len = Song::kMaxPositions;
  return len;
}

void SceneManager::setSongLength(int length) {
  int clamped = clampSongLength(length);
  scene_->songs[scene_->activeSongSlot].length = clamped;
  if (songPosition_ >= scene_->songs[scene_->activeSongSlot].length) songPosition_ = scene_->songs[scene_->activeSongSlot].length - 1;
  if (songPosition_ < 0) songPosition_ = 0;
  clampLoopRange();
}

int SceneManager::songLength() const {
  int len = scene_->songs[scene_->activeSongSlot].length;
  if (len < 1) len = 1;
  if (len > Song::kMaxPositions) len = Song::kMaxPositions;
  return len;
}

void SceneManager::setSongPosition(int position) {
  songPosition_ = clampSongPosition(position);
}

int SceneManager::getSongPosition() const {
  return clampSongPosition(songPosition_);
}

void SceneManager::setTrackVolume(int voiceIdx, float volume) {
  if (voiceIdx < 0 || voiceIdx >= static_cast<int>(VoiceId::Count)) return;
  if (volume < 0.0f) volume = 0.0f;
  if (volume > 1.5f) volume = 1.5f;
  scene_->trackVolumes[voiceIdx] = volume;
}

float SceneManager::getTrackVolume(int voiceIdx) const {
  if (voiceIdx >= 0 && voiceIdx < (int)VoiceId::Count) {
    return scene_->trackVolumes[voiceIdx];
  }
  return 1.0f;
}



void SceneManager::setSongMode(bool enabled) { songMode_ = enabled; }

bool SceneManager::songMode() const { return songMode_; }

void SceneManager::setLoopMode(bool enabled) {
  loopMode_ = enabled;
  if (loopMode_) {
    clampLoopRange();
  }
}

bool SceneManager::loopMode() const { return loopMode_; }

void SceneManager::setLoopRange(int startRow, int endRow) {
  loopStartRow_ = startRow;
  loopEndRow_ = endRow;
  clampLoopRange();
}

void SceneManager::setSongReverse(bool reverse) {
    scene_->songs[scene_->activeSongSlot].reverse = reverse;
}

bool SceneManager::isSongReverse() const {
    return scene_->songs[scene_->activeSongSlot].reverse;
}

bool SceneManager::isSongReverseAtSlot(int slot) const {
    if (slot < 0) slot = 0;
    if (slot > 1) slot = 1;
    return scene_->songs[slot].reverse;
}

void SceneManager::mergeSongs() {
  // Per-track merge: for each (row, track), prefer Active if it has data,
  // fall back to Other otherwise. This way a row with drums in A but no
  // bass still picks up B's bass, instead of skipping the whole row.
  int active = scene_->activeSongSlot;
  int other  = (active == 0) ? 1 : 0;

  Song&       a = scene_->songs[active];
  const Song& b = scene_->songs[other];

  int newLen = std::max(a.length, b.length);
  if (newLen > Song::kMaxPositions) newLen = Song::kMaxPositions;

  for (int i = 0; i < newLen; ++i) {
    if (!a.positions[i].dx && i < b.length) a.positions[i].dx = b.positions[i].dx;
    for (int t = 0; t < SongPosition::kTrackCount; ++t) {
      // Only write B's track data when A genuinely has nothing there.
      if (a.positions[i].patterns[t] < 0 && i < b.length) {
        a.positions[i].patterns[t] = b.positions[i].patterns[t];
        if (t < 2) a.setStepsOverride(t, i, b.stepsOverrideAt(t, i));
      }
    }
  }

  a.length = newLen;
  trimSongLength();
}

void SceneManager::alternateSongs() {
  // True interleave: weave A and B into a new sequence that is up to 2x
  // longer. Result[0]=A[0], Result[1]=B[0], Result[2]=A[1], Result[3]=B[1]…
  // This preserves the musical content of both slots in playback order.
  int active = scene_->activeSongSlot;
  int other  = (active == 0) ? 1 : 0;

  const Song a = scene_->songs[active]; // snapshot before we overwrite
  const Song& b = scene_->songs[other];

  int steps   = std::max(a.length, b.length);
  int newLen  = std::min(steps * 2, Song::kMaxPositions);

  Song& target = scene_->songs[active];

  for (int i = 0; i < steps; ++i) {
    int slotA = i * 2;       // even positions  → A's rows
    int slotB = i * 2 + 1;  // odd  positions  → B's rows

    if (slotA < Song::kMaxPositions) {
      target.positions[slotA] = (i < a.length)
          ? a.positions[i]
          : SongPosition{};  // pad with empty if A is shorter
    }

    if (slotB < Song::kMaxPositions) {
      target.positions[slotB] = (i < b.length)
          ? b.positions[i]
          : SongPosition{};  // pad with empty if B is shorter
    }
  }

  for (int v = 0; v < 2; ++v) {
    for (int i = 0; i < steps; ++i) {
      if (i * 2 < Song::kMaxPositions)
        target.setStepsOverride(v, i * 2, i < a.length && a.stepsOverrideAt(v, i));
      if (i * 2 + 1 < Song::kMaxPositions)
        target.setStepsOverride(v, i * 2 + 1, i < b.length && b.stepsOverrideAt(v, i));
    }
  }
  target.length = newLen;
  trimSongLength();
}

void SceneManager::insertSongRow(int position) {
    if (position < 0) position = 0;
    if (position >= Song::kMaxPositions) return;

    Song& song = editSong();
    int len = song.length;

    // Shift rows down
    int lastRow = std::min(len, Song::kMaxPositions - 1);
    for (int r = lastRow; r > position; --r) {
        song.positions[r] = song.positions[r - 1];
    }

    // Clear new row
    song.positions[position] = SongPosition{};
    song.insertOverrideRow(position);

    if (len < Song::kMaxPositions) {
        song.length = len + 1;
    }
}

void SceneManager::deleteSongRow(int position) {
    if (position < 0) return;

    Song& song = editSong();
    int len = song.length;
    if (len <= 0 || position >= len) return;

    // Shift rows up
    for (int r = position; r < len - 1; ++r) {
        song.positions[r] = song.positions[r + 1];
    }

    // Clear dangling last row
    int last = len - 1;
    song.positions[last] = SongPosition{};
    song.deleteOverrideRow(position);

    if (len > 1) {
        song.length = len - 1;
    }
}

int SceneManager::loopStartRow() const { return loopStartRow_; }

int SceneManager::loopEndRow() const { return loopEndRow_; }

void SceneManager::setCurrentBankIndex(int instrumentId, int bankIdx) {
  int clampedBank = clampBankIndex(bankIdx);
  if (instrumentId == 0) {
    drumBankIndex_ = clampedBank;
  } else {
    int synthIdx = clampSynthIndex(instrumentId - 1);
    synthBankIndex_[synthIdx] = clampedBank;
  }
}

int SceneManager::getCurrentBankIndex(int instrumentId) const {
  if (instrumentId == 0) return drumBankIndex_;
  int synthIdx = clampSynthIndex(instrumentId - 1);
  return synthBankIndex_[synthIdx];
}

void SceneManager::setDrumStep(int voiceIdx, int step, bool hit, bool accent) {
  DrumPatternSet& patternSet = editCurrentDrumPattern();
  int clampedVoice = clampIndex(voiceIdx, DrumPatternSet::kVoices);
  int clampedStep = clampIndex(step, DrumPattern::kSteps);
  patternSet.voices[clampedVoice].steps[clampedStep].hit = hit;
  patternSet.voices[clampedVoice].steps[clampedStep].accent = accent;
}

void SceneManager::setSynthStep(int synthIdx, int step, int note, bool slide, bool accent) {
  SynthPattern& pattern = editCurrentSynthPattern(synthIdx);
  int clampedStep = clampIndex(step, SynthPattern::kSteps);
  pattern.steps[clampedStep].note = note;
  pattern.steps[clampedStep].slide = slide;
  pattern.steps[clampedStep].accent = accent;
}


bool SceneManager::buildSceneDocument(ArduinoJson::JsonDocument& doc) const {
  doc.clear();
  const auto& map = scene_->songExportMap;
  if (map.assigned && !GroovePuterMidi::validSongExportMap(map)) return false;
  ArduinoJson::JsonObject root = doc.to<ArduinoJson::JsonObject>();

  ArduinoJson::JsonArray drumBanks = root["drumBanks"].to<ArduinoJson::JsonArray>();
  serializeDrumBanks(scene_->drumBanks, drumBanks);
  ArduinoJson::JsonArray synthABanks = root["synthABanks"].to<ArduinoJson::JsonArray>();
  serializeSynthBanks(scene_->synthABanks, synthABanks);
  ArduinoJson::JsonArray synthBBanks = root["synthBBanks"].to<ArduinoJson::JsonArray>();
  serializeSynthBanks(scene_->synthBBanks, synthBBanks);
  ArduinoJson::JsonArray dx;
  scene_json_detail::emitDx(scene_->dx, [&](int value) {
    if (dx.isNull()) dx = root["dx1"].to<ArduinoJson::JsonArray>();
    return dx.add(value);
  });
  if (scene_->dxKnobs != Scene::kDefaultDxKnobs) {
    auto knobs = root["dxk1"].to<ArduinoJson::JsonArray>();
    for (float value : scene_->dxKnobs) if (!knobs.add(value)) return false;
  }
  ArduinoJson::JsonArray melodies;
  for (int slot = 0; slot < 16; ++slot) {
    if (!scene_->dxMelodies.slots[slot]) continue;
    std::string encoded;
    if (!scene_json_detail::encodeDxMelody(scene_->dxMelodies, slot, encoded)) return false;
    if (melodies.isNull()) melodies = root["dxm1"].to<ArduinoJson::JsonArray>();
    if (!melodies.add(encoded)) return false;
  }
  if (map.assigned) root["smf1"] = scene_json_detail::encodeSongExportMap(map).data();
  ArduinoJson::JsonArray songsArr = root["songs"].to<ArduinoJson::JsonArray>();
  for (int sIdx = 0; sIdx < 2; ++sIdx) {
      ArduinoJson::JsonObject songObj = songsArr.add<ArduinoJson::JsonObject>();
      const Song& s = scene_->songs[sIdx];
      int songLen = s.length;
      if (songLen < 1) songLen = 1;
      if (songLen > Song::kMaxPositions) songLen = Song::kMaxPositions;
      songObj["length"] = songLen;
      songObj["reverse"] = s.reverse;
      ArduinoJson::JsonArray songPositions = songObj["positions"].to<ArduinoJson::JsonArray>();
      for (int i = 0; i < songLen; ++i) {
        ArduinoJson::JsonObject pos = songPositions.add<ArduinoJson::JsonObject>();
        pos["a"] = s.positions[i].patterns[0];
        pos["b"] = s.positions[i].patterns[1];
        pos["drums"] = s.positions[i].patterns[2];
        pos["voice"] = s.positions[i].patterns[3];
        if (s.positions[i].dx) pos["dx"] = s.positions[i].dx;
        if (s.stepsOverrideAt(0, i)) pos["as"] = 1;
        if (s.stepsOverrideAt(1, i)) pos["bs"] = 1;
      }
  }
  
  ArduinoJson::JsonArray phraseCore = root["phraseCore"].to<ArduinoJson::JsonArray>();
  for (int i = 0; i < PhraseCore::kPersistValueCount; ++i) {
    phraseCore.add(PhraseCore::persistentValueAt(scene_->phraseBank, i));
  }

  ArduinoJson::JsonArray customPhrases = root["customPhrases"].to<ArduinoJson::JsonArray>();
  for (int i = 0; i < Scene::kMaxCustomPhrases; ++i) {
    customPhrases.add(std::string(scene_->customPhrases[i]));
  }

  ArduinoJson::JsonObject state = root["state"].to<ArduinoJson::JsonObject>();
  state["drumPatternIndex"] = drumPatternIndex_;
  state["bpm"] = bpm_;
  state["songMode"] = songMode_;
  state["songPosition"] = clampSongPosition(songPosition_);
  state["activeSongSlot"] = scene_->activeSongSlot;
  state["midiOutDest"] = scene_->midiOutDest;
  {const auto fx=scene_->liveFx.encode();if(!fx.empty())state["fxBank1"]=fx;}
  if(!scene_->knobMotion.empty()) state["knobMotion"]=scene_->knobMotion.value();
  if (scene_->learnBank) state["learnBank"]=scene_->learnBank;
  if (!scene_->soundBank.empty()) state["soundBank"] = scene_->soundBank.value();
  if (scene_->liveView.encode() != SongLive::View{}.encode()) state["liveView"] = scene_->liveView.encode();
  if (scene_->learnProfile <= 1) state["learnProfile"] = scene_->learnProfile;
  if (scene_->tbGlide[0].encode() != LiveGlide{}.encode() ||
      scene_->tbGlide[1].encode() != LiveGlide{}.encode())
    state["tbGlide"] = LiveGlide::pack(scene_->tbGlide);
  state["loopMode"] = loopMode_;
  state["loopStart"] = loopStartRow_;
  state["loopEnd"] = loopEndRow_;
  state["drumEngine"] = drumEngineName_;

  ArduinoJson::JsonArray synthPatternIndices = state["synthPatternIndex"].to<ArduinoJson::JsonArray>();
  synthPatternIndices.add(synthPatternIndex_[0]);
  synthPatternIndices.add(synthPatternIndex_[1]);

  state["drumBankIndex"] = drumBankIndex_;
  ArduinoJson::JsonArray synthBankIndices = state["synthBankIndex"].to<ArduinoJson::JsonArray>();
  synthBankIndices.add(synthBankIndex_[0]);
  synthBankIndices.add(synthBankIndex_[1]);

  ArduinoJson::JsonObject mute = state["mute"].to<ArduinoJson::JsonObject>();
  ArduinoJson::JsonArray drumMutes = mute["drums"].to<ArduinoJson::JsonArray>();
  for (int i = 0; i < DrumPatternSet::kVoices; ++i) {
    drumMutes.add(drumMute_[i]);
  }
  ArduinoJson::JsonArray synthMutes = mute["synth"].to<ArduinoJson::JsonArray>();
  synthMutes.add(synthMute_[0]);
  synthMutes.add(synthMute_[1]);

  ArduinoJson::JsonObject synthState = state["synthState"].to<ArduinoJson::JsonObject>();
  synthState["version"] = kSynthStateSchemaVersion;
  synthState["aType"] = synthPatch_[0].engineName;
  synthState["aCount"] = synthPatch_[0].paramCount;
  ArduinoJson::JsonArray synthAParams = synthState["a"].to<ArduinoJson::JsonArray>();
  synthState["bType"] = synthPatch_[1].engineName;
  synthState["bCount"] = synthPatch_[1].paramCount;
  ArduinoJson::JsonArray synthBParams = synthState["b"].to<ArduinoJson::JsonArray>();
  for (int i = 0; i < PersistedSynthPatch::kMaxParams; ++i) {
    synthAParams.add(synthPatch_[0].params[i]);
    synthBParams.add(synthPatch_[1].params[i]);
  }
  ArduinoJson::JsonArray synthDistortion = state["synthDistortion"].to<ArduinoJson::JsonArray>();
  synthDistortion.add(synthDistortion_[0]);
  synthDistortion.add(synthDistortion_[1]);
  ArduinoJson::JsonArray synthDelay = state["synthDelay"].to<ArduinoJson::JsonArray>();
  synthDelay.add(synthDelay_[0]);
  synthDelay.add(synthDelay_[1]);

  state["masterVolume"] = scene_->masterVolume;
  for (int i = 0; i < 4; ++i) {
    char key[12];
    std::snprintf(key, sizeof(key), "songMark%d", i);
    state[key] = scene_->songMarks[i];
  }
  ArduinoJson::JsonArray volumes = state["trackVolumes"].to<ArduinoJson::JsonArray>();
  for (int i = 0; i < (int)VoiceId::Count; ++i) {
    volumes.add(scene_->trackVolumes[i]);
  }

  ArduinoJson::JsonObject feelObj = state["feel"].to<ArduinoJson::JsonObject>();
  feelObj["grid"] = scene_->feel.gridSteps;
  feelObj["tb"] = scene_->feel.timebase;
  feelObj["bars"] = scene_->feel.patternBars;
  feelObj["profile"] = scene_->feel.timingProfile;
  feelObj["lofi"] = scene_->feel.lofiEnabled;
  feelObj["lofiAmt"] = scene_->feel.lofiAmount;
  feelObj["drive"] = scene_->feel.driveEnabled;
  feelObj["driveAmt"] = scene_->feel.driveAmount;
  feelObj["tape"] = scene_->feel.tapeEnabled;

  ArduinoJson::JsonObject genreObj = state["genre"].to<ArduinoJson::JsonObject>();
  genreObj["gen"] = scene_->genre.generativeMode;
  genreObj["rcp"] = scene_->genre.recipe;
  genreObj["mto"] = scene_->genre.morphTarget;
  genreObj["mam"] = scene_->genre.morphAmount;
  genreObj["regen"] = scene_->genre.regenerateOnApply;
  genreObj["tempo"] = scene_->genre.applyTempoOnApply;
  genreObj["rsm"] = scene_->genre.rhythmSelectionMode;
  genreObj["rid"] = scene_->genre.rhythmArchetypeId;
  genreObj["hsm"] = scene_->genre.harmonicStrategy;
  if (scene_->genre.harmonicAuto) genreObj["hma"] = true;

  ArduinoJson::JsonObject genParams = root["generatorParams"].to<ArduinoJson::JsonObject>();
  serializeGeneratorParams(scene_->generatorParams, genParams);

  ArduinoJson::JsonObject ledObj = root["led"].to<ArduinoJson::JsonObject>();
  serializeLedSettings(scene_->led, ledObj);

  ArduinoJson::JsonArray samplerPadsArr = root["samplerPads"].to<ArduinoJson::JsonArray>();
  for (int i = 0; i < 16; ++i) {
    ArduinoJson::JsonObject padObj = samplerPadsArr.add<ArduinoJson::JsonObject>();
    const auto& p = scene_->samplerPads[i];
    padObj["id"] = p.sampleId;
    padObj["vol"] = p.volume;
    padObj["pch"] = p.pitch;
    padObj["str"] = p.startFrame;
    padObj["end"] = p.endFrame;
    padObj["chk"] = p.chokeGroup;
    padObj["rev"] = p.reverse;
    padObj["lop"] = p.loop;
  }
  root["samplerEnabled"] = scene_->samplerEnabled;

  ArduinoJson::JsonObject tapeObj = root["tape"].to<ArduinoJson::JsonObject>();
  tapeObj["mode"] = static_cast<int>(scene_->tape.mode);
  tapeObj["preset"] = static_cast<int>(scene_->tape.preset);
  tapeObj["speed"] = scene_->tape.speed;
  tapeObj["fxEnabled"] = scene_->tape.fxEnabled;
  tapeObj["wow"] = scene_->tape.macro.wow;
  tapeObj["age"] = scene_->tape.macro.age;
  tapeObj["sat"] = scene_->tape.macro.sat;
  tapeObj["tone"] = scene_->tape.macro.tone;
  tapeObj["crush"] = scene_->tape.macro.crush;
  tapeObj["vol"] = scene_->tape.looperVolume;
  tapeObj["space"] = scene_->tape.space;
  tapeObj["movement"] = scene_->tape.movement;
  tapeObj["groove"] = scene_->tape.groove;
  root["mode"] = static_cast<int>(mode_);
  root["flv"] = grooveFlavor_;
  return !doc.overflowed();
}

bool SceneManager::applySceneDocument(const ArduinoJson::JsonDocument& doc) {
  ArduinoJson::JsonObjectConst obj = doc.as<ArduinoJson::JsonObjectConst>();
  if (obj.isNull()) return false;

  ArduinoJson::JsonVariantConst drumBanksVal = obj["drumBanks"];
  ArduinoJson::JsonVariantConst synthABanksVal = obj["synthABanks"];
  ArduinoJson::JsonVariantConst synthBBanksVal = obj["synthBBanks"];
  if (drumBanksVal.isNull()) drumBanksVal = obj["drumBank"];
  if (synthABanksVal.isNull()) synthABanksVal = obj["synthABank"];
  if (synthBBanksVal.isNull()) synthBBanksVal = obj["synthBBank"];
  if (drumBanksVal.isNull() || synthABanksVal.isNull() || synthBBanksVal.isNull()) return false;

  auto loaded = std::make_unique<Scene>();
  clearSceneData(*loaded);

  if (!obj["smf1"].isUnbound()) {
    const auto encoded = obj["smf1"].as<ArduinoJson::JsonString>();
    if (!decodeSongExportMap(encoded.c_str(), encoded.size(), loaded->songExportMap)) return false;
  }

  if (!obj["dxk1"].isUnbound()) {
    const auto values = obj["dxk1"].as<ArduinoJson::JsonArrayConst>();
    if (values.size() != loaded->dxKnobs.size()) return false;
    size_t i = 0;
    for (ArduinoJson::JsonVariantConst value : values) {
      if (!value.is<double>() || !decodeDxKnob(*loaded, i++, value.as<double>())) return false;
    }
  }
  if (!obj["dxm1"].isUnbound()) {
    const auto values = obj["dxm1"].as<ArduinoJson::JsonArrayConst>();
    if (values.isNull()) return false;
    for (ArduinoJson::JsonVariantConst value : values) {
      const auto encoded = value.as<ArduinoJson::JsonString>();
      if (!decodeDxMelody(encoded.c_str(), encoded.size(), loaded->dxMelodies)) return false;
    }
  }
  if (!obj["dx1"].isUnbound()) {
    const auto values = obj["dx1"].as<ArduinoJson::JsonArrayConst>();
    if (values.isNull() || !completeDxValues(values.size())) return false;
    int step = -1;
    int index = 0;
    for (ArduinoJson::JsonVariantConst value : values) {
      if (!value.is<int>() || !decodeDxValue(loaded->dx, step, index++, value.as<int>())) return false;
    }
  }

  ArduinoJson::JsonArrayConst phraseCoreValues =
      obj["phraseCore"].as<ArduinoJson::JsonArrayConst>();
  if (!phraseCoreValues.isNull()) {
    if (static_cast<int>(phraseCoreValues.size()) !=
        PhraseCore::kPersistValueCount) {
      return false;
    }
    PhraseCore::beginPersistentDecode(loaded->phraseBank);
    int phraseIndex = 0;
    for (ArduinoJson::JsonVariantConst item : phraseCoreValues) {
      if (!item.is<int>() ||
          !PhraseCore::applyPersistentValue(
              loaded->phraseBank, phraseIndex, item.as<int>())) {
        return false;
      }
      ++phraseIndex;
    }
    PhraseCore::sanitize(loaded->phraseBank);
  }

  if (!deserializeDrumBanks(drumBanksVal, loaded->drumBanks)) return false;
  if (!deserializeSynthBanks(synthABanksVal, loaded->synthABanks)) return false;
  if (!deserializeSynthBanks(synthBBanksVal, loaded->synthBBanks)) return false;

  int drumPatternIndex = 0;
  int synthPatternIndexA = 0;
  int synthPatternIndexB = 0;
  int drumBankIndex = 0;
  int synthBankIndexA = 0;
  int synthBankIndexB = 0;
  bool drumMute[DrumPatternSet::kVoices] = {false, false, false, false, false, false, false, false};
  bool synthMute[2] = {false, false};
  bool synthDistortion[2] = {false, false};
  bool synthDelay[2] = {false, false};
  SynthParameters synthParams[2] = {SynthParameters(), SynthParameters()};
  float bpm = bpm_;
  // clearSceneData initialized both slots. Decode directly into the candidate,
  // without a second copy of all 256 arrangement rows on the load stack.
  auto& loadedSongs = loaded->songs;
  bool hasSongObj = false;
  bool songMode = songMode_;
  int songPosition = songPosition_;
  bool loopMode = false;
  int loopStartRow = 0;
  int loopEndRow = 0;
  std::string drumEngineName = drumEngineName_;

  auto readDxRow = [](ArduinoJson::JsonObjectConst pos, SongPosition& row) {
    if (pos["dx"].isUnbound()) return true;
    if (!pos["dx"].is<uint8_t>() || pos["dx"].as<uint8_t>() > 16) return false;
    row.dx = pos["dx"].as<uint8_t>();
    return true;
  };

  // Check for new "songs" array first
  ArduinoJson::JsonArrayConst songsArr = obj["songs"].as<ArduinoJson::JsonArrayConst>();
  if (!songsArr.isNull()) {
      hasSongObj = true;
      int sIdx = 0;
      for (ArduinoJson::JsonVariantConst songVal : songsArr) {
          if (sIdx > 1) break;
          ArduinoJson::JsonObjectConst songObj = songVal.as<ArduinoJson::JsonObjectConst>();
          if (!songObj.isNull()) {
             int length = valueToInt(songObj["length"], loadedSongs[sIdx].length);
             loadedSongs[sIdx].length = clampSongLength(length);
             loadedSongs[sIdx].reverse = songObj["reverse"].as<bool>();
             ArduinoJson::JsonArrayConst positions = songObj["positions"].as<ArduinoJson::JsonArrayConst>();
             if (!positions.isNull()) {
                 int posIdx = 0;
                 for (ArduinoJson::JsonVariantConst posVal : positions) {
                     if (posIdx >= Song::kMaxPositions) break;
                     ArduinoJson::JsonObjectConst posObj = posVal.as<ArduinoJson::JsonObjectConst>();
                     if (!posObj.isNull()) {
                         if (!readDxRow(posObj, loadedSongs[sIdx].positions[posIdx])) return false;
                         if (posObj["a"].is<int>()) loadedSongs[sIdx].positions[posIdx].patterns[0] = clampSongPatternIndex(posObj["a"].as<int>());
                         if (posObj["b"].is<int>()) loadedSongs[sIdx].positions[posIdx].patterns[1] = clampSongPatternIndex(posObj["b"].as<int>());
                         if (posObj["drums"].is<int>()) loadedSongs[sIdx].positions[posIdx].patterns[2] = clampSongPatternIndex(posObj["drums"].as<int>());
                         if (posObj["voice"].is<int>()) loadedSongs[sIdx].positions[posIdx].patterns[3] = clampSongPatternIndex(posObj["voice"].as<int>());
                         if (posObj["as"].is<int>() && posObj["as"].as<int>() != 0) loadedSongs[sIdx].setStepsOverride(0, posIdx, true);
                         if (posObj["bs"].is<int>() && posObj["bs"].as<int>() != 0) loadedSongs[sIdx].setStepsOverride(1, posIdx, true);
                     }
                     if (posIdx + 1 > loadedSongs[sIdx].length) loadedSongs[sIdx].length = posIdx + 1;
                     ++posIdx;
                 }
             }
          }
          ++sIdx;
      }
  } else {
      // Fallback: Legacy "song" object
      ArduinoJson::JsonObjectConst songObj = obj["song"].as<ArduinoJson::JsonObjectConst>();
      if (!songObj.isNull()) {
        hasSongObj = true;
        int length = valueToInt(songObj["length"], loadedSongs[0].length);
        loadedSongs[0].length = clampSongLength(length);
        ArduinoJson::JsonArrayConst positions = songObj["positions"].as<ArduinoJson::JsonArrayConst>();
        if (!positions.isNull()) {
          int posIdx = 0;
          for (ArduinoJson::JsonVariantConst posVal : positions) {
            if (posIdx >= Song::kMaxPositions) break;
            ArduinoJson::JsonObjectConst posObj = posVal.as<ArduinoJson::JsonObjectConst>();
            if (!posObj.isNull()) {
              if (!readDxRow(posObj, loadedSongs[0].positions[posIdx])) return false;
              auto a = posObj["a"];
              auto b = posObj["b"];
              if (a.is<int>()) {
                loadedSongs[0].positions[posIdx].patterns[0] = clampSongPatternIndex(a.as<int>());
              }
              if (b.is<int>()) {
                loadedSongs[0].positions[posIdx].patterns[1] = clampSongPatternIndex(b.as<int>());
              }
              if (posObj["drums"].is<int>()) {
                loadedSongs[0].positions[posIdx].patterns[2] = clampSongPatternIndex(posObj["drums"].as<int>());
              }
              if (posObj["voice"].is<int>()) {
                loadedSongs[0].positions[posIdx].patterns[3] = clampSongPatternIndex(posObj["voice"].as<int>());
              }
            }
            if (posIdx + 1 > loadedSongs[0].length) loadedSongs[0].length = posIdx + 1;
            ++posIdx;
          }
        }
      }
  }

  // Legacy distortion/delay arrays were in "song" object sometimes? 
  // Code looked like it checked songObj["synthDistortion"]...
  // Assuming those are handled in state now or by migration logic elsewhere if vital.
  // The provided snippet showed them being read from songObj, so let's keep that if it was there.
  if (!obj["song"].isNull()) {
      ArduinoJson::JsonObjectConst songObj = obj["song"].as<ArduinoJson::JsonObjectConst>();
        ArduinoJson::JsonArrayConst songDistortionArr = songObj["synthDistortion"].as<ArduinoJson::JsonArrayConst>();
        if (!songDistortionArr.isNull()) {
          if (!deserializeBoolArray(songDistortionArr, synthDistortion, 2)) return false;
        }
        ArduinoJson::JsonArrayConst songDelayArr = songObj["synthDelay"].as<ArduinoJson::JsonArrayConst>();
        if (!songDelayArr.isNull()) {
          if (!deserializeBoolArray(songDelayArr, synthDelay, 2)) return false;
        }
  }

  ArduinoJson::JsonObjectConst ledObj = obj["led"].as<ArduinoJson::JsonObjectConst>();
  if (!ledObj.isNull()) {
    deserializeLedSettings(ledObj, loaded->led);
  }

  ArduinoJson::JsonObjectConst state = obj["state"].as<ArduinoJson::JsonObjectConst>();
  // Missing state or key, or any value that is not a known integer: USB+DIN.
  {
    loaded->liveFx.decode(state["fxBank1"] | "");
    const char* motion=state["knobMotion"] | "";
    if (std::strlen(motion)<=2060) loaded->knobMotion=motion;
    loaded->learnBank=state["learnBank"].as<unsigned>()<6 ? state["learnBank"].as<unsigned>() : 0;
    if (state["soundBank"].is<const char*>()) loaded->soundBank = state["soundBank"].as<const char*>();
    loaded->liveView = SongLive::View::decode(state["liveView"] | -1);
    if (!state["learnProfile"].isNull())
      loaded->learnProfile = state["learnProfile"].as<int>() == 1 ? 1 : 0;
    LiveGlide::unpack(state["tbGlide"] | -1, loaded->tbGlide);
    ArduinoJson::JsonVariantConst outDest = state["midiOutDest"];
    loaded->midiOutDest = static_cast<uint8_t>(
        GroovePuterMidi::midiOutDestinationFromStored(
            outDest.is<int>() ? outDest.as<int>() : -1));
  }
  if (!state.isNull()) {
    drumPatternIndex = valueToInt(state["drumPatternIndex"], drumPatternIndex);
    bpm = valueToFloat(state["bpm"], bpm);
    ArduinoJson::JsonArrayConst synthPatternIndexArr = state["synthPatternIndex"].as<ArduinoJson::JsonArrayConst>();
    if (!synthPatternIndexArr.isNull()) {
      if (synthPatternIndexArr.size() > 0) synthPatternIndexA = valueToInt(synthPatternIndexArr[0], synthPatternIndexA);
      if (synthPatternIndexArr.size() > 1) synthPatternIndexB = valueToInt(synthPatternIndexArr[1], synthPatternIndexB);
    }
    drumBankIndex = valueToInt(state["drumBankIndex"], drumBankIndex);
    if (state["drumEngine"].is<const char*>()) {
      drumEngineName = state["drumEngine"].as<const char*>();
    } else if (state["drumEngine"].is<std::string>()) {
      drumEngineName = state["drumEngine"].as<std::string>();
    }
    ArduinoJson::JsonArrayConst synthBankIndexArr = state["synthBankIndex"].as<ArduinoJson::JsonArrayConst>();
    if (!synthBankIndexArr.isNull()) {
      if (synthBankIndexArr.size() > 0) synthBankIndexA = valueToInt(synthBankIndexArr[0], synthBankIndexA);
      if (synthBankIndexArr.size() > 1) synthBankIndexB = valueToInt(synthBankIndexArr[1], synthBankIndexB);
    }
    ArduinoJson::JsonObjectConst muteObj = state["mute"].as<ArduinoJson::JsonObjectConst>();
    if (!muteObj.isNull()) {
      ArduinoJson::JsonArrayConst drumMuteArr = muteObj["drums"].as<ArduinoJson::JsonArrayConst>();
      if (!drumMuteArr.isNull() && !deserializeBoolArray(drumMuteArr, drumMute, DrumPatternSet::kVoices)) return false;
      ArduinoJson::JsonArrayConst synthMuteArr = muteObj["synth"].as<ArduinoJson::JsonArrayConst>();
      if (!synthMuteArr.isNull() && !deserializeBoolArray(synthMuteArr, synthMute, 2)) return false;
    }
    ArduinoJson::JsonArrayConst synthDistortionArr = state["synthDistortion"].as<ArduinoJson::JsonArrayConst>();
    if (!synthDistortionArr.isNull() &&
        !deserializeBoolArray(synthDistortionArr, synthDistortion, 2)) {
      return false;
    }
    ArduinoJson::JsonArrayConst synthDelayArr = state["synthDelay"].as<ArduinoJson::JsonArrayConst>();
    if (!synthDelayArr.isNull() && !deserializeBoolArray(synthDelayArr, synthDelay, 2)) {
      return false;
    }
    ArduinoJson::JsonArrayConst synthParamsArr = state["synthParams"].as<ArduinoJson::JsonArrayConst>();
    if (!synthParamsArr.isNull()) {
      int idx = 0;
      for (ArduinoJson::JsonVariantConst paramValue : synthParamsArr) {
        if (idx >= 2) break;
        SynthParameters parsed = synthParams[idx];
        if (!deserializeSynthParameters(paramValue, parsed)) return false;
        synthParams[idx] = parsed;
        ++idx;
      }
    }
    songMode = state["songMode"].is<bool>() ? state["songMode"].as<bool>() : songMode;
    songPosition = valueToInt(state["songPosition"], songPosition);
    loaded->activeSongSlot = valueToInt(state["activeSongSlot"], loaded->activeSongSlot);
    if (loaded->activeSongSlot < 0) loaded->activeSongSlot = 0;
    if (loaded->activeSongSlot > 1) loaded->activeSongSlot = 1;
    loopMode = state["loopMode"].is<bool>() ? state["loopMode"].as<bool>() : loopMode;
    loopStartRow = valueToInt(state["loopStart"], loopStartRow);
    loopEndRow = valueToInt(state["loopEnd"], loopEndRow);
    loaded->masterVolume = valueToFloat(state["masterVolume"], loaded->masterVolume);
    for (int i = 0; i < 4; ++i) {
      char key[12];
      std::snprintf(key, sizeof(key), "songMark%d", i);
      loaded->songMarks[i] = static_cast<int16_t>(valueToInt(state[key], -1));
    }
  }

  ArduinoJson::JsonObjectConst feelObjRoot = obj["feel"].as<ArduinoJson::JsonObjectConst>();
  ArduinoJson::JsonObjectConst feelObjState = state.isNull() ? ArduinoJson::JsonObjectConst() : state["feel"].as<ArduinoJson::JsonObjectConst>();
  ArduinoJson::JsonObjectConst feelObj = feelObjRoot.isNull() ? feelObjState : feelObjRoot;
  if (!feelObj.isNull()) {
    int grid = valueToInt(feelObj["grid"], loaded->feel.gridSteps);
    if (grid != 8 && grid != 16 && grid != 32) grid = 16;
    loaded->feel.gridSteps = static_cast<uint8_t>(grid);

    int tb = valueToInt(feelObj["tb"], loaded->feel.timebase);
    if (tb < 0) tb = 0;
    if (tb > 2) tb = 2;
    loaded->feel.timebase = static_cast<uint8_t>(tb);

    int bars = valueToInt(feelObj["bars"], loaded->feel.patternBars);
    if (bars != 1 && bars != 2 && bars != 4 && bars != 8) bars = 1;
    loaded->feel.patternBars = static_cast<uint8_t>(bars);

    int profile = valueToInt(
        feelObj["profile"],
        static_cast<int>(GroovePuterRhythm::FeelProfileId::Straight));
    if (profile < 0 ||
        profile >= static_cast<int>(GroovePuterRhythm::FeelProfileId::Count)) {
      profile = static_cast<int>(GroovePuterRhythm::FeelProfileId::Straight);
    }
    loaded->feel.timingProfile = static_cast<uint8_t>(profile);

    loaded->feel.lofiEnabled = feelObj["lofi"].is<bool>() ? feelObj["lofi"].as<bool>() : loaded->feel.lofiEnabled;
    int lofiAmt = valueToInt(feelObj["lofiAmt"], loaded->feel.lofiAmount);
    if (lofiAmt < 0) lofiAmt = 0;
    if (lofiAmt > 100) lofiAmt = 100;
    loaded->feel.lofiAmount = static_cast<uint8_t>(lofiAmt);

    loaded->feel.driveEnabled = feelObj["drive"].is<bool>() ? feelObj["drive"].as<bool>() : loaded->feel.driveEnabled;
    int driveAmt = valueToInt(feelObj["driveAmt"], loaded->feel.driveAmount);
    if (driveAmt < 0) driveAmt = 0;
    if (driveAmt > 100) driveAmt = 100;
    loaded->feel.driveAmount = static_cast<uint8_t>(driveAmt);

    loaded->feel.tapeEnabled = feelObj["tape"].is<bool>() ? feelObj["tape"].as<bool>() : loaded->feel.tapeEnabled;
  }

  ArduinoJson::JsonObjectConst genreObjRoot = obj["genre"].as<ArduinoJson::JsonObjectConst>();
  ArduinoJson::JsonObjectConst genreObjState = state.isNull() ? ArduinoJson::JsonObjectConst() : state["genre"].as<ArduinoJson::JsonObjectConst>();
  ArduinoJson::JsonObjectConst genreObj = genreObjRoot.isNull() ? genreObjState : genreObjRoot;
  if (!genreObj.isNull()) {
    int gen = valueToInt(genreObj["gen"], loaded->genre.generativeMode);
    if (gen < 0) gen = 0;
    if (gen >= kGenerativeModeCount) gen = 0;
    loaded->genre.generativeMode = static_cast<uint8_t>(gen);

    // Historical tex/amt (and long-form aliases) are ignored. Concrete
    // synth/FX state already persisted in the Scene remains authoritative.

    int recipe = valueToInt(genreObj["rcp"], loaded->genre.recipe);
    if (recipe < 0) recipe = 0;
    if (recipe > 255) recipe = 255;
    loaded->genre.recipe = static_cast<uint8_t>(recipe);

    int morphTarget = valueToInt(genreObj["mto"], loaded->genre.morphTarget);
    if (morphTarget < 0) morphTarget = 0;
    if (morphTarget > 255) morphTarget = 255;
    loaded->genre.morphTarget = static_cast<uint8_t>(morphTarget);

    int morphAmount = valueToInt(genreObj["mam"], loaded->genre.morphAmount);
    if (morphAmount < 0) morphAmount = 0;
    if (morphAmount > 255) morphAmount = 255;
    loaded->genre.morphAmount = static_cast<uint8_t>(morphAmount);

    loaded->genre.regenerateOnApply = genreObj["regen"].is<bool>() ? genreObj["regen"].as<bool>() : loaded->genre.regenerateOnApply;
    loaded->genre.applyTempoOnApply = genreObj["tempo"].is<bool>() ? genreObj["tempo"].as<bool>() : loaded->genre.applyTempoOnApply;

    int rhythmMode = valueToInt(
        genreObj["rsm"],
        static_cast<int>(GroovePuterRhythm::RhythmSelectionMode::Auto));
    loaded->genre.rhythmSelectionMode =
        rhythmMode == static_cast<int>(
                          GroovePuterRhythm::RhythmSelectionMode::Manual)
            ? static_cast<uint8_t>(
                  GroovePuterRhythm::RhythmSelectionMode::Manual)
            : static_cast<uint8_t>(
                  GroovePuterRhythm::RhythmSelectionMode::Auto);
    int rhythmId = valueToInt(genreObj["rid"], 0);
    if (rhythmId < 0) rhythmId = 0;
    if (rhythmId > 0xFFFF) rhythmId = 0xFFFF;
    loaded->genre.rhythmArchetypeId = static_cast<uint16_t>(rhythmId);

    const int harmonicStrategy = valueToInt(genreObj["hsm"], 0);
    loaded->genre.harmonicStrategy =
        harmonicStrategy == 1 ? static_cast<uint8_t>(1) : static_cast<uint8_t>(0);
    loaded->genre.harmonicAuto = genreObj["hma"].is<bool>() && genreObj["hma"].as<bool>();
  }

  ArduinoJson::JsonObjectConst drumFXObj = obj["drumFX"].as<ArduinoJson::JsonObjectConst>();
  if (!drumFXObj.isNull()) {
    loaded->drumFX.compression = valueToFloat(drumFXObj["comp"], loaded->drumFX.compression);
    loaded->drumFX.transientAttack = valueToFloat(drumFXObj["tAtt"], loaded->drumFX.transientAttack);
    loaded->drumFX.transientSustain = valueToFloat(drumFXObj["tSus"], loaded->drumFX.transientSustain);
    loaded->drumFX.reverbMix = valueToFloat(drumFXObj["rMix"], loaded->drumFX.reverbMix);
    loaded->drumFX.reverbDecay = valueToFloat(drumFXObj["rDec"], loaded->drumFX.reverbDecay);
  }

  if (obj["samplerPads"].is<ArduinoJson::JsonArrayConst>()) {
    auto padsArr = obj["samplerPads"].as<ArduinoJson::JsonArrayConst>();
    if (!padsArr.isNull() && static_cast<int>(padsArr.size()) == 16) {
      for (int i = 0; i < 16; ++i) {
        auto pObj = padsArr[i].as<ArduinoJson::JsonObjectConst>();
        if (!pObj.isNull()) {
          loaded->samplerPads[i].sampleId = pObj["id"].as<uint32_t>();
          loaded->samplerPads[i].volume = pObj["vol"].as<float>();
          loaded->samplerPads[i].pitch = pObj["pch"].as<float>();
          loaded->samplerPads[i].startFrame = pObj["str"].as<uint32_t>();
          loaded->samplerPads[i].endFrame = pObj["end"].as<uint32_t>();
          loaded->samplerPads[i].chokeGroup = pObj["chk"].as<uint8_t>();
          loaded->samplerPads[i].reverse = pObj["rev"].as<bool>();
          loaded->samplerPads[i].loop = pObj["lop"].as<bool>();
        }
      }
    }
  }

  if (obj["tape"].is<ArduinoJson::JsonObjectConst>()) {
    auto tObj = obj["tape"].as<ArduinoJson::JsonObjectConst>();
    if (!tObj.isNull()) {
      // Load mode and preset (new fields)
      if (tObj["mode"].is<int>()) {
        int m = tObj["mode"].as<int>();
        if (m >= 0 && m <= 3) loaded->tape.mode = static_cast<TapeMode>(m);
      }
      if (tObj["preset"].is<int>()) {
        int p = tObj["preset"].as<int>();
        if (p >= 0 && p < static_cast<int>(TapePreset::Count)) {
          loaded->tape.preset = static_cast<TapePreset>(p);
        }
      }
      if (tObj["speed"].is<int>()) {
        int s = tObj["speed"].as<int>();
        if (s >= 0 && s <= 2) loaded->tape.speed = static_cast<uint8_t>(s);
      }
      if (tObj["fxEnabled"].is<bool>()) {
        loaded->tape.fxEnabled = tObj["fxEnabled"].as<bool>();
      }
      // Load macro values (new structure)
      if (tObj["wow"].is<int>()) {
        loaded->tape.macro.wow = std::min(100, std::max(0, tObj["wow"].as<int>()));
      }
      if (tObj["age"].is<int>()) {
        loaded->tape.macro.age = std::min(100, std::max(0, tObj["age"].as<int>()));
      }
      if (tObj["sat"].is<int>()) {
        loaded->tape.macro.sat = std::min(100, std::max(0, tObj["sat"].as<int>()));
      }
      if (tObj["tone"].is<int>()) {
        loaded->tape.macro.tone = std::min(100, std::max(0, tObj["tone"].as<int>()));
      }
      if (tObj["crush"].is<int>()) {
        loaded->tape.macro.crush = std::min(3, std::max(0, tObj["crush"].as<int>()));
      }
      // Looper volume
      if (tObj["vol"].is<float>()) {
        loaded->tape.looperVolume = tObj["vol"].as<float>();
      }
    }
  }

  ArduinoJson::JsonVariantConst genParams = obj["generatorParams"];
  if (!genParams.isNull()) {
    deserializeGeneratorParams(genParams, loaded->generatorParams);
  }

  ArduinoJson::JsonObjectConst vocalObj = obj["vocal"].as<ArduinoJson::JsonObjectConst>();
  if (!vocalObj.isNull()) {
    loaded->vocal.pitch = valueToFloat(vocalObj["pch"], loaded->vocal.pitch);
    loaded->vocal.speed = valueToFloat(vocalObj["spd"], loaded->vocal.speed);
    loaded->vocal.robotness = valueToFloat(vocalObj["rob"], loaded->vocal.robotness);
    loaded->vocal.volume = valueToFloat(vocalObj["vol"], loaded->vocal.volume);
  }

  ArduinoJson::JsonArrayConst volArr = obj["trackVolumes"].as<ArduinoJson::JsonArrayConst>();
  if (!volArr.isNull()) {
    int idx = 0;
    for (ArduinoJson::JsonVariantConst vVal : volArr) {
      if (idx >= (int)VoiceId::Count) break;
      loaded->trackVolumes[idx++] = valueToFloat(vVal, 1.0f);
    }
  }

  // M1: absent key means a scene from before material kinds existed, which
  // decodes as entirely Pattern -- decodeKinds handles the null itself.
  GroovePuterMaterial::decodeKinds(
      obj["matKind"].is<const char*>() ? obj["matKind"].as<const char*>()
                                       : nullptr,
      *loaded);

  if (obj["customPhrases"].is<ArduinoJson::JsonArrayConst>()) {
    auto phrasesArr = obj["customPhrases"].as<ArduinoJson::JsonArrayConst>();
    int idx = 0;
    for (ArduinoJson::JsonVariantConst phraseVal : phrasesArr) {
      if (idx >= Scene::kMaxCustomPhrases) break;
      if (phraseVal.is<const char*>()) {
        std::strncpy(loaded->customPhrases[idx], phraseVal.as<const char*>(), Scene::kMaxPhraseLength - 1);
        loaded->customPhrases[idx][Scene::kMaxPhraseLength - 1] = '\0';
      }
      ++idx;
    }
  }

  if (!hasSongObj) {
    loadedSongs[0].length = 1;
    loadedSongs[0].positions[0].patterns[0] = songPatternFromBank(synthBankIndexA,
                                                             clampPatternIndex(synthPatternIndexA));
    loadedSongs[0].positions[0].patterns[1] = songPatternFromBank(synthBankIndexB,
                                                             clampPatternIndex(synthPatternIndexB));
    loadedSongs[0].positions[0].patterns[2] = songPatternFromBank(drumBankIndex,
                                                             clampPatternIndex(drumPatternIndex));
  }

  int loadedMode = valueToInt(obj["mode"], static_cast<int>(loaded->mode));
  if (loadedMode < 0) loadedMode = 0;
  if (loadedMode > 4) loadedMode = 4;
  loaded->mode = static_cast<GrooveboxMode>(loadedMode);
  int loadedFlavor = valueToInt(obj["flv"], static_cast<int>(loaded->grooveFlavor));
  if (loadedFlavor < 0) loadedFlavor = 0;
  if (loadedFlavor > 4) loadedFlavor = 4;
  loaded->grooveFlavor = static_cast<uint8_t>(loadedFlavor);

  *scene_ = *loaded;
  markSceneReplaced();
  drumPatternIndex_ = clampPatternIndex(drumPatternIndex);
  synthPatternIndex_[0] = clampPatternIndex(synthPatternIndexA);
  synthPatternIndex_[1] = clampPatternIndex(synthPatternIndexB);
  drumBankIndex_ = clampIndex(drumBankIndex, kBankCount);
  synthBankIndex_[0] = clampIndex(synthBankIndexA, kBankCount);
  synthBankIndex_[1] = clampIndex(synthBankIndexB, kBankCount);
  for (int i = 0; i < DrumPatternSet::kVoices; ++i) {
    drumMute_[i] = drumMute[i];
  }
  synthMute_[0] = synthMute[0];
  synthMute_[1] = synthMute[1];
  synthDistortion_[0] = synthDistortion[0];
  synthDistortion_[1] = synthDistortion[1];
  synthDelay_[0] = synthDelay[0];
  synthDelay_[1] = synthDelay[1];
  synthParameters_[0] = synthParams[0];
  synthParameters_[1] = synthParams[1];
  drumEngineName_ = drumEngineName;
  setSongLength(scene_->songs[scene_->activeSongSlot].length);
  songPosition_ = clampSongPosition(songPosition);
  songMode_ = songMode;
  loopMode_ = loopMode;
  loopStartRow_ = loopStartRow;
  loopEndRow_ = loopEndRow;
  clampLoopRange();
  setBpm(bpm);
  setMode(scene_->mode);
  setGrooveFlavor(scene_->grooveFlavor);
  setMidiOutDestination(scene_->midiOutDest);
  return true;
}

std::string SceneManager::dumpCurrentScene() const {
  std::string serialized;
  writeSceneJson(serialized);
  return serialized;
}

bool SceneManager::loadScene(const std::string& json, bool restoreResidentPage,
                             const std::function<bool()>& acknowledge,
                             const SceneSynthPreparation& prepare) {
  size_t idx = 0;
  JsonVisitor::NextChar nextChar = [&json, &idx]() -> int {
    if (idx >= json.size()) return -1;
    return static_cast<unsigned char>(json[idx++]);
  };
  if (loadSceneEventedWithReader(nextChar, restoreResidentPage, acknowledge, prepare)) return true;
  
  // DISABLED: ArduinoJson fallback causes abort() on ESP32 due to insufficient DRAM
  // return loadSceneJson(json);
#ifdef ARDUINO
  Serial.println("ERROR: Streaming JSON parse failed, skipping ArduinoJson fallback (insufficient memory)");
#endif
  return false;
}

// Static buffer to avoid heap fragmentation during loading
static Scene s_tempLoadScene;

Scene& sceneTransactionScratch() {
  PatternPagingService::invalidateStagedPage();
  return s_tempLoadScene;
}

namespace {
bool validateStoredProjectMaterial(const Scene& resident) {
  bool referencedPages[kMaxPages]{};
  for (size_t songIndex = 0; songIndex < sizeof(resident.songs) / sizeof(resident.songs[0]); ++songIndex) {
    const auto& song = resident.songs[songIndex];
    for (int row = 0; row < std::clamp<int>(song.length, 0, Song::kMaxPositions); ++row) {
      // Synth A/B and drums reference pattern pages; the vocal column does not.
      for (int track = 0; track < 3; ++track) {
        const int reference = song.positions[row].patterns[track];
        if (reference < 0) continue;
        const int page = songPatternPage(reference);
        if (page < 0 || page >= kMaxPages) {
#ifdef ARDUINO
          Serial.printf("[SCENE-MATERIAL] reject=bad_song_ref song=%u row=%d track=%d ref=%d\n",
                        static_cast<unsigned>(songIndex), row, track, reference);
#endif
          return false;
        }
        referencedPages[page] = true;
      }
    }
  }
  PhraseRuntime::RuntimeSynthEventBuffer verified{};
  PatternPagingService::PageMaterialDescriptors descriptors{};
  const auto& project = PatternPagingService::currentProjectName();
  for (int page = 0; page < kMaxPages; ++page) {
    if (page != 0) {
      if (!PatternPagingService::pageExists(page)) {
        if (referencedPages[page]) {
#ifdef ARDUINO
          Serial.printf("[SCENE-MATERIAL] reject=missing_song_page page=%d project=%s\n",
                        page, project.c_str());
#endif
          return false;
        }
        continue;
      }
      if (!PatternPagingService::readPageMaterialDescriptors(page, descriptors)) {
#ifdef ARDUINO
        Serial.printf("[SCENE-MATERIAL] reject=page_descriptors page=%d project=%s\n",
                      page, project.c_str());
#endif
        return false;
      }
    }
    for (int voice = 0; voice < Scene::kMaterialVoices; ++voice) {
      for (int slot = 0; slot < Scene::kMaterialSlotsPerVoice; ++slot) {
        const auto& descriptor = page == 0 ? resident.materialSlots[voice][slot]
            : descriptors[voice * Scene::kMaterialSlotsPerVoice + slot];
        if (descriptor.kind != GroovePuterMaterial::MaterialKind::Melody) continue;
        const GroovePuterMaterial::MaterialAddress address{static_cast<uint8_t>(voice),
            static_cast<uint8_t>(page * Scene::kMaterialSlotsPerVoice + slot)};
        if (!MelodyPromotion::loadMaterial(MelodyPromotion::defaultFileSystem(),
                                          project, address, verified)) {
#ifdef ARDUINO
          const auto& fs = MelodyPromotion::defaultFileSystem();
          const auto pathA = MelodyPromotion::slotPath(
              project, address, GroovePuterMaterial::PublicationSlot::SlotA);
          const auto pathB = MelodyPromotion::slotPath(
              project, address, GroovePuterMaterial::PublicationSlot::SlotB);
          const auto legacyPath = MelodyPromotion::finalPath(project, address);
          Serial.printf("[SCENE-MATERIAL] payload_files a=%d b=%d legacy=%d\n",
                        fs.exists(pathA.c_str()), fs.exists(pathB.c_str()),
                        fs.exists(legacyPath.c_str()));
          Serial.printf("[SCENE-MATERIAL] reject=melody_payload page=%d voice=%d slot=%d project=%s\n",
                        page, voice, slot, project.c_str());
          // Check whether the same project's Melody folder contains valid
          // payloads under this or another slot. This is read-only and helps
          // distinguish a missing file from stale slot descriptors.
          const std::string melodyDirectoryPath =
              GROOVEPUTER_DATA_ROOT "/projects/" + project + "/melody";
          File melodyDirectory = SD.open(melodyDirectoryPath.c_str(), FILE_READ);
          if (melodyDirectory && melodyDirectory.isDirectory()) {
            for (File entry = melodyDirectory.openNextFile(); entry;
                 entry = melodyDirectory.openNextFile()) {
              const bool isDirectory = entry.isDirectory();
              std::string leaf = entry.name();
              entry.close();
              if (isDirectory) continue;
              const size_t slash = leaf.find_last_of('/');
              if (slash != std::string::npos) leaf.erase(0, slash + 1);
              if ((leaf.compare(0, 5, "v0_g") != 0 &&
                   leaf.compare(0, 5, "v1_g") != 0) ||
                  leaf.size() < 10 ||
                  leaf.compare(leaf.size() - 5, 5, ".gpml") != 0) continue;
              const int candidateVoice = leaf[1] - '0';
              int candidateSlot = -1;
              if (std::sscanf(leaf.c_str(), "v%*1d_g%3d_", &candidateSlot) != 1 ||
                  candidateSlot < 0 || candidateSlot >= kMaxGlobalPatterns) continue;
              const std::string fullPath = melodyDirectoryPath + "/" + leaf;
              std::vector<uint8_t> payload;
              uint32_t generation = 0;
              if (fs.read(fullPath.c_str(), payload) &&
                  MelodyStore::decode(payload.data(), payload.size(), verified,
                                      &generation)) {
                Serial.printf("[SCENE-MATERIAL] same_project_candidate voice=%d slot=%d bars=%u events=%u gen=%lu\n",
                              candidateVoice, candidateSlot,
                              static_cast<unsigned>(verified.lengthTicks /
                                  PhraseRuntime::kTicksPerBar),
                              static_cast<unsigned>(verified.count),
                              static_cast<unsigned long>(generation));
              }
            }
          }
          melodyDirectory.close();
          // Read-only recovery census: a prior Save As or interrupted project
          // migration may have left the payload under another project name.
          // Never copy or publish it automatically; report valid candidates so
          // recovery can be reviewed without changing the SD card.
          File projects = SD.open(GroovePuterStorage::kProjectsDirectory, FILE_READ);
          if (projects && projects.isDirectory()) {
            for (File entry = projects.openNextFile(); entry;
                 entry = projects.openNextFile()) {
              const bool isDirectory = entry.isDirectory();
              std::string candidateProject = entry.name();
              entry.close();
              if (!isDirectory) continue;
              const size_t slash = candidateProject.find_last_of('/');
              if (slash != std::string::npos) {
                candidateProject.erase(0, slash + 1);
              }
              if (candidateProject.empty() || candidateProject == project) continue;
              for (uint8_t candidateVoice = 0;
                   candidateVoice < Scene::kMaterialVoices; ++candidateVoice) {
                const GroovePuterMaterial::MaterialAddress candidateAddress{
                    candidateVoice, address.globalSlot};
                if (MelodyPromotion::loadMaterial(fs, candidateProject,
                                                  candidateAddress, verified)) {
                  Serial.printf("[SCENE-MATERIAL] recovery_candidate project=%s voice=%u slot=%u bars=%u events=%u\n",
                                candidateProject.c_str(),
                                static_cast<unsigned>(candidateVoice),
                                static_cast<unsigned>(address.globalSlot),
                                static_cast<unsigned>(verified.lengthTicks /
                                    PhraseRuntime::kTicksPerBar),
                                static_cast<unsigned>(verified.count));
                }
              }
            }
          }
          projects.close();
#endif
          return false;
        }
      }
    }
  }
  return true;
}
}

bool SceneManager::loadSceneEventedWithReader(JsonVisitor::NextChar nextChar,
    bool restoreResidentPage, const std::function<bool()>& acknowledge,
                             const SceneSynthPreparation& prepare) {
#ifdef ARDUINO
  Serial.println("  - loadSceneEventedWithReader: Using static loading buffer...");
#endif
  
  // Reuse the static buffer
  Scene* loaded = &sceneTransactionScratch();
  
  // Clear it before use
  clearSceneData(*loaded);
  
#ifdef ARDUINO
  Serial.println("  - loadSceneEventedWithReader: Starting Parse...");
#endif
  struct NextCharStream {
    JsonVisitor::NextChar next;
    int read() { return next(); }
  };

  NextCharStream stream{std::move(nextChar)};
  JsonVisitor visitor;
  SceneJsonObserver observer(*loaded, bpm_);
  bool parsed = visitor.parse(stream, observer);
#ifdef ARDUINO
  Serial.printf("  - loadSceneEventedWithReader: Parse done, result=%d, error=%d\n", (int)parsed, (int)observer.hadError());
#endif
  if (!parsed || observer.hadError()) {
#ifdef ARDUINO
    Serial.println("[SCENE-LOAD] rejected stage=json_parse");
#endif
    return false;
  }

  // JSON and the resident page form one candidate. Both readers use the same
  // existing staging Scene; no canonical state or page index is published yet.
  if (restoreResidentPage && PatternPagingService::pageExists(0) &&
      !PatternPagingService::loadPage(0, *loaded, false)) {
#ifdef ARDUINO
    Serial.println("[SCENE-LOAD] rejected stage=resident_page");
#endif
    return false;
  }
  // Validate stored material on every page without overwriting this resident
  // candidate. JSON-only page 0 remains valid for historical projects.
  if (restoreResidentPage && !validateStoredProjectMaterial(*loaded)) {
#ifdef ARDUINO
    Serial.println("[SCENE-LOAD] rejected stage=stored_material");
#endif
    return false;
  }
  if (prepare) {
    const uint8_t slotA = clampIndex(observer.synthBankIndex(0), kBankCount) *
        Bank<SynthPattern>::kPatterns + clampPatternIndex(observer.synthPatternIndex(0));
    const uint8_t slotB = clampIndex(observer.synthBankIndex(1), kBankCount) *
        Bank<SynthPattern>::kPatterns + clampPatternIndex(observer.synthPatternIndex(1));
    if (!prepare(*loaded, slotA, slotB)) {
#ifdef ARDUINO
      Serial.println("[SCENE-LOAD] rejected stage=melody_prepare");
#endif
      return false;
    }
  }
  // Streaming filters may reject the completed input after JSON parsing.
  // Their final acknowledgement must precede canonical Scene publication.
  if (acknowledge && !acknowledge()) {
#ifdef ARDUINO
    Serial.println("[SCENE-LOAD] rejected stage=finish_ack");
#endif
    return false;
  }

  *scene_ = *loaded;
  markSceneReplaced();
  currentPageIndex_ = 0;
  PatternPagingService::resetLoadedPageIndex();
  // Songs are already in *loaded (target_.songs populated by observer)
  // scene_->songs[0] = observer.songs(0); // Not needed, observer writes to loaded->songs
  drumPatternIndex_ = clampPatternIndex(observer.drumPatternIndex());
  synthPatternIndex_[0] = clampPatternIndex(observer.synthPatternIndex(0));
  synthPatternIndex_[1] = clampPatternIndex(observer.synthPatternIndex(1));
  drumBankIndex_ = clampIndex(observer.drumBankIndex(), kBankCount);
  synthBankIndex_[0] = clampIndex(observer.synthBankIndex(0), kBankCount);
  synthBankIndex_[1] = clampIndex(observer.synthBankIndex(1), kBankCount);
  synthBankIndex_[1] = clampIndex(observer.synthBankIndex(1), kBankCount);
  
  // A mapped project's explicit empty rows are intentional silence. Only
  // infer the selected patterns when a SONG is absent or needs legacy migration.
  bool hasSongData = scene_->songExportMap.assigned && observer.hasSong();
  for (int s = 0; s < 2 && !hasSongData; ++s) {
      if (scene_->songs[s].length > 1 || scene_->songs[s].positions[0].dx) {
          hasSongData = true;
          break;
      }
      for(int i=0; i<scene_->songs[s].length; ++i) {
          for(int t=0; t<SongPosition::kTrackCount; ++t) {
              if (scene_->songs[s].positions[i].patterns[t] != -1) {
                  hasSongData = true; 
                  goto check_done;
              }
          }
      }
  }
  check_done:

  if (!hasSongData) {
    scene_->songs[0].length = 1;
    scene_->songs[0].positions[0].patterns[0] = songPatternFromBank(synthBankIndex_[0],
                                                               clampPatternIndex(synthPatternIndex_[0]));
    scene_->songs[0].positions[0].patterns[1] = songPatternFromBank(synthBankIndex_[1],
                                                               clampPatternIndex(synthPatternIndex_[1]));
    scene_->songs[0].positions[0].patterns[2] = songPatternFromBank(drumBankIndex_,
                                                               drumPatternIndex_);
  }
  for (int i = 0; i < DrumPatternSet::kVoices; ++i) {
    drumMute_[i] = observer.drumMute(i);
  }
  synthMute_[0] = observer.synthMute(0);
  synthMute_[1] = observer.synthMute(1);
  synthDistortion_[0] = observer.synthDistortionEnabled(0);
  synthDistortion_[1] = observer.synthDistortionEnabled(1);
  synthDelay_[0] = observer.synthDelayEnabled(0);
  synthDelay_[1] = observer.synthDelayEnabled(1);
  synthParameters_[0] = observer.synthParameters(0);
  synthParameters_[1] = observer.synthParameters(1);
  legacySynthParametersPresent_[0] = observer.legacySynthParametersPresent(0);
  legacySynthParametersPresent_[1] = observer.legacySynthParametersPresent(1);
  synthEngineNames_[0] = observer.synthEngineName(0);
  synthEngineNames_[1] = observer.synthEngineName(1);
  clearVersionedSynthState();
  if (observer.hasVersionedSynthState()) {
    setSynthPatch(0, observer.synthPatch(0));
    setSynthPatch(1, observer.synthPatch(1));
    synthEngineNames_[0] = synthPatch_[0].engineName;
    synthEngineNames_[1] = synthPatch_[1].engineName;
  }
  drumEngineName_ = observer.drumEngineName();
  setSongLength(scene_->songs[scene_->activeSongSlot].length);
  songPosition_ = clampSongPosition(observer.songPosition());
  songMode_ = observer.songMode();
  loopMode_ = observer.loopMode();
  loopStartRow_ = observer.loopStartRow();
  loopEndRow_ = observer.loopEndRow();
  clampLoopRange();
  setBpm(observer.bpm());
  setMode(observer.mode());
  setGrooveFlavor(scene_->grooveFlavor);
  setMidiOutDestination(scene_->midiOutDest);

  // Restore Sampler/Tape from observer target (the loaded scene)
  // Observer target was 'loaded' unique_ptr, which we copied to scene_ at 1397.
  // So it's already in scene_-> We just need to make sure MiniAcid pulls it.

  // This is the single chokepoint every scene-replacement path converges on
  // (main load, auto/recovery load, and the SDL/string loadScene() path all
  // call loadSceneEvented -> here). Only a successful replacement reaches
  // this line -- the parse-failure path above returns false first -- so this
  // is exactly "successful Scene replacement", never a load attempt alone
  // (spec section 22: markLoadSucceeded()/revision bumps/setCurrentSceneName
  // are NOT equivalent and must not be used as this trigger).
  GroovePuterState::resetGeneratedPhraseProductState();

  return true;
}

int SceneManager::clampPatternIndex(int idx) const {
  return clampIndex(idx, Bank<DrumPatternSet>::kPatterns);
}

int SceneManager::clampBankIndex(int idx) const {
  return clampIndex(idx, kBankCount);
}

int SceneManager::clampSynthIndex(int idx) const {
  if (idx < 0) return 0;
  if (idx > 1) return 1;
  return idx;
}

int SceneManager::clampSongPosition(int position) const {
  int len = songLength();
  if (len < 1) len = 1;
  if (position < 0) return 0;
  if (position >= len) return len - 1;
  if (position >= Song::kMaxPositions) return Song::kMaxPositions - 1;
  return position;
}

int SceneManager::clampSongLength(int length) const {
  if (length < 1) return 1;
  if (length > Song::kMaxPositions) return Song::kMaxPositions;
  return length;
}

int SceneManager::songTrackToIndex(SongTrack track) const {
  switch (track) {
  case SongTrack::SynthA: return 0;
  case SongTrack::SynthB: return 1;
  case SongTrack::Drums: return 2;
  case SongTrack::Voice: return 3;
  default: return -1;
  }
}

void SceneManager::trimSongLength() {
  int lastUsed = -1;
  Song& s = scene_->songs[scene_->activeSongSlot];
  for (int pos = s.length - 1; pos >= 0; --pos) {
    bool hasData = s.positions[pos].dx != 0;
    for (int t = 0; t < SongPosition::kTrackCount; ++t) {
      if (s.positions[pos].patterns[t] >= 0) {
        hasData = true;
        break;
      }
    }
    if (hasData) {
      lastUsed = pos;
      break;
    }
  }
  int newLength = lastUsed >= 0 ? lastUsed + 1 : 1;
  s.length = clampSongLength(newLength);
  if (songPosition_ >= s.length) songPosition_ = s.length - 1;
  clampLoopRange();
}

void SceneManager::clearSongData(Song& song) const {
  clearSong(song);
}

void SceneManager::clampLoopRange() {
  int len = songLength();
  int maxPos = len - 1;
  if (maxPos < 0) maxPos = 0;
  if (loopStartRow_ < 0) loopStartRow_ = 0;
  if (loopEndRow_ < 0) loopEndRow_ = 0;
  if (loopStartRow_ > maxPos) loopStartRow_ = maxPos;
  if (loopEndRow_ > maxPos) loopEndRow_ = maxPos;
  if (loopStartRow_ > loopEndRow_) {
    int tmp = loopStartRow_;
    loopStartRow_ = loopEndRow_;
    loopEndRow_ = tmp;
  }
}
