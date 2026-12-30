#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>

#include "src/audio/pattern_paging.h"
#include "src/dsp/song_pattern_materializer.h"
#include "src/dsp/phrase_generator.h"
#include "src/state/slot_content_token.h"
#include "src/ui/drum_lanes.h"

SerialMock Serial;
SDMock SD;

int main() {
    namespace fs = std::filesystem;
    using namespace GroovePuterUi;
    const auto previous = fs::current_path();
    const auto dir = fs::temp_directory_path() /
        ("gp-drum-storage-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(dir));
    fs::current_path(dir);
    SD.setRoot(dir);
    assert(PatternPagingService::setProjectName("ToneStorage"));
    SceneManager manager;
    manager.wipeToZero();
    Scene& scene = manager.currentScene();
    // An unassigned first song row is automatically linked on stream load.
    scene.songs[0].positions[0].patterns[2] = 0;
    auto& first = scene.drumBanks[0].patterns[0];
    auto& last = scene.drumBanks[1].patterns[7];
    // dx.11 supports two independent attacks at the same instant, with
    // different settings and independent mute flags. Never coalesce these.
    auto& mid = first.voices[4].steps[3];
    auto& rim = first.voices[6].steps[3];
    mid.hit = rim.hit = true;
    mid.velocity = 107;
    rim.velocity = 75;
    mid.timing = -4;
    rim.timing = 8;
    rim.fx = DRUM_FX_ROLL;
    rim.fxParam = 5;
    rim.probability = 65;
    manager.setDrumMute(4, true);
    manager.setDrumMute(6, false);
    const auto assertLegacy = [&] {
        assert(drumLayered(first, 3));
        assert(mid.velocity == 107 && mid.timing == -4);
        assert(rim.velocity == 75 && rim.timing == 8);
        assert(rim.fx == DRUM_FX_ROLL && rim.fxParam == 5 && rim.probability == 65);
        assert(manager.getDrumMute(4) && !manager.getDrumMute(6));
    };
    const auto old = manager.dumpCurrentScene();
    assert(old.find("\"cym\"") == std::string::npos);
    assert(old.find("\"rimPref\"") == std::string::npos);
    const auto token = [&] { return GroovePuterMaterial::drumContentToken(first); };
    const auto defaultToken = token();
    first.voices[0].steps[0].unused = SongPatternMaterializer::kSongGeneratedOwnershipBit;
    assert(token() == defaultToken);
    first.voices[4].steps[0].setPrefersRim(true);
    const auto rimToken = token();
    assert(rimToken != defaultToken && drumCellVoice(first, kPerc1Lane, 0) == 6);
    first.voices[5].steps[0].setCymbal(true);
    assert(token() != rimToken);
    first.voices[5].steps[0].hit = true;
    last.setRimChoiceMask(0xaaaa);
    last.setCymbalMask(0x8001);
    assert(!SongPatternMaterializer::drumPatternSetIsStrictlyEmpty(last));
    assert(!PhraseGenerator::drumPatternSetIsEmpty(last));
    const auto saved = manager.dumpCurrentScene();
    auto verify = [&] {
        assertLegacy();
        assert(first.cymbalMask() == 1 && first.rimChoiceMask() == 1);
        assert(last.cymbalMask() == 0x8001 && last.rimChoiceMask() == 0xaaaa);
        assert(last.voices[5].steps[15].isCymbal());
        assert(!last.voices[5].steps[14].isCymbal());
    };
    for (bool stream : {true, false}) {
        const auto read = [&](const std::string& json) {
            return stream ? manager.loadScene(json) : manager.loadSceneJson(json.c_str());
        };
        assert(read(old));
        assertLegacy();
        assert(!first.cymbalMask() && !first.rimChoiceMask());
        assert(!last.cymbalMask() && !last.rimChoiceMask());
        assert(read(saved));
        verify();
        // JSON object keys may be reordered by an SD project editor.
        auto reordered = saved;
        const std::string masks = R"(,"rimPref":1,"cym":1)";
        const auto offset = reordered.find(masks);
        assert(offset != std::string::npos);
        const auto voices = reordered.rfind(R"({"v":[)", offset);
        assert(voices != std::string::npos);
        reordered.erase(offset, masks.size());
        reordered.insert(voices + 1, masks.substr(1) + ",");
        assert(read(reordered));
        verify();
        for (const char *bad : {"-1", "65536", "2.5", "true", "null", "\"1\"", "[]", "{}"}) {
            for (const std::string field : {R"("cym":)", R"("rimPref":)"}) {
                auto corrupt = saved;
                const auto at = corrupt.find(field + "1");
                assert(at != std::string::npos);
                corrupt.replace(at + field.size(), 1, bad);
                assert(!read(corrupt));
                verify();
            }
        }
    }
    assert(PatternPagingService::savePage(3, scene));
    last = {};
    first = {};
    assert(PatternPagingService::loadPage(3, scene));
    verify();
    for (auto& bank : scene.drumBanks) {
        for (auto& pattern : bank.patterns) {
            pattern.setRimChoiceMask(65535);
            pattern.setCymbalMask(65535);
        }
    }
    const auto dense = manager.dumpCurrentScene();
    assert(manager.loadScene(dense));
    assert(manager.dumpCurrentScene() == dense);
    manager.wipeToZero();
    assert(!first.cymbalMask() && !first.rimChoiceMask());
    fs::current_path(previous);
    fs::remove_all(dir);
    std::puts("Seven lanes: legacy overlap, tone masks, JSON, pages and edits PASS");
}
