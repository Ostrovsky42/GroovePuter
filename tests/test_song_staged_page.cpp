#include "../platform_sdl/arduino_compat.h"
#include "../src/audio/pattern_paging.h"
#include <cassert>
#include <filesystem>

SerialMock Serial;
SDMock SD;
Scene& sceneTransactionScratch() {
    PatternPagingService::invalidateStagedPage();
    static Scene scratch{};
    return scratch;
}
int main() {
    char temporary[] = "/tmp/groove-staged-XXXXXX";
    assert(mkdtemp(temporary));
    const std::filesystem::path root(temporary);
    SD.setRoot(root);
    assert(PatternPagingService::setProjectName("staged"));
    assert(PatternPagingService::clearProjectPages());
    static Scene scene{};
    scene.synthABanks[0].patterns[0].steps[0].note = 42;
    assert(PatternPagingService::savePage(1, scene));
    assert(PatternPagingService::residentPageUnchanged(1, scene));
    scene.materialSlots[0][0].id.value = 99;
    assert(!PatternPagingService::residentPageUnchanged(1, scene));
    scene.materialSlots[0][0].id.value = 0;
    scene.synthABanks[0].patterns[0].steps[0].note = 43;
    assert(!PatternPagingService::residentPageUnchanged(1, scene));
    uint32_t ticket = 0;
    assert(PatternPagingService::preparePage(1, ticket));
    assert(PatternPagingService::activePageIndex() == 1);
    assert(scene.synthABanks[0].patterns[0].steps[0].note == 43);
    assert(PatternPagingService::stagedPage(ticket));
    sceneTransactionScratch();
    assert(!PatternPagingService::publishStagedPageRam(ticket, scene));
    assert(scene.synthABanks[0].patterns[0].steps[0].note == 43);
    assert(PatternPagingService::preparePage(1, ticket));
    assert(PatternPagingService::publishStagedPageRam(ticket, scene));
    assert(scene.synthABanks[0].patterns[0].steps[0].note == 42);
    assert(PatternPagingService::residentPageUnchanged(1, scene));
    assert(!PatternPagingService::publishStagedPageRam(ticket, scene));
    assert(!PatternPagingService::preparePage(2, ticket));
    assert(ticket == 0);
    assert(PatternPagingService::setProjectName("other"));
    assert(!PatternPagingService::residentPageUnchanged(1, scene));
    std::filesystem::remove_all(root);
}
