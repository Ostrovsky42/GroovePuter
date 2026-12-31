#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>
#include "src/audio/pattern_paging.h"
#include "src/input/looper.h"
#include "src/input/looper_melody_export.h"
#include "src/input/looper_project.h"
#include "src/ui/dx_slot_selection.h"

namespace GroovePuterLooper {

// Main loop only. Passive post-keyboard edge history for direct DX mono.
// No clock, recording state machine, note player or active-note ownership.
// service() receives exactly the view passed to Looper::service().
class History final : public PerformanceInputObserver {
public:
    enum class Result { Ready, Empty, Busy, Stale, Unsupported, Overflow, NoMemory, Saved };
    static constexpr unsigned capacity = 128;
    static constexpr unsigned bars = 2;
    static constexpr unsigned steps = bars * kStepsPerBar;
    static constexpr unsigned span = steps * kTicksPerStep;

    void service(const TransportView* view) {
        if (!sameProject()) clear();
        missed_ = !view;
        if (missed_) return;
        if (!view->playing) { running_ = false; return; }
        const double tick = std::floor(view->steps * kTicksPerStep + 0.5);
        if (!std::isfinite(tick) || tick < 0 || tick >= UINT32_MAX) { clear(); return; }
        if (!running_ || view->epoch != epoch_) {
            clear();
            const auto& name = PatternPagingService::currentProjectName();
            if (name.empty() || name.size() >= sizeof(project_)) return;
            std::memcpy(project_, name.c_str(), name.size() + 1);
            generation_ = SceneManager::replaceGeneration();
            epoch_ = view->epoch;
            running_ = true;
        }
        now_ = std::max(now_, static_cast<uint32_t>(tick));
    }

    void onPerformanceInputNote(bool, uint16_t, uint8_t, uint8_t) override {}
    void onPerformanceOutput(const MusicalEvent& e) override {
        if (!running_ || e.target != MusicalEventTarget::Dx || !sameProject()) return;
        if (e.type != MusicalEventType::NoteOn && e.type != MusicalEventType::NoteOff &&
            e.type != MusicalEventType::AllNotesOff) return;
        if (missed_ || e.source != MusicalEventSource::PerformanceKeyboard) {
            problem_ = Result::Unsupported;
            return;
        }
        if (count_ == capacity) {
            // Keep only the mono state preceding the oldest surviving edge.
            // A window containing any lost transitions must fail as a whole.
            const auto old = events_[head_];
            if (old.velocity || old.note == 255 || old.note == carry_.note) carry_ = old;
            lost_ = ticks_[head_];
            wrapped_ = true;
            head_ = (head_ + 1) % capacity;
            --count_;
        }
        const unsigned at = (head_ + count_++) % capacity;
        ticks_[at] = now_;
        if (e.type == MusicalEventType::NoteOn && e.velocity) lastAttack_ = now_;
        events_[at] = {
            e.type == MusicalEventType::AllNotesOff ? uint8_t{255} : e.note,
            e.type == MusicalEventType::NoteOn ? e.velocity : uint8_t{0}};
    }

    Result preview(TakeBuffer& out) const {
        out = {};
        if (!sameProject()) return Result::Stale;
        if (running_) return Result::Busy;
        if (problem_ != Result::Ready) return problem_;
        // Replay just the retained transitions into the existing layer on demand.
        // A mono attack implicitly releases its predecessor, as in REC SOUND.
        LoopLayer scratch;
        scratch.reset();
        const uint32_t right = std::max(now_, lastAttack_ + 1);
        const uint32_t left = right > span ? right - span : 0;
        if (wrapped_ && lost_ >= left) return Result::Overflow;
        Edge held = carry_;
        uint32_t attack = 0;
        auto close = [&](uint32_t end) {
            if (!held.velocity || end < left || (end == left && attack < left) || attack >= right) return true;
            const double start = double(std::max(attack, left) - left) / kTicksPerStep;
            if (scratch.noteOn(1, 0, held.note, held.velocity, start, steps)
                    != LoopLayer::Write::Stored) return false;
            return scratch.noteOff(1, double(end - left) / kTicksPerStep, steps);
        };
        for (unsigned i = 0; i < count_; ++i) {
            const unsigned at = (head_ + i) % capacity;
            const Edge e = events_[at];
            if (!e.velocity && e.note != 255 && e.note != held.note) continue;
            if (!close(ticks_[at])) return Result::Overflow;
            held = e;
            attack = ticks_[at];
        }
        if (!close(right)) return Result::Overflow;
        const auto result = loopToMelody(scratch, steps, bars, 0, out);
        if (result == MelodyExportResult::Empty) return Result::Empty;
        return result == MelodyExportResult::Ok ? Result::Ready : Result::Overflow;
    }

    // Match SONG independent-copy protection. Even disabled Melodies, edited
    // rests and references outside a song's visible length reserve a slot.
    int freeSlot(const MiniAcid& engine) const {
        if (engine.isPlaying() || engine.isPageLoading() || engine.pairPlayActive(2)) return -1;
        const Scene& scene = engine.sceneManager().currentScene();
        uint16_t used = scene.dxMelodies.enabled;
        for (const auto& song : scene.songs)
            for (const auto& row : song.positions)
                if (row.dx && row.dx <= 16) used |= 1u << (row.dx - 1);
        for (int slot = 0; slot < 16; ++slot) {
            if (slot == scene.dx.selected || slot + 1 == engine.dxPlayingPattern() ||
                (used & (1u << slot)) || scene.dxMelodies.slots[slot]) continue;
            bool empty = true;
            for (const auto& s : scene.dx.patterns[slot].steps)
                if (s.note || s.velocity != DxStep{}.velocity || s.gate != DxStep{}.gate)
                    empty = false;
            if (empty) return slot;
        }
        return -1;
    }

    // Caller explicitly confirms the displayed destination. The existing
    // keepDxTake owner prepares memory before invoking the publication guard.
    template<class Guard>
    Result save(MiniAcid& engine, int slot, Guard guard) const try {
        if (slot < 0 || slot != freeSlot(engine)) return Result::Stale;
        std::unique_ptr<TakeBuffer> melody(new (std::nothrow) TakeBuffer());
        if (!melody) return Result::NoMemory;
        const auto prepared = preview(*melody);
        if (prepared != Result::Ready) return prepared;
        const auto epoch = epoch_;
        const auto generation = generation_;
        const bool saved = keepDxTake(engine, slot, std::move(melody), [&](auto apply) {
            guard([&] {
                if (running_ || epoch != epoch_ || generation != generation_ ||
                    !sameProject() || slot != freeSlot(engine)) return;
                const int previous = engine.sceneManager().currentScene().dx.selected;
                GroovePuterUi::selectDxSlot(engine, slot);
                apply();
                if (!engine.sceneManager().currentScene().dxMelodyActive())
                    GroovePuterUi::selectDxSlot(engine, previous);
            });
        });
        return saved ? Result::Saved : Result::Stale;
    } catch (const std::bad_alloc&) {
        // Host only: keepDxTake constructs a shared_ptr control block before
        // publication. A no-exceptions board needs a different allocation path.
        return Result::NoMemory;
    }

private:
    struct Edge { uint8_t note, velocity; };
    bool sameProject() const {
        return project_[0] && generation_ == SceneManager::replaceGeneration() &&
               PatternPagingService::currentProjectName() == project_;
    }
    void clear() {
        project_[0] = 0;
        head_ = count_ = now_ = lastAttack_ = 0;
        carry_ = {};
        running_ = wrapped_ = false;
        problem_ = Result::Ready;
    }
    uint32_t ticks_[capacity]{};
    Edge events_[capacity]{};
    char project_[64]{};
    uint32_t epoch_ = 0, now_ = 0;
    uint32_t lost_ = 0, lastAttack_ = 0;
    unsigned head_ = 0, count_ = 0;
    Edge carry_{};
    bool wrapped_ = false, missed_ = false;
    Result problem_ = Result::Ready;
    uint8_t generation_ = 0;
    bool running_ = false;
};
} // namespace GroovePuterLooper
