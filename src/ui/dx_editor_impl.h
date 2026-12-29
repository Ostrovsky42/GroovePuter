#pragma once

#include "src/midi/midi_out_destination.h"
#include "src/platform/cardputer_usb_midi_service.h"

// The DX editor borrows the existing display, transport and single Undo owner.
// No synth, delay line or secondary copy of the project bank is allocated.
namespace {
struct DxEdit {
    DxPattern pattern{};
    uint8_t slot = 0;
    int8_t song = -1;
    uint8_t row = 0;
    uint8_t assignment = 0;
    int length = 1;
};

const char* dxUsbOutputLabel(const CardputerUsbMidiStatusSnapshot& ports) {
    if (!ports.usbOutputEnabled) return "USB OFF";
    if (!ports.registered || !ports.started || !ports.mounted) return "USB OFFLINE";
    if (ports.suspended) return "USB SLEEP";
    return ports.stalled ? "USB BLOCKED" : "USB READY";
}

bool dxHasNotes(const DxPattern& pattern) {
    for (const auto& step : pattern.steps) if (step.note) return true;
    return false;
}

// A sparse response in the project scale. The local PRNG never changes the
// sequence of probability decisions made by the other tracks.
DxPattern dxGenerate(const Scene& scene, uint8_t slot) {
    DxPattern pattern{};
    const auto scale = static_cast<uint8_t>(scene.generatorParams.scale);
    const int tonic = 60 + std::clamp<int>(scene.generatorParams.scaleRoot, 0, 11);
    uint32_t seed = 0x6d23u + slot * 31u + tonic;
    for (int beat = 0; beat < 4; ++beat) {
        seed = seed * 1664525u + 1013904223u;
        const int step = beat * 4 + ((seed >> 16) % 3);
        const int degree = beat == 0 ? 0 : static_cast<int>(seed >> 29) - 2;
        const int note = tonic + GroovePuterRhythm::scaleDegreeToSemitone(scale, degree);
        pattern.steps[step] = {static_cast<uint8_t>(note),
                               static_cast<uint8_t>(beat ? 88 : 104), 18};
    }
    return pattern;
}
}  // namespace

void MiniAcidDisplay::toggleDxMute_() {
    const bool mute = mini_acid_.isTrackActive(10);
    withAudioGuard([&] { mini_acid_.setTrackMuted(10, mute); });
    GroovePuterState::markSceneMutated();
    if (!dx_.open) showToast(mute ? "DX MUTED   FN+- EDIT" : "DX UNMUTED   FN+- EDIT", 750);
}

void MiniAcidDisplay::handleDxEditor_(const UIEvent& e) {
    using namespace GroovePuterUndo;
    auto& manager = mini_acid_.sceneManager();
    auto& scene = manager.currentScene();
    auto& track = scene.dx;
    auto& song = manager.editSong();
    const int key = e.key >= 'A' && e.key <= 'Z' ? e.key + ('a'-'A') : e.key;
    const int vertical = UIInput::isUp(e) - UIInput::isDown(e);
    const int horizontal = UIInput::isRight(e) - UIInput::isLeft(e);
    if (e.repeat && !vertical && !horizontal) return;
    if (key == 27 || key == '`' || e.scancode == GROOVEPUTER_ESCAPE ||
        (e.meta && key == '-')) {
        dx_.open = false;
        return;
    }
    if (e.alt && !e.ctrl && key == 'm') {
        withAudioGuard([&] { mini_acid_.toggleSongMode(); });
        GroovePuterState::markSceneMutated();
        return;
    }
    if (key == 'm' && !e.ctrl && !e.alt) { dx_.memory = !dx_.memory; return; }
    if (key == ' ') {
        if (GroovePuterMidi::externalClockOwnsTransport()) {
            showToast(GroovePuterMidi::toggleFollowOutputMute(), 900);
            return;
        }
        if (!mini_acid_.isPlaying()) performance_keyboard_.setTransportPlaying(true);
        withAudioGuard([&] {
            if (mini_acid_.isPlaying()) mini_acid_.stop();
            else mini_acid_.start();
        });
        performance_keyboard_.setTransportPlaying(mini_acid_.isPlaying());
        return;
    }
    if (key == '-' && !e.ctrl && !e.alt) { toggleDxMute_(); return; }
    if (dx_.memory || mini_acid_.isPageLoading()) return;
    if (key == 's' && !e.ctrl && !e.alt) { dx_.song = !dx_.song; return; }
    const uint8_t slot = track.selected;
    if (slot >= 16) return;
    dx_.row = std::clamp(dx_.row, 0, Song::kMaxPositions - 1);
    const int songSlot = manager.activeSongSlot();
    if (GroovePuterUndoUx::isUndoShortcut(e) || GroovePuterUndoUx::isUndoEvent(e)) {
        auto result = undoOwner().togglePrepared<DxEdit>(UndoKind::Dx,
            [&](const DxEdit& old) {
                return old.song < 0 ? (!dx_.song && old.slot == slot)
                    : (dx_.song && old.song == songSlot && old.row < Song::kMaxPositions);
            }, [&](DxEdit& old) {
                withAudioGuard([&] {
                    if (old.song < 0) exchangeFixedValue(track.patterns[old.slot], old.pattern);
                    else {
                        dx_.row = old.row;
                        exchangeFixedValue(song.positions[old.row].dx, old.assignment);
                        exchangeFixedValue(song.length, old.length);
                    }
                });
            });
        if (result != UndoResult::Restored) showToast("DX: NO UNDO HERE", 750);
        return;
    }
    if (e.alt || e.meta) return;
    if (key == '[' || key == ']') {
        const int next = std::clamp<int>(slot + (key == ']' ? 1 : -1), 0, 15);
        if (next == slot) return;
        withAudioGuard([&] { track.selected = static_cast<uint8_t>(next); });
        GroovePuterState::markSceneMutated();
        return;
    }
    if (dx_.song) {
        if (vertical) {
            dx_.row = std::clamp(dx_.row - vertical, 0, Song::kMaxPositions - 1);
            return;
        }
        auto& ref = song.positions[dx_.row].dx;
        int next = ref;
        if (UIInput::isConfirm(e)) next = slot + 1;
        else if (key == '\b') next = 0;
        else if (horizontal) next = std::clamp<int>(ref + horizontal, 0, 16);
        if (next == ref && (!next || dx_.row < song.length)) return;
        if (dx_.row >= song.length && !next) return;
        DxEdit before{};
        before.song = songSlot;
        before.row = dx_.row;
        before.assignment = ref;
        before.length = song.length;
        undoOwner().commitPrepared(UndoKind::Dx, before, [&] {
            withAudioGuard([&] {
                ref = static_cast<uint8_t>(next);
                if (next && dx_.row >= song.length) song.length = dx_.row + 1;
            });
        });
        return;
    }
    if (UIInput::isTab(e)) { dx_.field = (dx_.field + 1) % 3; return; }
    if (horizontal) { dx_.cursor = (dx_.cursor + horizontal + 16) % 16; return; }
    DxPattern& pattern = track.patterns[slot];
    DxPattern next = pattern;
    auto& step = next.steps[dx_.cursor];
    if (key == 'g' && !e.ctrl) {
        if (dxHasNotes(pattern)) { showToast("DX: PICK EMPTY SLOT", 900); return; }
        next = dxGenerate(scene, slot);
    } else if (key == '\b' || (UIInput::isConfirm(e) && step.note)) {
        step = {};
    } else if (UIInput::isConfirm(e)) {
        step.note = dx_.pitch;
    } else if (vertical) {
        if (!step.note) step.note = dx_.pitch;
        if (dx_.field == 0) {
            step.note = std::clamp<int>(step.note + vertical * (e.ctrl ? 12 : 1), 1, 127);
            dx_.pitch = step.note;
        } else if (dx_.field == 1) {
            step.velocity = std::clamp<int>(step.velocity + vertical * (e.ctrl ? 1 : 5), 1, 127);
        } else step.gate = std::clamp<int>(step.gate + vertical, 1, 24);
    } else return;
    if (std::memcmp(&next, &pattern, sizeof next) == 0) return;
    DxEdit before{};
    before.pattern = pattern;
    before.slot = slot;
    undoOwner().commitPrepared(UndoKind::Dx, before, [&] {
        withAudioGuard([&] { pattern = next; });
    });
}

void MiniAcidDisplay::drawDxEditor_() {
    const auto p = UI::themePalette();
    gfx_.setFont(GfxFont::kFont5x7);
    gfx_.fillRect(0, 0, 240, 135, p.background);
    auto text = [&](int x, int y, IGfxColor color, const char* value) {
        gfx_.setTextColor(color);
        gfx_.drawText(x, y, value);
    };
    char label[40]{};
#ifndef GROOVEPUTER_DX_SPLIT_BENCH
    const int ch = GroovePuterUi::editorPatternRoutes().dxChannel;
#endif
    const auto& manager = mini_acid_.sceneManager();
    const auto& track = manager.currentScene().dx;
    const auto& song = manager.song();
    const int slot = track.selected;
    if (slot >= 16) return;
    const auto& pattern = track.patterns[slot];
    const int playing = mini_acid_.isPlaying() ? mini_acid_.dxPlayingPattern() : 0;
    text(5, 2, p.text, dx_.memory ? "DX MEMORY" : dx_.song ? "DX SONG" : "DX STEPS");
    const auto ports = snapshotCardputerUsbMidiStatus();
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
    text(86, 2, ports.dxCheckOutput ? p.danger : p.secondary,
         ports.dxCheckOutput ? "CHECK OUTPUT" :
         ports.dxBenchActive ? "DIN10 USB3" : "BENCH OFF");
#else
    text(86, 2, p.secondary, ch == 9 ? "SEQTRAK CH10" : ch == 2 ? "REAPER CH3" : "NO ROUTE");
#endif
    text(194, 2, mini_acid_.dxAudible() ? p.active : p.danger,
         !mini_acid_.dxAudible() ? "MUTED" : mini_acid_.isPlaying() ? "PLAY" : "STOP");

    // The binding and the ports are independent. Only the dispatcher knows
    // which wires are already enabled. DIN OPEN refers to the local UART.
    text(5, 12, ports.usbOutputEnabled ? p.text : p.secondary, dxUsbOutputLabel(ports));
    std::snprintf(label, sizeof label, "DIN %s", ports.dinStatus());
    text(86, 12, ports.dinOutputEnabled ? p.text : p.secondary, label);
    const auto requested = GroovePuterMidi::midiOutDestinationFromStored(manager.midiOutDestination());
    if (ports.registered && (ports.usbOutputEnabled != midiOutUsesUsb(requested) ||
                             ports.dinOutputEnabled != midiOutUsesDin(requested))) {
        std::snprintf(label, sizeof label, "NEXT %s", midiOutDestinationName(requested));
        text(158, 12, p.active, label);
    }
    gfx_.fillRect(4, 21, 232, 1, p.grid);
    if (dx_.memory) {
#if defined(ESP32) || defined(ESP_PLATFORM)
        const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
        const auto& stats = mini_acid_.perfStats;
        auto metric = [&](int y, const char* name, unsigned value) {
            text(9, y, p.secondary, name);
            std::snprintf(label, sizeof label, "%8u", value);
            text(173, y, p.text, label);
        };
        metric(25, "FREE RAM     B", heap_caps_get_free_size(caps));
        metric(42, "MIN SINCE BOOT", heap_caps_get_minimum_free_size(caps));
        metric(59, "LARGEST BLOCK", heap_caps_get_largest_free_block(caps));
        metric(76, "AUDIO CPU    %", static_cast<unsigned>(stats.cpuAudioPctActual));
        metric(93, "UNDERRUNS", stats.audioUnderruns);
#else
        text(8, 49, p.text, "RAM COUNTERS ON CARDPUTER ONLY");
        text(8, 68, p.secondary, "HOST SIMULATION");
#endif
        text(6, 121, p.secondary, "M BACK    SPACE PLAY/STOP    ESC EXIT");
        return;
    }
    std::snprintf(label, sizeof label, "[ ] P%02d  %s", slot + 1,
                  dxHasNotes(pattern) ? "USED" : "EMPTY");
    text(5, 24, p.text, label);
    if (playing) std::snprintf(label, sizeof label, "NOW P%02d", playing);
    else std::snprintf(label, sizeof label, "NOW --");
    text(104, 24, p.active, label);
    text(173, 24, p.secondary, mini_acid_.songModeEnabled() ? "SONG" : "PATTERN");
    if (dx_.song) {
        const int start = std::clamp(dx_.row - 2, 0, Song::kMaxPositions - 5);
        for (int i = 0; i < 5; ++i) {
            const int row = start + i, y = 35 + 13*i;
            const int ref = row < song.length ? song.positions[row].dx : 0;
            const bool selected = row == dx_.row;
            if (selected) gfx_.fillRect(4, y-2, 232, 12, p.focus);
            const auto fg = selected ? p.background : p.text;
            std::snprintf(label, sizeof label, "%c  %03d", 'A' + manager.activeSongSlot(), row + 1);
            text(9, y, fg, label);
            if (row >= song.length) std::snprintf(label, sizeof label, "+ ROW");
            else if (ref) std::snprintf(label, sizeof label, "DX %02d", ref);
            else std::snprintf(label, sizeof label, "DX --");
            text(72, y, fg, label);
            if (ref && ref <= 16) {
                for (int j = 0; j < 16; ++j)
                    if (track.patterns[ref-1].steps[j].note)
                        gfx_.fillRect(121+5*j, y+1, 4, 6, fg);
            }
            if (mini_acid_.isPlaying() && mini_acid_.songModeEnabled() &&
                mini_acid_.songPlaybackSlot() == manager.activeSongSlot() &&
                mini_acid_.songPlayheadPosition() == row) text(218, y, fg, ">");
        }
        text(6, 103, p.secondary, "U/D ROW  L/R SLOT  ENTER SET  DEL OFF");
        text(6, 121, p.text, "S STEPS    - MUTE    M RAM    ESC EXIT");
        return;
    }
    int lowest = 127, highest = 0;
    for (const auto& step : pattern.steps) if (step.note) {
        lowest = std::min(lowest, int(step.note));
        highest = std::max(highest, int(step.note));
    }
    const int range = std::max(12, highest - lowest);
    for (int i = 0; i < 16; ++i) {
        const int x = 8 + i * 14;
        const bool selected = i == dx_.cursor;
        const auto& step = pattern.steps[i];
        gfx_.fillRect(x, 35, 13, 36, i % 4 ? p.inset : p.gridDim);
        gfx_.fillRect(x+2, 68, 9, 1, i % 4 ? p.gridDim : p.secondary);
        if (step.note) {
            const int y = 64 - 26 * (step.note - lowest) / range;
            gfx_.fillRect(x+1, y, 2 + step.gate*9/24, 4, p.active);
        }
        if (selected) gfx_.drawRect(x-1, 33, 15, 40, p.focus);
        if (playing == slot+1 && mini_acid_.currentStep() == i)
            gfx_.fillRect(x, 74, 13, 2, p.active);
    }
    const auto& step = pattern.steps[dx_.cursor];
    const char* const names[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    for (int i=0; i<3; ++i) {
        const int x=6 + 77*i;
        const bool focus=dx_.field==i;
        if (focus) gfx_.fillRect(x, 81, 73, 13, p.focus);
        if (i==0 && step.note)
            std::snprintf(label, sizeof label, "%02d  %s%d", dx_.cursor+1,
                          names[step.note%12], step.note/12-1);
        else if (i==0) std::snprintf(label, sizeof label, "%02d  REST", dx_.cursor+1);
        else std::snprintf(label, sizeof label, i==1 ? "VEL  %3d" : "GATE %3d", i==1 ? step.velocity : step.gate);
        text(x+6, 84, focus ? p.background : p.text, label);
    }
    text(6, 102, p.secondary, "L/R STEP  UP/DN EDIT  TAB  ENTER HIT");
    text(6, 121, p.text, "G GEN   S SONG   - MUTE   M RAM   ESC");
}
