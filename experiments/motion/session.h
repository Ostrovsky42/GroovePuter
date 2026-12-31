#pragma once

#include "step_locks.h"
#include "src/input/live_parameter.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/state/material_identity.h"
#include <cstdio>

namespace Motion {
using Position = GroovePuterMidi::ProjectTransportBlockSnapshot;
using Reference = GroovePuterMaterial::MaterialReference;

inline bool decodePayload(const std::string& s, Reference& ref, KnobMotion::Take& take) {
    if (s.size() < 32 || s.size() > 280 ||
        s.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
    unsigned voice, slot, id;
    if (std::sscanf(s.c_str(), "%2x%2x%8x", &voice, &slot, &id) != 3 ||
        voice > 1 || !id || !take.decode(s.substr(12)) || take.bars != 1 ||
        take.address[0] != voice * 24 || take.address[1] != voice * 24 + 12 ||
        take.address[2] != KnobMotion::empty || take.address[3] != KnobMotion::empty) return false;
    for (unsigned i = 0; i < take.count; ++i) if (take.points[i].tick % 6) return false;
    ref = {{uint8_t(voice), uint8_t(slot)}, {id}};
    return true;
}

// Host-only storage hook. Keep experimental data away from the legacy
// continuous player, which would interpolate into unowned steps.
struct Storage : SceneStorageSdl {
    std::string payload;
    bool writingLocks = false;
    using SceneStorageSdl::writeScene;
    using SceneStorageSdl::readScene;

    bool writeScene(const std::string& json) override {
        if (!writingLocks) return SceneStorageSdl::writeScene(json);
        auto data = json;
        const std::string key = "\"knobMotion\":\"";
        const auto p = data.find(key);
        if (p == std::string::npos || data.find(key, p + 1) != std::string::npos) return false;
        const auto end = data.find('"', p + key.size());
        if (end == std::string::npos || data.substr(p + key.size(), end - p - key.size()) !=
            payload.substr(12)) return false;
        data.replace(p, end - p, "\"motionLocks1\":\"" + payload);
        return SceneStorageSdl::writeScene(data);
    }

    bool readScene(std::string& json) override {
        if (!SceneStorageSdl::readScene(json)) return false;
        ArduinoJson::JsonDocument fields, selected;
        fields["state"]["motionLocks1"] = true;
        fields["state"]["knobMotion"] = true;
        if (ArduinoJson::deserializeJson(selected, json,
            ArduinoJson::DeserializationOption::Filter(fields))) return false;
        // Validate the extension BEFORE SceneStorageSdl publishes this project.
        const auto state = selected["state"].as<ArduinoJson::JsonObjectConst>();
        payload.clear();
        if (!state["motionLocks1"].is<ArduinoJson::JsonVariantConst>()) return true;
        if (!state["motionLocks1"].is<const char*>() || !state["knobMotion"].isNull()) return false;
        const std::string bytes = state["motionLocks1"].as<std::string>();
        Reference ignored;
        KnobMotion::Take scratch;
        if (!decodePayload(bytes, ignored, scratch)) return false;
        payload = bytes;
        return true;
    }
};

// Single control thread only. Borrows the existing global Recorder including
// its work/previous buffers. The normal serviceMotion must not run in parallel.
class Session {
    MiniAcid& engine;
    Storage& storage;
    KnobMotion::Recorder& r = KnobMotion::recorder();
    Reference ref{};
    uint32_t epoch = 0;
    uint16_t touched[2]{};
    int pending[2]{-1, -1};
    unsigned current = 0;

    Reference target(unsigned voice) const {
        if (voice > 1 || engine.songModeEnabled() || engine.pairPlayActive(voice) ||
            engine.isPageLoading() || engine.soundMode(voice) == SoundMode::Lock ||
            engine.soundManual(voice, 0) || engine.liveMixModeEnabled() ||
            engine.currentSynthEngineName(voice) != "TB303" ||
            !engine.is303DelayEnabled(voice)) return {};
        const int slot = engine.display303PatternIndex(voice);
        if (slot < 0 || slot >= kMaxPatterns) return {};
        const auto& meta = engine.sceneManager().currentScene().materialSlots[voice][slot % kPatternsPerPage];
        return {{uint8_t(voice), uint8_t(slot)}, meta.id};
    }

    bool owned() const {
        if (r.play || !ref.id.valid()) return false;
        const auto t = target(ref.address.voice);
        return materialReferenceMatches(ref, t.address, t.id);
    }

    void flush() {
        for (int lane = 0; lane < 2; ++lane) {
            if (pending[lane] < 0) continue;
            r.manual(ref.address.voice, lane ? 12 : 0, pending[lane], r.begin + current * 6);
            touched[lane] |= 1u << current;
            pending[lane] = -1;
        }
    }

    bool change(unsigned lane, unsigned step, int value) {
        if (!owned() || r.recording() || lane >= 2 || step >= 16 ||
            valueAt(r.take, lane, step * 6) == value) return false;
        r.previous = r.take;
        r.canUndo = true;
        r.take.count = 0;
        for (unsigned s = 0; s < 16; ++s) {
            for (unsigned l = 0; l < 2; ++l) {
                const int v = s == step && l == lane ? value : valueAt(r.previous, l, s * 6);
                if (v >= 0) r.take.points[r.take.count++] = {uint16_t(s * 6), uint8_t(l), uint8_t(v)};
            }
        }
        r.dirty = true;
        return true;
    }

public:
    Session(MiniAcid& e, Storage& s) : engine(e), storage(s) {}

    bool begin(unsigned voice, const Position& p) {
        const auto t = target(voice);
        const auto tick = KnobMotion::tickOf(p);
        if (!t.id.valid() || !p.valid || !p.playing || tick % 96 || r.armed || r.recording() ||
            ((r.take.count || r.canUndo) && (!owned() || ref.address.voice != voice))) return false;
        ref = t;
        epoch = p.transportEpoch;
        touched[0] = touched[1] = current = 0;
        pending[0] = pending[1] = -1;
        const uint8_t params[] = {0, 12, 0, 0};
        r.play = r.running = false;
        r.arm(1, voice, params, 15);
        r.work.address[2] = r.work.address[3] = KnobMotion::empty;
        r.advance(tick);
        return r.recording();
    }

    bool move(unsigned voice, int param, int value, const Position& p) {
        if (!r.recording()) return false;
        if (!owned() || !p.valid || !p.playing || epoch != p.transportEpoch) {
            r.cancel();
            return false;
        }
        const unsigned step = (KnobMotion::tickOf(p) - r.begin) / 6;
        if (voice != ref.address.voice || (param != 0 && param != 12) || unsigned(value) > 127 ||
            step < current || step >= 16) return false;
        if (step != current) flush();
        current = step;
        pending[param == 12] = value; // last gesture per lane and step
        return true;
    }

    bool finish(const Position& p) {
        if (!r.recording()) return false;
        const auto tick = KnobMotion::tickOf(p);
        if (!owned() || !p.valid || !p.playing || epoch != p.transportEpoch ||
            tick - r.begin != 96 || KnobMotion::overflow) {
            r.cancel();
            return false;
        }
        flush();
        if (!r.work.count) { r.cancel(); return false; }
        r.advance(tick);
        r.play = false;
        // Recorder compresses collinear moves. Recover only the actually
        // touched steps and retain the old take in Recorder::previous.
        r.take.count = 0;
        for (unsigned s = 0; s < 16; ++s) for (unsigned l = 0; l < 2; ++l) {
            if (!(touched[l] & (1u << s))) continue;
            const auto v = r.work.at(l, s * 6);
            r.take.points[r.take.count++] = {uint16_t(s * 6), uint8_t(l), uint8_t(v)};
        }
        return true;
    }

    bool edit(unsigned lane, unsigned step, int value) {
        return unsigned(value) <= 127 && change(lane, step, value);
    }
    bool erase(unsigned lane, unsigned step) { return change(lane, step, -1); }
    bool clear() {
        if (!owned() || r.recording() || !r.take.count) return false;
        r.clear();
        return true;
    }
    bool undo() {
        if (!owned() || r.recording() || !r.canUndo) return false;
        r.undo();
        return true;
    }

    // Offline rendering only. The scoped values never enter the saved base patch.
    template<class Render> void withTick(const Position& p, Render render) {
        if (!p.valid || !p.playing || !r.take.count || r.recording() || !owned()) {
            render();
            return;
        }
        const auto tick = KnobMotion::tickOf(p) % 96;
        const auto voice = ref.address.voice;
        const float cutoff = engine.synthParameter(voice, 0).value();
        const float mix = engine.tempoDelay(voice).mixValue();
        const int c = valueAt(r.take, 0, tick), d = valueAt(r.take, 1, tick);
        if (c >= 0) LiveLearn::applyLiveParameter(engine, {voice, 0}, c, LiveLearn::ChangeOrigin::Automation);
        if (d >= 0) LiveLearn::applyLiveParameter(engine, {voice, 12}, d, LiveLearn::ChangeOrigin::Automation);
        render();
        if (c >= 0) engine.set303Parameter(TB303ParamId::Cutoff, cutoff, voice);
        if (d >= 0) engine.tempoDelay(voice).setMix(mix);
    }

    bool save(const std::string& name) {
        if (!owned() || r.recording() || engine.isPlaying()) return false;
        char header[13];
        std::snprintf(header, sizeof(header), "%02x%02x%08x", unsigned(ref.address.voice),
                      unsigned(ref.address.globalSlot), unsigned(ref.id.value));
        storage.writingLocks = r.take.count != 0;
        storage.payload = r.take.count ? header + r.take.encode() : "";
        const bool ok = engine.saveSceneAs(name);
        storage.writingLocks = false;
        return ok;
    }

    bool open(const std::string& name) {
        if (engine.isPlaying() || r.recording()) return false;
        storage.payload.clear();
        if (!engine.loadSceneByName(name)) return false;
        ref = {};
        const auto& s = storage.payload;
        if (s.empty()) return true;
        if (r.take.count || !decodePayload(s, ref, r.work)) return false;
        r.take = r.work;
        r.play = false;
        return true;
    }
};
}
