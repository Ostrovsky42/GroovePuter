#include <cassert>
#include <initializer_list>

#include "src/state/ui_session_state.h"

using namespace GroovePuterState;

int main() {
    // Product themes: CLEAN (0) and CYBER (2). A fresh session starts in
    // CLEAN; CYBER survives restore; AMBER (3), STAGE (1) and unknown bytes
    // restore as CLEAN.
    assert(defaultUiSessionState().visualStyle == kCleanVisualStyle);
    assert(kCleanVisualStyle == 0);
    assert(kCyberVisualStyle == 2);
    for (int value = 0; value < 256; ++value) {
        const uint8_t expected = value == 2 ? 2 : 0;
        assert(sanitizeVisualStyle(static_cast<uint8_t>(value)) == expected);
    }
    {
        UiSessionState saved = defaultUiSessionState();
        saved.visualStyle = 2;  // a session saved under CYBER
        sanitizeUiSessionState(saved);
        assert(saved.visualStyle == kCyberVisualStyle);
        saved.visualStyle = 3;  // a session saved under AMBER
        sanitizeUiSessionState(saved);
        assert(saved.visualStyle == kCleanVisualStyle);
    }

    UiSessionState state = defaultUiSessionState();
    sanitizeUiSessionState(state);
    assert(state.visualStyle == kCleanVisualStyle);

    assert(rememberedWorkflowPage(state, SessionWorkflow::Perform) ==
           SessionPages::kPerform);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Generate) ==
           SessionPages::kGenre);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Hub) ==
           SessionPages::kPattern);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Song) ==
           SessionPages::kArrange);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Settings) ==
           SessionPages::kProject);

    assert(pageCountForWorkflow(SessionWorkflow::Generate) == 2);
    assert(pageAt(SessionWorkflow::Generate, 0) == SessionPages::kGenre);
    assert(pageAt(SessionWorkflow::Generate, 1) == SessionPages::kFeel);
    assert(pageAt(SessionWorkflow::Generate, 2) == SessionPages::kGenre);
    assert(pageCountForWorkflow(SessionWorkflow::Hub) == 5);
    assert(pageAt(SessionWorkflow::Hub, 0) == SessionPages::kPattern);
    assert(pageAt(SessionWorkflow::Hub, 1) == SessionPages::kSynthA);
    assert(pageAt(SessionWorkflow::Hub, 2) == SessionPages::kSynthB);
    assert(pageAt(SessionWorkflow::Hub, 3) == SessionPages::kDx);
    assert(pageAt(SessionWorkflow::Hub, 4) == SessionPages::kDrums);
    assert(pageAt(SessionWorkflow::Hub, 5) == SessionPages::kPattern);
    assert(pageCountForWorkflow(SessionWorkflow::Song) == 3);
    assert(pageAt(SessionWorkflow::Song, 0) == SessionPages::kArrange);
    assert(pageAt(SessionWorkflow::Song, 1) == SessionPages::kPhrase);
    assert(pageAt(SessionWorkflow::Song, 2) == SessionPages::kPhraseCore);
    assert(pageCountForWorkflow(SessionWorkflow::Settings) == 1);
    assert(pageAt(SessionWorkflow::Settings, 0) == SessionPages::kProject);

    rememberWorkflowPage(state, SessionPages::kPlayer);
    rememberWorkflowPage(state, SessionPages::kFeel);
    rememberWorkflowPage(state, SessionPages::kSynthBParameters);
    rememberWorkflowPage(state, SessionPages::kPhrase);
    rememberWorkflowPage(state, SessionPages::kProject);

    assert(rememberedWorkflowPage(state, SessionWorkflow::Perform) ==
           SessionPages::kPlayer);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Generate) ==
           SessionPages::kFeel);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Hub) ==
           SessionPages::kSynthB);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Song) ==
           SessionPages::kPhrase);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Settings) ==
           SessionPages::kProject);

    const int fromSettingsToPerform = workflowNavigationTarget(
        state, SessionPages::kProject, 1, true);
    assert(fromSettingsToPerform == SessionPages::kPlayer);

    const int fromPerformToGenerate = workflowNavigationTarget(
        state, SessionPages::kPlayer, 1, true);
    assert(fromPerformToGenerate == SessionPages::kFeel);

    const int genreToFeel = workflowNavigationTarget(
        state, SessionPages::kGenre, 1, false);
    assert(genreToFeel == SessionPages::kFeel);
    const int feelToGenre = workflowNavigationTarget(
        state, SessionPages::kFeel, 1, false);
    assert(feelToGenre == SessionPages::kGenre);

    // Historical GENERATION/TEXTURE ids are accepted only as compatibility
    // aliases. Both resolve to FEEL before remembering, restoring or navigating.
    assert(normalizeLegacyUiPage(SessionPages::kTexture) == SessionPages::kFeel);
    assert(normalizeLegacyUiPage(SessionPages::kGeneration) == SessionPages::kFeel);
    rememberWorkflowPage(state, SessionPages::kTexture);
    assert(state.activePage == SessionPages::kFeel);
    rememberWorkflowPage(state, SessionPages::kGeneration);
    assert(state.activePage == SessionPages::kFeel);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Generate) ==
           SessionPages::kFeel);
    const int textureToGenre = workflowNavigationTarget(
        state, SessionPages::kTexture, 1, false);
    assert(textureToGenre == SessionPages::kGenre);
    const int generationToGenre = workflowNavigationTarget(
        state, SessionPages::kGeneration, 1, false);
    assert(generationToGenre == SessionPages::kGenre);

    // Historical standalone synth parameter pages normalize into their track.
    assert(normalizeLegacyUiPage(SessionPages::kSynthAParameters) ==
           SessionPages::kSynthA);
    assert(normalizeLegacyUiPage(SessionPages::kSynthBParameters) ==
           SessionPages::kSynthB);
    const int synthBParamToDx = workflowNavigationTarget(
        state, SessionPages::kSynthBParameters, 1, false);
    assert(synthBParamToDx == SessionPages::kDx);
    assert(workflowNavigationTarget(state, SessionPages::kDx, 1, false) == SessionPages::kDrums);
    assert(workflowNavigationTarget(state, SessionPages::kDrums, -1, false) == SessionPages::kDx);
    assert(workflowNavigationTarget(state, SessionPages::kDx, -1, false) == SessionPages::kSynthB);

    // Page ids, not digit shortcuts, are stored in the session. The old
    // DRUMS and MATERIAL BANK ids and the appended DX id must all survive.
    for (int id : {5, 16, 17}) {
        UiSessionState saved = defaultUiSessionState();
        rememberWorkflowPage(saved, id);
        sanitizeUiSessionState(saved);
        assert(saved.activePage == id);
        const auto workflow = id == 16 ? SessionWorkflow::Song : SessionWorkflow::Hub;
        assert(rememberedWorkflowPage(saved, workflow) == id);
        if (id == 17) {
            assert(rememberedAdjacentWorkflowPage(saved, SessionPages::kGenre, 1) == id);
            assert(rememberedAdjacentWorkflowPage(saved, SessionPages::kArrange, -1) == id);
        }
    }

    // Song workflow now cycles Arrange -> Phrase -> Phrase Core -> Arrange
    // (PHW-P1 split PHRASE CORE out as its own normally-reachable page).
    const int songToPhrase = workflowNavigationTarget(
        state, SessionPages::kArrange, 1, false);
    assert(songToPhrase == SessionPages::kPhrase);
    const int phraseToPhraseCore = workflowNavigationTarget(
        state, SessionPages::kPhrase, 1, false);
    assert(phraseToPhraseCore == SessionPages::kPhraseCore);
    const int phraseCoreToSong = workflowNavigationTarget(
        state, SessionPages::kPhraseCore, 1, false);
    assert(phraseCoreToSong == SessionPages::kArrange);
    const int songToPhraseCoreBackward = workflowNavigationTarget(
        state, SessionPages::kArrange, -1, false);
    assert(songToPhraseCoreBackward == SessionPages::kPhraseCore);

    state.activePage = SessionPages::kTexture;
    state.lastPageByWorkflow[workflowSessionIndex(SessionWorkflow::Generate)] =
        static_cast<int8_t>(SessionPages::kGeneration);
    state.lastPageByWorkflow[workflowSessionIndex(SessionWorkflow::Hub)] =
        static_cast<int8_t>(SessionPages::kSynthAParameters);
    sanitizeUiSessionState(state);
    assert(state.activePage == SessionPages::kFeel);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Generate) ==
           SessionPages::kFeel);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Hub) ==
           SessionPages::kSynthA);

    state.activePage = 99;
    state.lastPageByWorkflow[workflowSessionIndex(SessionWorkflow::Hub)] =
        static_cast<int8_t>(SessionPages::kPlayer);
    state.lastPageByWorkflow[workflowSessionIndex(SessionWorkflow::Settings)] =
        static_cast<int8_t>(SessionPages::kFeel);
    state.visualStyle = 1;
    state.waveformOverlayEnabled = 7;
    state.masterVolumePermille = 60000;
    sanitizeUiSessionState(state);

    assert(state.activePage == SessionPages::kPattern);
    assert(defaultUiSessionState().activePage == SessionPages::kPattern);
    assert(resumePage(SessionPages::kGenre, false) == SessionPages::kPattern);
    assert(resumePage(SessionPages::kGeneration, false) == SessionPages::kPattern);
    assert(resumePage(SessionPages::kGenre, true) == SessionPages::kGenre);
    assert(resumePage(SessionPages::kFeel, false) == SessionPages::kFeel);
    assert(resumePage(SessionPages::kDx, false) == SessionPages::kDx);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Hub) ==
           SessionPages::kPattern);
    assert(rememberedWorkflowPage(state, SessionWorkflow::Settings) ==
           SessionPages::kProject);
    assert(state.visualStyle == 0);
    assert(state.waveformOverlayEnabled == 1);
    assert(state.masterVolumePermille == kMaxMasterVolumePermille);

    assert(masterVolumeToPermille(0.6f) == 600);
    assert(masterVolumeToPermille(2.5f) == 1800);
    assert(masterVolumeFromPermille(600) > 0.599f &&
           masterVolumeFromPermille(600) < 0.601f);

    UiSessionState copy = state;
    assert(copy == state);
    copy.activePage = SessionPages::kPerform;
    assert(copy != state);

    return 0;
}