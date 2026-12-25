// Not #pragma once: the firmware build sees this file under two paths.
#ifndef GROOVEPUTER_SRC_AUDIO_SONG_PAGE_MANAGER_H
#define GROOVEPUTER_SRC_AUDIO_SONG_PAGE_MANAGER_H

#include "song_pages.h"
#include "../dsp/song_pattern_materializer.h"
#include "../platform/gp_breadcrumb.h"

// What PAGES shows and does: the contents of all 16 pages, copying a page to an
// empty one and emptying a page. UI thread only; nothing here holds the audio
// guard while it uses the card.
namespace SongPages {

struct PageContent {
  uint16_t fill[3]{};    // Synth A, Synth B, Drums: a bit per Pattern
  uint16_t melody[2]{};  // of them, slots that hold a Melody
  bool any() const { return fill[0] | fill[1] | fill[2]; }
  int patterns() const {
    return __builtin_popcount(fill[0]) + __builtin_popcount(fill[1]) +
           __builtin_popcount(fill[2]) - melodies();
  }
  int melodies() const {
    return __builtin_popcount(melody[0]) + __builtin_popcount(melody[1]);
  }
};

struct PageCatalog {
  PageContent content[kMaxPages]{};
  uint32_t epoch[kMaxPages]{};
  uint16_t known = 0, unreadable = 0, stored = 0;  // a bit per page
};

inline PageContent contentOf(const Scene& scene) {
  using namespace SongPatternMaterializer;
  PageContent out;
  for (int track = 0; track < 3; ++track) {
    for (int slot = 0; slot < kPatternsPerPage; ++slot) {
      const uint16_t bit = static_cast<uint16_t>(1u << slot);
      const bool melody = track < 2 && scene.materialSlots[track][slot].kind ==
                                           GroovePuterMaterial::MaterialKind::Melody;
      if (melody) out.melody[track] |= bit;
      if (melody || !slotContentIsEmpty(scene, editableTrackForIndex(track), slot))
        out.fill[track] |= bit;
    }
  }
  return out;
}

// Reads one closed page at most, `first` before the others. True if it did.
inline bool refreshCatalog(MiniAcid& engine, PageCatalog& catalog, int first) {
  const int open = engine.currentPageIndex();
  if (open >= 0 && open < kMaxPages) {
    catalog.content[open] = contentOf(engine.sceneManager().currentScene());
    catalog.unreadable &= static_cast<uint16_t>(~(1u << open));
    catalog.stored |= static_cast<uint16_t>(1u << open);
    catalog.known &= static_cast<uint16_t>(~(1u << open));  // read it once closed
  }
  for (int i = -1; i < kMaxPages; ++i) {
    const int page = i < 0 ? first : i;
    if (page < 0 || page >= kMaxPages || page == open) continue;
    const uint16_t bit = static_cast<uint16_t>(1u << page);
    const uint32_t epoch = PatternPagingService::storageEpoch(page);
    if ((catalog.known & bit) && catalog.epoch[page] == epoch) continue;
    catalog.content[page] = {};
    catalog.unreadable &= static_cast<uint16_t>(~bit);
    catalog.stored &= static_cast<uint16_t>(~bit);
    if (PatternPagingService::pageExists(page)) {
      catalog.stored |= bit;
      uint32_t ticket = 0;
      const Scene* staged = PatternPagingService::preparePage(page, ticket)
                                ? PatternPagingService::stagedPage(ticket) : nullptr;
      if (staged) catalog.content[page] = contentOf(*staged);
      else catalog.unreadable |= bit;
      PatternPagingService::invalidateStagedPage();
    }
    catalog.epoch[page] = epoch;
    catalog.known |= bit;
    return true;
  }
  return false;
}

// Rows of either Song and phrases that name a Pattern of this page.
struct PageUse {
  uint16_t slots[3]{};
  int rows = 0;
  int firstRows[4]{};  // 0-based, of the Song being edited first
  bool phrase = false;
  bool any() const { return rows > 0; }
};

inline PageUse pageUse(const Scene& scene, int page, int activeSong) {
  PageUse use;
  for (int n = 0; n < 2; ++n) {
    const Song& song = scene.songs[n ? 1 - activeSong : activeSong];
    for (int row = 0; row < song.length && row < Song::kMaxPositions; ++row) {
      bool here = false;
      for (int track = 0; track < 3; ++track) {
        const int pattern = song.positions[row].patterns[track];
        if (pattern < 0 || pattern >= kMaxGlobalPatterns || songPatternPage(pattern) != page)
          continue;
        use.slots[track] |= static_cast<uint16_t>(1u << (pattern % kPatternsPerPage));
        here = true;
      }
      if (!here) continue;
      if (use.rows < 4) use.firstRows[use.rows] = row;
      ++use.rows;
    }
  }
  for (const auto& slot : scene.phraseBank.slots) {
    if (!SongPatternMaterializer::phraseSlotHasPatternReferences(slot)) continue;
    for (const auto& bar : slot.patternRefs)
      for (const int pattern : bar)
        if (pattern >= 0 && pattern < kMaxGlobalPatterns && songPatternPage(pattern) == page)
          use.phrase = true;
  }
  return use;
}

// A Song may only name a page that is on the card: loading a project refuses
// anything else. Call before putting an address of `page` in a Song.
inline bool ensureStored(const MiniAcid& engine, int page) {
  return page == engine.currentPageIndex() || PatternPagingService::pageExists(page) ||
         PatternPagingService::createEmptyPage(page);
}

// nullptr when done, otherwise what to tell the user.
template <class Guard>
const char* copyPage(MiniAcid& engine, const Guard& guard, int from, int to) {
  using GroovePuterMaterial::MaterialKind;
  if (from == to || from < 0 || to < 0 || from >= kMaxPages || to >= kMaxPages)
    return "PICK ANOTHER PAGE";
  const int open = engine.currentPageIndex();
  if (to == open || PatternPagingService::rollbackPending()) return "SAVE PROJECT FIRST";
  if (!PatternPagingService::projectStored()) return "SAVE PROJECT FIRST";
  if (from == open) {
    for (int voice = 0; voice < 2; ++voice)
      if (engine.hasUnsavedWorkingMelody(voice) || engine.hasModifiedWorking303Pattern(voice))
        return "SAVE SYNTH EDITS FIRST";
  }

  // The target is checked on the card, not against what the screen remembers.
  uint32_t ticket = 0;
  if (PatternPagingService::pageExists(to)) {
    const Scene* there = PatternPagingService::preparePage(to, ticket)
                             ? PatternPagingService::stagedPage(ticket) : nullptr;
    const bool blank = there && !contentOf(*there).any();
    PatternPagingService::invalidateStagedPage();
    if (!there) return "PAGE UNREADABLE";
    if (!blank) return "PAGE NOT EMPTY";
  }
  // May probe slot files through the scratch: before the page is put there.
  const uint32_t generation = PatternPagingService::activeStorageGeneration(to);

  Scene& scratch = sceneTransactionScratch();
  if (from == open) {
    const Scene& live = engine.sceneManager().currentScene();
    guard([&]() {
      std::memcpy(scratch.synthABanks, live.synthABanks, sizeof(live.synthABanks));
      std::memcpy(scratch.synthBBanks, live.synthBBanks, sizeof(live.synthBBanks));
      std::memcpy(scratch.drumBanks, live.drumBanks, sizeof(live.drumBanks));
      std::memcpy(scratch.materialSlots, live.materialSlots, sizeof(live.materialSlots));
    });
  } else {
    const bool read = PatternPagingService::preparePage(from, ticket) &&
                      PatternPagingService::stagedPage(ticket) == &scratch;
    PatternPagingService::invalidateStagedPage();
    if (!read) return "PAGE UNREADABLE";
  }

  // The copies are Patterns of their own: new identities, own Melody files.
  auto& files = MelodyPromotion::defaultFileSystem();
  const std::string& project = PatternPagingService::currentProjectName();
  std::unique_ptr<MelodyPromotion::Buffer> notes;
  int needed = 0;
  for (const auto& voice : scratch.materialSlots)
    for (const auto& slot : voice)
      if (slot.id.valid() || slot.kind == MaterialKind::Melody) ++needed;
  GroovePuterMaterial::MaterialIdReservation ids{};
  int next = 0, reserved = 0;
  for (int voice = 0; voice < 2; ++voice) {
    for (int slot = 0; slot < kPatternsPerPage; ++slot) {
      auto& material = scratch.materialSlots[voice][slot];
      const bool melody = material.kind == MaterialKind::Melody;
      if (!material.id.valid() && !melody) continue;
      if (next == reserved) {
        reserved = needed < 8 ? needed : 8;
        ids = PatternPagingService::reserveMaterialIds(static_cast<uint8_t>(reserved));
        if (!ids.valid()) return "SLOT ID WRITE FAILED";
        next = 0;
      }
      --needed;
      material.id = ids.idAt(static_cast<uint8_t>(next++));
      if (!melody) continue;
      GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::CopyBlock);
      if (!notes) notes.reset(new (std::nothrow) MelodyPromotion::Buffer{});
      if (!notes) return "NO MEMORY";
      const auto at = [&](int page) {
        return GroovePuterMaterial::MaterialAddress{
            static_cast<uint8_t>(voice), static_cast<uint8_t>(page * kPatternsPerPage + slot)};
      };
      uint32_t written = 0;
      if (!MelodyPromotion::loadMaterial(files, project, at(from), *notes))
        return "MELODY READ FAILED";
      if (MelodyPromotion::commitMelodyCandidate(files, project, at(to), *notes, written) !=
          MelodyPromotion::Error::None) return "MELODY COPY FAILED";
    }
  }
  constexpr uint8_t kKeep =
      static_cast<uint8_t>(~SongPatternMaterializer::kSongGeneratedOwnershipBit);
  for (int slot = 0; slot < kPatternsPerPage; ++slot) {
    const int bank = slot / 8, index = slot % 8;
    scratch.synthABanks[bank].patterns[index].steps[0].unused &= kKeep;
    scratch.synthBBanks[bank].patterns[index].steps[0].unused &= kKeep;
    scratch.drumBanks[bank].patterns[index].voices[0].steps[0].unused &= kKeep;
  }
  // The page goes last: until it is written the target is still an empty page.
  return PatternPagingService::saveClosedPage(to, scratch, generation) ? nullptr
                                                                       : "PAGE SAVE FAILED";
}

// The page stays on the card as an empty one, so Song rows that name it are
// silent and the project still loads.
inline const char* clearPage(MiniAcid& engine, int page) {
  if (page < 0 || page >= kMaxPages) return "PICK ANOTHER PAGE";
  if (page == engine.currentPageIndex()) return "THIS PAGE IS OPEN";
  if (PatternPagingService::rollbackPending() || !PatternPagingService::projectStored())
    return "SAVE PROJECT FIRST";
  const uint32_t generation = PatternPagingService::activeStorageGeneration(page);
  Scene& blank = sceneTransactionScratch();
  PatternPagingService::initializeEmptyPage(blank);
  if (!PatternPagingService::saveClosedPage(page, blank, generation)) return "PAGE SAVE FAILED";
  // Nothing points at the old Melody files any more.
  auto& files = MelodyPromotion::defaultFileSystem();
  const std::string& project = PatternPagingService::currentProjectName();
  for (int voice = 0; voice < 2; ++voice) {
    for (int slot = 0; slot < kPatternsPerPage; ++slot) {
      GP_PROGRESS(FileOp, GroovePuterCrash::FileOpSite::ClearMelody);
      const GroovePuterMaterial::MaterialAddress at{
          static_cast<uint8_t>(voice), static_cast<uint8_t>(page * kPatternsPerPage + slot)};
      for (const auto& path :
           {MelodyPromotion::slotPath(project, at, GroovePuterMaterial::PublicationSlot::SlotA),
            MelodyPromotion::slotPath(project, at, GroovePuterMaterial::PublicationSlot::SlotB),
            MelodyPromotion::finalPath(project, at)})
        if (files.exists(path.c_str())) files.remove(path.c_str());
    }
  }
  return nullptr;
}

}  // namespace SongPages

#endif  // GROOVEPUTER_SRC_AUDIO_SONG_PAGE_MANAGER_H
