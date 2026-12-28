// Exercise the actual stopped-project adapter, not just a prepared snapshot.
#include <cassert>
#include <filesystem>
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

void verifyDx(MiniAcid& engine, MidiDeviceProfile profile, int channel) {
  midiDeviceProfileRuntime().applyProfile(profile);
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
  scene.songs[1].positions[0].dx = 16;
  manager.setActiveSongSlot(1);
  assert(engine.saveSceneAs("DxExport"));
  scene.dx = DxTrack{};
  assert(engine.loadSceneByName("DxExport"));
  manager.setActiveSongSlot(1);
  verifyDx(engine, MidiDeviceProfile::SeqtrakNative, 9);
  verifyDx(engine, MidiDeviceProfile::Reaper, 2);
  midiDeviceProfileRuntime().applyProfile(MidiDeviceProfile::GenericMidi);
  MidiSongExportFileResult result{};
  assert(!exportCurrentSongAsMidi(engine, result));
  assert(result.error == SongExportFileError::DxUnsupported);
  manager.setActiveSongSlot(0);
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile legacy(result.path);
  const auto index = SmfFileIndexer::build(legacy);
  assert(index.ok() && index.index.trackCount == 4);
}
