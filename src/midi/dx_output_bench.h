#pragma once
#ifndef GROOVEPUTER_DX_OUTPUT_BENCH_H
#define GROOVEPUTER_DX_OUTPUT_BENCH_H

#include <cstdint>

#include "midi_note_ownership_table.h"
#include "midi_realtime_word.h"
#include "midi_transport.h"
#include "midi_transport_capabilities.h"
#include "scheduled_midi_transport_event.h"

namespace GroovePuterMidi {

// The member (usb or din) is the physical port. PLAY and LIVE can join at
// the same address, while sync is always a single subscription per port.
struct DxPortRoute {
    MidiDeviceProfile profile;
    uint8_t channel;
    int8_t transpose;
    bool play;
    bool live;
    bool sync;

    bool valid() const {
        return channel <= kMidiChannelMax &&
               isKnownMidiDeviceProfile(static_cast<uint8_t>(profile));
    }
};

struct DxOutputRoutes {
    DxPortRoute usb{MidiDeviceProfile::Reaper, 2, 0, true, false, false};
    DxPortRoute din{MidiDeviceProfile::SeqtrakNative, 9, 0, true, true, true};
};

// Exclusive bench only. Never put this next to UsbMidiOutput on the same
// wires. The dispatcher owns both already-open transports and calls service()
// even in silence. Only stageRoutes() may run elsewhere (one control producer).
class DxOutputBench {
    using Source = MusicalEventSource;
    using Type = MusicalEventType;
    using Sync = MidiTransportEventType;
    // SPP is System Common, outside MidiTransportEventType. Keep the
    // dispatcher's compact transport event unchanged and tag it locally.
    struct Command {
        explicit Command(Sync type) : type(type) {}
        explicit Command(uint16_t beats) : position(true), beats(beats) {}
        Sync type = Sync::Clock;
        bool position = false;
        uint16_t beats = 0;
        Command() = default;
    };

public:
    static constexpr uint8_t kVoiceCapacity = 24;
    static constexpr uint8_t kWriteBudget = 4; // per port, including failed attempts
    struct Diagnostics {
        uint32_t droppedAttacks = 0;
        uint32_t refusedReleases = 0;
        uint32_t droppedSync = 0;
    };

    class Port {
    public:
        uint32_t session() const { return session_; }
        bool checkOutput() const { return checkOutput_; }
        uint8_t voiceCount() const { return count_; }
        uint16_t ownedChannels() const { return owners_.channelMask(); }
        uint8_t ownerCount(uint8_t ch, uint8_t note) const {
            return owners_.wireOwnerCount(ch, note);
        }
        const Diagnostics& diagnostics() const { return diagnostics_; }

    private:
        friend class DxOutputBench;
        explicit Port(IMidiTransport& wire) : wire_(wire) {}

        // A queued attack reserves its own slot. The same slot holds the
        // accepted owner, then any release debt. No release needs free space.
        // Port and session are implicit: no record survives closeSession().
        enum class State : uint8_t { Queued, Held, Releasing };
        struct Voice {
            uint32_t press;
            uint32_t generation;
            Source source;
            uint8_t channel;
            uint8_t note;
            uint8_t velocity;
            State state = State::Queued;
            uint8_t backoffMs = 0;
            uint32_t retryAt = 0;
        };

        void closeSession() {
            if (!online_) return;
            checkOutput_ |= owners_.liveCells() != 0;
            ++session_;
            online_ = false;
            count_ = 0;
            owners_.clear();
            clearSync();
        }

        void poll(bool enabled) {
            const bool online = enabled && wire_.mounted();
            const uint32_t epoch = wire_.controllerStateEpoch();
            if (!online || epoch != epoch_) closeSession();
            epoch_ = epoch;
            online_ = online;
        }

        void erase(uint8_t i) {
            --count_;
            for (; i < count_; ++i) voices_[i] = voices_[i + 1];
        }

        // Only a genuine new attack needs a write. Never join the previous
        // lifetime of a note whose last owner has already requested release.
        bool releasing(const Voice& v) const {
            for (uint8_t i = 0; i < count_; ++i) {
                const Voice& other = voices_[i];
                if (other.state == State::Releasing && v.channel == other.channel &&
                    v.note == other.note) return true;
            }
            return false;
        }

        void note(const MusicalEvent& event, uint32_t press, uint32_t generation,
                  const DxPortRoute& route) {
            const bool attack = event.type == Type::NoteOn && event.velocity != 0;
            for (uint8_t i = 0; i < count_; ++i) {
                const Voice& v = voices_[i];
                if (v.source != event.source || v.press != press ||
                    v.generation != generation || v.state == State::Releasing) continue;
                if (!attack) release(i, event.velocity);
                return;
            }
            if (!attack || !online_ ||
                !(event.source == Source::PatternPlayer ? route.play : route.live)) return;
            const int mapped = event.note + route.transpose;
            if (count_ == kVoiceCapacity || event.note > 127 || mapped < 0 ||
                mapped > 127 || event.velocity > 127) {
                ++diagnostics_.droppedAttacks;
                return;
            }
            Voice& v = voices_[count_++];
            v = {press, generation, event.source, route.channel,
                 static_cast<uint8_t>(mapped), event.velocity};
            // Joining a sounding voice does not wait for the USB pacer.
            auto* cell = owners_.peek(v.channel, v.note);
            if (cell && !releasing(v)) {
                ++cell->wire;
                v.state = State::Held;
            }
        }

        void release(uint8_t i, uint8_t velocity = 0) {
            Voice& v = voices_[i];
            if (v.state == State::Releasing) return;
            if (v.state == State::Queued) {
                erase(i); // release overtook a paced attack: nothing sounded
                return;
            }
            auto* cell = owners_.peek(v.channel, v.note);
            if (cell->wire > 1) {
                --cell->wire;
                erase(i);
                return;
            }
            v.state = State::Releasing;
            v.velocity = velocity & 0x7f;
        }

        void releaseLanes(bool play, bool live) {
            for (uint8_t i = count_; i > 0; --i) {
                if (voices_[i - 1].source == Source::PatternPlayer ? play : live)
                    release(i - 1);
            }
        }

        void changeRoute(const DxPortRoute& before, const DxPortRoute& after) {
            const bool moved = before.channel != after.channel ||
                               before.transpose != after.transpose;
            releaseLanes(moved || !after.play, moved || !after.live);
            if (!after.sync || before.profile != after.profile) clearSync();
        }

        void clearSync() { syncCount_ = 0; }

        void enqueue(Command cmd, const DxPortRoute& route) {
            if (!online_ || !route.sync) return;
            const auto caps = midiTransportCapabilitiesForProfile(route.profile);
            if (cmd.position) {
                if (!caps.songPositionTx) return;
            } else {
                switch (cmd.type) {
                    case Sync::Clock: if (!caps.clockTx) return; break;
                    case Sync::Start: if (!caps.startTx) return; break;
                    case Sync::Continue: if (!caps.continueTx) return; break;
                    case Sync::Stop:
                        if (!caps.stopTx) return;
                        clearSync(); // never replay old ticks after a stop
                        break;
                }
            }
            if (syncCount_ == kSyncCapacity) {
                ++diagnostics_.droppedSync;
                return;
            }
            sync_[syncCount_++] = cmd;
        }

        bool send(Command cmd) {
            if (cmd.position) return wire_.sendSongPositionPointer(cmd.beats);
            switch (cmd.type) {
                case Sync::Clock: return wire_.sendTimingClock();
                case Sync::Start: return wire_.sendStart();
                case Sync::Continue: return wire_.sendContinue();
                case Sync::Stop: return wire_.sendStop();
            }
            return false;
        }

        void serviceSync(uint32_t now, uint8_t& budget, uint8_t limit) {
            while (syncCount_ && limit && wire_.readyToSend(now)) {
                --limit;
                --budget;
                const Command cmd = sync_[0];
                if (send(cmd)) wire_.flush();
                else if (cmd.position || cmd.type != Sync::Clock)
                    break; // a refused lifecycle message stays in front of clocks
                else ++diagnostics_.droppedSync;
                --syncCount_;
                for (uint8_t j = 0; j < syncCount_; ++j) sync_[j] = sync_[j + 1];
            }
        }

        void service(uint32_t now) {
            if (!online_) return;
            uint8_t budget = kWriteBudget;
            // Stop ahead of a burst of releases. Reserve the rest of the
            // pass for due NoteOffs before draining any other sync backlog.
            const bool stopFirst = syncCount_ && sync_[0].type == Sync::Stop;
            if (stopFirst) serviceSync(now, budget, 1);
            for (uint8_t i = 0; i < count_ && budget;) {
                Voice& v = voices_[i];
                if (v.state != State::Releasing ||
                    (v.backoffMs && midiSequenceBefore(now, v.retryAt))) {
                    ++i;
                    continue;
                }
                if (!wire_.readyToSend(now)) return;
                --budget;
                if (!wire_.sendNoteOff(v.channel, v.note, v.velocity)) {
                    ++diagnostics_.refusedReleases;
                    v.backoffMs = !v.backoffMs ? 5 : (v.backoffMs == 5 ? 10 : 20);
                    v.retryAt = now + v.backoffMs * 1000u;
                    ++i;
                    continue;
                }
                wire_.flush();
                owners_.peek(v.channel, v.note)->wire = 0;
                owners_.prune();
                erase(i);
            }
            if (!stopFirst) serviceSync(now, budget, budget);
            if (syncCount_) return; // no attack may pass a refused Start/Continue
            for (uint8_t i = 0; i < count_ && budget;) {
                Voice& v = voices_[i];
                if (v.state != State::Queued || releasing(v)) {
                    ++i;
                    continue;
                }
                if (!wire_.readyToSend(now)) return;
                auto* cell = owners_.open(v.channel, v.note);
                if (cell && !cell->wire) {
                    --budget;
                    if (wire_.sendNoteOn(v.channel, v.note, v.velocity)) wire_.flush();
                    else cell = nullptr;
                }
                if (!cell) {
                    owners_.prune();
                    ++diagnostics_.droppedAttacks;
                    erase(i);
                    continue;
                }
                // A second owner may already be queued behind this one.
                // Coalescing costs no wire writes and must finish before a
                // mute can close the newly accepted lifetime.
                for (uint8_t j = i; j < count_; ++j) {
                    Voice& join = voices_[j];
                    if (join.state == State::Queued && join.channel == v.channel &&
                        join.note == v.note) {
                        ++cell->wire;
                        join.state = State::Held;
                    }
                }
                ++i;
            }
        }

        IMidiTransport& wire_;
        MidiEndpointOwnershipTable owners_;
        Voice voices_[kVoiceCapacity]{};
        static constexpr uint8_t kSyncCapacity = 8;
        Command sync_[kSyncCapacity]{};
        Diagnostics diagnostics_{};
        uint32_t session_ = 1, epoch_ = 0;
        uint8_t count_ = 0, syncCount_ = 0;
        bool online_ = false, checkOutput_ = false;
    };

    DxOutputBench(IMidiTransport& usb, IMidiTransport& din) : usb_(usb), din_(din) {}

    const Port& usb() const { return usb_; }
    const Port& din() const { return din_; }
    void setComputerRole(bool computer) { computer_ = computer; usb_.poll(computer_); }
    // Use for detach/reattach between two polls, even if mounted() stayed true.
    void closeUsbSession() { usb_.closeSession(); }

    // Double-buffer handoff. No overwrite until the dispatcher has retired the
    // previous snapshot. A later control edit can retry after a false return.
    bool stageRoutes(const DxOutputRoutes& routes) {
        const uint32_t seq = published_.loadRelaxed();
        if (!routes.usb.valid() || !routes.din.valid() ||
            seq != applied_.loadAcquire()) return false;
        snapshots_[(seq + 1) & 1] = routes;
        published_.storeRelease(seq + 1);
        return true;
    }
    bool applyRoutes(bool playing, bool barBoundary) {
        if (playing && !barBoundary) return false;
        const uint32_t seq = published_.loadAcquire();
        if (seq == applied_.loadRelaxed()) return false;
        const auto& next = snapshots_[seq & 1];
        usb_.changeRoute(current().usb, next.usb);
        din_.changeRoute(current().din, next.din);
        applied_.storeRelease(seq);
        return true;
    }

    // Only DX PLAY and keyboard LIVE (mono/poly) are in this bench. The
    // dispatcher supplies a matching press instance on NoteOn/Off and the
    // generation from the owning queue. No generic CC, Studio, SysEx, Answer,
    // LOOP, ARP or other target can get mirrored by this entry point.
    void handleMusicalEvent(const MusicalEvent& event, uint32_t press, uint32_t generation) {
        const bool play = event.source == Source::PatternPlayer;
        if (event.target != MusicalEventTarget::Dx ||
            (!play && event.source != Source::PerformanceKeyboard &&
             event.source != Source::PerformanceKeyboardPoly) ||
            (event.flags & (kMusicalEventWireChannel | kMusicalEventAnswerFollowDx |
                            kMusicalEventLoopLane))) return;
        if (event.type == Type::AllNotesOff) {
            barrier(play, generation);
            return;
        }
        if ((event.type != Type::NoteOn && event.type != Type::NoteOff) ||
            (play ? muted_ || generation != playGeneration_ : generation != liveGeneration_))
            return;
        poll();
        usb_.note(event, press, generation, current().usb);
        din_.note(event, press, generation, current().din);
    }

    // Supply the post-barrier DX generation from the scheduled queue.
    // Unmute alone does not roll the generation or flush a fresh attack.
    void mutePlay(bool muted, uint32_t generation) {
        if (midiSequenceBefore(generation, playGeneration_)) return;
        if (muted || generation != playGeneration_) barrier(true, generation);
        muted_ = muted;
    }
    // A standalone Stop advances both bench generations. Subsequent
    // events must belong to the next lifetime, including after Start.
    void stop() {
        barrier(true, playGeneration_ + 1);
        barrier(false, liveGeneration_ + 1);
        publish(Command{Sync::Stop});
    }
    void setClockSource(TransportClockSource source) {
        if (clock_ == source) return;
        usb_.clearSync();
        din_.clearSync();
        clock_ = source;
    }
    void transport(Sync type) {
        if (type == Sync::Stop) stop();
        else publish(Command{type});
    }
    void songPosition(uint16_t midiBeats) {
        publish(Command{clampSongPositionPointer(midiBeats)});
    }
    void service(uint32_t nowMicros) {
        poll();
        din_.service(nowMicros);
        usb_.service(nowMicros);
    }

private:
    void poll() { usb_.poll(computer_); din_.poll(true); }
    void barrier(bool play, uint32_t generation) {
        auto& currentGeneration = play ? playGeneration_ : liveGeneration_;
        if (midiSequenceBefore(generation, currentGeneration)) return;
        currentGeneration = generation;
        usb_.releaseLanes(play, !play);
        din_.releaseLanes(play, !play);
    }
    const DxOutputRoutes& current() const { return snapshots_[applied_.loadRelaxed() & 1]; }
    void publish(Command cmd) {
        if (!transportClockSourcePublishesOutboundClock(clock_)) return;
        poll();
        usb_.enqueue(cmd, current().usb);
        din_.enqueue(cmd, current().din);
    }

    Port usb_, din_;
    DxOutputRoutes snapshots_[2]{};
    MidiRealtimeWord published_, applied_;
    uint32_t playGeneration_ = 0, liveGeneration_ = 0;
    TransportClockSource clock_ = TransportClockSource::GroovePuterInternal;
    bool computer_ = false, muted_ = false;
};

static_assert(sizeof(DxOutputBench) <= 3072, "Keep both DX destinations within 3 KiB");
}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_DX_OUTPUT_BENCH_H
