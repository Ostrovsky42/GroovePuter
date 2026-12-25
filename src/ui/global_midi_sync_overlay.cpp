#include "components/relief.h"
#include "ui_common.h"
#include "global_midi_sync_overlay.h"

#include <cstdio>

#include "src/dsp/miniacid_engine.h"
#include "src/midi/transport_clock_runtime.h"
#include "ui_input.h"
#include "arrangement_style.h"
#include "fonts/Adafruit5x7.h"

namespace {
bool followsMidiClock(const GroovePuterMidi::TransportClockRuntime& runtime) {
    return runtime.source() == GroovePuterMidi::TransportClockSource::SeqtrakExternal &&
           runtime.externalFollowEnabled();
}
}

bool GlobalMidiSyncOverlay::handleEvent(UIEvent& event) {
    if (!visible_) return false;
    if (event.event_type != GROOVEPUTER_KEY_DOWN) return true;

    if (event.scancode == GROOVEPUTER_ESCAPE ||
        (event.alt && !event.ctrl && !event.meta &&
         (event.key == 'y' || event.key == 'Y'))) {
        close();
        return true;
    }

    if (event.ctrl || event.meta) return true;

    const int nav = UIInput::navCode(event);
    // Cardputer has no Shift on the arrow cluster: Alt+Left/Right is the
    // coarse BPM step, as Alt+Left/Right is elsewhere in the UI.
    if (event.alt && nav != GROOVEPUTER_LEFT && nav != GROOVEPUTER_RIGHT) return true;
    const bool confirm = event.key == '\n' || event.key == '\r';
    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
        selectedRow_ = nav == GROOVEPUTER_UP ? 0 : 1;
        return true;
    }

    auto& runtime = GroovePuterMidi::transportClockRuntime();
    // Y switches the clock source from any row; Alt+Y (handled above) closes.
    const bool toggleClock = !event.alt && (event.key == 'y' || event.key == 'Y');
    if (toggleClock) {
        const bool midiIn = !followsMidiClock(runtime);
        if (midiIn) runtime.setExternalFollowEnabled(true);
        runtime.setSource(midiIn
            ? GroovePuterMidi::TransportClockSource::SeqtrakExternal
            : GroovePuterMidi::TransportClockSource::GroovePuterInternal);
        return true;
    }

    // Row 0: BPM. Read-only while the tempo comes from incoming MIDI Clock.
    if (selectedRow_ == 0 && !followsMidiClock(runtime) &&
        (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
        // Held arrows repeat (Alt+arrows deliberately do not), so a held
        // arrow ramps 1 -> 4 BPM per repeat; Alt+Left/Right is a 5 BPM tap.
        const int direction = nav == GROOVEPUTER_RIGHT ? 1 : -1;
        if (event.alt) bpmHold_.reset();
        tempoDelta_ = direction * (event.alt ? 5 : bpmHold_.multiplier(direction));
        return true;
    }

    // Row 1: clock source. Choosing MIDI IN always means following it; the
    // legacy "external but follow off" state is only shown, never created here.
    if (selectedRow_ == 1 && !event.alt &&
        (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT || confirm)) {
        const bool midiIn = confirm ? !followsMidiClock(runtime)
                                    : nav == GROOVEPUTER_RIGHT;
        if (midiIn) runtime.setExternalFollowEnabled(true);
        runtime.setSource(midiIn
            ? GroovePuterMidi::TransportClockSource::SeqtrakExternal
            : GroovePuterMidi::TransportClockSource::GroovePuterInternal);
        return true;
    }

    return true;
}

namespace {
// Scale only the existing 5x7 glyphs. The decimal point uses a narrow advance.
void drawTempo(IGfx& gfx, int x, int y, const char* text, IGfxColor color) {
    constexpr int scale = 4;
    for (; *text; ++text) {
        if (*text == '.') {
            gfx.fillRect(x, y + 5 * scale, 2 * scale, 2 * scale, color);
            x += 3 * scale;
            continue;
        }
        const auto& glyph = adafruit_5x7::kFont5x7[*text - 32];
        for (int col = 0; col < 5; ++col) {
            for (int row = 0; row < 7; ++row) {
                if (glyph[col] & (1u << row))
                    gfx.fillRect(x + col * scale, y + row * scale, scale, scale, color);
            }
        }
        x += 6 * scale;
    }
}
}

void GlobalMidiSyncOverlay::draw(IGfx& gfx, const MiniAcid& miniAcid) const {
    if (!visible_) return;

    using GroovePuterMidi::ExternalClockLockState;
    const auto p = UI::arrangementStyle();
    const auto clock = GroovePuterMidi::transportClockRuntime().snapshot();
    const bool midiIn = clock.source ==
        GroovePuterMidi::TransportClockSource::SeqtrakExternal;
    const bool following = midiIn && clock.externalFollowEnabled;
    const bool held = clock.externalState == ExternalClockLockState::Hold ||
                      clock.externalState == ExternalClockLockState::Lost;
    const bool playing = miniAcid.isPlaying();
    const bool locked = clock.externalState == ExternalClockLockState::Locked;
    const bool muted = GroovePuterMidi::followOutputSilenced();
    const int w = gfx.width();
    const int footerY = gfx.height() - 16;

    gfx.setFont(GfxFont::kFont5x7);
    gfx.fillRect(0, 0, w, gfx.height(), p.background);
    UI::drawShellBand(gfx, 0, 0, w, 16, true);
    UI::drawShellBand(gfx, 0, footerY, w, 16, false);
    for (int i = 0; i < 3; ++i) {
        const int x = 4 + 5 * i;
        const auto color = UI::currentStyle == VisualStyle::RETRO_CLASSIC ? p.track(i) : p.live;
        gfx.drawLine(x, 10, x + 5, 4, color);
        gfx.drawLine(x + 1, 10, x + 6, 4, color);
    }
    gfx.setTextColor(p.text);
    gfx.drawText(24, 4, "TEMPO");
    const char* transport = playing ? "PLAY" : "STOP";
    const int right = w - 4 - gfx.textWidth(transport);
    gfx.drawLine(right - 6, 4, right - 6, 10, p.divider);
    if (playing) Relief::raised(gfx, right - 3, 2, gfx.textWidth(transport) + 5, 11, p.live);
    gfx.setTextColor(playing ? p.background : p.text);
    gfx.drawText(right, 4, transport);
    if (muted) {
        gfx.setTextColor(p.warning);
        gfx.drawText(right - 12 - gfx.textWidth("MUTE"), 4, "MUTE");
    }

    char tempo[12];
    if (following && !clock.externalTempoValid)
        std::snprintf(tempo, sizeof(tempo), "--.-");
    else
        std::snprintf(tempo, sizeof(tempo), "%.1f", following
            ? clock.externalBpm() : static_cast<double>(miniAcid.projectBpm()));
    const auto digits = following ? (locked && clock.externalTempoValid ? p.ink : p.secondary)
                                  : (selectedRow_ == 0 ? p.cursor : p.text);
    drawTempo(gfx, 8, 25, tempo, digits);

    const char* unit = following ? (held && clock.externalTempoValid ? "LAST BPM" : "BPM IN")
                                 : "BPM";
    gfx.setTextColor(p.secondary);
    gfx.drawText(w - 8 - gfx.textWidth(unit), 26, unit);
    const char* status = midiIn ? "FOLLOW OFF" : "PROJECT";
    auto color = midiIn ? p.warning : p.text;
    if (following) {
        switch (clock.externalState) {
            case ExternalClockLockState::Waiting: status = "WAITING"; color = p.secondary; break;
            case ExternalClockLockState::Locking: status = "SYNCING"; break;
            case ExternalClockLockState::Locked: status = "IN SYNC"; color = p.live; break;
            case ExternalClockLockState::Hold: status = "CLOCK HOLD"; break;
            case ExternalClockLockState::Lost: status = "CLOCK LOST"; break;
        }
    }
    gfx.setTextColor(color);
    gfx.drawText(w - 8 - gfx.textWidth(status), 44, status);

    // The engine reports step zero at rest. A missing external clock also
    // leaves a stale step, even if the local transport has not stopped yet.
    const int step = playing && (!following || (locked && clock.externalRunning && clock.externalTempoValid))
                     ? miniAcid.currentStep() : -1;
    for (int i = 0; i < 16; ++i) {
        const int x = 8 + i * (w - 16) / 16;
        const bool beat = i % 4 == 0;
        gfx.drawLine(x, beat ? 61 : 64, x, 69, beat ? p.divider : p.rule);
        if (i == step) Relief::raised(gfx, x + 2, 61, 11, 8, p.live);
        else Relief::sunken(gfx, x + 2, 62, 11, 7, beat ? p.cellBeat : p.cellOff);
    }
    gfx.drawLine(w - 8, 61, w - 8, 69, p.divider);

    gfx.setTextColor(p.secondary);
    gfx.drawText(8, 81, "CLOCK");
    for (int i = 0; i < 2; ++i) {
        const bool active = i == (midiIn ? 1 : 0);
        const bool focused = active && selectedRow_ == 1;
        const char* label = i == 0 ? "INTERNAL" : "MIDI IN";
        const int x = i == 0 ? 75 : w - 67;
        const int width = gfx.textWidth(label);
        if (focused) gfx.fillRect(x - 5, 78, width + 9, 13, p.cursor);
        else if (active) Relief::raised(gfx, x - 5, 78, width + 9, 13, p.chip);
        else Relief::sunken(gfx, x - 5, 78, width + 9, 13, p.cellOff);
        gfx.setTextColor(focused ? p.background : active ? p.chipText : p.secondary);
        gfx.drawText(x, 81, label);
    }

    gfx.setTextColor(p.secondary);
    if (following) {
        gfx.drawText(8, 101, clock.externalState == ExternalClockLockState::Lost
                              ? "CHECK USB MIDI" : "START/STOP ON DEVICE");
    } else if (midiIn) {
        gfx.drawText(8, 101, "USING PROJECT BPM");
    } else if (selectedRow_ == 1) {
        gfx.drawText(8, 101, "UP EDIT BPM");
        gfx.drawText(w - 8 - gfx.textWidth("ENT SWITCH"), 101, "ENT SWITCH");
    } else {
        gfx.drawText(8, 101, "HOLD L/R FAST");
        gfx.drawText(w - 8 - gfx.textWidth("ALT+L/R 5 BPM"), 101, "ALT+L/R 5 BPM");
    }

    gfx.drawLine(3, footerY, w - 4, footerY, p.frame);
    gfx.setTextColor(p.ink);
    gfx.drawText(4, footerY + 4, selectedRow_ == 1 ? "L/R SOURCE" :
                                following ? "DOWN SOURCE" : "L/R BPM");
    gfx.drawText((w - gfx.textWidth("Y CLOCK")) / 2, footerY + 4, "Y CLOCK");
    gfx.drawText(w - 4 - gfx.textWidth("ESC BACK"), footerY + 4, "ESC BACK");
    gfx.setTextColor(COLOR_TEXT);
}
