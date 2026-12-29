#include "global_midi_sync_overlay.h"

#include <cstdio>

#include "src/dsp/miniacid_engine.h"
#include "src/midi/transport_clock_runtime.h"
#include "ui_input.h"
#include "arrangement_style.h"
#include "fonts/Adafruit5x7.h"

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

    using namespace GroovePuterMidi;
    auto& runtime = transportClockRuntime();
    // Y works on either row. Ignore repeats so a held key cannot cycle masters.
    const bool cycle = !event.alt && (event.key == 'y' || event.key == 'Y' ||
                                      (selectedRow_ == 1 && confirm));
    const bool select = selectedRow_ == 1 && !event.alt &&
                        (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT);
    if (cycle || select) {
        if (event.repeat) return true;
        const auto current = runtime.source();
        auto next = nextTransportClockSource(current);
        if (select) {
            // Arrows stop at the visible ends. Enter and Y wrap around.
            if (nav == GROOVEPUTER_LEFT) {
                next = current == TransportClockSource::DinExternal
                    ? TransportClockSource::UsbExternal
                    : TransportClockSource::GroovePuterInternal;
            } else if (current == TransportClockSource::DinExternal) {
                next = current;
            }
        }
        if (isExternalClockSource(next)) runtime.setExternalFollowEnabled(true);
        runtime.setSource(next);
        return true;
    }

    // Row 0: BPM. Read-only while the tempo comes from incoming MIDI Clock.
    if (selectedRow_ == 0 && !externalClockOwnsTransport() &&
        (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
        // Held arrows repeat (Alt+arrows deliberately do not), so a held
        // arrow ramps 1 -> 4 BPM per repeat; Alt+Left/Right is a 5 BPM tap.
        const int direction = nav == GROOVEPUTER_RIGHT ? 1 : -1;
        if (event.alt) bpmHold_.reset();
        tempoDelta_ = direction * (event.alt ? 5 : bpmHold_.multiplier(direction));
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
    const bool midiIn = GroovePuterMidi::isExternalClockSource(clock.source);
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
    gfx.drawLine(3, 15, w - 4, 15, p.divider);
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
    gfx.setTextColor(playing ? p.live : p.text);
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
        if (i == step) gfx.fillRect(x + 2, 62, 10, 7, p.live);
    }
    gfx.drawLine(w - 8, 61, w - 8, 69, p.divider);

    gfx.setTextColor(p.secondary);
    gfx.drawText(8, 81, "CLOCK");
    using GroovePuterMidi::TransportClockSource;
    struct ClockChoice { TransportClockSource source; const char* label; int x; };
    const ClockChoice choices[] = {
        {TransportClockSource::GroovePuterInternal, "INTERNAL", 64},
        {TransportClockSource::UsbExternal, "USB", w - 94},
        {TransportClockSource::DinExternal, "DIN", w - 43},
    };
    for (const auto& choice : choices) {
        const bool active = clock.source == choice.source;
        const bool focused = active && selectedRow_ == 1;
        const char* label = choice.label;
        const int x = choice.x;
        const int width = gfx.textWidth(label);
        if (focused) gfx.fillRect(x - 5, 78, width + 9, 13, p.cursor);
        else if (active) gfx.fillRect(x - 5, 78, width + 9, 13, p.chip);
        gfx.setTextColor(focused ? p.background : active ? p.chipText : p.secondary);
        gfx.drawText(x, 81, label);
    }

    gfx.setTextColor(p.secondary);
    if (following) {
        const char* check = clock.source == TransportClockSource::DinExternal
            ? "CHECK DIN MIDI" : "CHECK USB MIDI";
        gfx.drawText(8, 101, clock.externalState == ExternalClockLockState::Lost
                              ? check : "START/STOP ON DEVICE");
    } else if (midiIn) {
        gfx.drawText(8, 101, "USING PROJECT BPM");
    } else if (selectedRow_ == 1) {
        gfx.drawText(8, 101, "UP EDIT BPM");
        gfx.drawText(w - 8 - gfx.textWidth("ENTER SWITCH"), 101, "ENTER SWITCH");
    } else {
        gfx.drawText(8, 101, "HOLD L/R FAST");
        gfx.drawText(w - 8 - gfx.textWidth("ALT+L/R 5 BPM"), 101, "ALT+L/R 5 BPM");
    }

    gfx.drawLine(3, footerY, w - 4, footerY, p.divider);
    gfx.setTextColor(p.ink);
    gfx.drawText(4, footerY + 4, selectedRow_ == 1 ? "L/R SOURCE" :
                                following ? "DOWN SOURCE" : "L/R BPM");
    gfx.drawText((w - gfx.textWidth("Y CLOCK")) / 2, footerY + 4, "Y CLOCK");
    gfx.drawText(w - 4 - gfx.textWidth("ESC BACK"), footerY + 4, "ESC BACK");
    gfx.setTextColor(p.text);
}
