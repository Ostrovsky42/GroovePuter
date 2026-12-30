#pragma once

#include "pattern_paging.h"
#include "src/dsp/song_pattern_materializer.h"

// Global pattern addressing for import. Only the live page is read from RAM.
// A nonresident page is validated in the existing transaction scratch once,
// without selecting, creating or saving it. Call on the control side with the
// audio reader excluded, as for other users of the page scratch.
namespace PatternPlacement {

inline bool available(const Scene& live, const Scene* page, int global, uint8_t tracks) {
    using namespace SongPatternMaterializer;
    const int local = global % kPatternsPerPage;
    for (int voice = 0; voice < kEditableTrackCount; ++voice) {
        const SongTrack track = editableTrackForIndex(voice);
        if (!(tracks & maskForTrack(track))) continue;
        if (globalPatternIsReferenced(live, track, global)) return false;
        if (!page) continue;  // No persisted page yet.
        if (!slotContentIsEmpty(*page, track, local) ||
            slotIsSongGenerated(*page, track, local)) return false;
        if (voice < Scene::kMaterialVoices && !page->materialSlots[voice][local].isFree()) {
            return false;
        }
    }
    return true;
}

// false means the range could not be validated. A readable but occupied
// range returns true with first == -1. Always visit the full fixed range
// before an intentional overwrite, including pages after the first clash.
inline bool inspect(const SceneManager& manager, int start, int length,
                    uint8_t tracks, bool search, int& first) {
    first = -1;
    if (start < 0 || start >= kMaxPatterns || length < 1 ||
        length > kMaxPatterns - start || !tracks) return false;
    const Scene& live = manager.currentScene();
    const int end = search ? kMaxPatterns : start + length;
    int run = 0;
    for (int slot = start; slot < end; ) {
        const int index = songPatternPage(slot);
        const Scene* page = nullptr;
        uint32_t ticket = 0;
        if (index == manager.currentPageIndex()) {
            page = &live;
        } else if (PatternPagingService::pageExists(index)) {
            if (!PatternPagingService::preparePage(index, ticket)) return false;
            page = PatternPagingService::stagedPage(ticket);
            if (!page) return false;
        }
        const int nextPage = (index + 1) * kPatternsPerPage;
        for (; slot < end && slot < nextPage; ++slot) {
            run = available(live, page, slot, tracks) ? run + 1 : 0;
            if (run == length) {
                first = slot + 1 - length;
                break;
            }
        }
        if (ticket) PatternPagingService::invalidateStagedPage();
        if (first >= 0) break;
    }
    return true;
}

}  // namespace PatternPlacement
