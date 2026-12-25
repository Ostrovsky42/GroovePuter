#pragma once

#include "pattern_paging.h"
#include "../dsp/miniacid_engine.h"
#include "../state/scene_revision.h"
#include "../state/melody_promotion.h"
#include "../phrase/runtime_phrase_edit.h"
#include <atomic>
#include <cstring>

// Song uses the existing scene transaction scratch, never a second Scene.
// The UI is the sole producer. The DSP can consume one published ticket and
// must never wait for a reader, a storage operation or a control task.
namespace SongPageTransition {
enum class Result { Idle, Ready, SaveFailed, ReadFailed, Invalid };
struct Candidate {
  MiniAcid* owner = nullptr;
  int from = -1;
  int target = -1;
  uint32_t ticket = 0;
  uint32_t revision = 0;
  uint32_t stamp = 0;
  float gate = 0;
  int swing = 0;
  unsigned mask = 0;
  PhraseRuntime::RuntimePatternEventBank events{};
  struct MelodyFile {
    int slot = -1;
    PhraseRuntime::RuntimeSynthEventBuffer data{};
  } melodies[NUM_303_VOICES];
};
inline Candidate next;
inline std::atomic<uint32_t> busy{0};
inline std::atomic<bool> imminent{false};

// A renderer may inspect the resident patterns. If a boundary already owns
// them, skip this frame. Conversely, a late frame can never block the DSP.
class Lease {
 public:
  Lease() {
    uint32_t idle = 0;
    held_ = busy.compare_exchange_strong(idle, 1, std::memory_order_acquire);
  }
  ~Lease() { release(); }
  void release() {
    if (held_) busy.store(0, std::memory_order_release);
    held_ = false;
  }
  Lease(const Lease&) = delete;
  Lease& operator=(const Lease&) = delete;
  explicit operator bool() const { return held_; }
 private:
  bool held_;
};

// Some live edits (including BAR_START recipe regeneration) bypass the UI
// revision counter. Check fixed-size RAM words once per actual page crossing.
// memcpy is intentional: packed drum and synth banks can be unaligned.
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

inline void cancel() {
  next.ticket = 0;
  imminent.store(false, std::memory_order_release);
}

inline bool matches(MiniAcid& engine, int target) {
  if (next.owner != &engine || next.target != target ||
      next.from != engine.currentPageIndex() ||
      next.from != PatternPagingService::activePageIndex() || engine.isPageLoading() ||
      !PatternPagingService::stagedPageCurrent(next.ticket) ||
      next.revision != GroovePuterState::sceneRevisionSnapshot().currentRevision)
    return false;
  const Scene* staged = PatternPagingService::stagedPage(next.ticket);
  if (!staged) return false;
  for (int i = 0; i < NUM_303_VOICES; ++i) {
    if (next.melodies[i].slot != engine.nextSongMelodySlot(i, target, *staged))
      return false;
  }
  const auto& feel = engine.sceneManager().currentScene().feel;
  return next.swing == feel.swingPct && next.mask == unsigned(feel.swingMask) &&
         next.gate == engine.genreManager().getGrooveRecipe().gateLengthRatio;
}

// Called from advanceSongPlayhead before mutating row selection. Consume
// a prepared page, or leave both the playhead and the instruments alone.
inline bool tryCommit(MiniAcid& engine, int target) {
  Lease lease;
  if (!lease) return false;
  Scene& live = engine.sceneManager().currentScene();
  if (!matches(engine, target) || bankStamp(live) != next.stamp ||
      !PatternPagingService::publishStagedPageRam(next.ticket, live)) {
    cancel();
    return false;
  }
  engine.publishPatternRuntimeEventBank(next.events);
  engine.setCurrentPage(static_cast<int8_t>(target));
  for (int i = 0; i < NUM_303_VOICES; ++i) {
    const auto& file = next.melodies[i];
    if (file.slot >= 0) engine.queuePreparedSongMelody(i, file.slot, file.data);
  }
  cancel();
  return true;
}

// UI only, under a Lease. Only the RAM snapshot needs the audio guard.
// SD and NVS run on the control side while the current row keeps playing.
template<class Guard>
Result prepare(MiniAcid& engine, const Guard& guard) {
  const int target = engine.nextSongRequiredPage();
  if (target < 0 || engine.isPageLoading()) {
    cancel();
    return Result::Idle;
  }
  if (matches(engine, target)) return Result::Ready;
  cancel();
  next.owner = &engine;
  next.from = engine.currentPageIndex();
  next.target = target;
  next.revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  if (PatternPagingService::activePageIndex() != next.from) return Result::Invalid;
  // Missing NVS and a surviving A/B slot require a scratch-based recovery
  // probe. Finish it before taking the immutable outgoing snapshot.
  const uint32_t generation = PatternPagingService::activeStorageGeneration(next.from);
  Scene& snapshot = sceneTransactionScratch();
  const Scene& live = engine.sceneManager().currentScene();
  guard([&]() {
    std::memcpy(snapshot.synthABanks, live.synthABanks, sizeof(live.synthABanks));
    std::memcpy(snapshot.synthBBanks, live.synthBBanks, sizeof(live.synthBBanks));
    std::memcpy(snapshot.drumBanks, live.drumBanks, sizeof(live.drumBanks));
    std::memcpy(snapshot.materialSlots, live.materialSlots, sizeof(live.materialSlots));
    next.gate = engine.genreManager().getGrooveRecipe().gateLengthRatio;
    next.swing = live.feel.swingPct;
    next.mask = live.feel.swingMask;
  });
  next.stamp = bankStamp(snapshot);
  if (!PatternPagingService::residentPageUnchanged(next.from, snapshot) &&
      !PatternPagingService::savePageSnapshot(next.from, snapshot, generation))
    return Result::SaveFailed;
  uint32_t ticket = 0;
  if (!PatternPagingService::preparePage(target, ticket)) return Result::ReadFailed;
  const Scene* staged = PatternPagingService::stagedPage(ticket);
  if (!staged || !engine.preparePatternRuntimeEventBank(next.events, target, *staged))
    return Result::Invalid;
  for (int i = 0; i < NUM_303_VOICES; ++i) {
    auto& file = next.melodies[i];
    file.slot = engine.nextSongMelodySlot(i, target, *staged);
    if (file.slot < 0) continue;
    const GroovePuterMaterial::MaterialAddress address{
        static_cast<uint8_t>(i), static_cast<uint8_t>(file.slot)};
    if (!MelodyPromotion::loadMaterial(MelodyPromotion::defaultFileSystem(),
                                       PatternPagingService::currentProjectName(),
                                       address, file.data) ||
        !RuntimePhraseEdit::validate(file.data)) return Result::ReadFailed;
  }
  next.ticket = ticket;
  return Result::Ready;
}
}  // namespace SongPageTransition
