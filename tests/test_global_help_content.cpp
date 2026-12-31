#include <cassert>
#include <cstring>
#include <iostream>

#include "src/ui/global_help_content.h"

namespace {

bool sectionContains(int page, const char* needle) {
    const int pageLines = HelpContent::getPageLineCount(page);
    for (int i = 0; i < pageLines; ++i) {
        const char* line = HelpContent::getLine(page, i);
        if (line && std::strstr(line, needle)) return true;
    }
    return false;
}

bool globalContains(const char* needle) {
    const int globalCount = static_cast<int>(sizeof(HelpContent::kGlobalLines) /
                                             sizeof(HelpContent::kGlobalLines[0]));
    for (int i = 0; i < globalCount; ++i) {
        if (std::strstr(HelpContent::kGlobalLines[i], needle)) return true;
    }
    return false;
}

}  // namespace

int main() {
    constexpr int kFirstPage = WorkflowPages::kGenre;
    constexpr int kLastPage = WorkflowPages::kDx;

    for (int page = kFirstPage; page <= kLastPage; ++page) {
        const int pageLineCount = HelpContent::getPageLineCount(page);
        assert(pageLineCount > 0);
        assert(std::strcmp(HelpContent::pageTitle(page), "PAGE") != 0);

        const char* first = HelpContent::getLine(page, 0);
        assert(first != nullptr);
        assert(std::strncmp(first, "===", 3) == 0);

        const int total = HelpContent::getTotalLines(page);
        assert(total > pageLineCount);
        assert(HelpContent::getLine(page, total - 1) != nullptr);
        assert(HelpContent::getLine(page, total) == nullptr);

        for (int line = 0; line < total; ++line) {
            const char* text = HelpContent::getLine(page, line);
            assert(text != nullptr);
            assert(std::strlen(text) <= 37u);
        }
    }

    assert(globalContains("Alt+H"));
    assert(globalContains("Fn+M"));
    assert(globalContains("Track mute fallback"));
    assert(globalContains("Waveform except CORE"));
    assert(!globalContains("Ctrl+H"));
    assert(globalContains("1 SYN-A 2 SYN-B 3 DX 4 DRUMS 5 HUB"));
    assert(globalContains("6 SONG 7 PERF 8 PLAY 9 GENRE 0 PROJ"));
    assert(globalContains("Alt+Y       Tempo / MIDI clock"));
    assert(sectionContains(WorkflowPages::kDx, "=== DX"));
    assert(sectionContains(WorkflowPages::kDx, "MIDI"));
    assert(sectionContains(WorkflowPages::kDx, "Alt+O       Toggle local TB-303"));
    assert(!sectionContains(WorkflowPages::kDx, "External MIDI only"));
    assert(sectionContains(WorkflowPages::kProject, "Method: F   Find free block"));
    assert(sectionContains(WorkflowPages::kProject, "R replaces only after warning"));
    assert(sectionContains(WorkflowPages::kProject, "Esc cancels replacement"));
    assert(sectionContains(WorkflowPages::kDx, "Velocity / gate"));
    assert(sectionContains(WorkflowPages::kDx, "Alt+R / Opt"));
    assert(sectionContains(WorkflowPages::kDx, "Alt+N"));
    assert(sectionContains(WorkflowPages::kArrange, "DX slots"));
    assert(sectionContains(WorkflowPages::kPattern, "Fn+3"));
    assert(!sectionContains(WorkflowPages::kPattern, "Fn+-"));
    // The synth help also covers the Melody editor, with the STEPS letters.
    assert(sectionContains(WorkflowPages::kSynthA, "--- MELODY (Alt+R / Opt) ---"));
    assert(sectionContains(WorkflowPages::kSynthB, "Alt+C       Chord -> arpeggio"));
    for (int page : {WorkflowPages::kSynthA, WorkflowPages::kSynthB}) {
        assert(!sectionContains(page, "Vary NEXT"));
        assert(sectionContains(page, "NUDGE +/-1  Move by one 16th"));
        assert(sectionContains(page, "NUDGE +/-2  Move by two 16ths"));
        assert(HelpContent::findLine(page, "--- MELODY") > 0);
        assert(HelpContent::findLine(page, "--- ANSWER") > HelpContent::findLine(page, "--- MELODY"));
        assert(sectionContains(page, "Alt+F       Preview a second bar"));
        assert(sectionContains(page, "Bar 2 empty"));
        assert(sectionContains(page, "Keep bar 2 after HEARD"));
        assert(sectionContains(page, "Esc         Cancel without changes"));
        assert(sectionContains(page, "STACC/LEG"));
        assert(sectionContains(page, "REVERSE"));
    }

    assert(!sectionContains(WorkflowPages::kDx, "Alt+F"));
    assert(HelpContent::findLine(WorkflowPages::kPattern, "HUB MIDI") > 0);
    assert(sectionContains(WorkflowPages::kDrums, "Alt+R       RHYTHMS"));
    assert(sectionContains(WorkflowPages::kDrums, "Replace ALL 7 lanes now"));
    assert(sectionContains(WorkflowPages::kDrums, "Muted lanes are replaced too"));
#if GROOVEPUTER_ENABLE_SAMPLER
    assert(sectionContains(WorkflowPages::kDrums, "GRID/SOUND/SAMPLES"));
    assert(sectionContains(WorkflowPages::kDrums, "SAMPLES Enter Preview pad"));
#else
    assert(sectionContains(WorkflowPages::kDrums, "GRID / SOUND"));
    assert(!sectionContains(WorkflowPages::kDrums, "SAMPLES"));
#endif
    assert(globalContains("Tab         Next help section"));
    for (int i = 0; i < HelpContent::getSeqtrakTotalLines(); ++i) {
        const char* text = HelpContent::getSeqtrakLine(i);
        assert(text && std::strlen(text) <= 37u);
    }
    assert(!HelpContent::getSeqtrakLine(HelpContent::getSeqtrakTotalLines()));

    // Every page digit maps to a distinct, non-legacy page.
    {
        const struct { char key; int page; } expected[] = {
            {'1', WorkflowPages::kSynthA},  {'2', WorkflowPages::kSynthB},
            {'3', WorkflowPages::kDx},      {'4', WorkflowPages::kDrums},
            {'5', WorkflowPages::kPattern}, {'6', WorkflowPages::kArrange},
            {'7', WorkflowPages::kPerform}, {'8', WorkflowPages::kPlayer},
            {'9', WorkflowPages::kGenre},   {'0', WorkflowPages::kProject},
        };
        for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i) {
            assert(WorkflowPages::directJumpPage(expected[i].key) == expected[i].page);
            assert(WorkflowPages::normalizeLegacyPage(expected[i].page) == expected[i].page);
            for (size_t j = 0; j < i; ++j) {
                assert(expected[j].page != expected[i].page);
            }
        }
        // MATERIAL has no digit (reach it with ] from SONG).
        for (const char* k = "1234567890"; *k; ++k) {
            assert(WorkflowPages::directJumpPage(*k) != WorkflowPages::kPhrase);
        }
        assert(WorkflowPages::directJumpPage('a') == -1);
    }

    assert(sectionContains(WorkflowPages::kArrange, "Assign existing pattern"));
    assert(!sectionContains(WorkflowPages::kArrange, "Generate/materialize cell"));
    assert(!sectionContains(WorkflowPages::kArrange, "Generate current row"));
    assert(!sectionContains(WorkflowPages::kArrange, "JAM 4 bars at cursor"));
    assert(!sectionContains(WorkflowPages::kArrange, "GENRE TAKE at row (STOP)"));
    // MATERIAL BANK retains the legacy capture/derive/write help content,
    // split out of MATERIAL into its own page in PHW-P1.
    assert(sectionContains(WorkflowPages::kPhraseCore, "PHRASE CORE"));
    assert(sectionContains(WorkflowPages::kPhraseCore, "Mutable pattern references"));
    assert(sectionContains(WorkflowPages::kPhraseCore, "Ctrl+L/R    Move TO row +/-1"));
    assert(sectionContains(WorkflowPages::kPhraseCore, "Ctrl+U/D    Move TO row +/-8"));
    assert(sectionContains(WorkflowPages::kPhraseCore, "INSERT before TO row"));
    assert(sectionContains(WorkflowPages::kPhraseCore, "Moves following rows"));
    assert(sectionContains(WorkflowPages::kPhraseCore, "REPLACE at TO row"));
    assert(sectionContains(WorkflowPages::kPhraseCore, "Other rows stay put"));

    // MATERIAL (generated-Phrase product page) no longer carries MATERIAL BANK's
    // write/insert help text. Placement is APPEND/EXPLICIT via a TO focus.
    assert(sectionContains(WorkflowPages::kPhrase, "=== MATERIAL ==="));
    assert(sectionContains(WorkflowPages::kPhrase, "APPEND or EXPLICIT"));
    assert(!sectionContains(WorkflowPages::kPhrase, "New TAKE at TO"));
    assert(!sectionContains(WorkflowPages::kPhrase, "DEVELOP fresh TAKE"));
    assert(!sectionContains(WorkflowPages::kPhrase, "House 4B P3: G then D before edits"));
    assert(sectionContains(WorkflowPages::kPhrase, "Make room / reuse"));
    assert(sectionContains(WorkflowPages::kPhrase, "FREE/OCCUPIED/NO ROOM"));
    assert(!sectionContains(WorkflowPages::kPhrase, "PHRASE CORE"));
    assert(!sectionContains(WorkflowPages::kPhrase, "Mutable pattern references"));
    assert(sectionContains(WorkflowPages::kPerform, "PERFORMANCE TOOLS"));
    assert(sectionContains(WorkflowPages::kPlayer, "Mute (not in browser)"));
    assert(sectionContains(WorkflowPages::kPattern, "SEQUENCER HUB"));
    // HUB MIDI changes the destination directly. C only shows a reminder.
    assert(sectionContains(WorkflowPages::kPattern, "M           Open HUB MIDI"));
    assert(sectionContains(WorkflowPages::kPattern, "Left/Right  Change output"));
    assert(sectionContains(WorkflowPages::kPattern, "O           SEQTRAK outputs"));
    assert(!sectionContains(WorkflowPages::kPattern, "Edit saved per-file route"));

    assert(sectionContains(WorkflowPages::kGenre, "GENRE 1/3"));
    assert(!sectionContains(WorkflowPages::kGenre, "Generate shown target"));
    assert(!sectionContains(WorkflowPages::kGenre, "GEN, then FEEL"));
    assert(sectionContains(WorkflowPages::kGenre, "RECIPE list or KEY scale"));
    assert(!sectionContains(WorkflowPages::kGenre, "Enter runs APPLY"));
    assert(!sectionContains(WorkflowPages::kGenre, "Enter also runs APPLY"));
    assert(!sectionContains(WorkflowPages::kGenre, "1 bar even in Profile only"));
    assert(!sectionContains(WorkflowPages::kGenre, "APPLY KEEP DR"));
    assert(!sectionContains(WorkflowPages::kGenre, "Length read on load"));
    assert(!sectionContains(WorkflowPages::kGenre, "KEEP DRUMS"));
    assert(!sectionContains(WorkflowPages::kGenre, "QUEUED"));
    assert(!sectionContains(WorkflowPages::kGenre, "Draft 4 bars when stopped"));
    assert(!sectionContains(WorkflowPages::kGenre, "Toggle KEEP (padlock)"));
    assert(!sectionContains(WorkflowPages::kGenre, "Reroll OPEN in ON bars"));
    assert(!sectionContains(WorkflowPages::kGenre, "J reviews all ON bars"));
    assert(!sectionContains(WorkflowPages::kGenre, "TAKE: OPEN rests   JAM: all ON parts"));
    assert(!sectionContains(WorkflowPages::kGenre, "Ctrl+Z here discards the whole draft"));
    assert(!sectionContains(WorkflowPages::kGenre, "Ctrl+Z in SONG undoes placement"));
    assert(!sectionContains(WorkflowPages::kGenre, "Generate full material"));
    assert(!sectionContains(WorkflowPages::kGenre, "Tab/Up/Dn"));
    assert(sectionContains(WorkflowPages::kGenre, "INPUT 2/3"));
    assert(sectionContains(WorkflowPages::kGenre, "A/B for MIDI GRAB"));
    assert(sectionContains(WorkflowPages::kGenre, "GRAB LENGTH"));
    assert(sectionContains(WorkflowPages::kGenre, "no ATLAS 4 data"));
    assert(sectionContains(WorkflowPages::kArrange, "Capture loop in PATTERN"));
    assert(sectionContains(WorkflowPages::kArrange, "Separate linked cell"));
    assert(sectionContains(WorkflowPages::kPhrase, "Generation OFF"));
    assert(sectionContains(WorkflowPages::kPerform, "TO DRUMS"));
    assert(globalContains("Ctrl+Y"));
    assert(globalContains("Fn+Ctrl+Z"));
    for (int page : {WorkflowPages::kSynthA, WorkflowPages::kSynthB, WorkflowPages::kDx}) {
        assert(sectionContains(page, "Block, arrows to size"));
        assert(sectionContains(page, "Preview copy/move"));
        assert(sectionContains(page, "PAIR: Ctrl+A, Ctrl+C"));
        assert(sectionContains(page, "Ctrl+V place"));
        assert(sectionContains(page, "Alt+J"));
    }
    assert(sectionContains(WorkflowPages::kFeel, "FEEL 3/3"));
    assert(sectionContains(WorkflowPages::kFeel, "Profile     Straight/Swing/Laid/Push"));
    assert(!sectionContains(WorkflowPages::kFeel, "Next gen; clock/pitch unchanged"));

    // Historical GENERATION/TEXTURE page ids remain readable but both resolve
    // to FEEL content; neither is a normal navigation destination anymore.
    assert(std::strcmp(WorkflowPages::pageName(WorkflowPages::kGeneration), "FEEL") == 0);
    assert(sectionContains(WorkflowPages::kGeneration, "FEEL 3/3"));
    assert(!sectionContains(WorkflowPages::kGeneration, "GENERATION"));
    assert(std::strcmp(WorkflowPages::pageName(WorkflowPages::kTexture), "FEEL") == 0);
    assert(sectionContains(WorkflowPages::kTexture, "FEEL 3/3"));
    assert(!sectionContains(WorkflowPages::kTexture, "TEXTURE"));

    std::cout << "global help content tests passed\n";
    return 0;
}
