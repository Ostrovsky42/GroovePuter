// Slice 1.2: page content must stay inside CONTENT.
//
// The arithmetic that makes this a real defect:
//
//   lineY(n) = CONTENT.y + CONTENT_PAD_Y + n * LINE_HEIGHT = 16 + 2 + n*12
//   CONTENT spans y 16..108; PERFORMANCE_HUD begins at 109 and paints over.
//
//   line 6 -> y=90,  bottom 98   fits
//   line 7 -> y=102, bottom 110  does not
//
// So CONTENT holds exactly seven lines and line 7 does not exist. Thirteen
// call sites across six pages use lineY(7); the sweep showed the result as
// half-erased text under the "G1/16 TN L1B" strip on FEEL, GENRE and DRM.
//
// A source grep cannot gate this, because lineY(7) - 2 lands at y=100 and is
// perfectly legal. The bound has to be computed from what the page actually
// asked the display to draw, which is what this file does: render the real
// page through a recording IGfx and check every string it emitted.
//
// Only the bottom edge is asserted here. Text above CONTENT.y cannot yet be
// separated from the legitimate header the page draws through
// UI::drawStandardHeader, and left/right clipping (the DRUMS lane labels at
// x=0) needs its own approach; both are recorded in the UI pass plan.

#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "src/ui/pages/feel_page.h"
#include "src/ui/pages/genre_page.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/ui/pages/perform_page.h"
#include "src/ui/pages/phrase_page.h"
#include "src/state/generated_phrase_product_state.h"
#include "src/ui/pages/song_page.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/layout_manager.h"
#include "src/ui/screen_geometry.h"
#include "src/ui/ui_common.h"

// The SDL production sources are linked without sdl_main.cpp, which is
// where these live; the PHW-P1 harness does the same.
SerialMock Serial;
SDMock SD;

namespace {

constexpr float kTestSampleRate = 44100.0f;
constexpr int kGlyphAdvance = 6;

class RecordingGfx : public IGfx {
 public:
  struct TextEntry {
    int x;
    int y;
    std::string text;
  };
  std::vector<TextEntry> texts;

  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int x, int y, const char* text) override {
    if (text && text[0] != '\0') texts.push_back({x, y, text});
  }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int, int, int, int, IGfxColor) override {}
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* text) const override {
    return text ? static_cast<int>(std::strlen(text)) * kGlyphAdvance : 0;
  }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

int g_failures = 0;

// The y coordinates the shared header legitimately uses. Recorded from the
// real header rather than guessed, so a page drawing above CONTENT.y can be
// told apart from the header the page draws through UI::drawStandardHeader.
std::vector<int> headerRowsY() {
  MiniAcid engine(kTestSampleRate, nullptr);
  RecordingGfx gfx;
  UI::drawStatusChrome(
      gfx, UI::captureUiStatusSnapshot(engine, UI::UiStatusContext::SynthA));
  std::vector<int> rows;
  for (const auto& entry : gfx.texts) rows.push_back(entry.y);
  return rows;
}

// Content drawn above CONTENT.y is sliced by the header rule -- on SONG the
// "EDIT:A PLAY:A PAT:A ALL" line loses its top row of pixels, on DRUMS the
// pattern row does.
void checkTopBound(const char* pageName, const RecordingGfx& gfx,
                   const std::vector<int>& headerRows) {
  for (const auto& entry : gfx.texts) {
    if (entry.y >= Layout::CONTENT.y) continue;
    bool isHeader = false;
    for (int y : headerRows) {
      if (y == entry.y) { isHeader = true; break; }
    }
    if (isHeader) continue;

    std::fprintf(stderr,
                 "content bounds FAIL: %s drew \"%s\" at y=%d, above CONTENT "
                 "top %d -- the header rule slices it\n",
                 pageName, entry.text.c_str(), entry.y, Layout::CONTENT.y);
    ++g_failures;
  }
}

// One page's worth of drawing, checked against the region it owns.
void checkBottomBound(const char* pageName, const RecordingGfx& gfx) {
  const int contentTop = Layout::CONTENT.y;
  const int contentBottom = Layout::CONTENT.y + Layout::CONTENT.h;

  for (const auto& entry : gfx.texts) {
    // Text above CONTENT belongs to the shared header this page draws; only
    // the page's own region is under test here.
    if (entry.y < contentTop) continue;

    const int bottom = entry.y + gfx.fontHeight();
    if (bottom <= contentBottom) continue;

    std::fprintf(stderr,
                 "content bounds FAIL: %s drew \"%s\" at y=%d, bottom %d, "
                 "past CONTENT bottom %d -- the HUD band erases it\n",
                 pageName, entry.text.c_str(), entry.y, bottom, contentBottom);
    ++g_failures;
  }
}

// Running off the right edge is the other half of the same defect, and the one
// that keeps coming back: "ALT+R PATTER", "SHORTER L...". Nothing catches it by
// eye reliably, and it is pure arithmetic.
void checkRightBound(const char* pageName, const RecordingGfx& gfx) {
  const int contentRight = Layout::CONTENT.x + Layout::CONTENT.w;
  for (const auto& entry : gfx.texts) {
    if (entry.y < Layout::CONTENT.y) continue;
    const int right = entry.x + gfx.textWidth(entry.text.c_str());
    if (right <= contentRight) continue;
    std::fprintf(stderr,
                 "content bounds FAIL: %s drew \"%s\" ending at x=%d, past the "
                 "right edge %d -- the tail is cut off\n",
                 pageName, entry.text.c_str(), right, contentRight);
    ++g_failures;
  }
}

// The footer stacks into two full-width rows when either hint overflows its
// half column. Both rows must land inside the 16 px band and must not share a
// pixel row with each other -- on GENRE they did both, so the top row lost its
// ascenders and the bottom row was cut by the edge of the screen.
void checkStackedFooter(RecordingGfx& gfx) {
  const int footerTop = Layout::FOOTER.y;
  const int footerBottom = Layout::FOOTER.y + Layout::FOOTER.h;

  // The real strings the Phrase editor publishes: they are the longest in use
  // and the ones that have twice been silently ellipsized.
  const char* kLeft = "SPACE LISTEN/STOP  U/D HIGHER LOWER";
  const char* kRight = "L/R PICK SOUND  ALT+L/R SHORTER LONGER";
  LayoutManager::drawFooter(gfx, kLeft, kRight);

  std::map<int, RecordingGfx::TextEntry> rowsByY;
  for (const auto& entry : gfx.texts) {
    if (entry.y < footerTop - 4) continue;
    auto found = rowsByY.find(entry.y);
    if (found == rowsByY.end()) {
      rowsByY.emplace(entry.y, entry);
    } else {
      found->second.text += entry.text;
    }
  }

  std::vector<RecordingGfx::TextEntry> rows;
  for (const auto& item : rowsByY) rows.push_back(item.second);

  if (rows.size() != 2) {
    std::fprintf(stderr,
                 "footer FAIL: expected two stacked rows, recorded %zu\n",
                 rows.size());
    ++g_failures;
    return;
  }

  // kFont5x7GlyphHeight is 7 px of ink plus 1 px of spacing. The bottom bound
  // is about ink; the distance between rows is about the spacing the font
  // design assumes, and losing it is what made the two rows illegible.
  const int inkHeight = gfx.fontHeight() - 1;

  for (const auto& row : rows) {
    if (row.y < footerTop) {
      std::fprintf(stderr,
                   "footer FAIL: \"%s\" starts at y=%d, above the footer "
                   "band top %d\n", row.text.c_str(), row.y, footerTop);
      ++g_failures;
    }
    const int bottom = row.y + inkHeight;
    if (bottom > footerBottom) {
      std::fprintf(stderr,
                   "footer FAIL: \"%s\" bottoms out at %d, past the footer "
                   "band %d -- the screen edge cuts it\n",
                   row.text.c_str(), bottom, footerBottom);
      ++g_failures;
    }
  }

  // drawClippedText truncates and appends an ellipsis rather than overflowing,
  // so a hint that does not fit arrives on screen quietly shortened. Comparing
  // what was drawn against what was asked for is the only way to see that.
  if (rows[0].text != kLeft || rows[1].text != kRight) {
    std::fprintf(stderr,
                 "footer FAIL: a hint was truncated -- asked \"%s\" / \"%s\", "
                 "drew \"%s\" / \"%s\"\n",
                 kLeft, kRight, rows[0].text.c_str(), rows[1].text.c_str());
    ++g_failures;
  }

  if (rows[1].y - rows[0].y < gfx.fontHeight()) {
    std::fprintf(stderr,
                 "footer FAIL: rows are %d px apart, less than the font's %d -- "
                 "\"%s\" and \"%s\" touch\n",
                 rows[1].y - rows[0].y, gfx.fontHeight(),
                 rows[0].text.c_str(), rows[1].text.c_str());
    ++g_failures;
  }
}

// Feed the same dense pattern to the two preview paths. This also catches a
// regression where individually narrow drum hits merge into a solid block.
void checkArrangementViews() {
  struct MarksGfx : RecordingGfx {
    struct Mark { int x, y, w, h; };
    std::vector<Mark> marks;
    void fillRect(int x, int y, int w, int h, IGfxColor) override {
      marks.push_back({x, y, w, h});
    }
  };
  MiniAcid engine(kTestSampleRate, nullptr);
  Scene& scene = engine.sceneManager().currentScene();
  Song& song = scene.songs[0];
  scene.activeSongSlot = 0;
  const int page = engine.currentPageIndex();
  const auto oldStyle = UI::currentStyle;
  for (int bar = 0; bar < 8; ++bar) {
    const int ref = songPatternFromPageBankIndex(page, 0, bar);
    for (int track = 0; track < 3; ++track) song.positions[bar].patterns[track] = ref;
    for (int step = 0; step < 16; ++step) {
      scene.synthABanks[0].patterns[bar].steps[step].note = 48;
      scene.synthBBanks[0].patterns[bar].steps[step].note = 60;
      scene.drumBanks[0].patterns[bar].voices[0].steps[step].hit = 1;
    }
  }
  for (const auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    for (auto context : {UI::UiStatusContext::Song, UI::UiStatusContext::Phrase,
                         UI::UiStatusContext::PhraseCore}) {
      auto status = UI::captureUiStatusSnapshot(engine, context);
      for (bool longCounter : {false, true}) {
        if (longCounter) {
          status.bar = status.totalBars = 65535;
          status.clock = UI::UiStatusClock::File;
          status.bpm = 999;
          status.liveMixLocked = status.dirty = true;
        }
        RecordingGfx gfx;
        UI::drawStatusChrome(gfx, status);
        assert(gfx.texts.size() == 2);
        const auto& title = gfx.texts.front();
        const auto& transport = gfx.texts.back();
        if (!longCounter && context == UI::UiStatusContext::PhraseCore)
          assert(title.text == "MATERIAL BANK");
        assert(title.x >= 0 && title.x + gfx.textWidth(title.text.c_str()) < transport.x);
        assert(transport.x + gfx.textWidth(transport.text.c_str()) <= gfx.width());
        if (longCounter) assert(transport.text.find("FILE LM*") != std::string::npos);
      }
    }
    {
      RecordingGfx gfx;
      SongPage view(gfx, engine, AudioGuard{});
      view.setBoundaries(Rect{0, 0, gfx.width(), gfx.height()});
      view.setVisualStyle(style);
      view.onEnter(0);
      view.draw(gfx);
      int eighthRows = 0;
      for (const auto& text : gfx.texts) {
        if (text.text == "08") ++eighthRows;
      }
      // An untouched Song B leaves its half to the PARTS list of Song A.
      assert(eighthRows == 1);
      checkBottomBound("SONG PARTS", gfx);
      checkRightBound("SONG PARTS", gfx);
      UIEvent split{};
      split.event_type = GROOVEPUTER_KEY_DOWN;
      split.key = 'x';
      view.handleEvent(split);
      gfx.texts.clear();
      view.draw(gfx);
      eighthRows = 0;
      for (const auto& text : gfx.texts) eighthRows += text.text == "08";
      assert(eighthRows == 2);
      checkBottomBound("SONG A/B", gfx);
      checkRightBound("SONG A/B", gfx);
    }
    for (int bars : {1, 2, 4, 8}) {
      song.length = bars;
      PhraseCore::reset(scene.phraseBank);
      assert(PhraseCore::captureSongRegion(scene.phraseBank, PhraseCore::SlotId::A,
          song, 0, 0, bars, PhraseCore::Role::Main, PhraseCore::Source::Generated));
      GroovePuterState::publishGeneratedPhraseAccepted(
          bars, bars, 0, page, 0, 0, false, false, 1, 0, 0);
      for (bool bank : {false, true}) {
        MarksGfx gfx;
        PhrasePage view(gfx, engine, AudioGuard{}, bank);
        view.onEnter(0);
        view.draw(gfx);
        checkBottomBound(view.getTitle().c_str(), gfx);
        checkRightBound(view.getTitle().c_str(), gfx);
        int notes = 0, hits = 0, firstRow = -1, drumRow = -1;
        for (const auto& text : gfx.texts) {
          if (text.text == "SA") firstRow = text.y;
          if (text.text == "DR") drumRow = text.y;
        }
        assert(firstRow > 0 && drumRow > firstRow);
        MarksGfx::Mark prev{-2, 0, 0, 0};
        for (const auto& mark : gfx.marks) {
          if (mark.y < firstRow || mark.h == 9) continue;  // bar dividers
          assert(mark.x >= 0 && mark.x + mark.w <= gfx.width());
          assert(mark.y + mark.h <= Layout::PERFORMANCE_HUD.y);
          if (mark.y < drumRow) {
            assert(mark.h == 2);
            ++notes;
          } else {
            assert(mark.w == 1 && mark.x > prev.x);
            if (mark.x == prev.x + 1)
              assert(mark.y >= prev.y + prev.h || prev.y >= mark.y + mark.h);
            prev = mark;
            ++hits;
          }
        }
        assert(notes == 32 * bars && hits == 16 * bars);
      }
    }
  }
  UI::currentStyle = oldStyle;
  GroovePuterState::resetGeneratedPhraseProductState();
}

}  // namespace

int main() {
  // The geometry this test exists to protect. If these change, the numbers in
  // the comment above and in the UI pass plan are stale.
  static_assert(Layout::CONTENT.y == 16, "CONTENT origin moved");
  static_assert(Layout::CONTENT.h == 93, "CONTENT height moved");
  static_assert(Layout::LINE_HEIGHT == 12, "line grid changed");

  const std::vector<int> headerRows = headerRowsY();

  {
    MiniAcid engine(kTestSampleRate, nullptr);
    AudioGuard guard{};
    RecordingGfx gfx;
    FeelPage page(gfx, engine, guard);
    page.onEnter(0);
    page.draw(gfx);
    checkBottomBound("FeelPage", gfx);
    checkTopBound("FeelPage", gfx, headerRows);
    checkRightBound("FeelPage", gfx);
  }

  {
    MiniAcid engine(kTestSampleRate, nullptr);
    RecordingGfx gfx;
    GenrePage page(gfx, engine, AudioGuard{});
    page.onEnter(0);
    UIEvent nav{};
    nav.event_type = GROOVEPUTER_KEY_DOWN;
    nav.scancode = GROOVEPUTER_DOWN;
    for (int i = 0; i < 4; ++i) (void)page.handleEvent(nav);
    nav.scancode = GROOVEPUTER_RIGHT;
    (void)page.handleEvent(nav);
    nav.scancode = GROOVEPUTER_NO_SCANCODE;
    nav.key = '\n';
    (void)page.handleEvent(nav);
    (void)page.handleEvent(nav);
    nav.scancode = GROOVEPUTER_DOWN;
    nav.key = 0;
    (void)page.handleEvent(nav);
    nav.scancode = GROOVEPUTER_NO_SCANCODE;
    nav.key = '\n';
    (void)page.handleEvent(nav);
    assert(engine.sceneManager().currentScene().generatorParams.scaleRoot == 1);
    page.draw(gfx);
    checkBottomBound("GenrePage", gfx);
    checkTopBound("GenrePage", gfx, headerRows);
    checkRightBound("GenrePage", gfx);
  }

  {
    MiniAcid engine(kTestSampleRate, nullptr);
    RecordingGfx gfx;
    PhrasePage page(gfx, engine, AudioGuard{}, false);
    page.onEnter(0);
    page.draw(gfx);
    checkBottomBound("PhrasePage", gfx);
    checkTopBound("PhrasePage", gfx, headerRows);
    checkRightBound("PhrasePage", gfx);
  }

  {
    MiniAcid engine(kTestSampleRate, nullptr);
    RecordingGfx gfx;
    SongPage page(gfx, engine, AudioGuard{});
    page.onEnter(0);
    page.draw(gfx);
    checkBottomBound("SongPage", gfx);
    checkTopBound("SongPage", gfx, headerRows);
    checkRightBound("SongPage", gfx);
  }

  {
    MiniAcid engine(kTestSampleRate, nullptr);
    MusicalEventRouter router;
    PerformanceKeyboard keyboard(router);
    RecordingGfx gfx;
    PerformPage page(gfx, engine, keyboard);
    page.onEnter(0);
    page.draw(gfx);
    checkBottomBound("PerformPage", gfx);
    checkTopBound("PerformPage", gfx, headerRows);
    checkRightBound("PerformPage", gfx);
  }

  // The melody editor, on the source it actually renders. It was missing from
  // this gate while being the page under the heaviest change, so two of its
  // hints were clipped on screen before anyone noticed.
  {
    MiniAcid engine(kTestSampleRate, nullptr);
    engine.init();
    engine.setSongMode(false);
    engine.set303PatternIndex(0, 3);
    // MAKE PHRASE binds to the resident page's runtime bank (c33ad622).
    (void)engine.rebuildPatternRuntimeEventBank();
    RecordingGfx gfx;
    SynthSequencerPage page(gfx, engine, AudioGuard{}, 0);
    page.onEnter(0);
    UIEvent startMelody{};
    startMelody.event_type = GROOVEPUTER_KEY_DOWN;
    startMelody.key = 'n';
    startMelody.alt = true;
    assert(page.handleEvent(startMelody));
    assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
    page.draw(gfx);
    // A gate that silently rendered the Pattern view would prove nothing, so
    // check the melody path was the one exercised before believing its result.
    bool drewMelodyView = false;
    for (const auto& entry : gfx.texts) {
      if (entry.text == "NO MELODY" || entry.text == "MELODY UNREADABLE" ||
          entry.text.find("SNAP ") == 0 || entry.text == "NOTES") {
        drewMelodyView = true;
      }
    }
    if (!drewMelodyView) {
      std::fprintf(stderr,
                   "content bounds FAIL: the melody editor view was never rendered, "
                   "so this page was not actually under test\n");
      ++g_failures;
    }

    checkBottomBound("SynthSequencerPage(melody)", gfx);
    checkTopBound("SynthSequencerPage(melody)", gfx, headerRows);
    checkRightBound("SynthSequencerPage(melody)", gfx);
  }

  // The list is the second view of the same melody, with its own presentation
  // and therefore its own chance to run off an edge. Leaving it out is how the
  // roll's hints got clipped twice before anyone noticed.
  {
    MiniAcid engine(kTestSampleRate, nullptr);
    engine.init();
    engine.setSongMode(false);
    engine.set303PatternIndex(0, 3);
    // MAKE PHRASE binds to the resident page's runtime bank (c33ad622).
    (void)engine.rebuildPatternRuntimeEventBank();
    RecordingGfx gfx;
    SynthSequencerPage page(gfx, engine, AudioGuard{}, 0);
    page.onEnter(0);
    UIEvent startMelody{};
    startMelody.event_type = GROOVEPUTER_KEY_DOWN;
    startMelody.key = 'n';
    startMelody.alt = true;
    assert(page.handleEvent(startMelody));
    assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
    UIEvent toList{};
    toList.event_type = GROOVEPUTER_KEY_DOWN;
    toList.key = 'v';
    (void)page.handleEvent(toList);
    page.draw(gfx);

    bool drewList = false;
    for (const auto& entry : gfx.texts) {
      if (entry.text == "NOTES") drewList = true;
    }
    if (!drewList) {
      std::fprintf(stderr,
                   "content bounds FAIL: the list view was never rendered, so "
                   "this view was not actually under test\n");
      ++g_failures;
    }

    checkBottomBound("SynthSequencerPage(list)", gfx);
    checkTopBound("SynthSequencerPage(list)", gfx, headerRows);
    checkRightBound("SynthSequencerPage(list)", gfx);
  }

  {
    RecordingGfx gfx;
    checkStackedFooter(gfx);
  }

  checkArrangementViews();

  if (g_failures == 0) {
    std::printf("UI content bounds: PASS\n");
    return 0;
  }
  std::fprintf(stderr, "UI content bounds: %d failure(s)\n", g_failures);
  return 1;
}
