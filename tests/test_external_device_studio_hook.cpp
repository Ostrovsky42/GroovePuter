#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_ui_screen.h"
#include "src/midi/external_device_sysex_hook.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/ui/external_device_studio.h"

SerialMock Serial;
SDMock SD;

namespace {

void testSysExHook() {
  using namespace GroovePuterMidi;
  auto& profile = midiDeviceProfileRuntime();

  // 1) Non-SEQTRAK profiles must disable SysEx & QuickMidi output cleanly.
  for (MidiDeviceProfile p : {MidiDeviceProfile::GeneralMidi,
                              MidiDeviceProfile::GenericMidi,
                              MidiDeviceProfile::Custom}) {
    profile.applyProfile(p);
    assert(!ExternalDeviceSysEx::activeProfileHasSysEx());
    assert(!ExternalDeviceSysEx::activeProfileEnabled());
    assert(!ExternalDeviceLink::activeProfileEnabled());

#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    // Even if stale requests exist, servicing under a non-SEQTRAK profile must
    // transmit zero SysEx packets and zero QuickMidi events while syncing link state.
    seqtrak::deviceReader().request(0);
    seqtrak::quickMidi().requestAudition(7, 60, 100);
    seqtrak::quickMidi().requestCc(7, 7, 90);

    std::vector<std::array<uint8_t, 4>> sentSysex;
    ExternalDeviceSysEx::serviceStopped(
        100, 2, true, true, true, false, true, false,
        [&](const uint8_t* bytes) {
          sentSysex.push_back({bytes[0], bytes[1], bytes[2], bytes[3]});
          return true;
        });
    assert(sentSysex.empty());
    assert(seqtrak::deviceReader().usbConnected());
    assert(seqtrak::deviceReader().usbGeneration() == 2);
    assert(!ExternalDeviceSysEx::sysexTransferActive());
    assert(!ExternalDeviceSysEx::partial());

    int quickEvents = 0;
    ExternalDeviceSysEx::serviceQuickMidi(
        100, 2, true,
        [&](uint8_t, uint8_t, uint8_t) {
          ++quickEvents;
          return true;
        },
        [&](uint8_t, uint8_t, uint8_t) {
          ++quickEvents;
          return true;
        },
        [&](uint8_t, uint8_t, uint8_t) {
          ++quickEvents;
          return true;
        });
    assert(quickEvents == 0);
    assert(!seqtrak::quickMidi().wireReady());
#endif
  }

  // 2) SeqtrakNative enables SysEx transport & QuickMidi hooks.
  profile.applyProfile(MidiDeviceProfile::SeqtrakNative);
  assert(ExternalDeviceSysEx::activeProfileHasSysEx());
  assert(ExternalDeviceSysEx::activeProfileEnabled());

#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  assert(seqtrak::deviceReader().request(0));
  assert(ExternalDeviceSysEx::engaged());
  assert(ExternalDeviceSysEx::sysexTransferActive());

  std::vector<std::array<uint8_t, 4>> sentSysex;
  ExternalDeviceSysEx::serviceStopped(
      200, 3, true, true, true, false, true, false,
      [&](const uint8_t* bytes) {
        sentSysex.push_back({bytes[0], bytes[1], bytes[2], bytes[3]});
        return true;
      });
  assert(!sentSysex.empty());
  assert(sentSysex.front()[1] == 0xF0);
  assert(sentSysex.front()[2] == 0x43);

  // Deliver a valid status reply packet through receivePacket (status = 0).
  const uint8_t replyPkt1[4] = {0x04, 0xF0, 0x43, 0x10};
  const uint8_t replyPkt2[4] = {0x04, 0x7F, 0x1C, 0x0C};
  const uint8_t replyPkt3[4] = {0x04, 0x00, 0x00, 0x00};
  const uint8_t replyPkt4[4] = {0x06, 0x00, 0xF7, 0x00};
  ExternalDeviceSysEx::receivePacket(replyPkt1, 205, 3);
  ExternalDeviceSysEx::receivePacket(replyPkt2, 205, 3);
  ExternalDeviceSysEx::receivePacket(replyPkt3, 205, 3);
  ExternalDeviceSysEx::receivePacket(replyPkt4, 205, 3);

  // Close the reader session cleanly and establish generation 3 on QuickMidi before queuing.
  seqtrak::deviceReader().close();
  for (uint32_t t = 210; t <= 210 + seqtrak::Session::kTimeoutMs && ExternalDeviceSysEx::sysexTransferActive(); t += 50) {
    ExternalDeviceSysEx::serviceStopped(
        t, 3, true, true, true, false, true, false,
        [](const uint8_t*) { return true; });
  }
  assert(!ExternalDeviceSysEx::sysexTransferActive());
  ExternalDeviceSysEx::serviceQuickMidi(
      980, 3, true,
      [](uint8_t, uint8_t, uint8_t) { return true; },
      [](uint8_t, uint8_t, uint8_t) { return true; },
      [](uint8_t, uint8_t, uint8_t) { return true; });

  seqtrak::quickMidi().requestAudition(7, 60, 100);
  seqtrak::quickMidi().requestCc(7, 7, 105);
  int noteOns = 0;
  int ccs = 0;
  ExternalDeviceSysEx::serviceQuickMidi(
      1000, 3, true,
      [&](uint8_t ch, uint8_t note, uint8_t vel) {
        assert(ch == 7 && note == 60 && vel == 100);
        ++noteOns;
        return true;
      },
      [](uint8_t, uint8_t, uint8_t) { return true; },
      [&](uint8_t ch, uint8_t cc, uint8_t val) {
        assert(ch == 7 && cc == 7 && val == 105);
        ++ccs;
        return true;
      });
  assert(noteOns == 1 && ccs == 1);
  assert(seqtrak::quickMidi().wireReady());

  // Switching away from SeqtrakNative immediately cancels pending QuickMidi & SysEx.
  seqtrak::quickMidi().requestCc(7, 7, 111);
  profile.applyProfile(MidiDeviceProfile::GeneralMidi);
  int postSwitchEvents = 0;
  ExternalDeviceSysEx::serviceQuickMidi(
      320, 3, true,
      [&](uint8_t, uint8_t, uint8_t) {
        ++postSwitchEvents;
        return true;
      },
      [&](uint8_t, uint8_t, uint8_t) {
        ++postSwitchEvents;
        return true;
      },
      [&](uint8_t, uint8_t, uint8_t) {
        ++postSwitchEvents;
        return true;
      });
  assert(postSwitchEvents == 0);
  assert(!seqtrak::quickMidi().wireReady());
#endif
}

void testStudioHook() {
  using namespace GroovePuterMidi;
  using namespace GroovePuterUi;

  Screen gfx;
  gfx.begin();
  SceneStorageSdl storage;
  MiniAcid engine{44100, &storage};
  engine.init();
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};

  auto& profile = midiDeviceProfileRuntime();

  // 1) Non-SEQTRAK profiles must not offer or open the studio.
  for (MidiDeviceProfile p : {MidiDeviceProfile::GeneralMidi,
                              MidiDeviceProfile::GenericMidi,
                              MidiDeviceProfile::Custom}) {
    profile.applyProfile(p);
    assert(!ExternalDeviceStudio::offered());
    assert(std::strcmp(ExternalDeviceStudio::menuLabel(), "") == 0);
    assert(std::strcmp(ExternalDeviceStudio::shortcutHint(), "") == 0);
    assert(!ExternalDeviceStudio::anyOpen());
    assert(!ExternalDeviceStudio::blocksGlobalNav());

    ExternalDeviceStudio::openHub(engine, guard, 0);
    assert(!ExternalDeviceStudio::anyOpen() && !ExternalDeviceStudio::hubOpen());
    ExternalDeviceStudio::openMelody(engine, guard, 0);
    assert(!ExternalDeviceStudio::anyOpen() && !ExternalDeviceStudio::melodyOpen());
    ExternalDeviceStudio::openDrums(engine, guard, 0);
    assert(!ExternalDeviceStudio::anyOpen() && !ExternalDeviceStudio::drumsOpen());
    ExternalDeviceStudio::openDefault(engine, guard, 0);
    assert(!ExternalDeviceStudio::anyOpen());
  }

#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  // 2) SeqtrakNative exposes studio labels and manages Hub/Melody/Drums lifecycle.
  profile.applyProfile(MidiDeviceProfile::SeqtrakNative);
  assert(ExternalDeviceStudio::supportedInBuild());
  assert(ExternalDeviceStudio::offered());
  assert(std::strcmp(ExternalDeviceStudio::menuLabel(), "SEQTRAK") == 0);
  assert(std::strcmp(ExternalDeviceStudio::shortcutHint(), "ALT+T SEQTRAK") == 0);
  assert(std::strcmp(ExternalDeviceStudio::launcherTitle(), "USB SEQTRAK Studio") == 0);
  assert(ExternalDeviceStudio::subViewCount() == 3);
  assert(std::strcmp(ExternalDeviceStudio::subViewLabel(0), "HUB") == 0);
  assert(std::strcmp(ExternalDeviceStudio::subViewLabel(1), "MELODY") == 0);
  assert(std::strcmp(ExternalDeviceStudio::subViewLabel(2), "DRUMS") == 0);

  ExternalDeviceStudio::openHub(engine, guard, 0);
  assert(ExternalDeviceStudio::anyOpen());
  assert(ExternalDeviceStudio::hubOpen());
  assert(ExternalDeviceStudio::blocksGlobalNav());
  gfx.text.clear();
  ExternalDeviceStudio::draw(gfx);
  assert(gfx.text.find("HUB\nMUTE\nVOL\n") != std::string::npos);

  assert(ExternalDeviceStudio::cycleView(1, engine, guard, 0));
  assert(ExternalDeviceStudio::melodyOpen() && !ExternalDeviceStudio::hubOpen());

  ExternalDeviceStudio::close();
  assert(!ExternalDeviceStudio::anyOpen());
  assert(!ExternalDeviceStudio::blocksGlobalNav());
#else
  profile.applyProfile(MidiDeviceProfile::SeqtrakNative);
  assert(!ExternalDeviceStudio::supportedInBuild());
  assert(!ExternalDeviceStudio::offered());
  assert(std::strcmp(ExternalDeviceStudio::menuLabel(), "") == 0);
  assert(!ExternalDeviceStudio::anyOpen());
#endif
}

}  // namespace

int main() {
  testSysExHook();
  testStudioHook();
  std::puts("External device studio & SysEx hook PASS");
  return 0;
}
