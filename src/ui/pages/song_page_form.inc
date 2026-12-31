// SONG -> FORM (F): an energy curve that inserts ordinary Song rows after the
// source block. Plan: docs/superpowers/plans/2026-10-08-0918-energy-curve.md.
// Included at the end of song_page.cpp.

namespace {
const char* formEnergyMeaning(uint8_t energy) {
  switch (energy) {
    case 0: return "SILENCE";
    case 1: return "DRUMS";
    case 2: return "DRUMS+BASS";
    case 3: return "LEAD REST";
    case 4: return "FULL";
    case 5: return "BASS+LEAD";
    case 6: return "DRUMS+LEAD";
    default: return "";
  }
}

bool formRowHasMaterial(const Song& song, int row) {
  if (song.positions[row].dx) return true;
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
  const int length = std::clamp(song.length, 1, Song::kMaxPositions);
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
  const int rows = EnergyCurve::totalBars(form_curve_);
  char toast[48];
  std::snprintf(toast, sizeof(toast), "+%d ROWS  %d BARS AT %02d  CTRL+Z",
                rows, rows * mini_acid_.cycleBarCount(), insertAt + 1);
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
  const auto p = UI::arrangementStyle();
  const auto rail = p.cellBeat;
  const auto focus = p.cellBeat;
  const auto dim = p.cellOff;
  auto put = [&](int x, int y, const char* text, IGfxColor color) {
    gfx.setTextColor(color);
    gfx.drawText(x, y, text);
  };
  gfx.setFont(GfxFont::kFont5x7);
  gfx.fillRect(Layout::CONTENT.x, Layout::CONTENT.y, Layout::CONTENT.w,
               Layout::CONTENT.h, p.background);
  const auto& curve = form_curve_;
  const auto& song = mini_acid_.sceneManager().currentScene().songs[mini_acid_.activeSongSlot()];
  int first = 0, count = 1;
  formSourceBlock(first, count);
  const int insertAt = first + count;
  const auto status = EnergyCurve::insertionStatus(song, curve, first, count, insertAt);
  const int rows = EnergyCurve::totalBars(curve);
  const int barsPerRow = mini_acid_.cycleBarCount();

  gfx.fillRect(4, 17, 29, 11, p.chip);
  put(7, 19, "FORM", p.chipText);
  put(39, 19, formLabel, p.text);
  gfx.fillRect(4, 30, 232, 1, p.rule);
  UI::publishShellFooter("UD ENERGY LR SECT", "P:STYLE 1-8 N BS F:GRID");
  if (status != EnergyCurve::Status::Ok && status != EnergyCurve::Status::NoRoom) {
    put(4, 50, EnergyCurve::statusText(status), p.warning);
    if (status == EnergyCurve::Status::NoSource) put(4, 66, GroovePuterState::legacyGenerationAllowed() ? "GENRE > TAKE" : "Q-I: ASSIGN IN SONG", p.text);
    UI::publishShellInfo("F GRID", "ESC BACK");
    return;
  }
  char line[48];
  std::snprintf(line, sizeof(line), "SRC %02d-%02d   +%d BARS",
                first + 1, insertAt, rows * barsPerRow);
  if (236 - gfx.textWidth(line) < 43 + gfx.textWidth(formLabel)) {
    std::snprintf(line, sizeof(line), "SRC %02d-%02d +%dB", first + 1, insertAt, rows * barsPerRow);
  }
  put(236 - gfx.textWidth(line), 19, line, p.secondary);

  // One mark per generated Song row. The same projection is used by G, so
  // pickups, drops and silent cells appear exactly where they will be placed.
  constexpr SongTrack lanes[] = {SongTrack::Drums, SongTrack::SynthA,
                                 SongTrack::SynthB, SongTrack::Voice};
  bool voice = false, dx = false;
  for (int r = first; r < insertAt; ++r) {
    voice |= GroovePuterUndo::SongEdit::patternAt(song, r, SongTrack::Voice) >= 0;
    dx |= song.positions[r].dx != 0;
  }
  const char* names[] = {"DRUM", "BASS", "LEAD", voice ? "VOX" : "DX", "DX"};
  const int laneCount = 3 + voice + dx;
  const int dxLane = dx ? laneCount - 1 : -1;
  const int top = laneCount > 3 ? 50 : 55;
  const int pitch = laneCount == 5 ? 8 : laneCount == 4 ? 10 : 12;
  auto xFor = [rows](int row) { return 36 + (row * 200 + rows / 2) / rows; };
  put(4, 39, "CURVE", p.secondary);
  for (int lane = 0; lane < laneCount; ++lane)
    put(4, top + lane * pitch, names[lane], lane == dxLane ? p.synth(2) : lane < 3 ? p.track(static_cast<int>(lanes[lane])) : p.secondary);

  int offset = 0, prevY = 0;
  for (int i = 0; i < curve.count; ++i) {
    const auto& section = curve.sections[i];
    const bool selected = i == form_section_;
    const int x = xFor(offset);
    const int width = xFor(offset + section.bars) - x - 1;
    const int y = top - 5 - (laneCount > 3 ? 2 : 3) * EnergyCurve::energyRank(section.energy);
    if (selected) gfx.fillRect(x, 33, width, 57, focus);
    if (i) gfx.fillRect(x - 1, std::min(y, prevY), 1, std::abs(y - prevY) + 1, p.divider);
    gfx.fillRect(x, y, width, selected ? 2 : 1, selected ? p.cursor : p.ink);
    for (int r = 0; r < section.bars; ++r, ++offset) {
      const auto planned = EnergyCurve::planRow(curve, i, r, offset, song.positions + first, count);
      const int left = xFor(offset), w = xFor(offset + 1) - left - 1;
      for (int lane = 0; lane < laneCount; ++lane) {
        const int laneY = top + lane * pitch;
        gfx.fillRect(left, laneY + 1, w, 6, selected ? rail : dim);
        if (lane == dxLane) {
          if (planned.position.dx) gfx.fillRect(left, laneY + 2, w, 4, p.synth(2));
        } else {
          const int track = GroovePuterUndo::SongEdit::trackIndex(lanes[lane]);
          if (planned.position.patterns[track] >= 0)
            gfx.fillRect(left, laneY + 2, w, 4, lane < 3 ? p.track(track) : p.text);
        }
      }
    }
    if (selected) gfx.fillRect(x, 89, width, 1, p.cursor);
    prevY = y;
  }

  const int index = std::min<int>(form_section_, curve.count - 1);
  const auto& section = curve.sections[index];
  std::snprintf(line, sizeof(line), "%02d/%02d", index + 1, curve.count);
  put(4, 97, line, p.cursor);
  put(42, 97, formEnergyMeaning(section.energy), p.text);
  std::snprintf(line, sizeof(line), "%d ROWS  %d BARS", section.bars, section.bars * barsPerRow);
  put(236 - gfx.textWidth(line), 97, line, p.secondary);
  if (status == EnergyCurve::Status::NoRoom) {
    UI::publishShellInfo("ENT LENGTH", "SONG FULL");
  } else {
    std::snprintf(line, sizeof(line), "G INSERT %d ROWS AT %02d", rows, insertAt + 1);
    UI::publishShellInfo("ENT LENGTH", line);
  }
}

bool SongPage::recordTrackMute() { return TakeUi::grid.placing; }

bool SongPage::handlePlacement(UIEvent& event) {
  auto& ui = TakeUi::grid;
  if (event.event_type != GROOVEPUTER_KEY_DOWN) return true;
  if (event.repeat && UIInput::isConfirm(event)) return true;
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
          ui.placementMask(), ui.row, [&](auto&& fn) { withAudioGuard(std::forward<decltype(fn)>(fn)); },
          ui.confirmOverwrite, ui.jam);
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
    showToast("PLACED  CTRL+Z UNDO", 1200);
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
  gfx.fillRect(0, 16, 240, 93, p.background);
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
    const int y = 33 + n * 13;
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
