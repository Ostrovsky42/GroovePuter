// Exercise the actual stopped-project adapter, not just a prepared snapshot.
#include <cassert>
#include <filesystem>
#include <vector>
#include "src/midi/song_export_map_policy.h"
#include "src/state/scene_revision.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/smf_stream.h"
#include "src/platform/cardputer_midi_song_export.h"

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterMidi;

class ExportedFile final : public ISmfByteSource {
 public:
  explicit ExportedFile(const char* path) : file_(SD.open(path, FILE_READ)) {
    assert(file_);
  }
  uint32_t size() const override { return file_.size(); }
  bool readAt(uint32_t offset, uint8_t* data, std::size_t length) override {
    return file_.seek(offset) && file_.read(data, length) == length;
  }
 private:
  File file_;
};

std::vector<uint8_t> verifyDx(MiniAcid& engine, MidiDeviceProfile profile, int channel,
                              bool enabled = true) {
  auto settings = makeDefaultMidiOutputSettings(profile);
  settings.enabled = enabled;
  midiDeviceProfileRuntime().initialize(settings);
  MidiSongExportFileResult result{};
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile file(result.path);
  const auto index = SmfFileIndexer::build(file);
  assert(index.ok() && index.index.trackCount == 5);
  SmfTrackStream track;
  assert(track.open(file, index.index.tracks[4], 4));
  SmfStreamEvent item{};
  int count = 0;
  while (track.next(item)) {
    const auto& e = item.event;
    if (e.kind != SmfEventKind::NoteOn && e.kind != SmfEventKind::NoteOff) continue;
    assert(e.channel == channel && e.data1 == 64);
    if (count == 0) {
      assert(e.kind == SmfEventKind::NoteOn && e.tick == 384 && e.data2 == 88);
    } else {
      assert(e.kind == SmfEventKind::NoteOff && e.tick == 384 + 16 * 7);
    }
    ++count;
  }
  assert(track.ended() && count == 2);
  std::vector<uint8_t> bytes(file.size());
  assert(file.readAt(0, bytes.data(), bytes.size()));
  return bytes;
}
}  // namespace

int main() {
  using namespace GroovePuterMidi;
  SD.setRoot(std::filesystem::current_path());
  SceneStorageSdl storage;
  assert(storage.setCurrentSceneName("DxExport"));
  MiniAcid engine(kSampleRate, &storage);
  engine.init();
  auto& manager = engine.sceneManager();
  manager.wipeToZero();
  auto& scene = manager.currentScene();
  scene.feel.patternBars = 1;
  scene.dx.patterns[15].steps[1] = {64, 88, 7};
  auto& row = scene.songs[1].positions[0];
  row.dx = 16;
  row.patterns[0] = row.patterns[1] = row.patterns[2] = 0;
  scene.synthABanks[0].patterns[0].steps[0].note = 50;
  scene.synthBBanks[0].patterns[0].steps[0].note = 52;
  scene.drumBanks[0].patterns[0].voices[0].steps[0].hit = true;
  manager.setActiveSongSlot(1);
  assert(engine.saveSceneAs("DxExport"));
  scene.dx = DxTrack{};
  assert(engine.loadSceneByName("DxExport"));
  manager.setActiveSongSlot(1);
  assert(!scene.songExportMap.assigned);
  midiDeviceProfileRuntime().applyProfile(MidiDeviceProfile::SeqtrakNative);
  assert(currentSongExportMap(scene).dxChannel == 9);
  midiDeviceProfileRuntime().applyProfile(MidiDeviceProfile::Reaper);
  assert(currentSongExportMap(scene).dxChannel == 2);
  auto custom = makeDefaultMidiOutputSettings(MidiDeviceProfile::Reaper);
  custom.synthAChannel = 2;  // 3 is now taken, 4 is already in use by B.
  assert(proposeSongExportMap(custom).dxChannel == 4);
  assert(!scene.songExportMap.assigned);
  auto bad = currentSongExportMap(scene);
  bad.dxChannel = bad.synthBChannel;
  MidiSongExportFileResult result{};
  const auto revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  assert(!exportCurrentSongAsMidi(engine, result, &bad));
  assert(result.error == SongExportFileError::ChannelConflict);
  assert(!scene.songExportMap.assigned);
  assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revision);
  manager.setMidiOutDestination(0);
  const auto offline = verifyDx(engine, MidiDeviceProfile::GenericMidi, 2, false);
  assert(scene.songExportMap.assigned && scene.songExportMap.drums[0].note == 36);
  assert(engine.saveSceneAs("MapCopy"));
  scene.songExportMap = {};
  assert(engine.loadSceneByName("MapCopy"));
  assert(scene.songExportMap.assigned && scene.activeSongSlot == 1);
  scene.dx.muted = true;
  manager.setMidiOutDestination(1);
  assert(offline == verifyDx(engine, MidiDeviceProfile::SeqtrakNative, 2));
  manager.setMidiOutDestination(2);
  assert(offline == verifyDx(engine, MidiDeviceProfile::Reaper, 2));
  assert(offline == verifyDx(engine, MidiDeviceProfile::GenericMidi, 2, false));
  manager.setActiveSongSlot(0);
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile legacy(result.path);
  const auto index = SmfFileIndexer::build(legacy);
  assert(index.ok() && index.index.trackCount == 4);
}
