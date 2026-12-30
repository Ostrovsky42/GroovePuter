#pragma once
#ifndef GROOVEPUTER_UI_PAGES_SMF_PLAYER_OUTPUT_H
#define GROOVEPUTER_UI_PAGES_SMF_PLAYER_OUTPUT_H

#include "src/platform/cardputer_usb_midi_service.h"

namespace GroovePuterUi {

// The MIDI player has no sound of its own: its notes only leave through USB or
// DIN. These say where they go, so PLAY is never shown over silence unexplained.
inline bool playerUsbReady(const CardputerUsbMidiStatusSnapshot& out) {
    return out.usbOutputEnabled && out.registered && out.mounted &&
           !out.suspended && !out.stalled;
}

inline bool playerDinReady(const CardputerUsbMidiStatusSnapshot& out) {
    return out.dinOutputEnabled && out.dinOpen;
}

// Why nothing can be heard, or nullptr while a selected port is open.
inline const char* playerOutputProblem(const CardputerUsbMidiStatusSnapshot& out) {
    if (playerUsbReady(out) || playerDinReady(out)) return nullptr;
    if (!out.usbOutputEnabled) return "NO MIDI OUT: DIN PORT CLOSED";
    if (out.registered && out.mounted)
        return out.suspended ? "NO MIDI OUT: USB ASLEEP" : "NO MIDI OUT: USB NOT READING";
    return out.dinOutputEnabled ? "NO MIDI OUT: CONNECT USB OR DIN"
                                : "NO MIDI OUT: CONNECT USB";
}

// USB+DIN with no USB host. An open DIN port cannot tell whether a synth listens.
inline bool playerDinOnlyByChance(const CardputerUsbMidiStatusSnapshot& out) {
    return out.usbOutputEnabled && !playerUsbReady(out) && playerDinReady(out);
}

// Longer than the usual confirmation: it is the reason for the silence.
inline constexpr int kPlayerProblemToastMs = 1800;

// What to say when a file is started.
inline const char* playerStartToast(const CardputerUsbMidiStatusSnapshot& out,
                                    const char* normal) {
    if (const char* problem = playerOutputProblem(out)) return problem;
    return playerDinOnlyByChance(out) ? "NO USB. SOUND ONLY ON DIN" : normal;
}

inline const char* playerOutputLabel(const CardputerUsbMidiStatusSnapshot& out) {
    if (playerUsbReady(out)) return playerDinReady(out) ? "USB+DIN" : "USB READY";
    if (!out.usbOutputEnabled) return playerDinReady(out) ? "DIN OPEN" : "DIN WAIT";
    if (!out.registered || !out.mounted) return "USB WAIT";
    return out.suspended ? "USB SLEEP" : "USB BLOCKED";
}

}  // namespace GroovePuterUi

#endif  // GROOVEPUTER_UI_PAGES_SMF_PLAYER_OUTPUT_H
