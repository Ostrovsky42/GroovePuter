#ifndef GROOVEPUTER_UI_RHYTHM_AUDITION_SESSION_H
#define GROOVEPUTER_UI_RHYTHM_AUDITION_SESSION_H

#include <cstdint>
#include <cstdio>

#include "../dsp/miniacid_engine.h"
#include "../midi/transport_clock_runtime.h"
#include "../output/output_ownership.h"
#include "ui_common.h"
#include "ui_core.h"

// One hearing of a catalog rhythm through the engine's audition overlay. The
// local DRUMS browser and the SEQTRAK import browser both own one: begin,
// stage (and retry while a bar is pending), SOLO, stop, and the state line.
//
// Local hearing starts the transport if it was stopped and stops it again
// afterwards; everything else is the engine's existing audition API, always
// called under the page's audio guard.
//
// deviceOnly (SEQTRAK): the rhythm must sound from the device and nothing may
// start the pattern stored in it. While such a session is alive
//   - MIDI OUT publishes no Start/Stop/Continue/Clock
//     (TransportClockRuntime::outboundTransportSuppressed), and
//   - local Pattern drum hits are not sounded (output_ownership
//     auditionExternalOnly); the MIDI half of the hit is unchanged.
// Both are runtime flags, set before MiniAcid::start() and cleared only after
// the transport has been stopped, in the same guard, on every way out of
// the session (stop(), end of an invalid session, destructor).
class RhythmAuditionSession {
 public:
  enum class Begin : uint8_t { Started, ExternalClock, Busy, Playing, NoMidiOut };

  RhythmAuditionSession() = default;
  RhythmAuditionSession(const RhythmAuditionSession&) = delete;
  RhythmAuditionSession& operator=(const RhythmAuditionSession&) = delete;
  ~RhythmAuditionSession() { stop(); }

  bool active() const { return id_ != 0; }
  uint32_t id() const { return id_; }
  bool deviceOnly() const { return deviceOnly_; }
  bool startedTransport() const { return started_; }
  bool soloRequested() const { return solo_; }

  // first (optional) is staged in the same guard as the start, so the rhythm
  // is audible from the first bar and the stored pattern never plays.
  Begin begin(MiniAcid& engine, AudioGuard guard, bool deviceOnly,
              const DrumPatternSet* first = nullptr, bool solo = false) {
    if (id_ != 0) return Begin::Busy;
    if (deviceOnly) {
      if (engine.isPlaying()) return Begin::Playing;
      if (!GroovePuterOutput::allowsMidi(GroovePuterOutput::Track::Drums,
                                         GroovePuterOutput::SourceClass::Pattern))
        return Begin::NoMidiOut;
    }
    if (!engine.isPlaying() && GroovePuterMidi::externalClockOwnsTransport())
      return Begin::ExternalClock;
    engine_ = &engine;
    guard_ = guard;
    deviceOnly_ = deviceOnly;
    solo_ = solo;
    pending_ = false;
    uint32_t id = 0;
    bool staged = true;
    guard([&]() {
      started_ = !engine.isPlaying();
      if (deviceOnly) holdDeviceOnly_(true);
      if (started_) engine.start();
      id = engine.beginRhythmAudition();
      if (id != 0 && first) staged = engine.stageRhythmAudition(id, *first);
      if (id != 0 && solo) (void)engine.setRhythmAuditionSolo(id, true);
      if (id == 0) {
        if (started_) engine.stop();
        if (deviceOnly) holdDeviceOnly_(false);
      }
    });
    if (id == 0) {
      started_ = false;
      return Begin::Busy;
    }
    id_ = id;
    pending_ = first && !staged;
    return Begin::Started;
  }

  // Stage a new candidate. A refusal (a bar is still pending) is retried by
  // tick() with the latest candidate.
  bool stage(const DrumPatternSet& drums) {
    if (id_ == 0) return false;
    bool staged = false;
    guard_([&]() { staged = engine_->stageRhythmAudition(id_, drums); });
    pending_ = !staged;
    return staged;
  }

  bool setSolo(bool solo) {
    if (id_ == 0) return false;
    solo_ = solo;
    guard_([&]() { (void)engine_->setRhythmAuditionSolo(id_, solo); });
    return true;
  }

  // PENDING NEXT BAR / MODE / NEXT BAR / SOLO / WITH SONG, null without a session.
  const char* stateLine() const {
    if (id_ == 0) return nullptr;
    const bool actualSolo = engine_->rhythmAuditionSolo(id_);
    if (pending_ || engine_->rhythmAuditionPending(id_)) return "PENDING NEXT BAR";
    if (solo_ != actualSolo) return "MODE / NEXT BAR";
    return actualSolo ? "SOLO" : "WITH SONG";
  }

  // Audition-only mutes (1/2 SYN-A/SYN-B, 3..0 the drum voices, SP12 swaps 9/0
  // like the global 1..0). They reuse the engine track mutes; the state before
  // the first change is kept here and put back when the session ends, on every
  // way out. Not a scene edit. Returns the engine track toggled, -1 when not
  // hearing or not a mute key.
  static bool isMuteKey(char key) { return key >= '0' && key <= '9'; }
  // The engine track (0..9) a 1..0 key means: 1/2 SYN-A/SYN-B, 3..0 the drum
  // voices, SP12 swaps 9 and 0. Shared with the global mute keys.
  static int trackForKey(char key, bool sp12) {
    if (!isMuteKey(key)) return -1;
    int track = key == '0' ? 9 : key - '1';
    if (key == '9' && sp12) track = 9;
    else if (key == '0' && sp12) track = 8;
    return track;
  }
  static const char* trackName(int track) {
    static const char* const names[10] = {"SYN-A", "SYN-B", "KICK", "SNARE", "HAT",
                                          "OHAT", "MTOM", "HTOM", "RIM", "CLAP"};
    return track >= 0 && track < 10 ? names[track] : "";
  }
  // showToast: "KICK MUTED" / "KICK ON" (the SEQTRAK screens show no tracks).
  int toggleMute(char key, bool showToast = false) {
    if (id_ == 0 || !isMuteKey(key)) return -1;
    const int track = trackForKey(key, engine_->currentDrumEngineName() == "SP12");
    guard_([&]() {
      if (!muteSnapshotValid_) {
        for (int i = 0; i < 10; ++i) muteSnapshot_[i] = !engine_->isTrackActive(i);
        muteSnapshotValid_ = true;
      }
      engine_->setTrackMuted(track, engine_->isTrackActive(track));
    });
    if (showToast) toastMute(engine_, track, "HEAR");
    return track;
  }
  static void toastMute(const MiniAcid* engine, int track, const char* owner = "GP MUTE") {
    char text[28];
    std::snprintf(text, sizeof(text), "%s %s %s", owner, trackName(track),
                  engine->isTrackActive(track) ? "ON" : "MUTED");
    UI::showToast(text, 700);
  }
  bool trackMuted(int track) const { return engine_ && !engine_->isTrackActive(track); }

  // Control-side poll. Returns true when the session ended by itself (the
  // engine invalidated it, or a deviceOnly session lost its transport owner).
  // latest is the candidate to retry when a stage was refused.
  bool tick(const DrumPatternSet* latest) {
    if (id_ == 0) return false;
    const bool externalOwns = deviceOnly_ && GroovePuterMidi::externalClockOwnsTransport();
    if (externalOwns || !engine_->rhythmAuditionSessionValid(id_)) {
      finish_(false);
      return true;
    }
    if (pending_ && latest && engine_->rhythmAuditionCanStage(id_)) {
      bool staged = false;
      guard_([&]() { staged = engine_->stageRhythmAudition(id_, *latest); });
      pending_ = !staged;
    }
    return false;
  }

  // End the session and, when it started the transport, stop it again.
  void stop() {
    if (id_ == 0) return;
    finish_(true);
  }

  // End the session but leave the transport running (APPLY on the local page).
  void endKeepingTransport() {
    if (id_ == 0) return;
    guard_([&]() {
      restoreMutes_();
      (void)engine_->endRhythmAudition(id_);
    });
    id_ = 0;
    started_ = pending_ = solo_ = false;
  }

 private:
  // Inside the guard.
  void restoreMutes_() {
    if (!muteSnapshotValid_) return;
    muteSnapshotValid_ = false;
    for (int i = 0; i < 10; ++i) engine_->setTrackMuted(i, muteSnapshot_[i]);
  }

  void holdDeviceOnly_(bool on) {
    GroovePuterMidi::transportClockRuntime().setOutboundTransportSuppressed(on);
    GroovePuterOutput::setAuditionExternalOnly(on);
  }

  // stopTransport: the local rule (stop what the session started, while its
  // context is still valid). A device-only session always stops a running
  // transport: it started it, and a Start must never follow the flag clear.
  void finish_(bool stopTransport) {
    guard_([&]() {
      restoreMutes_();
      const bool valid = engine_->rhythmAuditionContextValid(id_);
      (void)engine_->endRhythmAudition(id_);
      if (engine_->isPlaying() &&
          (deviceOnly_ || (stopTransport && started_ && valid)))
        engine_->stop();
      if (deviceOnly_) holdDeviceOnly_(false);
    });
    id_ = 0;
    started_ = pending_ = solo_ = deviceOnly_ = false;
  }

  MiniAcid* engine_ = nullptr;
  AudioGuard guard_{};
  uint32_t id_ = 0;
  bool started_ = false;
  bool pending_ = false;
  bool solo_ = false;
  bool deviceOnly_ = false;
  bool muteSnapshotValid_ = false;
  bool muteSnapshot_[10] = {};
};

#endif  // GROOVEPUTER_UI_RHYTHM_AUDITION_SESSION_H
