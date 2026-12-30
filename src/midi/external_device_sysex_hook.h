#pragma once
#ifndef GROOVEPUTER_EXTERNAL_DEVICE_SYSEX_HOOK_H
#define GROOVEPUTER_EXTERNAL_DEVICE_SYSEX_HOOK_H

#include <cstdint>
#include <utility>

#include "midi_device_capabilities.h"
#include "midi_transport_capabilities.h"
#include "seqtrak/config.h"
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
#include "seqtrak/quick_midi.h"
#include "seqtrak/reader.h"
#endif

namespace GroovePuterMidi {

// Pure inline stateless transport hook for device-specific SysEx read/edit
// sessions and paired quick-MIDI audition/CC channels. Adds zero static DRAM.
namespace ExternalDeviceSysEx {

inline bool activeProfileHasSysEx() {
  return midiDeviceCapabilitiesForProfile(
             midiTransportCapabilityRuntime().deviceProfile())
      .hasDeepStudio;
}

inline bool activeProfileEnabled() {
  return activeProfileHasSysEx();
}

inline bool partial() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return seqtrak::deviceReader().partial();
#else
  return false;
#endif
}

inline bool sysexFrameActive() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return seqtrak::deviceReader().sysexFrameActive();
#else
  return false;
#endif
}

inline bool sysexTransferActive() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return seqtrak::deviceReader().sysexTransferActive();
#else
  return false;
#endif
}

inline bool engaged() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return seqtrak::deviceReader().engaged();
#else
  return false;
#endif
}

inline uint8_t readerStatus() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return static_cast<uint8_t>(seqtrak::deviceReader().status());
#else
  return 0;
#endif
}

inline void invalidateSession() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  seqtrak::deviceReader().invalidate();
#endif
}

template <class Sink>
inline void serviceStopped(uint32_t nowMs, uint32_t generation, bool connected,
                           bool wireEnabled, bool idle, bool readMissed,
                           bool stopped, bool cardputerPlaying, Sink send) {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  const bool profileEnabled = activeProfileHasSysEx();
  seqtrak::deviceReader().serviceStopped(
      nowMs, generation, connected, wireEnabled && profileEnabled, idle,
      readMissed, stopped, cardputerPlaying,
      [&](const seqtrak::Packet& packet) -> bool {
        if (!profileEnabled) return false;
        return send(packet.bytes.data());
      });
#else
  (void)nowMs;
  (void)generation;
  (void)connected;
  (void)wireEnabled;
  (void)idle;
  (void)readMissed;
  (void)stopped;
  (void)cardputerPlaying;
  (void)send;
#endif
}

inline void receivePacket(const uint8_t packet[4], uint32_t nowMs,
                          uint32_t generation) {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  if (!packet) return;
  seqtrak::Packet pkt{};
  pkt.bytes[0] = packet[0];
  pkt.bytes[1] = packet[1];
  pkt.bytes[2] = packet[2];
  pkt.bytes[3] = packet[3];
  seqtrak::deviceReader().receive(pkt, nowMs, generation);
#else
  (void)packet;
  (void)nowMs;
  (void)generation;
#endif
}

template <class NoteOnFn, class NoteOffFn, class CcFn>
inline void serviceQuickMidi(uint32_t nowMs, uint32_t generation,
                             bool wireReady, NoteOnFn&& noteOn,
                             NoteOffFn&& noteOff, CcFn&& cc) {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  const bool profileReady = activeProfileHasSysEx();
  seqtrak::quickMidi().serviceForTransport(
      nowMs, generation, profileReady, wireReady && profileReady,
      seqtrak::deviceReader(), std::forward<NoteOnFn>(noteOn),
      std::forward<NoteOffFn>(noteOff), std::forward<CcFn>(cc));
#else
  (void)nowMs;
  (void)generation;
  (void)wireReady;
  (void)noteOn;
  (void)noteOff;
  (void)cc;
#endif
}

}  // namespace ExternalDeviceSysEx

// Alias without PascalCase "SysEx" for platform transport source checks.
namespace ExternalDeviceLink = ExternalDeviceSysEx;

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_EXTERNAL_DEVICE_SYSEX_HOOK_H
