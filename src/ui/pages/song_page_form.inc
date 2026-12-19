// SONG -> FORM (F): an energy curve that inserts ordinary Song rows after the
// source block. Plan: docs/superpowers/plans/2026-10-08-0918-energy-curve.md.
// Included at the end of song_page.cpp.

namespace {
const char* formEnergyMeaning(uint8_t energy) {
  switch (energy) {
    case 0: return "E0 SILENCE";
    case 1: return "E1 DRUMS";
    case 2: return "E2 DRUMS+BASS";
    case 3: return "E3 +LEAD WITH SPACE";
    case 4: return "E4 FULL";
    case 5: return "E5 A+B";
    case 6: return "E6 DR+B";
    default: return "";
  }
}

bool formRowHasMaterial(const Song& song, int row) {
  for (int t = 0; t < SongPosition::kTrackCount; ++t) {
    if (song.positions[row].patterns[t] >= 0) return true;
  }
  return false;
}
}  // namespace

// Source = the selected rows (up to 8), else the run of rows with material
// at the cursor (up to 8): normally the TAKE the cursor is on. On an empty row
// (typically just below the TAKE, or after a previous insert) the nearest TAKE
// above the cursor is used, so the curve lands after what the user sees.
void SongPage::formSourceBlock(int& first, int& count) const {
  const Song& song = mini_acid_.sceneManager().currentScene().songs[
      mini_acid_.activeSongSlot()];
  const int length = song.length < 1 ? 1 : song.length;
  if (has_selection_) {
    int minRow, maxRow, minTrack, maxTrack;
    getSelectionBounds(minRow, maxRow, minTrack, maxTrack);
    first = std::max(0, std::min(minRow, length - 1));
    count = std::max(1, std::min<int>(maxRow - first + 1, EnergyCurve::kMaxSourceRows));
    count = std::min(count, length - first);
    return;
  }
  first = std::max(0, std::min(cursorRow(), length - 1));
  count = 1;
  if (!formRowHasMaterial(song, first)) {
    int last = first;
    while (last > 0 && !formRowHasMaterial(song, last)) --last;
    if (!formRowHasMaterial(song, last)) return;  // nothing above: NoSource
    first = last;
    while (count < EnergyCurve::kMaxSourceRows && first > 0 &&
           formRowHasMaterial(song, first - 1)) {
      --first;
      ++count;
    }
    return;
  }
  while (count < EnergyCurve::kMaxSourceRows && first + count < length &&
         formRowHasMaterial(song, first + count)) {
    ++count;
  }
}

bool SongPage::applyForm() {
  int first = 0, count = 1;
  formSourceBlock(first, count);
  const int insertAt = first + count;
  EnergyCurve::Status status = EnergyCurve::Status::BadRange;
  const bool committed = commitSongMutation([&](Song& song) {
    status = EnergyCurve::apply(song, form_curve_, first, count, insertAt);
  });
  if (!committed) {
    if (status != EnergyCurve::Status::Ok) {
      showToast(EnergyCurve::statusText(status), 1200);
    }
    return true;
  }
  char toast[40];
  std::snprintf(toast, sizeof(toast), "FORM: %u BARS AT ROW %d  CTRL+Z",
                static_cast<unsigned>(EnergyCurve::totalBars(form_curve_)),
                insertAt + 1);
  showToast(toast, 1600);
  // Show the result where it now lives: the GRID, cursor on the first new row.
  form_view_ = false;
  clearSelection();
  moveCursorToRow(insertAt);
  return true;
}

bool SongPage::handleFormEvent(UIEvent& ui_event) {
  EnergyCurve::Curve& curve = form_curve_;
  if (curve.count == 0) curve = EnergyCurve::presetCurve(EnergyCurve::Preset::Wave);
  if (form_section_ >= curve.count) form_section_ = curve.count - 1;
  EnergyCurve::Section& section = curve.sections[form_section_];

  if (ui_event.scancode == GROOVEPUTER_ESCAPE || ui_event.key == 0x1B ||
      ui_event.key == '`') {
    form_view_ = false;
    return true;
  }
  if (UIInput::isLeft(ui_event)) {
    if (form_section_ > 0) --form_section_;
    return true;
  }
  if (UIInput::isRight(ui_event)) {
    if (form_section_ + 1 < curve.count) ++form_section_;
    return true;
  }
  if (UIInput::isUp(ui_event)) {
    const uint8_t rank = EnergyCurve::energyRank(section.energy);
    if (rank + 1 < EnergyCurve::kEnergyLevels) {
      section.energy = EnergyCurve::energyAtRank(rank + 1);
      form_is_genre_ = false;
      form_is_custom_ = true;
    }
    return true;
  }
  if (UIInput::isDown(ui_event)) {
    const uint8_t rank = EnergyCurve::energyRank(section.energy);
    if (rank > 0) {
      section.energy = EnergyCurve::energyAtRank(rank - 1);
      form_is_genre_ = false;
      form_is_custom_ = true;
    }
    return true;
  }
  const char key = static_cast<char>(
      std::tolower(static_cast<unsigned char>(ui_event.key)));
  if (key == '\n' || key == '\r') {
    section.bars = section.bars == 4 ? 8 : 4;
    form_is_genre_ = false;
    form_is_custom_ = true;
    return true;
  }
  if (key == 'n') {  // a new section after this one, same energy and length
    if (curve.count >= EnergyCurve::kMaxSections) {
      showToast("8 SECTIONS MAX", 800);
      return true;
    }
    for (int i = curve.count; i > form_section_ + 1; --i) curve.sections[i] = curve.sections[i - 1];
    curve.sections[form_section_ + 1] = section;
    ++curve.count;
    ++form_section_;
    form_is_genre_ = false;
    form_is_custom_ = true;
    return true;
  }
  if (key == '\b' || key == 0x7F) {
    if (curve.count <= 1) return true;
    for (int i = form_section_; i + 1 < curve.count; ++i) curve.sections[i] = curve.sections[i + 1];
    --curve.count;
    if (form_section_ >= curve.count) form_section_ = curve.count - 1;
    form_is_genre_ = false;
    form_is_custom_ = true;
    return true;
  }
  if (key >= '1' && key <= '8') {
    const auto preset = static_cast<EnergyCurve::Preset>(key - '1');
    curve = EnergyCurve::presetCurve(preset);
    form_section_ = 0;
    form_preset_ = preset;
    form_is_genre_ = false;
    form_is_custom_ = false;
    showToast(EnergyCurve::presetName(preset), 600);
    return true;
  }
  if (key == 'g') return applyForm();
  if (ui_event.ctrl || ui_event.alt || ui_event.meta) return false;
  if (key == 'p') {
    const auto level = GroovePuterState::cycleGenerationLevel();
    showToast(GroovePuterState::generationStyleName(level), 700);
    return true;
  }
  // Space, page keys and the rest stay global.
  return false;
}

void SongPage::drawForm(IGfx& gfx) {
  UI::drawStandardHeader(gfx, mini_acid_, "SONG FORM");
  char formLabel[16];
  const char* label = form_is_custom_ ? "CUSTOM" : "WAVE";
  if (form_is_genre_) {
    const auto mode = static_cast<GenerativeMode>(form_genre_);
    const char* genre = GenreManager::generativeModeName(mode);
    label = genre ? genre : "GENRE";
  } else if (!form_is_custom_) {
    label = EnergyCurve::presetName(form_preset_);
  }
  std::snprintf(formLabel, sizeof(formLabel), "%.15s", label);
  for (char* c = formLabel; *c; ++c)
    *c = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
  LayoutManager::clearContent(gfx);
  const auto palette = UI::themePalette();
  const EnergyCurve::Curve& curve = form_curve_;

  int first = 0, count = 1;
  formSourceBlock(first, count);
  char line[48];
  const Song& song = mini_acid_.sceneManager().currentScene().songs[
      mini_acid_.activeSongSlot()];
  bool anySource = false;
  for (int r = first; r < first + count; ++r) anySource = anySource || formRowHasMaterial(song, r);
  if (anySource) {
    std::snprintf(line, sizeof(line), "%s  SRC %d-%d >%d  %uB",
                  formLabel, first + 1, first + count, first + count + 1,
                  static_cast<unsigned>(EnergyCurve::totalBars(curve)));
  } else {
    std::snprintf(line, sizeof(line), "%s  SRC --  GENRE > TAKE", formLabel);
  }
  gfx.setTextColor(anySource ? palette.secondary : palette.warning);
  gfx.drawText(Layout::COL_1, LayoutManager::lineY(0), line);

  // One column per section: height = energy, width ~ bars.
  const int top = LayoutManager::lineY(1);
  const int bottom = LayoutManager::lineY(5) + Layout::LINE_HEIGHT - 2;
  const int height = std::max(8, bottom - top);
  const int left = Layout::COL_1;
  const int width = Layout::CONTENT.w - Layout::CONTENT_PAD_X * 2;
  const int unitBars = std::max<int>(1, EnergyCurve::totalBars(curve));
  int x = left;
  for (uint8_t i = 0; i < curve.count; ++i) {
    const EnergyCurve::Section& s = curve.sections[i];
    const int w = std::max(6, (width * s.bars) / unitBars);
    const bool selected = i == form_section_;
    const int barH = s.energy == 0 ? 2
        : (height * EnergyCurve::energyRank(s.energy)) / (EnergyCurve::kEnergyLevels - 1);
    gfx.drawRect(x, top, w - 2, height, selected ? palette.focus : palette.dim);
    gfx.fillRect(x + 1, top + height - barH, w - 4, barH,
                 selected ? palette.accent : palette.secondary);
    char label[6];
    std::snprintf(label, sizeof(label), "%u", static_cast<unsigned>(s.bars));
    gfx.setTextColor(selected ? palette.text : palette.dim);
    gfx.drawText(x + 2, top + 2, label);
    x += w;
  }

  if (form_section_ < curve.count) {
    gfx.setTextColor(palette.text);
    gfx.drawText(Layout::COL_1, LayoutManager::lineY(6),
                 formEnergyMeaning(curve.sections[form_section_].energy));
  }
  // Summary: the applied genre and style (what new takes use now) and the tracks
  // the source holds.
  const GenerativeMode genre = mini_acid_.genreManager().generativeMode();
  const char* style = GroovePuterState::generationStyleName(
      GroovePuterState::currentGenerationLevel());
  char tracks[8] = "";
  static const char kTrackLetter[] = {'A', 'B', 'D', 'V'};
  size_t used = 0;
  for (int t = 0; t < SongPosition::kTrackCount && t < 4; ++t) {
    bool present = false;
    for (int r = first; r < first + count; ++r) present = present || song.positions[r].patterns[t] >= 0;
    if (present && used + 1 < sizeof(tracks)) tracks[used++] = kTrackLetter[t];
  }
  tracks[used] = '\0';
  std::snprintf(line, sizeof(line), "%s %s  SRC %s",
                GenreManager::generativeModeName(genre), style,
                used > 0 ? tracks : "--");
  gfx.setTextColor(palette.secondary);
  gfx.drawText(Layout::COL_1, LayoutManager::lineY(7), line);

  UI::drawStandardFooter(gfx, "[UD]ENERGY [LR]SECT G:INSERT",
                         "P:STYLE 1-8 N BS F:GRID");
}

bool SongPage::recordTrackMute() { return TakeUi::grid.placing; }

bool SongPage::handlePlacement(UIEvent& event) {
  auto& ui = TakeUi::grid;
  if (event.event_type != GROOVEPUTER_KEY_DOWN) return true;
  if (event.key == 27 || event.key == '`' || event.scancode == GROOVEPUTER_ESCAPE) {
    if (ui.confirmOverwrite) {
      ui.confirmOverwrite = false;
      return true;
    }
    ui.placing = false;
    requestPageTransition(WorkflowPages::kGenre);
  } else if (UIInput::isConfirm(event)) {
    const auto result = TakeUi::prepareTakeEdit(mini_acid_, [&] {
      return GeneratedPhraseSong::placeTakeDraft(mini_acid_, ui.take_session_,
          ui.take_kept_mask_, ui.row, [&](auto&& fn) { withAudioGuard(std::forward<decltype(fn)>(fn)); },
          ui.confirmOverwrite);
    });
    ui.confirmOverwrite = result == GeneratedPhraseSong::TakeRerollStatus::RowOccupied;
    if (ui.confirmOverwrite) return true;
    if (result != GeneratedPhraseSong::TakeRerollStatus::Applied) {
      showToast(TakeUi::message(result), 1200);
      return true;
    }
    mini_acid_.setSongMode(ui.savedSongMode);
    form_view_ = false;
    clearSelection();
    moveCursorToRow(ui.row);
    ui = {};
    showToast("TAKE SAVED  CTRL+Z", 1200);
  } else if (!ui.confirmOverwrite) {
    const int step = UIInput::isUp(event) ? -1 : UIInput::isDown(event) ? 1 :
                     UIInput::isLeft(event) ? -8 : UIInput::isRight(event) ? 8 : 0;
    ui.row = std::clamp(ui.row + step, 0, Song::kMaxPositions - 1);
  }
  return true;
}

void SongPage::drawPlacement(IGfx& gfx) {
  const auto& ui = TakeUi::grid;
  const auto& song = mini_acid_.sceneManager().currentScene().songs[ui.take_session_.recipe.songSlot];
  const int count = __builtin_popcount(ui.take_session_.onBars);
  const auto p = UI::themePalette();
  UI::drawStandardHeader(gfx, mini_acid_, "SONG");
  gfx.setFont(GfxFont::kFont5x7);
  gfx.fillRect(0, 16, 240, 103, p.background);
  gfx.setTextColor(p.text);
  char line[44];
  if (ui.confirmOverwrite)
    std::snprintf(line, sizeof line, "OVERWRITE ROWS %d-%d? ENT YES  ESC NO", ui.row + 1, ui.row + count);
  else
    std::snprintf(line, sizeof line, "PLACE TAKE  %d BARS  %03d-%03d", count, ui.row + 1, ui.row + count);
  gfx.drawText(5, 18, line);
  const int first = std::clamp(ui.row - 1, 0, Song::kMaxPositions - 6);
  for (int n = 0; n < 6; ++n) {
    const int row = first + n;
    const int y = 33 + n * 14;
    const bool target = row >= ui.row && row < ui.row + count;
    const bool occupied = GeneratedPhraseSong::takeRowOccupied(song, row);
    if (row == ui.row) gfx.drawRect(2, y - 3, 233, 13, p.text);
    std::snprintf(line, sizeof line, "%c %03d   %-9s   %s", row == ui.row ? '>' : ' ',
        row + 1, occupied ? "IN USE" : "EMPTY", target ? "<<< TAKE" : "");
    gfx.drawText(6, y, line);
  }
  const char* hint = ui.confirmOverwrite ? "OLD PATTERNS STAY IN THEIR SLOTS" :
                                           "UP/DN ROW  ENT PLACE  ESC DRAFT";
  UI::publishShellFooter(hint);
  UI::publishShellInfo(hint);
}
