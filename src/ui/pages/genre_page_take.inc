bool GenrePage::recordTrackMute() {
  TakeUi::grid.take_session_.clipboard.armed = false;
  return TakeUi::grid.take_session_.active;
}

void GenrePage::discardDraft() {
  TakeUi::discard(mini_acid_, [&](auto&& fn) { withAudioGuard(std::forward<decltype(fn)>(fn)); });
  UI::showToast("DRAFT DISCARDED", 900);
}

bool GenrePage::generateDraft() {
  auto& ui = TakeUi::grid;
  if (ui.take_session_.active) return rollDraft(ui.scopedBar());
  const bool fromSong = ui.fromSong;
  const int row = fromSong ? ui.row : mini_acid_.currentSongPosition();
  ui = {};
  ui.fromSong = fromSong;
  ui.row = row;
  ui.savedSongMode = mini_acid_.songModeEnabled();
  const auto genre = pendingSettings();
  const auto status = TakeUi::prepareTakeEdit(mini_acid_, [&] {
    return GeneratedPhraseSong::beginTakeDraft(mini_acid_, ui.take_session_, genre,
        [&](auto&& fn) { withAudioGuard(std::forward<decltype(fn)>(fn)); });
  });
  if (status != GeneratedPhraseSong::TakeRerollStatus::Applied) {
    UI::showToast(TakeUi::message(status), 1200);
    return true;
  }
  mini_acid_.setSongMode(false);
  return true;
}

bool GenrePage::rollDraft(int bar) {
  auto& ui = TakeUi::grid;
  const bool restart = mini_acid_.isPlaying();
  if (restart) mini_acid_.stop();
  const auto settings = bar < 0 ? pendingSettings() : ui.take_session_.recipe.genre;
  const auto& project = mini_acid_.sceneManager().currentScene().generatorParams;
  const uint16_t scope = bar >= 0 ? (0x111u << bar) : 0xfffu;
  auto proposed = ui.take_session_;
  bool reset = false;
  bool fixedDrums = false;
  const auto status = TakeUi::prepareTakeEdit(mini_acid_, [&] {
    // A new common genre or recipe can make an old local choice invalid.
    // Reconcile in a copy so refusal never loses a musician's overrides.
    if (bar < 0 && !GeneratedPhraseSong::sameGenre(settings, proposed.recipe.genre)) {
      auto common = proposed.recipe;
      common.genre = settings;
      common.materialization.scaleTypeValue = static_cast<uint8_t>(project.scale);
      for (int i = 0; i < 4; ++i) {
        auto& local = proposed.bars[i];
        if (!(local.recipe || local.rhythmSet)) continue;
        if (!GeneratedPhraseSong::TakeRerollDetail::compatibleRecipe(common, i, local)) {
          local.recipe = 0;
          local.rhythmSet = 0;
          local.rhythmId = 0;
          reset = true;
        }
      }
    }
    return GeneratedPhraseSong::rerollOpenTakeCells(
        mini_acid_, proposed, scope & ~ui.take_kept_mask_,
        [&](auto&& fn) { withAudioGuard(std::forward<decltype(fn)>(fn)); }, &settings, &fixedDrums);
  });
  if (restart) { mini_acid_.start(); }
  if (status == GeneratedPhraseSong::TakeRerollStatus::Applied) {
    ui.take_session_ = proposed;
    UI::showToast(fixedDrums ? TakeUi::message(GeneratedPhraseSong::TakeRerollStatus::DrumsFixed) :
                  reset ? "BAR RECIPE/RHYTHM RESET" :
                  restart ? "STOPPED REROLLED RESTARTED" : "REROLLED", 1100);
  } else {
    UI::showToast(TakeUi::message(status), 1100);
  }
  return true;
}

void GenrePage::setBarRecipe(GenreRecipeId id) {
  auto& ui = TakeUi::grid;
  const int bar = ui.scopedBar();
  auto& session = ui.take_session_;
  auto& value = session.bars[bar];
  const auto& r = session.recipe;
  auto candidate = value;
  candidate.recipe = id == r.genre.recipe ? 0 : id + 1;
  const bool accepted = TakeUi::prepareTakeEdit(mini_acid_, [&] {
    return GeneratedPhraseSong::TakeRerollDetail::compatibleRecipe(r, bar, candidate);
  });
  if (accepted) {
    value = candidate;
  } else {
    value.recipe = 0;
    UI::showToast("RECIPE CONFLICT - USE =", 1200);
  }
}

void GenrePage::changeBarField(int delta) {
  auto& ui = TakeUi::grid;
  auto& session = ui.take_session_;
  auto& value = session.bars[ui.scopedBar()];
  const auto& common = session.recipe.genre;
  const auto local = GeneratedPhraseSong::TakeRerollDetail::barGenre(common, value);
  const auto genre = static_cast<GenerativeMode>(common.generativeMode);
  using namespace GroovePuterRhythm;
  if (focus_ == FocusRow::Variant) {
    const int count = availableRecipeCount(genre);
    GenreRecipeId next{};
    if (count && listedRecipeAt(genre, wrapIndex(recipeChoiceIndex(genre, local.recipe) + delta,
                                                count), next)) setBarRecipe(next);
  } else if (focus_ == FocusRow::Rhythm) {
    const int count = compatibleRhythmCount(local);
    int position = 0;
    if (local.rhythmSelectionMode == static_cast<uint8_t>(RhythmSelectionMode::Manual))
      for (int i = 0; i < count; ++i)
        if (compatibleRhythmId(local, i) == local.rhythmArchetypeId) position = i + 1;
    position = wrapIndex(position + delta, count + 1);
    value.rhythmId = position ? compatibleRhythmId(local, position - 1) : kNoArchetypeId;
    value.rhythmSet = value.rhythmId != (common.rhythmSelectionMode ?
        common.rhythmArchetypeId : kNoArchetypeId);
  } else if (focus_ == FocusRow::Depth || focus_ == FocusRow::Apply) {
    const bool level = focus_ == FocusRow::Depth;
    const int inherited = level ? static_cast<int>(GroovePuterState::currentGenerationLevel())
                                : static_cast<int>(GroovePuterState::generationLiveliness());
    const int current = level ? value.level : value.lively;
    const int next = wrapIndex((current ? current - 1 : inherited) + delta, 3);
    const int encoded = next == inherited ? 0 : next + 1;
    if (level) value.level = encoded;
    else value.lively = encoded;
  } else UI::showToast(focus_ == FocusRow::Key ?
      "TAB ON ALL TO CHANGE KEY" : "TAB ON ALL TO CHANGE", 1000);
}

bool GenrePage::handleTakeGridEvent(UIEvent& event) {
  auto& ui = TakeUi::grid;
  const char key = static_cast<char>(std::tolower(static_cast<unsigned char>(event.key)));
  const bool back = key == 0x1b || key == '`' || event.scancode == GROOVEPUTER_ESCAPE;
  if (event.ctrl && key == 'z') { discardDraft(); return true; }
  const int bar = ui.take_grid_col_ - 1;
  if (event.ctrl && !event.alt && !event.meta && !ui.take_confirm_exit_) {
    const bool copy = key == 'c' || key == 3 || event.scancode == GROOVEPUTER_C;
    const bool paste = key == 'v' || key == 22 || event.scancode == GROOVEPUTER_V;
    if (copy) {
      if (!GeneratedPhraseSong::copyTakeCells(mini_acid_, ui.take_session_, bar, ui.take_grid_row_))
        UI::showToast("SELECT AN ON BAR", 900);
      return true;
    }
    if (paste) {
      if (!ui.take_session_.clipboard.armed) { UI::showToast("CTRL+C FIRST", 900); return true; }
      if (!(ui.take_session_.onBars & (1u << bar))) { UI::showToast("BAR OFF", 900); return true; }
      const bool restart = mini_acid_.isPlaying();
      if (restart) mini_acid_.stop();
      using Status = GeneratedPhraseSong::TakeRerollStatus;
      const auto status = TakeUi::prepareTakeEdit(mini_acid_, [&] {
        return GeneratedPhraseSong::pasteTakeCells(
            mini_acid_, ui.take_session_, bar,
            [&](auto&& fn) { withAudioGuard(std::forward<decltype(fn)>(fn)); });
      });
      if (restart) { mini_acid_.start(); }
      if (status == Status::Applied) {
        ui.take_kept_mask_ |= ui.take_session_.clipboard.maskAt(bar);
        UI::showToast(restart ? "PASTED - RESTARTED" : "PASTED", 700);
      } else {
        UI::showToast(TakeUi::message(status), 1100);
      }
      return true;
    }
  }
  // SDL and Cardputer fall back to pattern randomization for I/O/P.
  // Consume these even with modifiers while the source is borrowed.
  if (ui.take_session_.clipboard.armed &&
      (key == 'i' || key == 'o' || key == 'p' || event.scancode == GROOVEPUTER_I ||
       event.scancode == GROOVEPUTER_O || event.scancode == GROOVEPUTER_P)) {
    ui.take_session_.clipboard.armed = false;
    return true;
  }
  if (event.ctrl || event.meta || event.alt) return false;
  // Leave global mutes, navigation and keyboard input to MiniAcidDisplay.
  if (!back && !UIInput::isConfirm(event) && !UIInput::isTab(event) &&
      !UIInput::navCode(event) && key != 'o' && event.scancode != GROOVEPUTER_O &&
      key != 'g' && event.scancode != GROOVEPUTER_G && key != 'x' && key != ' ') return false;
  if (ui.take_session_.clipboard.armed) {
    if (back || key == 'g' || UIInput::isTab(event)) ui.take_session_.clipboard.armed = false;
    else if (UIInput::isLeft(event) && ui.take_grid_col_ > 1) --ui.take_grid_col_;
    else if (UIInput::isRight(event) && ui.take_grid_col_ < 4) ++ui.take_grid_col_;
    return true;
  }
  if (ui.take_confirm_exit_) {
    if (UIInput::isConfirm(event)) {
      if (mini_acid_.isPlaying()) mini_acid_.stop();
      ui.take_confirm_exit_ = false;
      ui.placing = true;
      if (ui.fromSong) {
        const auto& song = mini_acid_.sceneManager().currentScene().songs[ui.take_session_.recipe.songSlot];
        ui.confirmOverwrite = GeneratedPhraseSong::takePlacementStatus(song, ui.row,
            __builtin_popcount(ui.take_session_.onBars)) == GeneratedPhraseSong::TakeRerollStatus::RowOccupied;
        ui.fromSong = false;
      }
      ui.pending = pendingSettings();
      requestPageTransition(WorkflowPages::kArrange);
    }
    else if (key == 'x') discardDraft();
    else if (back) ui.take_confirm_exit_ = false;
    return true;
  }
  if (back) { ui.take_confirm_exit_ = true; return true; }
  if (UIInput::isTab(event)) {
    ui.settings = true;
    panel_ = Panel::Genre;
    focus_ = bar < 0 ? FocusRow::Genre : FocusRow::Variant;
    return true;
  }
  if (key == 'o' || event.scancode == GROOVEPUTER_O) {
    if (bar < 0) { UI::showToast("SELECT A BAR", 850); return true; }
    const uint8_t mask = ui.take_session_.onBars ^ (1u << bar);
    if (!mask) { UI::showToast("LAST BAR MUST STAY ON", 950); return true; }
    const bool playing = mini_acid_.isPlaying();
    if (playing) mini_acid_.stop();
    const auto& key = ui.take_session_.recipe.materialization;
    if (!(mask & (1u << bar))) {
      ui.disabledKey[bar] = {key.rootPitchClass, key.scaleTypeValue};
    } else {
      auto single = ui.take_session_;
      single.onBars = 1u << bar;
      single.recipe.materialization.rootPitchClass = ui.disabledKey[bar].root;
      single.recipe.materialization.scaleTypeValue = ui.disabledKey[bar].scale;
      const auto status = TakeUi::prepareTakeEdit(mini_acid_, [&] {
        return GeneratedPhraseSong::transposeTakeDraft(mini_acid_, single,
            key.rootPitchClass, key.scaleTypeValue,
            [&](auto&& fn) { withAudioGuard(std::forward<decltype(fn)>(fn)); });
      });
      if (status != GeneratedPhraseSong::TakeRerollStatus::Applied) {
        if (playing) mini_acid_.start();
        UI::showToast(TakeUi::message(status), 1100);
        return true;
      }
    }
    ui.take_session_.onBars = mask;
    mini_acid_.setDraftPreview(ui.take_session_.recipe.firstLocalSlot, mask);
    if (playing) {
      mini_acid_.start();
    }
    return true;
  }
  if (UIInput::isConfirm(event)) {
    const uint16_t enabled = ui.take_session_.enabledCells();
    const uint16_t bits = enabled & (bar < 0 ? 0xfff : 0x111 << bar) &
        (ui.take_grid_row_ ? 15 << (4 * (ui.take_grid_row_ - 1)) : 0xfff);
    if (!bits) return true;
    if ((ui.take_kept_mask_ & bits) == bits) ui.take_kept_mask_ &= ~bits;
    else ui.take_kept_mask_ |= bits;
    ui.take_confirm_exit_ = (ui.take_kept_mask_ & enabled) == enabled;
    return true;
  }
  if (key == 'g' || event.scancode == GROOVEPUTER_G) return rollDraft(-1);
  if (key == ' ') {
    if (mini_acid_.isPlaying()) mini_acid_.stop();
    else { mini_acid_.start(); }
    return true;
  }
  if (!UIInput::navCode(event)) return false;
  if (UIInput::isUp(event) && ui.take_grid_row_ > 0) --ui.take_grid_row_;
  else if (UIInput::isDown(event) && ui.take_grid_row_ < 3) ++ui.take_grid_row_;
  else if (UIInput::isLeft(event) && ui.take_grid_col_ > 0) --ui.take_grid_col_;
  else if (UIInput::isRight(event) && ui.take_grid_col_ < 4) ++ui.take_grid_col_;
  return true;
}

// Keep the grid and its command hint above the performance HUD.
void GenrePage::drawTakeGrid(IGfx& gfx) {
  const auto& ui = TakeUi::grid;
  const auto p = UI::themePalette();
  gfx.setFont(GfxFont::kFont5x7);
  LayoutManager::clearContent(gfx);
  auto text = [&](int x, int y, const char* label, bool inverse = false) {
    gfx.setTextColor(inverse ? p.background : p.text);
    gfx.drawText(x, y, label);
  };
  auto footer = [&](const char* hint) {
    UI::publishShellInfo(hint);
    UI::publishShellFooter(hint);
  };
  const auto& grid = ui.take_session_;

  const bool playing = mini_acid_.isPlaying();
  const int current = playing ? mini_acid_.draftBar()
                              : std::max(0, ui.take_grid_col_ - 1);
  const uint16_t kept = grid.enabledCells() & ui.take_kept_mask_;
  char line[48];
  std::snprintf(line, sizeof line, "TAKE DRAFT  KEEP %d/%d  BAR %d/4 %c",
      __builtin_popcount(kept), __builtin_popcount(grid.enabledCells()),
      current + 1, playing ? '>' : ' ');
  text(4, 18, line);
  gfx.drawLine(3, 28, 236, 28, p.dim);
  const char* levels[] = {"=", "P1", "P2", "P3"};
  if (ui.take_confirm_exit_) {
    std::snprintf(line, sizeof line, "SAVE %d BARS?   OPEN = EMPTY", __builtin_popcount(grid.onBars));
    text(5, 34, line);
    int row = 0;
    for (int bar = 0; bar < 4; ++bar) {
      if (!(grid.onBars & (1 << bar))) continue;
      std::snprintf(line, sizeof line, "BAR %d    %-5s %-5s %-5s", bar + 1,
          kept & (1 << bar) ? "DRUM" : "-",
          kept & (16 << bar) ? "BASS" : "-", kept & (256 << bar) ? "LEAD" : "-");
      text(5, 50 + 16 * row++, line);
    }
    footer("ENT SAVE   X DISCARD   ESC BACK");
    return;
  }
  constexpr int kFirstTrackY = 56;
  constexpr int kTrackPitch = 13;
  constexpr int kUnderlineY = kFirstTrackY + 3 * kTrackPitch;
  const char* rows[] = {"ALL", "DRUM", "BASS", "LEAD"};
  for (int row = 0; row < 4; ++row) {
    const int y = row ? kFirstTrackY + (row - 1) * kTrackPitch : 31;
    const bool sourceRow = grid.clipboard.armed && row == grid.clipboard.row;
    if (sourceRow) {
      gfx.fillRect(1, y, 34, 12, p.text);
      text(2, y + 2, ">", true);
    }
    text(8, y + 2, rows[row], sourceRow);
    for (int col = 0; col <= 4; ++col) {
      const int x = 36 + col * 40;
      const int bar = col - 1;
      const bool off = col && !(grid.onBars & (1 << bar));
      const bool focus = row == ui.take_grid_row_ && col == ui.take_grid_col_;
      // Keep the playhead and the inverse KEEP marker visible inside the cursor.
      if (focus) {
        gfx.fillRect(x, y, 38, 12, p.selectBg);
        gfx.drawRect(x, y - 1, 38, 14, p.focus);
      }
      const bool head = col && playing && bar == current && !row;
      if (head) {
        gfx.fillRect(x + 2, y, 34, 12, p.text);
        gfx.fillRect(x + 2, kUnderlineY, 34, 2, p.text);
      }
      if (playing && bar == current && row) {
        gfx.drawLine(x + 2, y, x + 2, y + 10, p.text);
        gfx.drawLine(x + 35, y, x + 35, y + 10, p.text);
      }
      if (sourceRow && bar == grid.clipboard.source)
        text(x + 2, y + 2, ">", head);
      const char* label = "ALL";
      if (!row && col) {
        std::snprintf(line, sizeof line, "BAR%d", col);
        label = line;
      } else if (row && col) {
        const bool locked = kept & (1 << (4 * (row - 1) + bar));
        label = off ? "-" : locked ? "#" : ".";
        if (off) gfx.drawLine(x + 11, y + 5, x + 26, y + 5, p.text);
        else if (locked) gfx.fillRect(x + 12, y + 1, 14, 10, p.text);
        else gfx.fillRect(x + 17, y + 7, 3, 2, p.text);
        text(x + 16, y + 2, label, locked && !off);
        continue;
      }
      text(x + (38 - gfx.textWidth(label)) / 2, y + 2, label, head);
      if (!row && col) {
        std::snprintf(line, sizeof line, "%s %c", levels[grid.bars[bar].level], "=CNL"[grid.bars[bar].lively]);
        text(x + 7, 45, off ? "OFF" : line);
      }
    }
  }
  const int hintY = LayoutManager::lastLineY(gfx) - 1;
  if (grid.clipboard.armed) {
    std::snprintf(line, sizeof line, "PASTE  %s  BAR %d -> %d", grid.clipboard.row ?
        rows[grid.clipboard.row] : "FULL", grid.clipboard.source + 1, ui.take_grid_col_);
    text(4, hintY, line);
    footer("L/R TARGET   CTRL+V PASTE   ESC BACK");
  } else {
    text(4, hintY, "ENT KEEP   G ROLL   O OFF   TAB GENRE");
    footer("CTRL+C COPY  SPACE PLAY  ESC DONE");
  }
}
