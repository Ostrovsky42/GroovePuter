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

std::vector<SmfEvent> readDxNotes(ExportedFile& file, int channel) {
  const auto index = SmfFileIndexer::build(file);
  assert(index.ok() && index.index.trackCount == 5);
  SmfTrackStream track;
  assert(track.open(file, index.index.tracks[4], 4));
  std::vector<SmfEvent> events;
  SmfStreamEvent item{};
  while (track.next(item)) {
    const auto& e = item.event;
    if (e.kind != SmfEventKind::NoteOn && e.kind != SmfEventKind::NoteOff) continue;
    assert(e.channel == channel);
    events.push_back(e);
  }
  assert(track.ended());
  return events;
}

std::vector<uint8_t> verifyDx(MiniAcid& engine, MidiDeviceProfile profile, int channel,
                              bool enabled = true) {
  auto settings = makeDefaultMidiOutputSettings(profile);
  settings.enabled = enabled;
  midiDeviceProfileRuntime().initialize(settings);
  MidiSongExportFileResult result{};
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile file(result.path);
  const auto notes = readDxNotes(file, channel);
  assert(notes.size() == 2 && notes[0].data1 == 64 && notes[1].data1 == 64);
  assert(notes[0].kind == SmfEventKind::NoteOn && notes[0].tick == 384 && notes[0].data2 == 88);
  assert(notes[1].kind == SmfEventKind::NoteOff && notes[1].tick == 384 + 16 * 7);
  std::vector<uint8_t> bytes(file.size());
  assert(file.readAt(0, bytes.data(), bytes.size()));
  return bytes;
}

void verifyDxMelody(MiniAcid& engine) {
  auto& scene = engine.sceneManager().currentScene();
  auto& song = scene.songs[0];
  song = Song{};
  song.length = 2;
  song.positions[0].dx = 1;
  song.positions[1].dx = 2;
  scene.feel.patternBars = 2;
  auto& bank = scene.dxMelodies;
  bank.slots[0] = std::make_shared<DxMelodyBank::Buffer>();
  bank.slots[1] = std::make_shared<DxMelodyBank::Buffer>();
  bank.enabled = 3;
  // A one-bar chord repeats in row 1, with the shorter note ending first.
  auto& chord = *bank.slots[0];
  chord.count = 2;
  chord.events[0] = {0, 768, 60, 85};
  chord.events[1] = {12, 192, 67, 95};
  // Row 2 restarts the clock and clips a long sustain at the SONG boundary.
  auto& held = *bank.slots[1];
  held.lengthTicks = 1536;
  held.count = 1;
  held.events[0] = {0, 14000, 71, 100};
  MidiSongExportFileResult result{};
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile file(result.path);
  auto events = readDxNotes(file, 2);
  assert(events.size() == 10);
  for (int bar : {0, 1}) {
    const auto* ev = events.data() + 4 * bar;
    const unsigned start = 6144 * bar;
    assert(ev[0].kind == SmfEventKind::NoteOn && ev[0].tick == start &&
           ev[0].data1 == 60 && ev[0].data2 == 85);
    assert(ev[1].kind == SmfEventKind::NoteOn && ev[1].tick == start + 192 &&
           ev[1].data1 == 67 && ev[1].data2 == 95);
    assert(ev[2].kind == SmfEventKind::NoteOff && ev[2].tick == start + 384 && ev[2].data1 == 67);
    assert(ev[3].kind == SmfEventKind::NoteOff && ev[3].tick == start + 768 && ev[3].data1 == 60);
  }
  assert(events[8].kind == SmfEventKind::NoteOn && events[8].tick == 12288 && events[8].data1 == 71);
  assert(events[9].kind == SmfEventKind::NoteOff && events[9].tick == 24576 && events[9].data1 == 71);

  // A silent active Melody masks STEPS, even when its notes start beyond
  // the SONG row. An invalid Melody must never silently fall back to STEPS.
  scene.dx.patterns[0].steps[0] = {75, 88, 7};
  chord.count = 0;
  held.events[0] = {800, 256, 72, 99};
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile silent(result.path);
  assert(SmfFileIndexer::build(silent).index.trackCount == 4);
  held.events[0].durationSubticks = 0;
  assert(!exportCurrentSongAsMidi(engine, result));
  assert(result.error == SongExportFileError::InvalidSnapshot);
  bank.enabled = 0;
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile steps(result.path);
  assert(SmfFileIndexer::build(steps).index.trackCount == 5);

  // Even a linked repeat restarts a two-bar Melody on each one-bar SONG
  // row. Release the held note at the boundary and never play bar two.
  scene.feel.patternBars = 1;
  song.positions[0].dx = 2;
  bank.enabled = 2;
  held.lengthTicks = 768;
  held.count = 2;
  held.events[0] = {360, 640, 63, 91};
  held.events[1] = {408, 128, 75, 97};
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile linked(result.path);
  events = readDxNotes(linked, 2);
  assert(events.size() == 4);
  for (const auto& note : events) assert(note.data1 == 63);
  assert(events[0].kind == SmfEventKind::NoteOn && events[0].tick == 5760);
  assert(events[1].kind == SmfEventKind::NoteOff && events[1].tick == 6144);
  assert(events[2].kind == SmfEventKind::NoteOn && events[2].tick == 11904);
  assert(events[3].kind == SmfEventKind::NoteOff && events[3].tick == 12288);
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
  scene.dx.patterns[15].steps[1].twice = true;
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile repeatFile(result.path);
  const auto repeat = readDxNotes(repeatFile, 2);
  assert(repeat.size() == 4 && repeat[0].tick == 384 && repeat[1].tick == 448);
  assert(repeat[2].tick == 576 && repeat[3].tick == 640);
  manager.setActiveSongSlot(0);
  assert(exportCurrentSongAsMidi(engine, result));
  ExportedFile legacy(result.path);
  const auto index = SmfFileIndexer::build(legacy);
  assert(index.ok() && index.index.trackCount == 4);
  verifyDxMelody(engine);
}
