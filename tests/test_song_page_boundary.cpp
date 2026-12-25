#include <cassert>
#include <chrono>
#include <cstdio>

#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/song_page_transition.h"
#include <filesystem>

SerialMock Serial;
SDMock SD;

int main() {
  char temporary[] = "/tmp/groove-song-XXXXXX";
  assert(mkdtemp(temporary));
  SD.setRoot(temporary);
  const auto root = std::filesystem::path(temporary);
  SceneStorageSdl storage;
  MiniAcid engine{44100.0f, &storage};
  engine.init();
  constexpr int lastBank = kBankCount - 1;
  constexpr int lastPattern = Bank<SynthPattern>::kPatterns - 1;
  const int page0 = songPatternFromPageBankIndex(0, lastBank, lastPattern);
  const int page1 = songPatternFromPageBankIndex(1, 0, 0);
  assert(page0 == 15 && page1 == 16);
  engine.setSongLength(3);
  engine.setSongPattern(0, SongTrack::Drums, page0);
  engine.setSongPattern(1, SongTrack::Drums, page1);
  engine.setSongPattern(0, SongTrack::SynthA, page0);
  engine.setSongPattern(1, SongTrack::SynthA, page1);
  engine.setSongPattern(1, SongTrack::SynthB, page1);
  engine.setSongPattern(2, SongTrack::SynthA, page0);
  engine.setSongMode(true);
  engine.setSongPosition(0);
  engine.playing = true;
  assert(engine.nextSongRequiredPage() == 1);
  // Without a ready candidate the old row and playback state remain intact.
  engine.advanceSongPlayhead();
  assert(engine.songPlayheadPosition() == 0);
  assert(engine.currentPageIndex() == 0);
  engine.setSongReverse(true);
  assert(engine.nextSongRequiredPage() == -1);
  engine.setLoopRange(0, 1);
  engine.setLoopMode(true);
  assert(engine.nextSongRequiredPage() == 1);
  engine.setSongReverse(false);
  // A previously acknowledged pause must survive a late page.
  engine.rehearsalAcknowledged_ = true;
  engine.advanceSongPlayhead();
  assert(engine.songPlayheadPosition() == 0);
  assert(engine.rehearsalAcknowledged_);
  using namespace SongPageTransition;
  using Pages = PatternPagingService;
  auto& live = engine.sceneManager().currentScene();
  assert(Pages::setProjectName("song-lookahead-test"));
  live.synthABanks[0].patterns[0].steps[0].note = 51;
  live.drumBanks[0].patterns[0].voices[0].steps[0].hit = 1;
  live.drumBanks[0].patterns[0].voices[0].steps[0].velocity = 115;
  const auto original = live.materialSlots[1][0];
  live.materialSlots[1][0].kind = GroovePuterMaterial::MaterialKind::Melody;
  live.materialSlots[1][0].id = Pages::allocateMaterialId();
  assert(Pages::savePage(1, live));
  live.materialSlots[1][0] = original;
  live.drumBanks[lastBank].patterns[lastPattern].voices[0].steps[0].hit = 1;
  live.drumBanks[lastBank].patterns[lastPattern].voices[0].steps[0].velocity = 81;
  auto& firstNote = live.synthABanks[lastBank].patterns[lastPattern].steps[0].note;
  firstNote = 42;
  assert(Pages::savePage(0, live));
  auto prepareNext = [&]() {
    Lease lease;
    assert(lease);
    return prepare(engine, [](auto snapshot) { snapshot(); });
  };
  std::filesystem::path path;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
    if (entry.path().filename() == "page_00.gpp") path = entry.path();
  }
  assert(!path.empty());
  const auto stamp = std::filesystem::last_write_time(path) - std::chrono::hours(1);
  std::filesystem::last_write_time(path, stamp);
  // A descriptor without its separate Melody file is not a ready page.
  assert(prepareNext() == Result::ReadFailed);
  PhraseRuntime::RuntimeSynthEventBuffer melody{};
  melody.count = 1;
  melody.events[0].note = 67;
  melody.events[0].durationSubticks = 24 * PhraseRuntime::kSubticksPerTick;
  uint32_t gen = 0;
  assert(MelodyPromotion::commitMelodyCandidate(
      MelodyPromotion::defaultFileSystem(), Pages::currentProjectName(),
      {1, static_cast<uint8_t>(page1)}, melody, gen) == MelodyPromotion::Error::None);
  assert(prepareNext() == Result::Ready);
  assert(std::filesystem::last_write_time(path) == stamp);
  {
    Lease rendering;
    assert(rendering);
    engine.advanceSongPlayhead();
    assert(engine.songPlayheadPosition() == 0);
  }
  assert(Pages::activePageIndex() == 0 && engine.currentPageIndex() == 0);
  assert(firstNote == 42);
  // Stale scratch and edits after preparation cannot replace live material.
  sceneTransactionScratch();
  engine.advanceSongPlayhead();
  assert(engine.songPlayheadPosition() == 0);
  assert(prepareNext() == Result::Ready);
  firstNote = 43;
  engine.advanceSongPlayhead();
  assert(engine.currentPageIndex() == 0 && engine.songPlayheadPosition() == 0);
  SD.setRoot(path);  // a regular file cannot contain the project directory
  assert(prepareNext() == Result::SaveFailed);
  engine.advanceSongPlayhead();
  assert(engine.currentPageIndex() == 0 && engine.songPlayheadPosition() == 0);
  assert(firstNote == 43);
  SD.setRoot(root);
  assert(prepareNext() == Result::Ready);
  // Force SD to disappear after preparation. The first event of the new
  // row must have its new banks even though no file is available.
  std::filesystem::rename(root / "grooveputer", root / "offline");
  engine.advanceSongPlayhead();
  assert(engine.currentPageIndex() == 1 && engine.songPlayheadPosition() == 1);
  assert(engine.patternRuntimeBank_.pageIdentity() == 1);
  const auto* sounding = engine.workingMaterial_[1].melodyIfHeld();
  assert(sounding && sounding->events[0].note == 67);
  assert(engine.songVoiceState_[1] == MiniAcid::SongVoiceState::InSync);
  assert(live.synthABanks[0].patterns[0].steps[0].note == 51);
  assert(prepareNext() == Result::ReadFailed);
  live.feel.patternBars = 4;
  engine.songBarIndex_ = 3;
  engine.advanceSongBar_();
  assert(engine.songBarIndex_ == 3 && engine.songPlayheadPosition() == 1);
  std::filesystem::rename(root / "offline", root / "grooveputer");
  assert(prepareNext() == Result::Ready);
  engine.advanceSongBar_();
  assert(engine.songPlayheadPosition() == 0 && engine.currentPageIndex() == 0);
  assert(firstNote == 43);
  // Drive the real transport. Verify the first tick, including a separate
  // Melody on B, on every crossing, with control serviced every 48 ticks.
  engine.stop();
  live.feel.patternBars = 1;
  engine.setSongLength(2);
  engine.setSongPosition(0);
  assert(engine.rebuildPatternRuntimeEventBank());
  engine.start();
  for (int tick = 0; tick <= 32 * 384; ++tick) {
    ++engine.currentTick_;
    engine.advanceTick();
    if (tick % 384 == 0) {
      const int page = (tick / 384) % 2;
      assert(engine.currentPageIndex() == page);
      assert(engine.songPlayheadPosition() == page);
      assert(engine.activeDrumPattern(0).steps[0].hit);
      assert(engine.activeDrumPattern(0).steps[0].velocity == (page ? 115 : 81));
      assert(engine.patternPlaybackState_[0].active());
      assert(engine.patternPlaybackState_[0].activeNote() == (page ? 51 : 43));
      if (page) {
        assert(engine.patternPlaybackState_[1].active());
        assert(engine.patternPlaybackState_[1].activeNote() == 67);
      }
    }
    if (tick % 48 == 47) assert(prepareNext() == Result::Ready);
  }
  std::puts("32 page crossings verified at tick zero");
  // Simulate an explicit NEXT reservation made after the file was read.
  assert(prepareNext() == Result::Ready);
  auto& user = engine.pendingMaterial_[1];
  user.queued = user.lifecycleBound = true;
  user.songRow = -1;
  *user.melody = melody;
  user.melody->events[0].note = 88;
  engine.goQueued_[1] = true;
  engine.advanceSongPlayhead();
  assert(engine.currentPageIndex() == 1);
  assert(engine.userOwnsNext_(1) && engine.goQueued_[1]);
  assert(user.melody->events[0].note == 88);
  std::filesystem::remove_all(root);
  std::puts("song page boundary: ok");
}
