#pragma once
#ifndef GROOVEPUTER_EXTERNAL_DEVICE_STUDIO_H
#define GROOVEPUTER_EXTERNAL_DEVICE_STUDIO_H

#include <cstdint>

#include "../midi/midi_device_capabilities.h"
#include "../midi/midi_device_profile_runtime.h"
#include "../midi/seqtrak/config.h"
#include "ui_common.h"
#include "ui_input.h"
#include "editor_origin.h"
#include "../midi/pattern_route_view.h"
#ifndef ARDUINO
#include "../midi/midi_output_route_projection.h"
#endif
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#include "seqtrak_drums.h"
#include "seqtrak_editor.h"
#include "seqtrak_studio.h"
#endif

namespace GroovePuterUi {

// Pure inline stateless facade over the external-device studio views (Hub,
// Melody, Drums). Keeps callers profile-agnostic and adds zero static DRAM.
namespace ExternalDeviceStudio {

inline constexpr bool supportedInBuild() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return true;
#else
  return false;
#endif
}

inline bool offered() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  const bool byCapabilities =
      GroovePuterMidi::midiDeviceCapabilitiesForProfile(
          GroovePuterMidi::midiDeviceProfileRuntime().profile())
          .hasDeepStudio;
  return byCapabilities && seqtrak::Editor::offered();
#else
  return false;
#endif
}

inline const char* menuLabel() {
  return offered() ? "SEQTRAK" : "";
}

inline const char* shortcutHint() {
  return offered() ? "ALT+T SEQTRAK" : "";
}

inline int subViewCount() {
  return 3;
}

inline const char* subViewLabel(int subView) {
  switch (subView) {
    case 0: return "HUB";
    case 1: return "MELODY";
    case 2: return "DRUMS";
    default: return "HUB";
  }
}

inline const char* launcherTitle() {
  return offered() ? "USB SEQTRAK Studio" : "";
}

inline const char* launcherSubtitle() {
  return offered() ? "S1/S2/DX, Drums, CC" : "";
}

inline bool anyOpen() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return seqtrak::studio().anyOpen();
#else
  return false;
#endif
}

inline bool hubOpen() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return seqtrak::studio().hubOpen();
#else
  return false;
#endif
}

inline bool melodyOpen() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return seqtrak::editor().open();
#else
  return false;
#endif
}

inline bool drumsOpen() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return seqtrak::drumPatterns().open();
#else
  return false;
#endif
}

// Space and Tab belong to the SEQTRAK rhythm browser while it shows its
// choices (hear and stop); the transport is not toggled behind it.
inline bool rhythmBrowserOwnsTransportKeys() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return seqtrak::drumPatterns().browsing();
#else
  return false;
#endif
}

// Fn+1..0 on a SEQTRAK screen while a rhythm is heard: the audition mute.
inline bool toggleAuditionMute(char key) {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return seqtrak::drumPatterns().toggleAuditionMute(key) >= 0;
#else
  (void)key;
  return false;
#endif
}

// Alt+Up/Down repeats only while the SEQTRAK melody editor shows its plain Roll.
// The editor takes the keys before drums, so hub and drums never repeat.
inline bool melodyRollRepeatsAltVertical() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return melodyOpen() && !hubOpen() && !drumsOpen() && !rhythmBrowserOwnsTransportKeys() &&
         seqtrak::editor().plainRollView();
#else
  return false;
#endif
}

inline bool fullScreenRollVisible() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return seqtrak::editor().rollVisible();
#else
  return false;
#endif
}

inline bool canSwitchView() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  if (seqtrak::editor().open() && !seqtrak::editor().canSwitchToDrums()) {
    return false;
  }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  if (seqtrak::drumPatterns().open() && !seqtrak::drumPatterns().canSwitchView()) {
    return false;
  }
#endif
#endif
  return true;
}

inline const char* busyEditMessage() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  if (seqtrak::editor().open() && !seqtrak::editor().canSwitchToDrums()) {
    return "FINISH MELODY EDIT";
  }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  if (seqtrak::drumPatterns().open() && !seqtrak::drumPatterns().canSwitchView()) {
    return "FINISH DRUM EDIT";
  }
#endif
#endif
  return nullptr;
}

inline bool melodyBusy() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  return seqtrak::editor().open() && !seqtrak::editor().canSwitchToDrums();
#endif
#endif
  return false;
}

inline bool blocksGlobalNav() {
  return anyOpen();
}

inline void openSubView(int subView, MiniAcid& engine, AudioGuard guard,
                        int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::StudioView view = seqtrak::StudioView::Hub;
  if (subView == 1) view = seqtrak::StudioView::Melody;
  else if (subView == 2) view = seqtrak::StudioView::Drums;
  seqtrak::studio().openView(view, engine, guard, voice);
#else
  (void)subView;
  (void)engine;
  (void)guard;
  (void)voice;
#endif
}

inline bool openLinked(MiniAcid& engine, AudioGuard guard, const EditorOrigin& origin) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  if (!offered()) return false;
  const int voice = origin.track == 1 ? 1 : 0;
  auto& studio = seqtrak::studio();
  if (origin.track == EditorOrigin::Free) {
    studio.openView(studio.lastView(), engine, guard, voice);
    return true;
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  if (seqtrak::deviceReader().editUnknown()) {
    studio.openView(seqtrak::StudioView::Hub, engine, guard, voice);
    return true;
  }
#endif
  GroovePuterMidi::PatternRouteView routes;
  const bool published = GroovePuterMidi::readPatternRouteView(routes);
#ifndef ARDUINO
  // Desktop has no hardware dispatch task. Simulate the profile's Pattern lanes.
  if (!published) {
    const auto p = GroovePuterMidi::projectMidiOutputRoutes(
        GroovePuterMidi::midiDeviceProfileRuntime().settings());
    if (p.patternSynthA.enabled) routes.channel[0] = p.patternSynthA.channel;
    if (p.patternSynthB.enabled) routes.channel[1] = p.patternSynthB.channel;
    for (unsigned i = 0; i < p.patternDrums.size(); ++i)
      if (p.patternDrums[i].enabled) routes.channel[2 + i] = p.patternDrums[i].channel;
  }
#else
  (void)published;
#endif
  const int track = origin.track;
  const bool sampler = track == EditorOrigin::Sampler;
  const int ch = sampler ? 10 : track >= 0 && track < 10 ? routes.channel[track] : -1;
  if (!sampler && (track < 2 ? (ch < 7 || ch > 9) : (ch < 0 || ch >= 7))) {
    UI::showToast("NO ROUTE / FN+M HUB", 1400);
    return true;
  }
  const auto view = sampler || origin.view == EditorView::Hub ? seqtrak::StudioView::Hub
      : track >= 2 ? seqtrak::StudioView::Drums : seqtrak::StudioView::Melody;
  studio.openView(view, engine, guard, voice, ch, &origin);
  return true;
#else
  (void)engine; (void)guard; (void)origin;
  return false;
#endif
}

inline void openDefault(MiniAcid& engine, AudioGuard guard, int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().openView(seqtrak::studio().lastView(), engine, guard, voice);
#else
  (void)engine; (void)guard; (void)voice;
#endif
}

inline void openHub(MiniAcid& engine, AudioGuard guard, int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().openView(seqtrak::StudioView::Hub, engine, guard, voice);
#else
  (void)engine;
  (void)guard;
  (void)voice;
#endif
}

inline void openMelody(MiniAcid& engine, AudioGuard guard, int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().openView(seqtrak::StudioView::Melody, engine, guard, voice);
#else
  (void)engine;
  (void)guard;
  (void)voice;
#endif
}

inline void openMelodyPart(MiniAcid& engine, AudioGuard guard, int voice,
                           uint8_t part) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  if (!offered()) {
    UI::showToast("SELECT SEQTRAK PROFILE", 1300);
    return;
  }
  if (engine.isPlaying()) {
    UI::showToast("STOP FIRST", 900);
    return;
  }
  seqtrak::editor().enterPart(engine, guard, voice, part);
#else
  (void)engine;
  (void)guard;
  (void)voice;
  (void)part;
#endif
}

inline void enterMelody(MiniAcid& engine, AudioGuard guard, int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  if (!offered()) {
    UI::showToast("SELECT SEQTRAK PROFILE", 1300);
    return;
  }
  if (engine.isPlaying()) {
    UI::showToast("STOP FIRST", 900);
    return;
  }
  seqtrak::editor().enter(engine, guard, voice);
#else
  (void)engine;
  (void)guard;
  (void)voice;
#endif
}

inline void openDrums(MiniAcid& engine, AudioGuard guard, int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().openView(seqtrak::StudioView::Drums, engine, guard, voice);
#else
  (void)engine;
  (void)guard;
  (void)voice;
#endif
}

inline void openDrumsFromMelody(MiniAcid& engine, AudioGuard guard, int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().openDrumsFromMelody(engine, guard, voice);
#else
  (void)engine;
  (void)guard;
  (void)voice;
#endif
}

// One command owns exit on every Studio view. Plain 4 still visits Drums.
inline bool handleTransition(const UIEvent& ev, MiniAcid& engine,
                             AudioGuard guard, int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  const bool back = UIInput::seqtrakShortcut(ev);
  const bool drums = melodyOpen() && ev.event_type == GROOVEPUTER_KEY_DOWN &&
      ev.key == '4' && !ev.alt && !ev.meta && !ev.ctrl && !ev.shift;
  if (!anyOpen() || (!back && !drums)) return false;
  if (ev.repeat) return true;
  if (const char* reason = busyEditMessage()) UI::showToast(reason, 1000);
  else if (back) seqtrak::studio().closeAll();
  else openDrumsFromMelody(engine, guard, voice);
  return true;
#else
  (void)ev; (void)engine; (void)guard; (void)voice;
  return false;
#endif
}

inline bool cycleView(int dir, MiniAcid& engine, AudioGuard guard, int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return seqtrak::studio().cycleView(dir, engine, guard, voice);
#else
  (void)dir;
  (void)engine;
  (void)guard;
  (void)voice;
  return false;
#endif
}

inline bool handleHub(UIEvent& ev, MiniAcid& engine, AudioGuard guard,
                      int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return seqtrak::studio().handleHub(ev, engine, guard, voice);
#else
  (void)ev;
  (void)engine;
  (void)guard;
  (void)voice;
  return false;
#endif
}

inline bool handleDrums(const UIEvent& ev, MiniAcid& engine, AudioGuard guard,
                        int voice) {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  return seqtrak::studio().handleDrums(ev, engine, guard, voice);
#else
  (void)ev;
  (void)engine;
  (void)guard;
  (void)voice;
  return false;
#endif
}

inline bool handleMelody(UIEvent& ev) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  return seqtrak::editor().handle(ev);
#else
  (void)ev;
  return false;
#endif
}

inline bool handleEvent(UIEvent& ev, MiniAcid& engine, AudioGuard guard,
                        int voice) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  if (seqtrak::studio().hubOpen()) {
    return seqtrak::studio().handleHub(ev, engine, guard, voice);
  }
  if (seqtrak::editor().open()) {
    return seqtrak::editor().handle(ev);
  }
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  if (seqtrak::drumPatterns().open()) {
    return seqtrak::studio().handleDrums(ev, engine, guard, voice);
  }
#endif
#else
  (void)ev;
  (void)engine;
  (void)guard;
  (void)voice;
#endif
  return false;
}

inline void tickBootView(bool playing, uint32_t nowMs) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  if (seqtrak::editor().open()) {
    seqtrak::editor().tick(playing, nowMs);
  }
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  if (seqtrak::drumPatterns().open()) {
    seqtrak::drumPatterns().tick(playing, nowMs);
  }
#endif
#else
  (void)playing;
  (void)nowMs;
#endif
}

inline void tick(bool playing, uint32_t nowMs) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().tickActive(playing, nowMs);
#else
  (void)playing;
  (void)nowMs;
#endif
}

inline void tickAndDraw(IGfx& gfx, MiniAcid& engine, bool playing,
                        uint32_t nowMs) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().tickAndDraw(gfx, engine, playing, nowMs);
#else
  (void)gfx;
  (void)engine;
  (void)playing;
  (void)nowMs;
#endif
}

inline void draw(IGfx& gfx) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().drawActive(gfx);
#else
  (void)gfx;
#endif
}

inline void closeEditors() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  seqtrak::drumPatterns().close();
#endif
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::editor().close();
#endif
}

inline void close() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::studio().closeAll();
#endif
}

inline void serviceImport() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  seqtrak::editor().serviceImport();
#endif
}

}  // namespace ExternalDeviceStudio

}  // namespace GroovePuterUi

#endif  // GROOVEPUTER_EXTERNAL_DEVICE_STUDIO_H
