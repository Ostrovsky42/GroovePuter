#include "phrase_page.h"
#include "../generation_access.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <utility>

#include "../../debug_log.h"
#include "../layout_manager.h"
#include "../ui_colors.h"
#include "../genre_tempo_text.h"
#include "../ui_common.h"
#include "../ui_theme.h"
#include "../arrangement_style.h"
#include "../ui_input.h"
#include "../workflow_mode.h"
#include "src/dsp/generated_phrase_song.h"
#include "src/state/generated_phrase_product_state.h"
#include "src/state/generation_request_state.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/state/scene_revision.h"

// Diagnostic image only (-DGROOVEPUTER_P0_CYCLE_PROBE, never set by default): after every
// growKeptPhrase call, print the control-task stack high-water mark and internal heap state.
#if defined(GROOVEPUTER_P0_CYCLE_PROBE) && defined(ARDUINO_M5STACK_CARDPUTER)
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
namespace {
struct CycleProbe {
  uint32_t stackBefore, freeBefore, largestBefore, startedUs;
  CycleProbe() {
    constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    stackBefore = uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t);
    freeBefore = heap_caps_get_free_size(caps);
    largestBefore = heap_caps_get_largest_free_block(caps);
    startedUs = micros();
  }
  void report(int status, unsigned bars, bool playing) const {
    constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    Serial.printf(
        "[P0-CYCLE-PROBE] status=%d bars=%u playing=%d us=%lu "
        "stackMinFreeBytes before=%lu after=%lu "
        "internalFree before=%lu after=%lu largestBlock before=%lu after=%lu minEverFree=%lu\n",
        status, bars, playing ? 1 : 0, static_cast<unsigned long>(micros() - startedUs),
        static_cast<unsigned long>(stackBefore),
        static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)),
        static_cast<unsigned long>(freeBefore),
        static_cast<unsigned long>(heap_caps_get_free_size(caps)),
        static_cast<unsigned long>(largestBefore),
        static_cast<unsigned long>(heap_caps_get_largest_free_block(caps)),
        static_cast<unsigned long>(heap_caps_get_minimum_free_size(caps)));
  }
};

// One line per user action of the MATERIAL page (G, R open/allow/cancel, Undo): the stack
// high-water mark is the minimum free stack since the task started, so a later line also covers
// every draw and handler that ran before it.
void probeNow(const char* label) {
  constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  Serial.printf(
      "[PML-PROBE] %s stackMinFreeBytes=%lu internalFree=%lu largestBlock=%lu minEverFree=%lu\n",
      label,
      static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)),
      static_cast<unsigned long>(heap_caps_get_free_size(caps)),
      static_cast<unsigned long>(heap_caps_get_largest_free_block(caps)),
      static_cast<unsigned long>(heap_caps_get_minimum_free_size(caps)));
}
}  // namespace
#define GP_CYCLE_PROBE_BEGIN CycleProbe cycleProbe_;
#define GP_CYCLE_PROBE_END(result, playing) \
  cycleProbe_.report(static_cast<int>((result).status), (result).bars, (playing))
#define GP_PROBE(label) probeNow(label)
#else
#define GP_CYCLE_PROBE_BEGIN
#define GP_CYCLE_PROBE_END(result, playing) ((void)0)
#define GP_PROBE(label) ((void)0)
#endif

namespace {

// Room and replacement dialogs keep their existing warning colours.
struct PhrasePalette {
  IGfxColor background, border, dim, text, warning, accent;
};

PhrasePalette paletteForStyle(VisualStyle style) {
  switch (style) {
    case VisualStyle::RETRO_CLASSIC:
      return {IGfxColor(0x02040A), IGfxColor(0x35506C), IGfxColor(0x61798E),
              IGfxColor(0xE7F6FF), IGfxColor(0xFFD166), IGfxColor(0x73E2A7)};
    case VisualStyle::AMBER:
      return {IGfxColor(0x090603), IGfxColor(0x6E4A18), IGfxColor(0x9E7136),
              IGfxColor(0xFFE7B0), IGfxColor(0xFF8A3D), IGfxColor(0xFFD166)};
    case VisualStyle::MINIMAL:
    case VisualStyle::MINIMAL_DARK:
    default: {
      const UI::ThemePalette t = UI::themePalette(VisualStyle::MINIMAL);
      return {t.background, t.gridDim, t.dim, t.text, t.secondary, t.accent};
    }
  }
}

const char* roleShort(PhraseCore::Role role) {
  switch (role) {
    case PhraseCore::Role::Main: return "MAIN";
    case PhraseCore::Role::Variation: return "VAR";
    case PhraseCore::Role::Break: return "BREAK";
    case PhraseCore::Role::Ending: return "END";
  }
  return "?";
}

const char* sourceShort(PhraseCore::Source source) {
  switch (source) {
    case PhraseCore::Source::None: return "NONE";
    case PhraseCore::Source::InternalPattern: return "STEPS";
    case PhraseCore::Source::Generated: return "GENERATED";
    case PhraseCore::Source::Derived: return "DERIVED";
    case PhraseCore::Source::SmfRegion: return "SMF";
    case PhraseCore::Source::LiveCapture: return "LIVE";
  }
  return "?";
}

const char* storageBadge(const PhraseCore::SlotSummary& summary) {
  if (!summary.valid) return "EMPTY";
  switch (summary.storage) {
    case PhraseCore::StorageMode::ReferenceView:
      return summary.mutableBacking ? "REF MUT" : "REF";
    case PhraseCore::StorageMode::OwnedEvents:
      return "OWNED";
    case PhraseCore::StorageMode::Empty:
      return "EMPTY";
  }
  return "?";
}

void formatTrackMask(uint8_t mask, char* output, size_t outputSize) {
  if (!output || outputSize == 0) return;
  output[0] = '\0';
  const char* separator = "";
  if ((mask & PhraseCore::kTrackSynthA) != 0) {
    std::snprintf(output, outputSize, "SA");
    separator = "+";
  }
  if ((mask & PhraseCore::kTrackSynthB) != 0) {
    const size_t used = std::char_traits<char>::length(output);
    std::snprintf(output + used, outputSize - used, "%sSB", separator);
    separator = "+";
  }
  if ((mask & PhraseCore::kTrackDrums) != 0) {
    const size_t used = std::char_traits<char>::length(output);
    std::snprintf(output + used, outputSize - used, "%sDR", separator);
  }
  if (output[0] == '\0') std::snprintf(output, outputSize, "---");
}

void formatPatternRef(int16_t reference, char* output, size_t outputSize) {
  if (!output || outputSize == 0) return;
  if (reference < 0) {
    std::snprintf(output, outputSize, "---");
    return;
  }
  const int page = songPatternPage(reference) + 1;
  const int bank = songPatternBank(reference);
  const int slot = songPatternIndexInBank(reference) + 1;
  if (bank < 0 || slot <= 0) {
    std::snprintf(output, outputSize, "---");
    return;
  }
  std::snprintf(output, outputSize, "%d%c%d", page,
                static_cast<char>('A' + bank), slot);
}

int generatedPatternForBar(
    const GroovePuterState::GeneratedPhraseAcceptedSnapshot& accepted,
    uint8_t bar) {
  if (!accepted.valid || bar >= accepted.bars ||
      accepted.pageIndex < 0 || accepted.pageIndex >= kMaxPages ||
      accepted.firstLocalSlot < 0) {
    return -1;
  }
  const int localSlot = static_cast<int>(accepted.firstLocalSlot) + bar;
  if (localSlot < 0 || localSlot >= kPatternsPerPage) return -1;
  const int bank = localSlot / Bank<SynthPattern>::kPatterns;
  const int index = localSlot % Bank<SynthPattern>::kPatterns;
  return songPatternFromPageBankIndex(accepted.pageIndex, bank, index);
}

int currentGeneratedBar(
    const MiniAcid& engine,
    const GroovePuterState::GeneratedPhraseAcceptedSnapshot& accepted) {
  if (!accepted.valid || !engine.songModeEnabled() ||
      engine.songPlaybackSlot() != accepted.songSlot) {
    return -1;
  }
  const int row = engine.currentSongPosition();
  if (row < accepted.songStart || row >= accepted.songStart + accepted.bars) {
    return -1;
  }
  return row - accepted.songStart;
}

// Each column represents one real bar. Draw from the occupancy masks directly
// so the bank and the last take need neither a second cache nor a bitmap.
struct PhraseShape {
  const UI::ArrangementStyle& p;
  int y;
  int pitch;
  int bars;
  int start = Layout::COL_1 + 20;

  int edge(int bar) const {
    return start + (Layout::CONTENT.w - Layout::CONTENT_PAD_X - start) * bar / bars;
  }

  void drawPhraseShape(IGfx& gfx, int selected, int position, bool playing,
                       bool focused, bool showTracks = true) const {
    if (showTracks) {
      gfx.setTextColor(p.voiceA);
      gfx.drawText(Layout::COL_1, y + pitch, "SA");
      gfx.setTextColor(p.voiceB);
      gfx.drawText(Layout::COL_1, y + pitch * 2, "SB");
      gfx.setTextColor(p.drums);
      gfx.drawText(Layout::COL_1, y + pitch * 3, "DR");
    }
    for (int bar = 0; bar < bars; ++bar) {
      const int center = (edge(bar) + edge(bar + 1)) / 2;
      const bool sounding = bar == position && playing;
      if (sounding)
        gfx.fillRect(center - 6, y - 1, 12, 9, p.live);
      else if (bar == position)
        gfx.drawRect(center - 6, y - 1, 12, 9, p.secondary);
      const char number[] = {static_cast<char>('1' + bar), '\0'};
      gfx.setTextColor(sounding ? p.background : p.text);
      gfx.drawText(center - 3, y, number);
      if (bar == selected)
        gfx.fillRect(center - 5, y + 9, 10, 1, focused ? p.cursor : p.secondary);
    }
  }

  void drawBar(IGfx& gfx, int bar, uint16_t synthA, uint16_t synthB,
               uint16_t drums, uint8_t resolved, uint8_t energy = 0) const {
    const int left = edge(bar);
    const int width = edge(bar + 1) - left;
    if (energy) {
      const int height = 1 + energy * 6 / 255;
      gfx.fillRect(left + width - 4, y + 7 - height, 1, height, p.secondary);
    }
    for (int track = 0; track < PhraseCore::kTrackCount; ++track) {
      const int middle = y + pitch * (track + 1) + 3;
      if (bar) gfx.fillRect(left, middle - 4, 1, 9, p.rule);
      if (!(resolved & PhraseCore::maskForTrackIndex(track))) {
        gfx.setTextColor(p.rule);
        gfx.drawText(left + width / 2 - 6, middle - 3, "--");
        continue;
      }
      const uint16_t mask = track == 0 ? synthA : track == 1 ? synthB : drums;
      for (int step = 0; step < 16; ++step) {
        if (!(mask & (1u << step))) continue;
        const int from = left + 3 + step * (width - 5) / 16;
        const int to = left + 3 + (step + 1) * (width - 5) / 16;
        if (track == 2) {
          // At eight bars some steps are only one pixel apart. Alternate
          // two equal-height ticks so consecutive hits stay distinct.
          const bool dense = width - 5 < 32;
          const int top = dense ? middle + ((step & 1) ? 1 : -3) : middle - 2;
          gfx.fillRect((from + to - 1) / 2, top, 1, dense ? 3 : 5, p.drums);
        } else {
          gfx.fillRect(from, middle, std::max(1, to - from - 1), 1, p.track(track));
        }
      }
    }
  }
};

}  // namespace

PhrasePage::PhrasePage(IGfx& gfx,
                       MiniAcid& mini_acid,
                       AudioGuard audio_guard,
                       bool coreMode)
    : mini_acid_(mini_acid), audio_guard_(audio_guard),
      core_mode_(coreMode) {
  (void)gfx;
  if (core_mode_) {
    destination_row_ = static_cast<uint8_t>(
        std::clamp(mini_acid_.currentSongPosition(), 0,
                   Song::kMaxPositions - 1));
  }
  title_ = core_mode_ ? "MATERIAL BANK" : "MATERIAL";
}

void PhrasePage::onEnter(int context) {
  if (core_mode_) return;
  room_view_ = false;
  replace_view_ = false;          // entering the page always starts on the product view
  replace_confirming_ = false;
  replace_confirmed_ = false;
  if (context > 0) {
    // Explicit placement only on a row with no material yet; a filled row keeps APPEND.
    const int row = context - 1;
    if (row >= 0 && row < Song::kMaxPositions) {
      bool filled = false;
      for (SongTrack track : {SongTrack::SynthA, SongTrack::SynthB, SongTrack::Drums}) {
        if (mini_acid_.songPatternAt(row, track) >= 0) filled = true;
      }
      if (!filled) {
        placement_mode_ = PlacementMode::Explicit;
        explicit_row_ = static_cast<int16_t>(row);
        return;
      }
    }
  }
  placement_mode_ = PlacementMode::Append;
  explicit_row_ = 0;
}

PhraseCore::Role PhrasePage::defaultRoleForSlot(PhraseCore::SlotId slot) {
  switch (slot) {
    case PhraseCore::SlotId::A: return PhraseCore::Role::Main;
    case PhraseCore::SlotId::B: return PhraseCore::Role::Variation;
    case PhraseCore::SlotId::C: return PhraseCore::Role::Break;
    case PhraseCore::SlotId::D: return PhraseCore::Role::Ending;
  }
  return PhraseCore::Role::Main;
}

PhraseCore::SlotId PhrasePage::slotFromIndex(int index) {
  while (index < 0) index += PhraseCore::kSlotCount;
  while (index >= PhraseCore::kSlotCount) index -= PhraseCore::kSlotCount;
  return static_cast<PhraseCore::SlotId>(index);
}

int PhrasePage::indexFromSlot(PhraseCore::SlotId slot) {
  return PhraseCore::slotIndex(slot);
}

void PhrasePage::cycleRequestedLength(int delta) {
  (void)GroovePuterState::cycleRequestedPhraseBars(delta);
  const auto& product = GroovePuterState::generatedPhraseProductState();
  if (!product.accepted.valid &&
      product_bar_cursor_ >= GroovePuterState::requestedPhraseBars()) {
    product_bar_cursor_ = 0;
  }
}

void PhrasePage::cycleProductBar(int delta) {
  const auto& product = GroovePuterState::generatedPhraseProductState();
  const int bars = std::max(
      1, static_cast<int>(product.accepted.valid
          ? product.accepted.bars
          : GroovePuterState::requestedPhraseBars()));
  int bar = static_cast<int>(product_bar_cursor_) + delta;
  while (bar < 0) bar += bars;
  while (bar >= bars) bar -= bars;
  product_bar_cursor_ = static_cast<uint8_t>(bar);
}

bool PhrasePage::focusProductBar() {
  const auto& accepted =
      GroovePuterState::generatedPhraseProductState().accepted;
  if (!accepted.valid || product_bar_cursor_ >= accepted.bars) {
    UI::showToast("NO MATERIAL YET", 1000);
    return true;
  }
  if (!acceptedLive()) {
    UI::showToast("MATERIAL NOT LIVE", 1000);
    return true;
  }
  if (mini_acid_.isPlaying()) {
    UI::showToast("STOP TO FOCUS BAR", 1000);
    return true;
  }

  const int row = accepted.songStart + product_bar_cursor_;
  const int pattern = generatedPatternForBar(accepted, product_bar_cursor_);
  if (accepted.songSlot < 0 || accepted.songSlot > 1 ||
      row < 0 || row >= Song::kMaxPositions || pattern < 0) {
    UI::showToast("MATERIAL TARGET UNAVAILABLE", 1200);
    return true;
  }

  mini_acid_.setActiveSongSlot(accepted.songSlot);
  mini_acid_.setSongMode(true);
  mini_acid_.setSongPlaybackSlot(accepted.songSlot);
  mini_acid_.setSongPosition(row);

  char ref[12];
  formatPatternRef(static_cast<int16_t>(pattern), ref, sizeof(ref));
  char toast[48];
  std::snprintf(toast, sizeof(toast), "BAR %u/%u -> %s",
                static_cast<unsigned>(product_bar_cursor_ + 1),
                static_cast<unsigned>(accepted.bars), ref);
  UI::showToast(toast, 1000);
  return true;
}

int PhrasePage::resolvedAppendRow() const {
  // A blank project has one placeholder row. As with MIDI import, start
  // there only when all four tracks are empty. Preserve authored rests in
  // a longer arrangement and any existing Voice take on the first row.
  const int rows = mini_acid_.songLength();
  if (rows == 1) {
    for (SongTrack track : {SongTrack::SynthA, SongTrack::SynthB, SongTrack::Drums, SongTrack::Voice})
      if (mini_acid_.songPatternAt(0, track) >= 0) return rows;
    return 0;
  }
  return rows;
}

int PhrasePage::resolvedToRow() const {
  return placement_mode_ == PlacementMode::Append
      ? resolvedAppendRow()
      : static_cast<int>(explicit_row_);
}

void PhrasePage::adjustToField(int delta) {
  if (placement_mode_ == PlacementMode::Append) {
    const int row = std::clamp(
        resolvedAppendRow() + delta, 0, Song::kMaxPositions - 1);
    placement_mode_ = PlacementMode::Explicit;
    explicit_row_ = static_cast<int16_t>(row);
    return;
  }
  const int row = std::clamp(
      static_cast<int>(explicit_row_) + delta, 0, Song::kMaxPositions - 1);
  explicit_row_ = static_cast<int16_t>(row);
}

bool PhrasePage::handleToEnter() {
  if (placement_mode_ == PlacementMode::Explicit) {
    placement_mode_ = PlacementMode::Append;
    explicit_row_ = 0;
  }
  return true;
}

namespace {

// Count backing slots, not takes. Automatic reuse can help only if the
// *combined* run of free, already allowed and newly eligible slots fits.
struct SlotSpace {
  int freeCount = 0, freeRun = 0, allowedRun = 0;
  int offered = 0, autoRun = 0, manualRun = 0, inSong = 0;

  explicit SlotSpace(const MiniAcid& engine, int bars, bool showOffers = false) {
    const Scene& scene = engine.sceneManager().currentScene();
    const uint16_t empty = SlotReuse::usableMask(engine, scene, false);
    freeCount = __builtin_popcount(empty);
    freeRun = SlotReuse::longestRun(empty);
    const uint16_t usable = engine.reuseMarks().mask
        ? SlotReuse::usableMask(engine, scene, true) : empty;
    allowedRun = SlotReuse::longestRun(usable);
    if (!showOffers && allowedRun >= bars) return;

    const uint16_t candidates = SlotReuse::autoCandidateMask(engine) & ~usable;
    offered = __builtin_popcount(candidates);
    autoRun = SlotReuse::longestRun(usable | candidates);
    if (!showOffers && autoRun >= bars) return;
    uint16_t manual = usable | candidates;
    for (int slot = 0; slot < kPatternsPerPage; ++slot) {
      if (manual & (1u << slot)) continue;
      const auto held = SlotReuse::holders(engine, scene, slot);
      if (held & SlotReuse::kHolderSong) ++inSong;
      if (!held) manual |= (1u << slot);
    }
    manualRun = SlotReuse::longestRun(manual);
  }

  void explain(char* out, size_t size, int bars, bool grow) const {
    // R previews the selected TAKE length. D can need a different
    // number of bars, and MATERIAL BANK has its own unrelated R key.
    if (autoRun >= bars && autoRun >= GroovePuterState::requestedPhraseBars())
      std::snprintf(out, size, "MATERIAL R REUSE %d FOR %dB", offered, bars);
    else if (autoRun >= bars || manualRun >= bars)
      std::snprintf(out, size, "MATERIAL R THEN S FOR %dB", bars);
    else if (grow)  // D must remain on the page of the original take.
      std::snprintf(out, size, "GROW NEEDS %dB ON TAKE PAGE", bars);
    else if (!allowedRun && inSong)
      std::snprintf(out, size, "SONG USES %d: ALT+] NEXT PAGE", inSong);
    else
      std::snprintf(out, size, "NEED %d IN A ROW: ALT+] NEXT PAGE", bars);
  }
};

}  // namespace

bool PhrasePage::hasLiveBarFocus() const {
  return GroovePuterState::generatedPhraseProductState().accepted.valid &&
         acceptedLive();
}

void PhrasePage::cycleProductFocus(int delta) {
  const int count = hasLiveBarFocus() ? 4 : 3;
  int index = static_cast<int>(product_focus_);
  if (index >= count) index = count - 1;
  index = ((index + delta) % count + count) % count;
  product_focus_ = static_cast<ProductFocus>(index);
}

bool PhrasePage::acceptedLive() const {
  const auto& accepted =
      GroovePuterState::generatedPhraseProductState().accepted;
  if (!accepted.valid || accepted.pageIndex < 0 ||
      accepted.pageIndex >= kMaxPages || accepted.songSlot < 0 ||
      accepted.songSlot > 1 || accepted.songStart < 0 ||
      accepted.bars < 1 ||
      accepted.songStart + accepted.bars > Song::kMaxPositions ||
      accepted.firstLocalSlot < 0 ||
      accepted.firstLocalSlot + accepted.bars > kPatternsPerPage) {
    return false;
  }
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  const Song& song = scene.songs[accepted.songSlot];
  for (int bar = 0; bar < accepted.bars; ++bar) {
    const int localSlot = accepted.firstLocalSlot + bar;
    const int bank = localSlot / Bank<SynthPattern>::kPatterns;
    const int index = localSlot % Bank<SynthPattern>::kPatterns;
    const int expected = songPatternFromPageBankIndex(
        accepted.pageIndex, bank, index);
    const SongPosition& row = song.positions[accepted.songStart + bar];
    if (row.patterns[static_cast<int>(SongTrack::SynthA)] != expected) {
      return false;
    }
  }
  return true;
}

PhrasePage::BarActivity PhrasePage::readAcceptedBarActivity(
    uint8_t bar) const {
  BarActivity activity{};
  const auto& accepted =
      GroovePuterState::generatedPhraseProductState().accepted;
  if (bar >= accepted.bars || accepted.pageIndex < 0 ||
      accepted.firstLocalSlot < 0) {
    return activity;
  }
  if (accepted.pageIndex != mini_acid_.currentPageIndex()) {
    return activity;
  }
  const int localSlot = accepted.firstLocalSlot + bar;
  const int bank = localSlot / Bank<SynthPattern>::kPatterns;
  const int index = localSlot % Bank<SynthPattern>::kPatterns;
  if (bank < 0 || bank >= kBankCount || index < 0 ||
      index >= Bank<SynthPattern>::kPatterns) {
    return activity;
  }
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  uint16_t events = 0;
  activity.synthAMask = PhraseCore::synthOccupancyMask(
      scene.synthABanks[bank].patterns[index], events);
  events = 0;
  activity.synthBMask = PhraseCore::synthOccupancyMask(
      scene.synthBBanks[bank].patterns[index], events);
  events = 0;
  activity.drumMask = PhraseCore::drumOccupancyMask(
      scene.drumBanks[bank].patterns[index], events);
  activity.contentAvailable = true;
  return activity;
}

void PhrasePage::drawProductView(IGfx& gfx) {
  cycleProductFocus(0);

  const auto palette = UI::arrangementStyle();
  const auto& product = GroovePuterState::generatedPhraseProductState();
  const auto& accepted = product.accepted;
  const uint8_t requestedBars = GroovePuterState::requestedPhraseBars();
  const auto depth = GroovePuterState::currentGenerationLevel();
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  const bool live = hasLiveBarFocus();
  const auto* recipe = mini_acid_.generatedPhraseRecipe();
  const auto* cycleOrigin = mini_acid_.generatedSynthAOrigin();
  const int cycleBars = recipe != nullptr && cycleOrigin != nullptr &&
          recipe->cycleSongStart >= 0 &&
          recipe->songSlot == std::clamp(scene.activeSongSlot, 0, 1) &&
          (cycleOrigin->common.barCount == 4 || cycleOrigin->common.barCount == 8) &&
          recipe->cycleSongStart + cycleOrigin->common.barCount <=
              scene.songs[recipe->songSlot].length
      ? cycleOrigin->common.barCount : 0;

  UI::drawStandardHeader(gfx, mini_acid_, "MATERIAL");

  const int x = Layout::COL_1;
  const int width = Layout::CONTENT.w - Layout::CONTENT_PAD_X * 2;
  char line[96];

  const int settingsY = LayoutManager::lineY(0) + 1;
  const int toY = settingsY + 13;
  const int summaryY = toY + 14;
  const auto drawValue = [&](int tx, int ty, const char* value, ProductFocus focus) {
    const bool selected = product_focus_ == focus;
    if (selected)
      gfx.fillRect(tx - 3, ty - 2, gfx.textWidth(value) + 6, 11, palette.cursor);
    gfx.setTextColor(selected ? palette.background : palette.text);
    gfx.drawText(tx, ty, value);
  };

  gfx.setTextColor(palette.secondary);
  gfx.drawText(x, settingsY, "LENGTH");
  gfx.drawText(x + 94, settingsY, "STYLE");
  gfx.drawText(x, toY, "TO");
  std::snprintf(line, sizeof(line), "%uB", static_cast<unsigned>(requestedBars));
  drawValue(x + 46, settingsY, line, ProductFocus::Length);
  drawValue(x + 134, settingsY, GroovePuterState::generationStyleName(depth),
            ProductFocus::Depth);

  const int toRow = resolvedToRow();
  const int songSlot = std::clamp(scene.activeSongSlot, 0, 1);
  const SlotSpace space(mini_acid_, requestedBars);
  // Test the Song destination first, in the same order as generation.
  const Admissibility admissibility =
      toRow < 0 || toRow + requestedBars > Song::kMaxPositions ? Admissibility::NoRoom :
      !PhraseGenerator::songRowsAreAvailable(scene.songs[songSlot], toRow, requestedBars)
          ? Admissibility::Occupied :
      space.freeRun >= requestedBars ? Admissibility::Free :
      space.allowedRun >= requestedBars ? Admissibility::Replace : Admissibility::NoSlots;
  char roomHint[32];
  const char* admissibilityText = roomHint;
  const char* recovery = "G RETRY";
  switch (admissibility) {
    case Admissibility::Free:
      std::snprintf(roomHint, sizeof(roomHint), "FREE %d/%d", space.freeCount, kPatternsPerPage);
      break;
    case Admissibility::Replace: admissibilityText = "REPLACES ALLOWED"; break;
    case Admissibility::Occupied: admissibilityText = "OCCUPIED"; recovery = "MOVE TO"; break;
    case Admissibility::NoRoom: admissibilityText = "NO ROOM IN SONG"; recovery = "MOVE TO"; break;
    case Admissibility::NoSlots:
      if (space.autoRun >= requestedBars) {
        std::snprintf(roomHint, sizeof(roomHint), "R REUSE %d", space.offered);
        recovery = "R REUSE";
      } else if (space.manualRun >= requestedBars) {
        admissibilityText = "R THEN S";
        recovery = "R THEN S";
      } else {
        recovery = "ALT+] NEXT PAGE";
        if (space.freeCount)
          std::snprintf(roomHint, sizeof(roomHint), "%d OPEN / MAX %d", space.freeCount, space.freeRun);
        else if (space.inSong)
          std::snprintf(roomHint, sizeof(roomHint), "SONG %d  ALT+]", space.inSong);
        else admissibilityText = "NO SLOTS  ALT+]";
      }
      break;
  }
  std::snprintf(line, sizeof(line), "%s %c%d",
                placement_mode_ == PlacementMode::Append ? "APPEND" : "EXPLICIT",
                static_cast<char>('A' + songSlot), toRow + 1);
  drawValue(x + 24, toY, line, ProductFocus::To);
  gfx.setTextColor(admissibility == Admissibility::Free ? palette.ink : palette.warning);
  gfx.drawText(x + width - gfx.textWidth(admissibilityText), toY, admissibilityText);
  gfx.drawLine(x, toY + 10, x + width - 1, toY + 10, palette.divider);

  bool occA = false;
  bool occB = false;
  bool occD = false;
  for (int i = 0; i < requestedBars; ++i) {
    const int row = toRow + i;
    if (row < 0 || row >= Song::kMaxPositions) continue;
    const SongPosition& pos = scene.songs[songSlot].positions[row];
    if (pos.patterns[static_cast<int>(SongTrack::SynthA)] >= 0) occA = true;
    if (pos.patterns[static_cast<int>(SongTrack::SynthB)] >= 0) occB = true;
    if (pos.patterns[static_cast<int>(SongTrack::Drums)] >= 0) occD = true;
  }
  if (occA || occB || occD) {
    std::snprintf(line, sizeof(line), "USED %c%c%c",
                  occA ? 'A' : '.', occB ? 'B' : '.', occD ? 'D' : '.');
    gfx.setTextColor(palette.secondary);
    gfx.drawText(x + width - gfx.textWidth(line), settingsY, line);
  }

  if (cycleBars > 0) {
    std::snprintf(line, sizeof(line), "%s %dB -> SONG %c%d-%d",
                  cycleBars == 4 ? "BREAK ONLY" : "GROW", cycleBars,
                  static_cast<char>('A' + recipe->songSlot),
                  recipe->cycleSongStart + 1,
                  recipe->cycleSongStart + cycleBars);
  } else if (live) {
    std::snprintf(line, sizeof(line), "LAST %c%02d-%c%02d",
                  'A' + accepted.songSlot, accepted.songStart + 1,
                  'A' + accepted.songSlot, accepted.songStart + accepted.bars);
  } else {
    std::snprintf(line, sizeof(line), "LAST  --");
  }
  gfx.setTextColor(palette.text);
  gfx.drawText(x, summaryY, line);

  if (!live) {
    const char* prompt = "G CREATES A NEW TAKE";
    if (!GroovePuterState::legacyGenerationAllowed()) prompt = UI::kGenerationOffMessage;
    else if (admissibility == Admissibility::NoSlots)
      prompt = space.autoRun >= requestedBars ? "REVIEW UNUSED SLOTS" :
               space.manualRun >= requestedBars ? "CHOOSE SLOTS IN THE GRID" :
               "NEXT PAGE KEEPS YOUR SONG";
    else if (admissibility == Admissibility::Replace)
      prompt = "G REPLACES ALLOWED SLOTS";
    else if (admissibility != Admissibility::Free)
      prompt = "CHOOSE EMPTY SONG ROWS";
    gfx.setTextColor(palette.ink);
    gfx.drawText(x + (width - gfx.textWidth(prompt)) / 2, LayoutManager::lineY(5), prompt);
  } else {
    if (product_bar_cursor_ >= accepted.bars) product_bar_cursor_ = 0;
    char ref[12];
    formatPatternRef(generatedPatternForBar(accepted, product_bar_cursor_), ref, sizeof(ref));
    gfx.setTextColor(palette.secondary);
    gfx.drawText(x + width - gfx.textWidth(ref), summaryY, ref);

    const int bars = std::min<int>(accepted.bars, PhraseCore::kMaxBars);
    const PhraseShape shape{palette, summaryY + 12, 13, bars};
    const bool onPage = accepted.pageIndex == mini_acid_.currentPageIndex();
    shape.drawPhraseShape(gfx, product_bar_cursor_, currentGeneratedBar(mini_acid_, accepted),
                          mini_acid_.isPlaying(), product_focus_ == ProductFocus::Bar, onPage);
    if (!onPage) {
      std::snprintf(line, sizeof(line), "ACTIVITY: SWITCH TO PAGE %d TO VIEW",
                    accepted.pageIndex + 1);
      gfx.setTextColor(palette.secondary);
      gfx.drawText(x, LayoutManager::lineY(6), line);
    } else {
      for (int bar = 0; bar < bars; ++bar) {
        const BarActivity activity = readAcceptedBarActivity(bar);
        shape.drawBar(gfx, bar, activity.synthAMask, activity.synthBMask,
                      activity.drumMask, activity.contentAvailable ? PhraseCore::kAllTracks : 0);
      }
    }
  }

  if (!GroovePuterState::legacyGenerationAllowed()) {
    UI::publishShellInfo("TAB SONG  [ ] MATERIAL BANK", "GEN OFF");
    UI::drawStandardFooter(gfx, "TAB SONG  [ ] BANK", "GENERATION OFF");
    return;
  }

  // MATERIAL generates in the scene's active genre and never sets the tempo,
  // yet showed neither: a TAKE made after browsing GENRE without applying, or
  // at a tempo the genre does not expect, looked like any other.
  char genreLine[56];
  GenreTempoText::formatStatus(
      scene.genre, GenreTempoText::infoFor(scene.genre, mini_acid_.bpm()),
      nullptr, genreLine, sizeof(genreLine));
  using Outcome = GroovePuterState::GeneratedPhraseOutcome;
  if (admissibility == Admissibility::NoSlots) {
    std::snprintf(line, sizeof(line), "NEED %d IN A ROW", requestedBars);
    UI::publishShellInfo(line, recovery);
  } else if (product.lastOutcome == Outcome::TypedRejection ||
             product.lastOutcome == Outcome::ExecutionFailure) {
    std::snprintf(line, sizeof(line), "LAST TRY: %s",
                  product.lastOutcome == Outcome::TypedRejection ? "REJECTED" : "NO TAKE");
    UI::publishShellInfo(line, recovery);
  } else {
    const char* actions = "G TAKE D GROW";
    UI::publishShellInfo(genreLine, gfx.textWidth(genreLine) + gfx.textWidth(actions) + 8 <= width
                                      ? actions : nullptr);
  }

  UI::drawStandardFooter(gfx,
                         "[TAB]SONG [U/D]FOCUS [L/R]ADJ",
                         "G:TAKE D:GROW P:STYLE R:ROOM");
}

bool PhrasePage::growKeptPhrase() {
  if (UI::rejectLegacyGeneration()) return true;
  const auto* recipe = mini_acid_.generatedPhraseRecipe();
  if (recipe != nullptr && recipe->bars != GeneratedPhraseSong::kCycleSectionBars) {
    UI::showToast("SET 4B, PRESS G", 1800);
    return true;
  }
  GP_CYCLE_PROBE_BEGIN
  const bool probePlaying = mini_acid_.isPlaying();
  const GeneratedPhraseSong::CycleResult result =
      GeneratedPhraseSong::generateCycle(mini_acid_, [&](auto&& operation) {
        if (audio_guard_) audio_guard_(std::forward<decltype(operation)>(operation));
        else operation();
      });
  GP_CYCLE_PROBE_END(result, probePlaying);
  (void)probePlaying;

  if (result) {
    const char* section = result.developSkipped ? "BREAK ONLY" :
                          result.breakSkipped ? "DEVELOP ONLY" : "DEVELOP + BREAK";
    char message[48];
    std::snprintf(message, sizeof(message), "%s %uB %s", section,
                  static_cast<unsigned>(result.bars),
                  result.status == GeneratedPhraseSong::CycleStatus::PendingNextBar
                      ? "NEXT BAR" : "IN SONG");
    UI::showToast(message, 1800);
    invalidatePreview();
    return true;
  }

  using S = GeneratedPhraseSong::CycleStatus;
  const char* message = "GROW FAILED: PRESS G";
  char explanation[48];
  switch (result.status) {
    case S::NoRecipe: message = "PRESS G FIRST"; break;
    case S::CycleAlreadyPublished: message = "ALREADY GROWN"; break;
    case S::NothingToAdd: message = "NOTHING TO ADD: PRESS G"; break;
    case S::NotAdmitted:
      // Another TAKE in the same genre is refused the same way; say what helps.
      std::snprintf(explanation, sizeof(explanation), "%s CAN'T GROW: SONG F FORM",
                    GenreManager::generativeModeName(
                        mini_acid_.genreManager().generativeMode()));
      for (char* c = explanation; *c; ++c) *c = static_cast<char>(std::toupper(*c));
      message = explanation;
      break;
    case S::NoTrajectory: message = "TRY ANOTHER TAKE: G"; break;
    case S::DepthNotP3: message = "P: SET P3, THEN G"; break;
    case S::ContextChanged: message = "SOUND CHANGED: PRESS G"; break;
    case S::EditedSinceGeneration: message = "EDITED TAKE: PRESS G"; break;
    case S::NoSafeSlots:
      SlotSpace(mini_acid_, result.bars).explain(explanation, sizeof(explanation), result.bars, true);
      message = explanation;
      break;
    case S::RowsOccupied: message = "SONG ROWS AFTER ARE USED"; break;
    case S::ReservationFailed: message = "STORAGE BUSY: TRY AGAIN"; break;
    case S::TargetChanged: message = "MOVED: PRESS D AGAIN"; break;
    case S::Busy: message = "BUSY: TRY AGAIN"; break;
    default: break;
  }
  UI::showToast(message, 1800);
  return true;
}

namespace {

// Esc reaches pages in two shapes: a scancode (the emulator and the normalised device path, which is
// what the global help, Project and the file manager test) or key 0x1B; Backspace also leaves.
bool isLeaveKey(const UIEvent& event) {
  return UIInput::isBack(event) || event.scancode == GROOVEPUTER_ESCAPE;
}

// One character per slot. Protection wins over the mark: a slot that is allowed but held shows the
// holder. '.' free, '*' allowed and usable, '~' unused (may be allowed), letters = holder.
char replaceGlyph(const MiniAcid& engine, const Scene& scene, int slot) {
  if (SlotReuse::slotIsFree(scene, engine.currentPageIndex(), slot)) return '.';
  const uint8_t held = SlotReuse::holders(engine, scene, slot);
  if (held & SlotReuse::kHolderSong) return 'S';
  if (held & SlotReuse::kHolderPhraseBank) return 'P';
  if (held & SlotReuse::kHolderCurrent) return 'C';
  if (held & SlotReuse::kHolderWorking) return 'W';
  if (held & SlotReuse::kHolderNext) return 'N';
  if (held & SlotReuse::kHolderMelody) return 'M';
  if (held & SlotReuse::kHolderUndoReceipt) return 'U';
  return SlotReuse::verify(engine, scene, slot) == SlotReuse::Verdict::Ok ? '*' : '~';
}

const char* replaceHolderName(char glyph) {
  switch (glyph) {
    case 'S': return "SONG";
    case 'P': return "PHRASE BANK";
    case 'C': return "CURRENT";
    case 'W': return "WORKING";
    case 'N': return "NEXT";
    case 'M': return "MELODY";
    case 'U': return "LIVE UNDO";
    default: return "?";
  }
}

const char* yesNo(bool value) { return value ? "YES" : "NO"; }

}  // namespace

void PhrasePage::replaceLeave() {
  replace_view_ = false;
  replace_confirming_ = false;
}

bool PhrasePage::replaceEnter() {
  const int slot = std::min<int>(replace_cursor_, kPatternsPerPage - 1);
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  const char glyph = replaceGlyph(mini_acid_, scene, slot);
  if (glyph == '.') {
    UI::showToast("ALREADY FREE", 900);
    return true;
  }
  if (glyph == '*') {
    SlotReuse::unmark(mini_acid_, slot);
    GP_PROBE("R-cancel");
    UI::showToast("REPLACEMENT CANCELED", 900);
    return true;
  }
  if (glyph != '~') {
    char message[40];
    std::snprintf(message, sizeof(message), "HELD BY %s", replaceHolderName(glyph));
    UI::showToast(message, 1200);
    return true;
  }
  if (!replace_confirmed_) {
    replace_confirming_ = true;   // explicit warning first; nothing has changed yet
    return true;
  }
  uint8_t held = 0;
  if (SlotReuse::mark(mini_acid_, slot, &held) != SlotReuse::MarkResult::Marked) {
    UI::showToast("CANNOT ALLOW THIS SLOT", 1000);
    return true;
  }
  const auto preview = SlotReuse::preview(mini_acid_);
  GP_PROBE("R-allow");
  const int bars = GroovePuterState::requestedPhraseBars();
  char message[40];
  if (preview.longestAfter >= bars) {
    std::snprintf(message, sizeof(message), "ALLOWED: %dB POSSIBLE", bars);
  } else {
    std::snprintf(message, sizeof(message), "ALLOWED, %dB NOT YET", bars);
  }
  UI::showToast(message, 1300);
  return true;
}

bool PhrasePage::handleReplaceEvent(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return false;
  if (replace_confirming_) {
    if (UIInput::isConfirm(ui_event)) {
      replace_confirmed_ = true;
      replace_confirming_ = false;
      return replaceEnter();
    }
    if (isLeaveKey(ui_event)) {
      replace_confirming_ = false;
      UI::showToast("CANCELED", 700);
      return true;
    }
    return true;   // modal: swallow everything else
  }
  const bool plain = !ui_event.ctrl && !ui_event.alt && !ui_event.meta;
  const char lower = ui_event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(ui_event.key)))
      : 0;
  if (isLeaveKey(ui_event) || (plain && lower == 'r')) {
    replaceLeave();
    return true;
  }
  const int nav = UIInput::navCode(ui_event);
  int cursor = replace_cursor_;
  if (nav == GROOVEPUTER_LEFT) cursor -= 1;
  else if (nav == GROOVEPUTER_RIGHT) cursor += 1;
  else if (nav == GROOVEPUTER_UP) cursor -= Bank<SynthPattern>::kPatterns;
  else if (nav == GROOVEPUTER_DOWN) cursor += Bank<SynthPattern>::kPatterns;
  if (cursor != replace_cursor_) {
    replace_cursor_ = static_cast<uint8_t>(
        ((cursor % kPatternsPerPage) + kPatternsPerPage) % kPatternsPerPage);
    return true;
  }
  if (UIInput::isConfirm(ui_event)) return replaceEnter();
  return false;
}

void PhrasePage::drawReplaceView(IGfx& gfx) {
  const PhrasePalette palette = paletteForStyle(UI::currentStyle);
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  UI::drawStandardHeader(gfx, mini_acid_, "ALLOW REPLACEMENT");

  const int x = Layout::COL_1;
  const int width = Layout::CONTENT.w - Layout::CONTENT_PAD_X * 2;
  char line[96];

  if (replace_confirming_) {
    gfx.setTextColor(palette.accent);
    std::snprintf(line, sizeof(line), "ALLOW REPLACEMENT OF SLOT %d?",
                  static_cast<int>(replace_cursor_) + 1);
    gfx.drawText(x, LayoutManager::lineY(1), line);
    gfx.setTextColor(palette.text);
    gfx.drawText(x, LayoutManager::lineY(2), "THE NEXT TAKE OR GROW MAY");
    gfx.drawText(x, LayoutManager::lineY(3), "REPLACE ITS CONTENT.");
    gfx.setTextColor(palette.warning);
    gfx.drawText(x, LayoutManager::lineY(4), "AFTER REPLACEMENT UNDO WILL NOT");
    gfx.drawText(x, LayoutManager::lineY(5), "RESTORE THE OLD CONTENT.");
    gfx.setTextColor(palette.dim);
    gfx.drawText(x, LayoutManager::lineY(6), "NOTHING IS ERASED NOW.");
    UI::drawStandardFooter(gfx, "[ENTER]ALLOW  [ESC]CANCEL", "");
    return;
  }

  std::snprintf(line, sizeof(line), "PAGE %d", mini_acid_.currentPageIndex() + 1);
  gfx.setTextColor(palette.dim);
  gfx.drawText(x + width - gfx.textWidth(line), LayoutManager::lineY(0), line);

  constexpr int kGap = 2;
  const int cellW = std::max(9, (width - kGap * (kPatternsPerPage - 1)) / kPatternsPerPage);
  const int cellH = 10;
  const int gridY = LayoutManager::lineY(1);
  char glyphs[kPatternsPerPage];
  for (int slot = 0; slot < kPatternsPerPage; ++slot) {
    glyphs[slot] = replaceGlyph(mini_acid_, scene, slot);
    const int cx = x + slot * (cellW + kGap);
    const bool cursor = slot == replace_cursor_;
    if (glyphs[slot] == '*') {
      gfx.fillRect(cx, gridY, cellW, cellH, palette.accent);
      gfx.setTextColor(palette.background);
    } else {
      gfx.setTextColor(glyphs[slot] == '~' ? palette.text
                     : (glyphs[slot] == '.' ? palette.dim : palette.warning));
    }
    gfx.drawRect(cx, gridY, cellW, cellH, cursor ? palette.text : palette.border);
    char label[2] = {glyphs[slot], 0};
    gfx.drawText(cx + std::max(1, (cellW - gfx.textWidth(label)) / 2), gridY + 1, label);
  }

  gfx.setTextColor(palette.dim);
  gfx.drawText(x, LayoutManager::lineY(0), ". FREE  ~ UNUSED  * ALLOWED");

  const int cursorSlot = std::min<int>(replace_cursor_, kPatternsPerPage - 1);
  const char here = glyphs[cursorSlot];
  if (here == '.') {
    std::snprintf(line, sizeof(line), "SLOT %d: FREE", cursorSlot + 1);
  } else if (here == '*') {
    std::snprintf(line, sizeof(line), "SLOT %d: ALLOWED  ENTER: CANCEL", cursorSlot + 1);
  } else if (here == '~') {
    const bool edited = mini_acid_.reuseMarks().marked(cursorSlot) &&
        SlotReuse::verify(mini_acid_, scene, cursorSlot) == SlotReuse::Verdict::Edited;
    std::snprintf(line, sizeof(line), edited ? "SLOT %d: EDITED, ALLOW AGAIN?"
                                              : "SLOT %d: UNUSED  ENTER: ALLOW",
                  cursorSlot + 1);
  } else {
    std::snprintf(line, sizeof(line), "SLOT %d: HELD BY %s", cursorSlot + 1, replaceHolderName(here));
  }
  gfx.setTextColor(palette.text);
  gfx.drawText(x, LayoutManager::lineY(2), line);

  // Two results, per operation length: what is possible NOW and what becomes possible AFTER the
  // allowed replacement. "Allowed" is not "possible now".
  const auto preview = SlotReuse::preview(mini_acid_);
  const int takeBars = GroovePuterState::requestedPhraseBars();
  // SLOT SPACE only: a YES here means a consecutive run of that length exists; it does not promise
  // that GROW can run (style, edits and an already published cycle are reported by D itself).
  gfx.setTextColor(palette.dim);
  gfx.drawText(x, LayoutManager::lineY(3), "SLOT SPACE:  NOW / AFTER ALLOWED");
  const auto spaceColor = [&](int bars) {
    return preview.longestNow >= bars ? palette.accent
           : (preview.longestAfter >= bars ? palette.text : palette.warning);
  };
  std::snprintf(line, sizeof(line), "TAKE %dB  %s / %s", takeBars,
                yesNo(preview.longestNow >= takeBars), yesNo(preview.longestAfter >= takeBars));
  gfx.setTextColor(spaceColor(takeBars));
  gfx.drawText(x, LayoutManager::lineY(4), line);
  std::snprintf(line, sizeof(line), "GROW 4B  %s / %s     8B  %s / %s",
                yesNo(preview.longestNow >= 4), yesNo(preview.longestAfter >= 4),
                yesNo(preview.longestNow >= 8), yesNo(preview.longestAfter >= 8));
  gfx.setTextColor(spaceColor(4));
  gfx.drawText(x, LayoutManager::lineY(5), line);

  int counts[128] = {};
  for (int slot = 0; slot < kPatternsPerPage; ++slot) {
    const char g = glyphs[slot];
    if (g != '.' && g != '~' && g != '*') ++counts[static_cast<unsigned char>(g)];
  }
  line[0] = 0;
  int shown = 0;
  for (const char g : {'S', 'P', 'C', 'W', 'N', 'M', 'U'}) {
    const int n = counts[static_cast<unsigned char>(g)];
    if (n == 0 || shown >= 3) continue;
    char part[24];
    std::snprintf(part, sizeof(part), "%s%s %d", shown ? "  " : "BLOCKED BY ", replaceHolderName(g), n);
    std::strncat(line, part, sizeof(line) - std::strlen(line) - 1);
    ++shown;
  }
  gfx.setTextColor(palette.dim);
  gfx.drawText(x, LayoutManager::lineY(6),
               shown ? line : "D ALSO CHECKS STYLE, EDITS, CYCLE");

  UI::drawStandardFooter(gfx, "[L/R]MOVE [ENTER]ALLOW", "R/ESC:BACK");
}

bool PhrasePage::handleRoomEvent(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return false;
  const bool plain = !ui_event.ctrl && !ui_event.alt && !ui_event.meta;
  const char lower = ui_event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(ui_event.key)))
      : 0;
  if (isLeaveKey(ui_event) || (plain && lower == 'r')) {
    room_view_ = false;
    return true;
  }
  if (plain && lower == 's') {          // slot by slot: anything the automatic offer leaves out
    room_view_ = false;
    replace_view_ = true;
    replace_cursor_ = 0;
    replace_confirming_ = false;
    replace_confirmed_ = false;
    return true;
  }
  if (!UIInput::isConfirm(ui_event)) return false;
  const int bars = GroovePuterState::requestedPhraseBars();
  const SlotSpace space(mini_acid_, bars, true);
  if (!space.offered || space.autoRun < bars) {
    UI::showToast(space.offered ? "SLOTS ARE SPLIT" : "NOTHING TO REUSE", 1000);
    return true;
  }
  (void)SlotReuse::makeRoom(mini_acid_);
  GP_PROBE("R-room");
  const auto preview = SlotReuse::preview(mini_acid_);
  char message[40];
  std::snprintf(message, sizeof(message), "%d SLOTS IN A ROW", preview.longestAfter);
  UI::showToast(message, 1600);
  room_view_ = false;
  return true;
}

void PhrasePage::drawRoomView(IGfx& gfx) {
  const PhrasePalette palette = paletteForStyle(UI::currentStyle);
  UI::drawStandardHeader(gfx, mini_acid_, "MAKE ROOM");
  const int x = Layout::COL_1;
  char line[64];
  const int bars = GroovePuterState::requestedPhraseBars();
  const SlotSpace space(mini_acid_, bars, true);
  if (space.offered && space.autoRun >= bars) {
    std::snprintf(line, sizeof(line), "REUSE %d UNUSED SLOT%s?", space.offered, space.offered == 1 ? "" : "S");
    gfx.setTextColor(palette.accent);
    gfx.drawText(x, LayoutManager::lineY(1), line);
    gfx.setTextColor(palette.text);
    gfx.drawText(x, LayoutManager::lineY(2), "NOT IN SONG, NOT EDITED BY YOU.");
    std::snprintf(line, sizeof(line), "AFTER REUSE: %d SLOTS IN A ROW", space.autoRun);
    gfx.drawText(x, LayoutManager::lineY(3), line);
    gfx.setTextColor(palette.warning);
    gfx.drawText(x, LayoutManager::lineY(4), "AFTER THAT UNDO WILL NOT");
    gfx.drawText(x, LayoutManager::lineY(5), "RESTORE THEIR OLD CONTENT.");
    gfx.setTextColor(palette.dim);
    gfx.drawText(x, LayoutManager::lineY(6), "[S] CHOOSE SLOTS YOURSELF");
    UI::drawStandardFooter(gfx, "[ENTER]YES  [ESC]NO", "");
    return;
  }
  gfx.setTextColor(palette.accent);
  if (space.inSong)
    std::snprintf(line, sizeof(line), "SONG USES %d SLOT%s", space.inSong, space.inSong == 1 ? "" : "S");
  else
    std::snprintf(line, sizeof(line), "%s", space.offered ? "SLOTS ARE SPLIT" : "NOTHING TO REUSE");
  gfx.drawText(x, LayoutManager::lineY(1), line);
  gfx.setTextColor(palette.text);
  std::snprintf(line, sizeof(line), "NEED %d IN A ROW. BEST RUN %d.", bars, space.autoRun);
  gfx.drawText(x, LayoutManager::lineY(2), line);
  gfx.drawText(x, LayoutManager::lineY(3), "ALT+] NEXT PAGE KEEPS SONG.");
  if (space.inSong) {
    gfx.drawText(x, LayoutManager::lineY(4), "R NEVER REMOVES SONG ROWS.");
    gfx.drawText(x, LayoutManager::lineY(5), "TAB: SONG. CTRL+M REMOVES A ROW.");
  } else {
    gfx.drawText(x, LayoutManager::lineY(4), "OLDER MATERIAL IS NEVER");
    gfx.drawText(x, LayoutManager::lineY(5), "REUSED AUTOMATICALLY.");
  }
  gfx.setTextColor(palette.dim);
  gfx.drawText(x, LayoutManager::lineY(6),
               space.manualRun >= bars ? "[S] CHOOSE SLOTS YOURSELF" : "[S] SEE WHAT HOLDS EACH SLOT");
  UI::drawStandardFooter(gfx, "[S]SLOTS  [ESC]BACK", "");
}

bool PhrasePage::handleProductEvent(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return false;
  cycleProductFocus(0);
  const int nav = UIInput::navCode(ui_event);

  if (nav == GROOVEPUTER_DOWN) {
    cycleProductFocus(1);
    return true;
  }
  if (nav == GROOVEPUTER_UP) {
    cycleProductFocus(-1);
    return true;
  }
  if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
    const int delta = nav == GROOVEPUTER_RIGHT ? 1 : -1;
    switch (product_focus_) {
      case ProductFocus::Length:
        cycleRequestedLength(delta);
        break;
      case ProductFocus::Depth: {
        const auto level = GroovePuterState::cycleGenerationLevel(delta);
        UI::showToast(GroovePuterState::generationStyleName(level), 700);
        break;
      }
      case ProductFocus::To:
        adjustToField(delta);
        break;
      case ProductFocus::Bar:
        cycleProductBar(delta);
        break;
    }
    return true;
  }

  char key = ui_event.key;
  if (!key) return false;
  const char lower = static_cast<char>(
      std::tolower(static_cast<unsigned char>(key)));
  if (key == '\n' || key == '\r') {
    if (product_focus_ == ProductFocus::To) return handleToEnter();
    if (product_focus_ == ProductFocus::Bar) return focusProductBar();
    return true;
  }
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta && lower == 'g') {
    return generatePhraseToSong();
  }
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta && lower == 'd') {
    return growKeptPhrase();
  }
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta && lower == 'r') {
    // Plain R only: Alt/Meta/Ctrl combinations belong to the global handlers (e.g. Alt+R). The
    // performance keyboard is active on PERFORM only, so MATERIAL does not compete for this key.
    room_view_ = true;
    replace_view_ = false;
    replace_confirming_ = false;
    replace_confirmed_ = false;
    replace_cursor_ = 0;
    GP_PROBE("R-open");
    return true;
  }
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta && lower == 'p') {
    const auto level = GroovePuterState::cycleGenerationLevel();
    UI::showToast(GroovePuterState::generationStyleName(level), 1100);
    return true;
  }
  return false;
}

void PhrasePage::selectSlot(int index) {
  selected_slot_ = slotFromIndex(index);
  capture_role_ = defaultRoleForSlot(selected_slot_);
  if (parent_slot_ == selected_slot_) {
    parent_slot_ = slotFromIndex(index + 1);
  }
  preview_bar_ = 0;
  invalidatePreview();
}

void PhrasePage::cycleLength(int delta) {
  static constexpr uint8_t kLengths[] = {1, 2, 4, 8};
  int index = 0;
  for (int i = 0; i < 4; ++i) {
    if (capture_length_ == kLengths[i]) {
      index = i;
      break;
    }
  }
  index = (index + delta + 4) % 4;
  capture_length_ = kLengths[index];

  const Scene& scene = mini_acid_.sceneManager().currentScene();
  const PhraseCore::SlotSummary current =
      PhraseWorkspace::summary(scene, selected_slot_);
  if (!current.valid && preview_bar_ >= capture_length_) preview_bar_ = 0;
}

void PhrasePage::cycleRole(int delta) {
  int value = static_cast<int>(capture_role_) + delta;
  while (value < 0) value += 4;
  while (value >= 4) value -= 4;
  capture_role_ = static_cast<PhraseCore::Role>(value);
}

void PhrasePage::cyclePreviewBar(int delta) {
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  const PhraseCore::SlotSummary current =
      PhraseWorkspace::summary(scene, selected_slot_);
  const int bars = std::max(
      1, static_cast<int>(current.valid ? current.lengthBars : capture_length_));
  int value = static_cast<int>(preview_bar_) + delta;
  while (value < 0) value += bars;
  while (value >= bars) value -= bars;
  preview_bar_ = static_cast<uint8_t>(value);

  if (current.valid && preview_bar_ < cached_preview_bars_) {
    preview_valid_ = bar_preview_valid_[preview_bar_];
    preview_ = bar_previews_[preview_bar_];
  }
}

void PhrasePage::cycleParent(int delta) {
  int value = indexFromSlot(parent_slot_);
  do {
    value += delta;
    parent_slot_ = slotFromIndex(value);
  } while (parent_slot_ == selected_slot_);
}

void PhrasePage::cycleDestinationRow(int delta) {
  int row = static_cast<int>(destination_row_) + delta;
  row = std::clamp(row, 0, Song::kMaxPositions - 1);
  destination_row_ = static_cast<uint8_t>(row);
}

void PhrasePage::invalidatePreview() {
  preview_valid_ = false;
  preview_page_ = -1;
  preview_phrase_id_ = PhraseCore::kNoPhraseId;
  cached_preview_bars_ = 0;
  bar_preview_valid_.fill(false);
}

void PhrasePage::refreshPreview() {
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  const PhraseCore::SlotSummary current =
      PhraseWorkspace::summary(scene, selected_slot_);
  const uint32_t revision =
      GroovePuterState::sceneRevisionSnapshot().currentRevision;
  const int page = mini_acid_.currentPageIndex();

  if (!current.valid) {
    preview_valid_ = false;
    preview_phrase_id_ = PhraseCore::kNoPhraseId;
    preview_revision_ = revision;
    preview_page_ = page;
    cached_preview_bars_ = 0;
    bar_preview_valid_.fill(false);
    return;
  }

  if (preview_bar_ >= current.lengthBars) preview_bar_ = 0;
  const bool cacheMatches =
      preview_phrase_id_ == current.phraseId &&
      preview_revision_ == revision &&
      preview_page_ == page &&
      cached_preview_bars_ == current.lengthBars;

  if (!cacheMatches) {
    bar_preview_valid_.fill(false);
    cached_preview_bars_ =
        std::min<uint8_t>(current.lengthBars, PhraseCore::kMaxBars);
    for (uint8_t bar = 0; bar < cached_preview_bars_; ++bar) {
      bar_preview_valid_[bar] = PhraseWorkspace::barPreview(
          scene, page, selected_slot_, bar, bar_previews_[bar]);
    }
    preview_phrase_id_ = current.phraseId;
    preview_revision_ = revision;
    preview_page_ = page;
  }

  preview_valid_ =
      preview_bar_ < cached_preview_bars_ &&
      bar_preview_valid_[preview_bar_];
  preview_ = preview_valid_ ? bar_previews_[preview_bar_]
                            : PhraseCore::BarPreview{};
}

void PhrasePage::showResult(const char* action,
                            const PhraseCore::Result& result) {
  char message[64];
  if (result) {
    std::snprintf(message, sizeof(message), "%s %s #%u",
                  action,
                  PhraseCore::slotName(result.slot),
                  static_cast<unsigned>(result.phraseId));
  } else {
    std::snprintf(message, sizeof(message), "%s: %s",
                  action, PhraseWorkspace::errorName(result.error));
  }
  UI::showToast(message, result ? 1100 : 1500);
}

bool PhrasePage::captureCurrentRegion() {
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  PhraseWorkspace::CaptureRequest request{};
  request.targetSlot = selected_slot_;
  request.sourceSongSlot =
      static_cast<uint8_t>(std::clamp(scene.activeSongSlot, 0, 1));
  request.startRow = static_cast<uint8_t>(
      std::clamp(mini_acid_.currentSongPosition(), 0,
                 Song::kMaxPositions - 1));
  request.lengthBars = capture_length_;
  request.role = capture_role_;
  request.source = PhraseCore::Source::InternalPattern;
  request.trackMask = PhraseCore::kAllTracks;

  const PhraseCore::Result result = commitPhraseMutation(
      [&](PhraseCore::PhraseBank& preparedBank) {
        return PhraseWorkspace::capturePrepared(scene, request, preparedBank);
      });
  if (result) {
    preview_bar_ = 0;
    const int nextRow = std::min(
        Song::kMaxPositions - 1,
        static_cast<int>(request.startRow) + static_cast<int>(request.lengthBars));
    destination_row_ = static_cast<uint8_t>(nextRow);
    invalidatePreview();
  }
  showResult("CAPTURED", result);
  return true;
}

MaterialTakeOutcome generateMaterialTakeAtRow(MiniAcid& mini_acid,
                                              const AudioGuard& audio_guard,
                                              int songStart,
                                              uint8_t requestedBars) {
  MaterialTakeOutcome out;
  if (!GroovePuterState::legacyGenerationAllowed()) {
    std::snprintf(out.message, sizeof(out.message), "%s", UI::kGenerationOffMessage);
    return out;
  }
  const GeneratedPhraseSong::Result result = GeneratedPhraseSong::generate(
      mini_acid, requestedBars, songStart,
      [&](auto&& operation) {
        if (audio_guard) {
          audio_guard(std::forward<decltype(operation)>(operation));
        } else {
          operation();
        }
      });

  GP_PROBE("G");
  if (!result) {
    const bool typedRejection =
        result.status == GeneratedPhraseSong::LifecycleStatus::Failed &&
        result.p1r.usedP1r &&
        result.p1r.executionStatus ==
            GroovePuterRhythm::PhraseExecutionStatus::Rejected;
    if (typedRejection) {
      GroovePuterState::publishGeneratedPhraseTypedRejection(requestedBars);
    } else {
      GroovePuterState::publishGeneratedPhraseExecutionFailure(requestedBars);
    }
    LOG_WARN_UI("Generated Phrase -> Song failed at TO=%d: %s",
                songStart + 1, GeneratedPhraseSong::statusText(result));
    // House can grow a fresh 4B take even though direct 8B is unavailable.
    // Keep the requested length and the existing Song intact on refusal.
    const auto& genre = mini_acid.sceneManager().currentScene().genre;
    if (typedRejection && requestedBars == 8 &&
        genre.generativeMode == static_cast<uint8_t>(GenerativeMode::House)) {
      std::snprintf(out.message, sizeof(out.message), "HOUSE 8B: SET 4B P3, G THEN D");
      out.toastMs = 3000;
      return out;
    }
    if (result.phrase.error == PhraseGenerator::PhraseError::NoContiguousPatternSlots) {
      SlotSpace(mini_acid, requestedBars).explain(out.message, sizeof(out.message), requestedBars, false);
      out.toastMs = 1800;
    } else {
      std::snprintf(out.message, sizeof(out.message), "%s", GeneratedPhraseSong::statusText(result));
      out.toastMs = 1600;
    }
    return out;
  }

  const PhraseGenerator::PhraseResult& phraseResult = result.phrase;
  const int firstGlobal = phraseResult.firstGlobalPattern;
  const int pageIndex = firstGlobal >= 0 ? songPatternPage(firstGlobal) : -1;
  const int firstLocalSlot = firstGlobal >= 0
      ? songPatternBank(firstGlobal) * Bank<SynthPattern>::kPatterns +
            songPatternIndexInBank(firstGlobal)
      : -1;
  const int songSlot = std::clamp(
      mini_acid.sceneManager().currentScene().activeSongSlot, 0, 1);
  GroovePuterState::publishGeneratedPhraseAccepted(
      requestedBars,
      static_cast<uint8_t>(phraseResult.bars),
      songSlot,
      pageIndex,
      firstLocalSlot,
      phraseResult.songStart,
      result.p1r.usedP1r,
      result.status == GeneratedPhraseSong::LifecycleStatus::PendingNextBar,
      result.p1r.phraseGenerationIdentity,
      static_cast<uint8_t>(result.p1r.progression),
      result.p1r.harmonicEventPositions);
  out.ok = true;
  out.bars = static_cast<int>(phraseResult.bars);
  out.songStart = phraseResult.songStart;
  out.songSlot = songSlot;
  out.pending = result.status == GeneratedPhraseSong::LifecycleStatus::PendingNextBar;
  LOG_INFO_UI("Generated %dB phrase -> Song rows %d..%d page=%d firstPattern=%d status=%s",
              phraseResult.bars,
              phraseResult.songStart + 1,
              phraseResult.songStart + phraseResult.bars,
              mini_acid.currentPageIndex() + 1,
              phraseResult.firstGlobalPattern,
              GeneratedPhraseSong::statusText(result));
  return out;
}

bool PhrasePage::generatePhraseToSong() {
  if (UI::rejectLegacyGeneration()) return true;
  const int songStart = core_mode_
      ? static_cast<int>(destination_row_)
      : resolvedToRow();
  const uint8_t requestedBars = GroovePuterState::requestedPhraseBars();
  const MaterialTakeOutcome out =
      generateMaterialTakeAtRow(mini_acid_, audio_guard_, songStart, requestedBars);
  if (!out.ok) {
    UI::showToast(out.message, out.toastMs);
    return true;
  }

  product_bar_cursor_ = 0;
  preview_bar_ = 0;
  invalidatePreview();

  char message[64];
  if (core_mode_) {
    const int nextRow = std::min(
        Song::kMaxPositions - 1,
        static_cast<int>(songStart) + static_cast<uint8_t>(out.bars));
    destination_row_ = static_cast<uint8_t>(nextRow);
    if (out.pending) {
      std::snprintf(message, sizeof(message), "%dB NEW -> NEXT BAR %d-%d",
                    static_cast<uint8_t>(out.bars),
                    out.songStart + 1,
                    out.songStart + static_cast<uint8_t>(out.bars));
    } else {
      std::snprintf(message, sizeof(message), "%dB NEW -> SONG %d-%d",
                    static_cast<uint8_t>(out.bars),
                    out.songStart + 1,
                    out.songStart + static_cast<uint8_t>(out.bars));
    }
    UI::showToast(message, 1600);
  } else {
    placement_mode_ = PlacementMode::Append;
    explicit_row_ = 0;
    std::snprintf(message, sizeof(message), "NEW TAKE %dB -> %c%d-%d",
                  static_cast<uint8_t>(out.bars), static_cast<char>('A' + out.songSlot),
                  out.songStart + 1,
                  out.songStart + static_cast<uint8_t>(out.bars));
    UI::showToast(message, 1500);
  }
  return true;
}

bool PhrasePage::deriveFromParent() {
  PhraseWorkspace::DeriveRequest request{};
  request.targetSlot = selected_slot_;
  request.parentSlot = parent_slot_;
  request.role = capture_role_;
  const PhraseCore::Result result = commitPhraseMutation(
      [&](PhraseCore::PhraseBank& preparedBank) {
        return PhraseWorkspace::derivePrepared(request, preparedBank);
      });
  if (result) {
    preview_bar_ = 0;
    invalidatePreview();
  }
  showResult("DERIVED", result);
  return true;
}

bool PhrasePage::writeToCurrentRow(bool overwrite) {
  const Scene& scene = mini_acid_.sceneManager().currentScene();
  const PhraseCore::SlotSummary source =
      PhraseWorkspace::summary(scene, selected_slot_);
  PhraseWorkspace::WriteRequest request{};
  request.sourceSlot = selected_slot_;
  request.destinationSongSlot =
      static_cast<uint8_t>(std::clamp(scene.activeSongSlot, 0, 1));
  request.startRow = destination_row_;
  request.overwrite = overwrite;

  const PhraseCore::Result result = commitSongMutation(
      [&](Song& preparedSong) {
        return PhraseWorkspace::writeToSongPrepared(
            scene.phraseBank, request, preparedSong);
      });
  if (result) {
    if (!overwrite && source.valid) {
      const int nextRow = std::min(
          Song::kMaxPositions - 1,
          static_cast<int>(request.startRow) + static_cast<int>(source.lengthBars));
      destination_row_ = static_cast<uint8_t>(nextRow);
    }
    invalidatePreview();
  }
  showResult(overwrite ? "REPLACED" : "INSERTED", result);
  return true;
}

bool PhrasePage::clearCurrentSlot() {
  const PhraseCore::Result result = commitPhraseMutation(
      [&](PhraseCore::PhraseBank& preparedBank) {
        return PhraseWorkspace::clearPrepared(selected_slot_, preparedBank);
      });
  if (result) {
    preview_bar_ = 0;
    invalidatePreview();
  }
  showResult("CLEAR", result);
  return true;
}

bool PhrasePage::undoPreparedOwnedState() {
  using GroovePuterUndo::PhraseUndoPayload;
  using GroovePuterUndo::SongUndoPayload;
  using GroovePuterUndo::UndoKind;
  using GroovePuterUndo::UndoResult;

  auto& owner = GroovePuterUndo::undoOwner();
  if (!owner.hasUndo()) return false;

  if (owner.kind() == UndoKind::Generation &&
      GeneratedPhraseSong::ownsCurrentUndoReceipt()) {
    const UndoResult result = GeneratedPhraseSong::undoLastGeneratedPhrase(
        mini_acid_,
        [&](auto&& operation) {
          if (audio_guard_) {
            audio_guard_(std::forward<decltype(operation)>(operation));
          } else {
            operation();
          }
        });
    if (result == UndoResult::Restored) {
      invalidatePreview();
      GP_PROBE("UNDO");
      UI::showToast("UNDO: MATERIAL", 1000);
      return true;
    }
    if (result == UndoResult::TargetUnavailable) {
      UI::showToast(mini_acid_.isPlaying()
                        ? "UNDO: STOP OR WAIT"
                        : "UNDO: RETURN PAGE",
                    1200);
      return true;
    }
    return result == UndoResult::Expired;
  }

  if (owner.kind() == UndoKind::Phrase) {
    const bool redo = owner.nextIsRedo();
    const UndoResult result = owner.togglePrepared<PhraseUndoPayload>(
        UndoKind::Phrase,
        [&](const PhraseUndoPayload& receipt) {
          return GroovePuterUndo::phraseUndoTargetAvailable(
              mini_acid_.sceneManager(), receipt);
        },
        [&](PhraseUndoPayload& receipt) {
          const auto exchange = [&]() {
            GroovePuterUndo::exchangePhraseUndo(
                mini_acid_.sceneManager(), receipt);
          };
          if (audio_guard_) audio_guard_(exchange);
          else exchange();
        });
    if (result == UndoResult::Restored) {
      invalidatePreview();
      UI::showToast(redo ? "REDO: MATERIAL" : "UNDO: MATERIAL", 900);
      return true;
    }
    if (result == UndoResult::ContextUnavailable ||
        result == UndoResult::TargetUnavailable) {
      return false;
    }
    return result == UndoResult::Expired;
  }

  if (owner.kind() == UndoKind::Song) {
    // A copy also restores runtime pattern slots and the loop in SONG.
    SongUndoPayload retained{};
    if (owner.read(UndoKind::Song, retained) && retained.copy.active()) return false;
    const bool redo = owner.nextIsRedo();
    const UndoResult result = owner.togglePrepared<SongUndoPayload>(
        UndoKind::Song,
        [&](const SongUndoPayload& receipt) {
          return GroovePuterUndo::songUndoTargetAvailable(
              mini_acid_.sceneManager(), receipt);
        },
        [&](SongUndoPayload& receipt) {
          const auto exchange = [&]() {
            GroovePuterUndo::exchangeSongUndo(
                mini_acid_.sceneManager(), receipt);
          };
          if (audio_guard_) audio_guard_(exchange);
          else exchange();
        });
    if (result == UndoResult::Restored) {
      invalidatePreview();
      UI::showToast(redo ? "REDO: SONG" : "UNDO: SONG", 900);
      return true;
    }
    if (result == UndoResult::ContextUnavailable ||
        result == UndoResult::TargetUnavailable) {
      return false;
    }
    return result == UndoResult::Expired;
  }

  return false;
}

void PhrasePage::draw(IGfx& gfx) {
  if (!core_mode_) {
    if (room_view_) drawRoomView(gfx);
    else if (replace_view_) drawReplaceView(gfx);
    else drawProductView(gfx);
    return;
  }

  const Scene& scene = mini_acid_.sceneManager().currentScene();
  const PhraseCore::SlotSummary current =
      PhraseWorkspace::summary(scene, selected_slot_);
  refreshPreview();

  const auto palette = UI::arrangementStyle();
  UI::drawStandardHeader(gfx, mini_acid_, "MATERIAL BANK");

  const int x = Layout::COL_1;
  const int width = Layout::CONTENT.w - Layout::CONTENT_PAD_X * 2;
  const int slotY = LayoutManager::lineY(0);
  constexpr int kGap = 3;
  const int slotWidth = (width - kGap * 3) / 4;

  for (int i = 0; i < PhraseCore::kSlotCount; ++i) {
    const PhraseCore::SlotId slot = slotFromIndex(i);
    const PhraseCore::SlotSummary summary =
        PhraseWorkspace::summary(scene, slot);
    const int slotX = x + i * (slotWidth + kGap);
    const bool selected = slot == selected_slot_;
    if (selected)
      gfx.fillRect(slotX, slotY, slotWidth, 14, palette.cursor);
    else
      gfx.drawRect(slotX, slotY, slotWidth, 14, palette.rule);

    char label[16];
    std::snprintf(label, sizeof(label), "%s %s", PhraseCore::slotName(slot),
                  summary.valid ? roleShort(summary.role) : "--");
    const auto ink = selected ? palette.background :
                     summary.valid ? palette.text : palette.secondary;
    gfx.setTextColor(ink);
    gfx.drawText(slotX + 11, slotY + 4, label);
    if (summary.valid)
      gfx.fillRect(slotX + 4, slotY + 5, 4, 4, ink);
    else
      gfx.drawRect(slotX + 4, slotY + 5, 4, 4, ink);
  }

  char line[96];
  const int summaryY = slotY + 18;
  const int contextY = summaryY + 11;
  const int songSlot = std::clamp(scene.activeSongSlot, 0, 1);
  const int captureStart = std::clamp(mini_acid_.currentSongPosition(), 0,
                                      Song::kMaxPositions - 1);
  const char songName = static_cast<char>('A' + songSlot);
  const int destination = static_cast<int>(destination_row_) + 1;
  if (current.valid) {
    std::snprintf(line, sizeof(line), "%u %s",
                  static_cast<unsigned>(current.lengthBars),
                  current.lengthBars == 1 ? "BAR" : "BARS");
    gfx.setTextColor(palette.text);
    gfx.drawText(x, summaryY, line);
    std::snprintf(line, sizeof(line), "TO %c%d", songName, destination);
    gfx.drawText(x + 78, summaryY, line);
    const char* ownership = current.mutableBacking ? "REF LINKED" : storageBadge(current);
    gfx.setTextColor(palette.ink);
    gfx.drawText(x + width - gfx.textWidth(ownership), summaryY, ownership);
  } else {
    std::snprintf(line, sizeof(line), "FROM:%c%d DERIVE:%s  TO:%c%d",
                  songName, captureStart + 1, PhraseCore::slotName(parent_slot_),
                  songName, destination);
    gfx.setTextColor(palette.text);
    gfx.drawText(x, summaryY, line);
  }

  // Keep operational settings visible. Holding H exposes the reference IDs
  // and the track mask in the same space, without hiding the destination.
  gfx.setTextColor(palette.secondary);
  if (current.valid && UI::isHintOverlayActive()) {
    char tracks[20];
    formatTrackMask(current.trackMask, tracks, sizeof(tracks));
    std::snprintf(line, sizeof(line), "ID:%u P:%u %s  TO:%c%d",
                  static_cast<unsigned>(current.phraseId),
                  static_cast<unsigned>(current.parentId),
                  tracks, songName, destination);
  } else {
    std::snprintf(line, sizeof(line), "CAP %uB %s  P:%s",
                  static_cast<unsigned>(capture_length_),
                  roleShort(capture_role_),
                  PhraseCore::slotName(parent_slot_));
    const char* source = current.valid ? sourceShort(current.source) : "EMPTY SLOT";
    gfx.drawText(x + width - gfx.textWidth(source), contextY, source);
  }
  gfx.drawText(x, contextY, line);
  gfx.drawLine(x, contextY + 10, x + width - 1, contextY + 10, palette.divider);

  const int bars = std::min<int>(current.valid ? current.lengthBars : capture_length_,
                                 PhraseCore::kMaxBars);
  const PhraseShape shape{palette, contextY + 14, 12, bars, x + 45};
  shape.drawPhraseShape(gfx, preview_bar_, -1, false, true, current.valid);
  if (current.valid) {
    for (int bar = 0; bar < bars; ++bar) {
      const auto& preview = bar_previews_[bar];
      if (bar_preview_valid_[bar])
        shape.drawBar(gfx, bar, preview.synthAMask, preview.synthBMask,
                      preview.drumMask, preview.resolvedMask, preview.energy);
      else
        shape.drawBar(gfx, bar, 0, 0, 0, 0);
    }
    if (preview_valid_) {
      gfx.setTextColor(palette.secondary);
      for (int track = 0; track < PhraseCore::kTrackCount; ++track) {
        char ref[12];
        formatPatternRef(preview_.patternRefs[track], ref, sizeof(ref));
        gfx.drawText(x + 17, shape.y + (track + 1) * shape.pitch, ref);
      }
    }
  } else {
    gfx.setTextColor(palette.secondary);
    gfx.drawText(x, shape.y, "BARS");
    if (captureStart + bars <= scene.songs[songSlot].length) {
      std::snprintf(line, sizeof(line), "CAPTURE %c%02d-%c%02d", songName,
                    captureStart + 1, songName, captureStart + bars);
      gfx.setTextColor(palette.ink);
    } else {
      std::snprintf(line, sizeof(line), "PAST SONG END  UP/DN LENGTH");
      gfx.setTextColor(palette.warning);
    }
    gfx.drawText(x + (width - gfx.textWidth(line)) / 2, shape.y + 25, line);
  }

  UI::publishShellInfo("ENT CAPTURE", current.valid ? "W INSERT" : "P PARENT");
  UI::drawStandardFooter(gfx,
                         "1-4:SLOT [L/R]BAR [U/D]LEN",
                         "ENT CAPTURE D DERIVE W INSERT");
}

bool PhrasePage::handleEvent(UIEvent& ui_event) {
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_UNDO) {
    return undoPreparedOwnedState();
  }
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) return false;

  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    if (UIInput::isTab(ui_event)) {
      // On a focused live bar, Tab opens SONG on that bar's row (context row+1).
      const auto& accepted = GroovePuterState::generatedPhraseProductState().accepted;
      if (product_focus_ == ProductFocus::Bar && accepted.valid &&
          product_bar_cursor_ < accepted.bars) {
        const int row = static_cast<int>(accepted.songStart) + product_bar_cursor_;
        requestPageTransition(WorkflowPages::kArrange, row + 1);
      } else {
        requestPageTransition(WorkflowPages::kArrange);
      }
      return true;
    }
    // [ / ] are left to the workflow page navigation (0.9.17): swallowing
    // them here left MATERIAL BANK without a key to reach it.
  }

  if (!core_mode_ && room_view_) return handleRoomEvent(ui_event);
  if (!core_mode_ && replace_view_) return handleReplaceEvent(ui_event);
  if (!core_mode_) return handleProductEvent(ui_event);

  const int nav = UIInput::navCode(ui_event);

  if (ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    if (nav == GROOVEPUTER_LEFT) {
      cycleDestinationRow(-1);
      return true;
    }
    if (nav == GROOVEPUTER_RIGHT) {
      cycleDestinationRow(1);
      return true;
    }
    if (nav == GROOVEPUTER_UP) {
      cycleDestinationRow(-8);
      return true;
    }
    if (nav == GROOVEPUTER_DOWN) {
      cycleDestinationRow(8);
      return true;
    }
  }

  if (nav == GROOVEPUTER_UP) {
    cycleLength(1);
    return true;
  }
  if (nav == GROOVEPUTER_DOWN) {
    cycleLength(-1);
    return true;
  }
  if (nav == GROOVEPUTER_LEFT) {
    cyclePreviewBar(-1);
    return true;
  }
  if (nav == GROOVEPUTER_RIGHT) {
    cyclePreviewBar(1);
    return true;
  }

  char key = ui_event.key;
  if (!key) return false;
  const char lower = static_cast<char>(
      std::tolower(static_cast<unsigned char>(key)));

  if (!ui_event.ctrl && key >= '1' && key <= '4') {
    selectSlot(key - '1');
    return true;
  }
  if (key == '\n' || key == '\r') return captureCurrentRegion();
  if (key == '\b' || key == 0x7F) return clearCurrentSlot();
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta && lower == 'g') {
    return generatePhraseToSong();
  }

  switch (lower) {
    case 'r': cycleRole(1); return true;
    case 'p': cycleParent(1); return true;
    case 'd': return deriveFromParent();
    case 'w': return writeToCurrentRow(ui_event.alt);
    default: break;
  }
  return false;
}

const std::string& PhrasePage::getTitle() const {
  return title_;
}

GroovePuterUndo::UndoResult undoLastMaterialTake(MiniAcid& mini_acid,
                                                 const AudioGuard& audio_guard) {
  return GeneratedPhraseSong::undoLastGeneratedPhrase(
      mini_acid,
      [&](auto&& operation) {
        if (audio_guard) audio_guard(std::forward<decltype(operation)>(operation));
        else operation();
      });
}

bool materialTakeUndoOwned() {
  return GeneratedPhraseSong::ownsCurrentUndoReceipt();
}
