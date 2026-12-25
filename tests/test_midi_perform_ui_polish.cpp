#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "src/platform/cardputer_midi_settings_session.h"
#include "src/platform/cardputer_usb_role_runtime.h"
#include "src/input/performance_keyboard.h"
#include "src/ui/midi_device_profile_ui.h"
#include "src/ui/pages/project_page.h"
#include "src/ui/pages/perform_page.h"
#include "src/ui/pages/synth_midi_page.h"
#include "src/midi/cutoff_sweep.h"
#include "src/ui/ui_common.h"

SerialMock Serial;
SDMock SD;

class RecordingGfx : public IGfx {
 public:
  struct Text { int x, y; std::string value; };
  std::vector<Text> texts;
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int x, int y, const char* s) override {
    if (s && *s) texts.push_back({x, y, s});
  }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int, int, int, int, IGfxColor) override {}
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* s) const override { return s ? std::strlen(s) * 6 : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
  bool has(const char* value) const {
    for (const auto& t : texts) if (t.value.find(value) != std::string::npos) return true;
    return false;
  }
  void bodyFits() const {
    for (const auto& t : texts) {
      if (t.y < 16 || t.y >= 119) continue;
      assert(t.y + 8 <= 109);
      assert(t.x >= 0 && t.x + static_cast<int>(t.value.size()) * 6 <= 240);
    }
  }
};

UIEvent key(char value) {
  UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.key = value; return e;
}
UIEvent scan(KeyScanCode value) {
  UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.scancode = value; return e;
}
namespace ProfileUi = GroovePuterUi::MidiDeviceProfileUi;

class Events : public IMusicalEventSink {
 public:
  std::vector<MusicalEvent> notes;
  void handleMusicalEvent(const MusicalEvent& e) override { notes.push_back(e); }
};

int main() {
  MiniAcid engine(44100.f, nullptr);
  RecordingGfx gfx;
  ProjectPage project(gfx, engine, AudioGuard{});
  project.onEnter(0);
  auto projectSend = [&](UIEvent e) { project.handleEvent(e); };
  for (int i = 0; i < 3; ++i) projectSend(key('\t'));
  project.draw(gfx);
  // A role must be readable before applying it, not hidden behind an ellipsis.
  assert(gfx.has("COMPUTER"));
  gfx.bodyFits();
  projectSend(scan(GROOVEPUTER_RIGHT));
  projectSend(key('\n'));
  gfx.texts.clear(); project.draw(gfx);
  assert(gfx.has("KEYBOARD"));
  assert(gfx.has("RESTART"));
  assert(!gfx.has("ACTIVE"));
  gfx.bodyFits();

  // Device profile and output destination are next-boot route settings. Freeze
  // their UI edits while playback is active so no route change can be mistaken
  // for a live rebind.
  const auto savedProfile =
      GroovePuterPlatform::pendingCardputerMidiDeviceProfile();
  const bool savedOutput =
      GroovePuterPlatform::pendingCardputerMidiOutputEnabled();
  engine.start();
  ProjectPage lockedMidiProject(gfx, engine, AudioGuard{});
  lockedMidiProject.onEnter(0);
  auto lockedMidiSend = [&](UIEvent e) { lockedMidiProject.handleEvent(e); };
  for (int i = 0; i < 3; ++i) lockedMidiSend(key('\t'));
  lockedMidiSend(scan(GROOVEPUTER_DOWN));  // USB ROLE -> DEVICE PROFILE
  lockedMidiSend(scan(GROOVEPUTER_RIGHT));
  lockedMidiSend(key('\n'));
  assert(GroovePuterPlatform::pendingCardputerMidiDeviceProfile() == savedProfile);
  gfx.texts.clear(); lockedMidiProject.draw(gfx);
  assert(gfx.has("STOP TO CHANGE ROUTE"));
  gfx.bodyFits();
  lockedMidiSend(scan(GROOVEPUTER_DOWN));  // DEVICE PROFILE -> OUTPUT
  lockedMidiSend(scan(GROOVEPUTER_RIGHT));
  lockedMidiSend(key('\n'));
  assert(GroovePuterPlatform::pendingCardputerMidiOutputEnabled() == savedOutput);

  engine.stop();
  lockedMidiSend(scan(GROOVEPUTER_RIGHT));
  lockedMidiSend(key('\n'));
  assert(GroovePuterPlatform::pendingCardputerMidiOutputEnabled() != savedOutput);
  assert(GroovePuterPlatform::selectCardputerMidiOutputEnabledForNextBoot(savedOutput));
  lockedMidiSend(scan(GROOVEPUTER_UP));  // OUTPUT -> DEVICE PROFILE
  lockedMidiSend(scan(GROOVEPUTER_RIGHT));
  lockedMidiSend(key('\n'));
  assert(GroovePuterPlatform::pendingCardputerMidiDeviceProfile() ==
         ProfileUi::stepSelectableProfile(savedProfile, 1));
  assert(GroovePuterPlatform::selectCardputerMidiDeviceProfileForNextBoot(savedProfile));

  project.onEnter(0);
  projectSend(key('\t')); projectSend(key('\t'));
  engine.sceneManager().currentScene().led.brightness = 255;
  gfx.texts.clear(); project.draw(gfx);
  assert(gfx.has("100%"));
  gfx.bodyFits();

  // Route labels must follow the applied profile instead of always describing
  // the SEQTRAK default channels.
  SynthMidiPage synthA(gfx, engine, AudioGuard{}, 0);
  SynthMidiPage synthB(gfx, engine, AudioGuard{}, 1);
  const auto checkMidiRouteLabels = [&] (
      GroovePuterMidi::MidiDeviceProfile profile,
      const char* synthALabel, const char* synthBLabel) {
    GroovePuterMidi::midiDeviceProfileRuntime().initialize(
        GroovePuterMidi::makeDefaultMidiOutputSettings(profile));
    gfx.texts.clear();
    synthA.draw(gfx);
    assert(gfx.has(synthALabel));
    gfx.bodyFits();
    gfx.texts.clear();
    synthB.draw(gfx);
    assert(gfx.has(synthBLabel));
    gfx.bodyFits();
  };
  checkMidiRouteLabels(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative,
                       "SEQTRAK CH08", "SEQTRAK CH09");
  checkMidiRouteLabels(GroovePuterMidi::MidiDeviceProfile::GeneralMidi,
                       "GM CH01", "GM CH02");
  checkMidiRouteLabels(GroovePuterMidi::MidiDeviceProfile::GenericMidi,
                       "GENERIC CH01", "GENERIC CH02");
  checkMidiRouteLabels(GroovePuterMidi::MidiDeviceProfile::Custom,
                       "CUSTOM CH08", "CUSTOM CH09");
  GroovePuterMidi::midiDeviceProfileRuntime().initialize(
      GroovePuterMidi::makeDefaultMidiOutputSettings(
          GroovePuterMidi::MidiDeviceProfile::SeqtrakNative));
  gfx.texts.clear();

  auto& midi = GroovePuterMidi::gCutoffControl[0];
  const auto midiDraw = [&] {
    gfx.texts.clear();
    synthA.draw(gfx);
    gfx.bodyFits();
  };
  const auto midiKey = [&](UIEvent e) { assert(synthA.handleEvent(e)); };
  midiDraw();
  assert(gfx.has("CUTOFF") && gfx.has("RESO") && gfx.has("DELAY") && gfx.has("REVERB"));
  assert(gfx.has("--") && gfx.has("CC74"));
  midiKey(scan(GROOVEPUTER_DOWN));
  midiDraw();
  assert(gfx.has("SET A VALUE") && gfx.has("TARGET") && gfx.has("TIME"));
  midi.publish(46, true, 2, true, 3, false, 2, 0);
  midiDraw();
  assert(gfx.has("CUTOFF") && gfx.has("RESO") && gfx.has("2/4 BARS"));
  assert(std::strstr(UI::publishedShellInfoRight(), "STOPS CUTOFF"));
  midiKey(scan(GROOVEPUTER_ESCAPE));
  midiDraw();
  assert(gfx.has("46") && gfx.has("CC71") && !gfx.has("TARGET"));
  midiKey(key('\n'));
  assert(synthA.popupOpen());
  midiKey(scan(GROOVEPUTER_ESCAPE));
  assert(!synthA.popupOpen());
  midiKey(scan(GROOVEPUTER_RIGHT));
  assert(GroovePuterMidi::CutoffRequest::controller(midi.loadRequest()) == 3);
  assert(GroovePuterMidi::CutoffRequest::value(midi.loadRequest()) == 51);
  midi.publish(127, false, 0, true, 8, false);
  midiDraw();
  assert(gfx.has("EXPR") && gfx.has("127"));
  gfx.texts.clear();

  MusicalEventRouter router;
  Events events;
  router.addSink(events);
  PerformanceKeyboard keyboard(router);
  PerformPage popupPerform(gfx, engine, keyboard);
  auto popupSend = [&](UIEvent e) { popupPerform.handleEvent(e); };
  popupSend(key('\t'));  // open tools on KEY
  popupSend(key('\t'));  // switch to CHORD
  popupSend(key('\n'));  // open the shared selector on CHORD MODE
  gfx.texts.clear();
  popupPerform.drawContent(gfx);
  assert(gfx.has("CHORD MODE"));
  popupSend(scan(GROOVEPUTER_DOWN));
  popupSend(key('\n'));
  // One Down from OFF is the first entry of the display order: SCALE3 (0.9.23 step 2, 89eae22f);
  // the old order had MAJ there: assert(keyboard.chordMode() == PerformanceChordMode::Major);
  assert(keyboard.chordMode() == PerformanceChordMode::ScaleTriad);

  PerformPage perform(gfx, engine, keyboard);
  auto send = [&](UIEvent e) { perform.handleEvent(e); };
  for (int i = 0; i < 5; ++i) send(key('\t'));
  gfx.texts.clear(); perform.drawContent(gfx);
  assert(gfx.has("INPUT"));
  gfx.bodyFits();
  // PERFORM edits the same persistent input configuration as PROJECT.
  send(scan(GROOVEPUTER_RIGHT));
  assert(GroovePuterPlatform::cardputerMidiInputRoutingConfig().enabled);
  send(scan(GROOVEPUTER_DOWN)); send(scan(GROOVEPUTER_DOWN));
  for (int i = 0; i < 3; ++i) send(scan(GROOVEPUTER_RIGHT));
  assert(GroovePuterPlatform::cardputerMidiInputRoutingConfig().target ==
         GroovePuterMidi::MidiInputTarget::Perform);
  gfx.texts.clear(); perform.drawContent(gfx);
  assert(gfx.has("PERFORM"));
  gfx.bodyFits();

  send(scan(GROOVEPUTER_DOWN));  // INPUT: SEND TO -> PLAY AS
  send(scan(GROOVEPUTER_RIGHT));
  assert(keyboard.performanceRole() == GroovePuterPerformance::PerformanceRole::Bass);
  // INPUT has no TARGET row (variant A): the target lives in KEY (row 4).
  send(key('\t'));  // INPUT -> LOOP (0.9.23 T14)
  send(key('\t'));  // LOOP -> MACRO
  send(key('\t'));  // MACRO -> KEY
  gfx.texts.clear(); perform.drawContent(gfx);
  assert(gfx.has("KEY"));
  send(key('\b'));  // KEY -> MACRO
  gfx.texts.clear(); perform.drawContent(gfx);
  assert(gfx.has("MACRO"));
  assert(gfx.has("TEMP / PATTERN, PHRASE, SONG"));
  assert(gfx.has("TENSION"));
  assert(gfx.has("CC LINK"));   // row 4 is on the first screen; RESET ALL (row 5) scrolls in
  gfx.bodyFits();
  // Rows are ENERGY, SPACE, MUTATION, TENSION, RESET ALL; the cursor starts on ENERGY.
  send(scan(GROOVEPUTER_RIGHT));  // ENERGY +5%
  assert(engine.performanceMacroState().energy == 5);
  send(scan(GROOVEPUTER_LEFT));   // back to 0
  send(scan(GROOVEPUTER_LEFT));   // negative values are allowed: ENERGY -5%
  assert(engine.performanceMacroState().energy == -5);
  send(scan(GROOVEPUTER_RIGHT));  // back to 0
  send(scan(GROOVEPUTER_RIGHT));  // +5% again
  assert(engine.performanceMacroState().energy == 5);
  send(key('\n'));               // reset only ENERGY
  assert(engine.performanceMacroState().energy == 0);
  for (int i = 0; i < 3; ++i) send(scan(GROOVEPUTER_DOWN));  // ENERGY -> TENSION
  send(scan(GROOVEPUTER_RIGHT));  // TENSION +5%
  assert(engine.performanceMacroState().tension == 5);
  send(scan(GROOVEPUTER_UP));     // MUTATION: reset only that row (stays 0)
  send(key('\n'));
  assert(engine.performanceMacroState().mutation == 0);
  send(scan(GROOVEPUTER_DOWN));   // TENSION
  send(key('\n'));               // reset only TENSION
  assert(engine.performanceMacroState().tension == 0);
  for (int i = 0; i < 4; ++i) send(scan(GROOVEPUTER_DOWN));
  send(key('\n'));               // RESET ALL
  assert(engine.performanceMacroState().valid());
  assert(engine.performanceMacroState().tension == 0 &&
         engine.performanceMacroState().energy == 0 &&
         engine.performanceMacroState().space == 0 &&
         engine.performanceMacroState().mutation == 0);
  send(key('\t'));              // MACRO -> KEY
  for (int i = 0; i < 4; ++i) send(scan(GROOVEPUTER_DOWN));  // ROOT -> TARGET
  assert(keyboard.externalNoteOn(60, 100));
  events.notes.clear();
  send(scan(GROOVEPUTER_RIGHT));  // TARGET A -> B, clears old held notes
  assert(keyboard.target() == MusicalEventTarget::SynthB);
  assert(keyboard.heldCount() == 0);
  bool cleanupA = false;
  for (const auto& e : events.notes)
    if (e.target == MusicalEventTarget::SynthA &&
        (e.type == MusicalEventType::NoteOff || e.type == MusicalEventType::AllNotesOff)) cleanupA = true;
  assert(cleanupA);
  events.notes.clear();
  assert(keyboard.externalNoteOn(64, 100));
  bool startedB = false;
  for (const auto& e : events.notes)
    if (e.target == MusicalEventTarget::SynthB && e.type == MusicalEventType::NoteOn) startedB = true;
  assert(startedB);
  send(scan(GROOVEPUTER_RIGHT)); // B -> DX
  assert(keyboard.target() == MusicalEventTarget::Dx);
  assert(keyboard.heldCount() == 0);
  events.notes.clear();
  assert(keyboard.externalNoteOn(67, 100));
  bool startedDx = false;
  for (const auto& e : events.notes)
    if (e.target == MusicalEventTarget::Dx && e.type == MusicalEventType::NoteOn) startedDx = true;
  assert(startedDx);
  // Direct routes stay independent: SEND TO a synth never moves the KEY target.
  for (int i = 0; i < 4; ++i) send(key('\t'));  // KEY -> INPUT (still on PLAY AS)
  send(scan(GROOVEPUTER_UP));  // PLAY AS -> SEND TO
  send(scan(GROOVEPUTER_RIGHT)); // PERFORM -> direct SYN A
  assert(GroovePuterPlatform::cardputerMidiInputRoutingConfig().target ==
         GroovePuterMidi::MidiInputTarget::SynthA);
  send(scan(GROOVEPUTER_DOWN)); send(scan(GROOVEPUTER_DOWN));  // SEND TO -> LEAD STYLE
  send(scan(GROOVEPUTER_RIGHT));  // N/A without PLAY AS LEAD: nothing changes
  assert(keyboard.target() == MusicalEventTarget::Dx);
  gfx.texts.clear(); perform.drawContent(gfx);
  assert(gfx.has("N/A"));
  // SEND TO a direct synth: PLAY AS and LEAD STYLE both say they do not apply.
  assert(gfx.has("SET SEND TO = PERFORM"));
  send(scan(GROOVEPUTER_UP));  // LEAD STYLE -> PLAY AS
  gfx.texts.clear(); perform.drawContent(gfx);
  assert(gfx.has("SET SEND TO = PERFORM"));
  assert(!gfx.has("BASS"));
  gfx.bodyFits();
  // Back to PERFORM: the role is shown again; BASS without a published harmony says so.
  send(scan(GROOVEPUTER_UP));  // PLAY AS -> SEND TO
  for (int i = 0; i < 4 && GroovePuterPlatform::cardputerMidiInputRoutingConfig().target !=
                               GroovePuterMidi::MidiInputTarget::Perform; ++i) {
    send(scan(GROOVEPUTER_RIGHT));
  }
  assert(GroovePuterPlatform::cardputerMidiInputRoutingConfig().target ==
         GroovePuterMidi::MidiInputTarget::Perform);
  send(scan(GROOVEPUTER_DOWN));  // SEND TO -> PLAY AS
  assert(keyboard.performanceRole() == GroovePuterPerformance::PerformanceRole::Bass);
  assert(!keyboard.performanceHarmonyAvailable());
  gfx.texts.clear(); perform.drawContent(gfx);
  assert(gfx.has("BASS"));
  assert(gfx.has("NO HARMONY"));
  assert(!gfx.has("SET SEND TO = PERFORM"));
  gfx.bodyFits();
  std::puts("MIDI/PERFORM UI polish: PASS");
}
