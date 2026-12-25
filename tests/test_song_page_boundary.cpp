// Song rows may name Patterns of any page. The open page belongs to the editor;
// tracks of closed pages play from SongPageGuests.
#include <cassert>
#include <cstdio>
#include <filesystem>

#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/song_pages.h"

SerialMock Serial;
SDMock SD;

namespace {
using Pages = PatternPagingService;
using Kind = GroovePuterMaterial::MaterialKind;
using State = MiniAcid::SongVoiceState;
using SongPages::GuestResult;

// What sounds: Synth A note, Synth B note, kick velocity. 0 = silent.
struct Sound {
  int a, b, kick;
  bool operator==(const Sound& o) const { return a == o.a && b == o.b && kick == o.kick; }
};

struct Rig {
  MiniAcid& engine;
  int guardDepth = 0;
  void frame(bool retry = false) {
    auto guard = [&](auto&& fn) { ++guardDepth; fn(); --guardDepth; };
    // One read per frame, as on the device; several frames fit in a bar.
    for (int i = 0; i < 6; ++i) {
      SongPages::service(engine, guard, retry);
      if (engine.songMaterialServiceDue()) guard([&]() { engine.serviceSongMaterial(); });
    }
  }
  SongPages::OpenResult open(int page) {
    return SongPages::open(engine, page, [&](auto&& fn) { fn(); });
  }
  Sound downbeat() {
    Sound out{0, 0, 0};
    if (engine.patternPlaybackState_[0].active())
      out.a = engine.patternPlaybackState_[0].activeNote();
    if (engine.patternPlaybackState_[1].active())
      out.b = engine.patternPlaybackState_[1].activeNote();
    const auto& kick = engine.playingDrumSet_().voices[0].steps[0];
    if (engine.songPatternIndexForTrack(SongTrack::Drums) >= 0 && kick.hit) out.kick = kick.velocity;
    return out;
  }
  // From the downbeat just played to the next one, servicing like the UI does.
  Sound nextBar(bool serviced = true) {
    for (int tick = 0; tick < 384; ++tick) {
      ++engine.currentTick_;
      engine.advanceTick();
      if (serviced && tick % 48 == 47 && tick < 383) frame();
    }
    return downbeat();
  }
  Sound start(int row = 0) {
    engine.stop();
    engine.setSongPosition(row);
    engine.setPageLoading(false);
    engine.setTargetPage(-1);
    frame();
    engine.start();
    engine.currentTick_ = 0;
    engine.advanceTick();
    return downbeat();
  }
};

int at(int page, int bank = 0, int slot = 0) {
  return songPatternFromPageBankIndex(page, bank, slot);
}
}  // namespace

int main() {
  char temporary[] = "/tmp/groove-song-XXXXXX";
  assert(mkdtemp(temporary));
  SD.setRoot(temporary);
  const auto root = std::filesystem::path(temporary);
  SceneStorageSdl storage;
  MiniAcid engine{44100.0f, &storage};
  engine.init();
  assert(Pages::setProjectName("song-guests"));
  Scene& live = engine.sceneManager().currentScene();
  live.feel.patternBars = 1;

  // Page p: Synth A 1A1 = 40+p, Synth B 1A1 = 60+p, kick velocity 80+p.
  auto fill = [&](int page) {
    live.synthABanks[0].patterns[0].steps[0].note = static_cast<int8_t>(40 + page);
    live.synthBBanks[0].patterns[0].steps[0].note = static_cast<int8_t>(60 + page);
    auto& kick = live.drumBanks[0].patterns[0].voices[0].steps[0];
    kick.hit = 1;
    kick.velocity = static_cast<uint8_t>(80 + page);
  };
  // Page 3 holds a Melody in Synth B, next to the steps it was made from.
  fill(3);
  live.materialSlots[1][0].kind = Kind::Melody;
  live.materialSlots[1][0].id = Pages::allocateMaterialId();
  assert(Pages::savePage(3, live));
  live.materialSlots[1][0] = {};
  PhraseRuntime::RuntimeSynthEventBuffer melody{};
  melody.count = 1;
  melody.events[0].note = 77;
  melody.events[0].durationSubticks = 24 * PhraseRuntime::kSubticksPerTick;
  uint32_t generation = 0;
  assert(MelodyPromotion::commitMelodyCandidate(
      MelodyPromotion::defaultFileSystem(), Pages::currentProjectName(),
      {1, static_cast<uint8_t>(at(3))}, melody, generation) == MelodyPromotion::Error::None);
  for (int page : {2, 1, 0}) {
    fill(page);
    assert(Pages::savePage(page, live));
  }
  assert(engine.rebuildPatternRuntimeEventBank());
  assert(engine.currentPageIndex() == 0);

  auto row = [&](int index, int a, int b, int d) {
    const int cells[] = {a, b, d};
    for (int track = 0; track < 3; ++track) {
      if (cells[track] < 0) engine.clearSongPattern(index, static_cast<SongTrack>(track));
      else engine.setSongPattern(index, static_cast<SongTrack>(track), cells[track]);
    }
  };
  Rig rig{engine};
  engine.setSongLength(4);
  row(0, at(0), at(1), at(2));  // three pages in one row
  row(1, at(1), at(3), at(0));  // Melody of a closed page
  row(2, at(2), -1, at(1));
  row(3, at(0), at(0), -1);
  engine.setSongMode(true);
  const Sound want[] = {{40, 61, 82}, {41, 77, 80}, {42, 0, 81}, {40, 60, 0}};

  // Every row sounds its own Patterns from the first tick, and the page open
  // for editing never moves.
  assert(rig.start() == want[0]);
  for (int bar = 1; bar <= 32; ++bar) {
    assert(rig.nextBar() == want[bar % 4]);
    assert(engine.songPlayheadPosition() == bar % 4);
    assert(engine.currentPageIndex() == 0 && Pages::activePageIndex() == 0);
    assert(live.synthABanks[0].patterns[0].steps[0].note == 40);
    assert(engine.current303BankIndex(0) == 0 && engine.current303BankIndex(1) == 0);
  }
  std::puts("mixed-page rows: 32 bars on time, open page untouched");

  // SONG knows what closed pages hold without opening them.
  using Cell = MiniAcid::SongCellMaterialKind;
  assert(engine.songCellMaterialKind(1, at(3), 1) == Cell::Unknown);
  int reads = 0;
  while (SongPages::refreshDirectory(engine)) ++reads;
  assert(reads == 3);
  assert(engine.songCellMaterialKind(1, at(3), 1) == Cell::Melody);
  assert(engine.songCellMaterialKind(0, at(3), 1) == Cell::Pattern);
  assert(engine.songCellMaterialKind(1, at(1), 0) == Cell::Pattern);
  assert(!engine.songPageMissing(at(3)));
  assert(engine.playheadStep(0) == engine.currentStep() && engine.playheadStep(1) == -1);

  // The editor: steps stay editable, a Melody of a closed page is read-only.
  assert(engine.songPlayheadPosition() == 0);
  assert(engine.voicePlaysOtherPage(1) && !engine.voicePlaysOtherPage(0));
  assert(engine.display303LocalPatternIndex(1) == 0);
  assert(engine.display303PatternIndex(1) == at(1));
  assert(rig.nextBar() == want[1]);
  assert(engine.melodyOnOtherPage(1) && engine.display303LocalPatternIndex(1) == -1);
  engine.stop();
  assert(engine.acceptMaterialWorking(1) == MiniAcid::AcceptResult::UnsupportedCurrentState);

  // Reverse and loop choose the row; the guests follow.
  engine.setSongReverse(true);
  assert(rig.start(1) == want[1]);
  assert(rig.nextBar() == want[0]);
  assert(rig.nextBar() == want[3]);
  engine.setSongReverse(false);
  engine.setLoopRange(1, 2);
  engine.setLoopMode(true);
  assert(rig.start(1) == want[1]);
  for (int bar = 1; bar <= 6; ++bar) assert(rig.nextBar() == want[1 + bar % 2]);
  engine.setLoopMode(false);

  // Opening pages by hand while Song plays: no wrong or missing downbeat,
  // whatever page is open, and the note in progress is not cut.
  assert(rig.start() == want[0]);
  const int visit[] = {1, 3, 2, 0, 3, 1, 0, 2};
  for (int bar = 1; bar <= 32; ++bar) {
    const int page = visit[bar % 8];
    const auto before = rig.downbeat();
    assert(rig.open(page) == SongPages::OpenResult::Opened);
    assert(rig.downbeat() == before);
    assert(engine.currentPageIndex() == page && Pages::activePageIndex() == page);
    assert(live.synthABanks[0].patterns[0].steps[0].note == 40 + page);
    assert(rig.nextBar() == want[bar % 4]);
  }
  std::puts("manual page changes while playing: 32 bars on time");

  // An edit on the open page is heard, and survives closing that page.
  assert(rig.open(1) == SongPages::OpenResult::Opened);
  live.synthABanks[0].patterns[0].steps[0].note = 47;
  assert(engine.refreshPatternRuntimeEvents(0, 0, 0));
  assert(rig.start(1).a == 47);
  assert(rig.open(0) == SongPages::OpenResult::Opened);
  assert(rig.nextBar() == want[2]);
  for (int i = 0; i < 2; ++i) rig.nextBar();
  assert(rig.nextBar().a == 47);
  assert(rig.open(1) == SongPages::OpenResult::Opened);
  live.synthABanks[0].patterns[0].steps[0].note = 41;
  assert(engine.refreshPatternRuntimeEvents(0, 0, 0));
  assert(rig.open(0) == SongPages::OpenResult::Opened);

  // A closed page rewritten by someone else (import, copy) is read again.
  engine.stop();
  {
    auto scene = std::make_unique<Scene>(live);
    fill(2);
    live.synthABanks[0].patterns[0].steps[0].note = 55;
    assert(Pages::savePage(2, live));
    live = *scene;
    assert(Pages::savePage(0, live));
  }
  assert(rig.start(1) == want[1]);
  assert(rig.nextBar().a == 55);

  // Groove changes reach Patterns that are not on the open page.
  live.feel.swingPct = 70;
  live.feel.swingMask = 0xffff;
  rig.frame();
  assert(engine.songGuests_.synth[0][engine.songGuests_.liveIndex(0)].swing == 70);
  live.feel.swingPct = 50;
  rig.frame();

  // A late load repeats the bar instead of playing something else.
  assert(rig.start(3) == want[3]);
  engine.songGuests_.clear();
  assert(rig.nextBar(false) == want[3]);
  assert(engine.songPlayheadPosition() == 3);
  rig.frame();
  assert(rig.nextBar() == want[0]);

  // Song never stalls on a page nobody has used, and does not create it.
  row(1, at(5), at(5), at(5));
  assert(rig.start(0) == want[0]);
  assert((rig.nextBar() == Sound{0, 0, 0}));
  assert(engine.songPlayheadPosition() == 1);
  assert(!Pages::pageExists(5));
  while (SongPages::refreshDirectory(engine)) {}
  assert(engine.songCellMaterialKind(0, at(5), 1) == Cell::Missing);
  assert(engine.songPageMissing(at(5)));
  assert(rig.nextBar().kick == 81);

  // Nor when the card is gone: silence for that track, then recovery.
  row(1, at(1), -1, at(0));
  engine.stop();
  engine.songGuests_.clear();
  assert(rig.start(0) == want[0]);
  std::filesystem::rename(root / "grooveputer", root / "offline");
  engine.songGuests_.clear();
  assert(SongPages::service(engine, [](auto&& fn) { fn(); }) == GuestResult::ReadFailed);
  rig.frame();
  assert((rig.nextBar() == Sound{0, 0, 80}));
  std::filesystem::rename(root / "offline", root / "grooveputer");
  rig.frame(true);
  assert(engine.songGuests_.sounding(0, at(1)));
  assert(!engine.songGuests_.half(0, engine.songGuests_.liveIndex(0)).failed);

  // A page that cannot be saved stays open with its edit.
  engine.stop();
  const int8_t edited = live.synthBBanks[0].patterns[0].steps[0].note = 33;
  std::filesystem::rename(root / "grooveputer", root / "offline");
  { FILE* f = std::fopen((root / "grooveputer").c_str(), "w"); assert(f); std::fclose(f); }
  assert(rig.open(1) != SongPages::OpenResult::Opened);
  assert(engine.currentPageIndex() == 0);
  assert(live.synthBBanks[0].patterns[0].steps[0].note == edited);
  std::filesystem::remove(root / "grooveputer");
  std::filesystem::rename(root / "offline", root / "grooveputer");

  // An unsaved Working Melody holds its voice; Song goes on without it, and a
  // user NEXT with GO is never replaced by a guest.
  row(0, at(0), at(0), at(0));
  row(1, at(1), at(3), at(1));
  assert(engine.refreshPatternRuntimeEvents(1, 0, 0));
  assert(rig.start(0).b == 33);
  auto& user = engine.pendingMaterial_[1];
  user.queued = user.lifecycleBound = true;
  user.songRow = -1;
  *user.melody = melody;
  user.melody->events[0].note = 88;
  rig.nextBar();
  assert(engine.songPlayheadPosition() == 1);
  assert(engine.songVoiceState_[1] == State::Awaiting);
  assert(engine.userOwnsNext_(1) && user.melody->events[0].note == 88);
  user.queued = user.lifecycleBound = false;

  // Leaving Song returns each voice to the slot selected on the open page.
  rig.frame();
  engine.stop();
  engine.setSongMode(false);
  for (int voice = 0; voice < 2; ++voice) {
    assert(songPatternPage(engine.activeMaterial_[voice].slot) == engine.currentPageIndex());
    assert(!engine.workingMaterial_[voice].holdsMelody());
  }
  // Pattern mode: a Melody of the opened page sounds as its own.
  assert(rig.open(3) == SongPages::OpenResult::Opened);
  assert(engine.workingMaterial_[1].holdsMelody());
  assert(engine.workingMaterial_[1].melody().events[0].note == 77);
  assert(rig.open(0) == SongPages::OpenResult::Opened);
  assert(!engine.workingMaterial_[1].holdsMelody());

  std::printf("guest buffers: %zu bytes\n", sizeof(SongPageGuests));
  std::filesystem::remove_all(root);
  std::puts("song page boundary: ok");
}
