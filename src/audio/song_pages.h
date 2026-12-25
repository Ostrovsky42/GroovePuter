// Not #pragma once: the firmware build sees this file under two paths.
#ifndef GROOVEPUTER_SRC_AUDIO_SONG_PAGES_H
#define GROOVEPUTER_SRC_AUDIO_SONG_PAGES_H

#include "pattern_paging.h"
#include "../dsp/miniacid_engine.h"
#include "../state/melody_promotion.h"
#include "../phrase/runtime_phrase_edit.h"
#include <cstring>
#include <memory>
#include <new>

// Storage side of pages: what Song needs from closed pages, and opening another
// page for editing. UI thread only. SD and NVS are used without the audio
// guard; the guard covers RAM copies, so neither can stop the sound.
namespace SongPages {

enum class GuestResult { Idle, Loaded, ReadFailed };

struct GuestPlan {
  int slot[SongPageGuests::kTracks]{-1, -1, -1};
  bool current[SongPageGuests::kTracks]{};
  bool any = false;
};

inline bool guestFresh(const SongGuestSlot& half, int slot, bool retryFailed) {
  return half.slot.load(std::memory_order_acquire) == slot &&
         half.epoch == PatternPagingService::storageEpoch(songPatternPage(slot)) &&
         !(half.failed && retryFailed);
}

// The current row first: it is audible now. Then the next one.
inline GuestPlan planGuests(MiniAcid& engine, bool retryFailed) {
  GuestPlan plan;
  const SongPageGuests& guests = engine.songGuests();
  for (int track = 0; track < SongPageGuests::kTracks; ++track) {
    const int now = engine.songGuestWanted(track, false);
    const SongGuestSlot& live = guests.half(track, guests.liveIndex(track));
    const SongGuestSlot& idle = guests.half(track, guests.idleIndex(track));
    if (now >= 0 && !guestFresh(live, now, retryFailed)) {
      plan.slot[track] = now;
      plan.current[track] = plan.any = true;
      continue;
    }
    if (!engine.isPlaying()) continue;
    const int next = engine.songGuestWanted(track, true);
    if (next < 0 || next == now || guestFresh(live, next, retryFailed) ||
        guestFresh(idle, next, retryFailed)) continue;
    plan.slot[track] = next;
    plan.any = true;
  }
  return plan;
}

// One call reads at most one page, so a frame never waits for more than that.
template <class Guard>
GuestResult service(MiniAcid& engine, const Guard& guard, bool retryFailed = false) {
  SongPageGuests& guests = engine.songGuests();
  // Groove changes re-project the bytes already in RAM.
  for (int voice = 0; voice < 2; ++voice) {
    for (auto& guest : guests.synth[voice]) {
      if (guest.slot.load(std::memory_order_acquire) >= 0 &&
          !engine.songGuestProjectionCurrent(guest, voice)) {
        guard([&]() { (void)engine.projectSongGuest(voice, guest); });
      }
    }
  }
  const GuestPlan plan = planGuests(engine, retryFailed);
  if (!plan.any) return GuestResult::Idle;
  int first = -1;
  for (int track = 0; track < SongPageGuests::kTracks; ++track) {
    if (plan.slot[track] >= 0 && (first < 0 || (plan.current[track] && !plan.current[first])))
      first = track;
  }
  const int page = songPatternPage(plan.slot[first]);
  int half[SongPageGuests::kTracks]{-1, -1, -1};
  // Withdraw the idle halves first: the DSP may flip to one at any boundary.
  guard([&]() {
    for (int track = 0; track < SongPageGuests::kTracks; ++track) {
      if (plan.slot[track] < 0 || songPatternPage(plan.slot[track]) != page) continue;
      half[track] = guests.idleIndex(track);
      guests.half(track, half[track]).slot.store(-1, std::memory_order_release);
    }
  });
  PatternPagingService::PatternPick picks[SongPageGuests::kTracks];
  int count = 0;
  for (int track = 0; track < SongPageGuests::kTracks; ++track) {
    if (half[track] < 0) continue;
    auto& pick = picks[count++];
    pick.track = static_cast<uint8_t>(track);
    pick.slot = static_cast<uint8_t>(plan.slot[track] % kPatternsPerPage);
    pick.target = track < 2 ? static_cast<void*>(&guests.synth[track][half[track]].pattern)
                            : static_cast<void*>(&guests.drums[half[track]].set);
  }
  const uint32_t epoch = PatternPagingService::storageEpoch(page);
  PatternPagingService::PageMaterialDescriptors materials{};
  // A cell may name a page nobody has used yet. That is an empty Pattern.
  const bool exists = PatternPagingService::pageExists(page);
  const bool failed = !exists && !PatternPagingService::projectStored();
  const bool read = exists &&
      PatternPagingService::readPagePatterns(page, picks, count, materials);
  if (!read) materials = {};
  for (int track = 0; track < SongPageGuests::kTracks; ++track) {
    if (half[track] < 0) continue;
    const int local = plan.slot[track] % kPatternsPerPage;
    if (track < 2) {
      SongSynthGuest& guest = guests.synth[track][half[track]];
      if (!read) guest.pattern = SynthPattern{};
      guest.material = materials[track * Scene::kMaterialSlotsPerVoice + local];
      if (!engine.projectSongGuest(track, guest)) guest.events = {};
    } else if (!read) {
      guests.drums[half[track]].set = DrumPatternSet{};
    }
    guests.half(track, half[track]).epoch = epoch;
    guests.half(track, half[track]).failed = failed || (exists && !read);
  }
  guard([&]() {
    for (int track = 0; track < SongPageGuests::kTracks; ++track) {
      if (half[track] < 0) continue;
      guests.half(track, half[track]).slot.store(
          static_cast<int16_t>(plan.slot[track]), std::memory_order_release);
      if (!plan.current[track]) continue;
      // Same address, newer bytes: the stale half must not win the lookup.
      auto& old = guests.half(track, half[track] ^ 1);
      if (old.slot.load(std::memory_order_acquire) == plan.slot[track])
        old.slot.store(-1, std::memory_order_release);
      engine.activateSongGuest(track, plan.slot[track]);
    }
  });
  return failed || (exists && !read) ? GuestResult::ReadFailed : GuestResult::Loaded;
}

// Learn what one page named by a Song holds. Returns true if it read storage:
// call it when nothing more urgent needs the card.
inline bool refreshDirectory(MiniAcid& engine) {
  SongPageDirectory& directory = engine.songPageDirectory();
  const Scene& scene = engine.sceneManager().currentScene();
  uint16_t used = 0;
  for (const Song& song : scene.songs) {
    for (int row = 0; row < song.length && row < Song::kMaxPositions; ++row) {
      for (int track = 0; track < 3; ++track) {
        const int pattern = song.positions[row].patterns[track];
        if (pattern >= 0 && pattern < kMaxGlobalPatterns)
          used |= static_cast<uint16_t>(1u << songPatternPage(pattern));
      }
    }
  }
  for (int page = 0; page < kMaxPages; ++page) {
    const uint16_t bit = static_cast<uint16_t>(1u << page);
    const uint32_t epoch = PatternPagingService::storageEpoch(page);
    if (!(used & bit) || page == engine.currentPageIndex() ||
        ((directory.known & bit) && directory.epoch[page] == epoch)) continue;
    PatternPagingService::PageMaterialDescriptors materials{};
    const bool stored = PatternPagingService::pageExists(page);
    if (stored) (void)PatternPagingService::readPageMaterialDescriptors(page, materials);
    for (int voice = 0; voice < 2; ++voice) {
      uint16_t melody = 0;
      for (int slot = 0; slot < kPatternsPerPage; ++slot) {
        if (materials[voice * Scene::kMaterialSlotsPerVoice + slot].kind ==
            GroovePuterMaterial::MaterialKind::Melody)
          melody |= static_cast<uint16_t>(1u << slot);
      }
      directory.melody[voice][page] = melody;
    }
    directory.epoch[page] = epoch;
    directory.known |= bit;
    if (stored) directory.stored |= bit;
    else directory.stored &= static_cast<uint16_t>(~bit);
    return true;
  }
  return false;
}

enum class OpenResult { Opened, Created, SaveFailed, ReadFailed, CreateFailed, Busy };

// Some live edits (including BAR_START recipe regeneration) bypass the UI
// revision counter. memcpy: packed drum and synth banks can be unaligned.
inline uint32_t bankStamp(const Scene& scene) {
  uint32_t stamp = 2166136261u;
  auto add = [&](const auto& bank) {
    const auto* p = reinterpret_cast<const unsigned char*>(&bank);
    size_t n = sizeof(bank);
    while (n >= 4) {
      uint32_t word;
      std::memcpy(&word, p, 4);
      stamp = (stamp ^ word) * 16777619u;
      p += 4;
      n -= 4;
    }
    while (n--) stamp = (stamp ^ *p++) * 16777619u;
  };
  add(scene.synthABanks);
  add(scene.synthBBanks);
  add(scene.drumBanks);
  add(scene.materialSlots);
  return stamp;
}

// Save the open page if it changed, then put another one in its place. The
// outgoing page stays live and audible until the final RAM exchange.
template <class Guard>
OpenResult open(MiniAcid& engine, int target, const Guard& guard) {
  const int from = engine.currentPageIndex();
  Scene& live = engine.sceneManager().currentScene();
  std::unique_ptr<PhraseRuntime::RuntimePatternEventBank> events(
      new (std::nothrow) PhraseRuntime::RuntimePatternEventBank());
  if (!events) return OpenResult::Busy;
  const bool created = !PatternPagingService::pageExists(target);
  if (created && !PatternPagingService::createEmptyPage(target)) return OpenResult::CreateFailed;

  for (int attempt = 0; attempt < 3; ++attempt) {
    // Missing NVS and a surviving A/B slot need a recovery probe that uses the
    // scratch. Finish it before taking the snapshot there.
    const uint32_t generation = PatternPagingService::activeStorageGeneration(from);
    Scene& snapshot = sceneTransactionScratch();
    guard([&]() {
      std::memcpy(snapshot.synthABanks, live.synthABanks, sizeof(live.synthABanks));
      std::memcpy(snapshot.synthBBanks, live.synthBBanks, sizeof(live.synthBBanks));
      std::memcpy(snapshot.drumBanks, live.drumBanks, sizeof(live.drumBanks));
      std::memcpy(snapshot.materialSlots, live.materialSlots, sizeof(live.materialSlots));
    });
    const uint32_t stamp = bankStamp(snapshot);
    if (!PatternPagingService::residentPageUnchanged(from, snapshot) &&
        !PatternPagingService::savePageSnapshot(from, snapshot, generation))
      return OpenResult::SaveFailed;
    uint32_t ticket = 0;
    if (!PatternPagingService::preparePage(target, ticket)) return OpenResult::ReadFailed;
    const Scene* staged = PatternPagingService::stagedPage(ticket);
    if (!staged || !engine.preparePatternRuntimeEventBank(*events, target, *staged))
      return OpenResult::ReadFailed;

    // Pattern mode plays the selected slot of the new page. A Melody that
    // cannot be read stays silent rather than keeping the old page's tune.
    std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer[]> melodies;
    uint8_t loaded = 0;
    for (int voice = 0; voice < 2 && !engine.songModeEnabled(); ++voice) {
      const int local = engine.current303BankIndex(voice) * Bank<SynthPattern>::kPatterns +
                        engine.sceneManager().getCurrentSynthPatternIndex(voice);
      if (local < 0 || local >= kPatternsPerPage ||
          staged->materialSlots[voice][local].kind !=
              GroovePuterMaterial::MaterialKind::Melody) continue;
      if (!melodies)
        melodies.reset(new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer[2]);
      if (!melodies) return OpenResult::Busy;
      const GroovePuterMaterial::MaterialAddress address{
          static_cast<uint8_t>(voice),
          static_cast<uint8_t>(target * kPatternsPerPage + local)};
      if (MelodyPromotion::loadMaterial(MelodyPromotion::defaultFileSystem(),
                                        PatternPagingService::currentProjectName(), address,
                                        melodies[voice]) &&
          RuntimePhraseEdit::validate(melodies[voice]))
        loaded |= static_cast<uint8_t>(1u << voice);
    }

    bool done = false;
    guard([&]() {
      if (bankStamp(live) != stamp) return;  // edited meanwhile: save that too
      engine.captureSongGuests(target);
      if (!PatternPagingService::publishStagedPageRam(ticket, live)) return;
      engine.publishPatternRuntimeEventBank(*events);
      engine.setCurrentPage(static_cast<int8_t>(target));
      engine.adoptOpenedPage(melodies.get(), loaded);
      done = true;
    });
    if (done) return created ? OpenResult::Created : OpenResult::Opened;
  }
  return OpenResult::Busy;
}
}  // namespace SongPages

#endif  // GROOVEPUTER_SRC_AUDIO_SONG_PAGES_H
