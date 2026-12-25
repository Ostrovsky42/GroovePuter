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
  // JAM places the whole audible arrangement. KEEP only protects cells
  // from G. The ordinary TAKE workflow still exports just its kept cells.
  if (ui.jam && !event.alt && !event.meta && !event.ctrl && key == 'j') {
    if (!event.repeat && !ui.take_session_.clipboard.armed) ui.take_confirm_exit_ = true;
    return true;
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
    if (event.repeat) return true;
    if (ui.jam && key == ' ') {
      withAudioGuard([&] {
        if (mini_acid_.isPlaying()) mini_acid_.stop();
        else mini_acid_.start();
      });
      return true;
    }
    if (UIInput::isConfirm(event)) {
      if (mini_acid_.isPlaying()) withAudioGuard([&] { mini_acid_.stop(); });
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

// The shell owns y=0..15 and y=109..134. Keep the grid legible in monochrome.
void GenrePage::drawTakeGrid(IGfx& gfx) {
  const auto& ui = TakeUi::grid;
  const auto& take = ui.take_session_;
  const auto& scene = mini_acid_.sceneManager().currentScene();
  const auto p = UI::arrangementStyle();
  const bool cyber = UI::currentStyle == VisualStyle::RETRO_CLASSIC;
  const IGfxColor base = cyber ? IGfxColor(0x091830) : IGfxColor(0x141a1c);
  const IGfxColor strong = cyber ? IGfxColor(0x103057) : IGfxColor(0x293236);
  const int col = ui.take_grid_col_, row = ui.take_grid_row_;
  const bool playing = mini_acid_.isPlaying();
  const int current = playing ? mini_acid_.draftBar() : -1;
  const int step = std::clamp(mini_acid_.currentStep(), 0, 15);
  const uint16_t enabled = take.enabledCells();
  const uint16_t kept = ui.take_kept_mask_ & enabled;
  const char* names[] = {"ALL", "DRUM", "BASS", "LEAD"};
  UI::publishPanel(ui.jam ? UI::Panel::Jam : UI::Panel::Take);
  UI::publishShellFeelOverlay(true);
  gfx.setFont(GfxFont::kFont5x7);
  gfx.fillRect(0, 16, 240, 93, p.background);
  auto text = [&](int x, int y, const char* label, IGfxColor color) {
    gfx.setTextColor(color);
    gfx.drawText(x, y, label);
  };
  auto footer = [&](const char* left, const char* right) {
    UI::publishShellInfo(left, right);
    UI::publishShellFooter(left, right);
  };
  char line[48];

  // Use the same pitch scale across all visible bars of each synth.
  constexpr int n = Bank<SynthPattern>::kPatterns;
  const int first = take.recipe.firstLocalSlot;
  const bool resident = take.recipe.pageIndex == mini_acid_.currentPageIndex() &&
                        first >= 0 && first <= kPatternsPerPage - 4;
  const uint16_t visible = ui.take_confirm_exit_ ? enabled & ui.placementMask() : enabled;
  int lo[2] = {127, 127}, hi[2] = {-1, -1};
  for (int bar = 0; resident && bar < 4; ++bar) {
    const int slot = first + bar;
    for (int v = 0; v < 2; ++v) {
      if (!(visible & (1 << (4 * (v + 1) + bar)))) continue;
      const auto& banks = v ? scene.synthBBanks : scene.synthABanks;
      for (const auto& ev : banks[slot / n].patterns[slot % n].steps) {
        if (ev.note < 0) continue;
        lo[v] = std::min(lo[v], int(ev.note));
        hi[v] = std::max(hi[v], int(ev.note));
      }
    }
  }
  auto stepX = [](int s) { return 2 * s + s / 4; };
  auto mini = [&](int bar, int part, int x, int y, int height, IGfxColor color) {
    if (!resident) return;
    const int slot = first + bar;
    if (part == 1) {
      const auto& kit = scene.drumBanks[slot / n].patterns[slot % n];
      for (int k = 0; k < DrumPatternSet::kVoices; ++k) {
        const int dy = k * (height - 2) / (DrumPatternSet::kVoices - 1);
        for (int s = 0; s < DrumPattern::kSteps; ++s) {
          if (kit.voices[k].steps[s].hit)
            gfx.fillRect(x + stepX(s), y + height - 2 - dy, 2, 2, color);
        }
      }
    } else {
      const int v = part - 2;
      const auto& banks = v ? scene.synthBBanks : scene.synthABanks;
      const auto& pat = banks[slot / n].patterns[slot % n];
      const int span = hi[v] - lo[v];
      for (int s = 0; s < SynthPattern::kSteps; ++s) {
        const int note = pat.steps[s].note;
        if (note < 0) continue;
        const int dy = span > 0 ? (note - lo[v]) * (height - 2) / span : height / 2;
        gfx.fillRect(x + stepX(s), y + height - 2 - dy, 2, 2, color);
      }
    }
  };

  if (ui.take_confirm_exit_) {
    const int active = __builtin_popcount(take.onBars);
    text(4, 20, "PLACE IN SONG", p.cursor);
    std::snprintf(line, sizeof line, "%d ROWS   %d BAR/ROW", active,
                  ui.jam ? scene.feel.patternBars : 1);
    text(236 - gfx.textWidth(line), 20, line, p.text);
    gfx.fillRect(4, 31, 232, 1, p.rule);
    const auto& song = scene.songs[take.recipe.songSlot];
    int target = ui.row;
    bool occupied = false;
    for (int bar = 0; bar < 4; ++bar) {
      const int x = 45 + 48 * bar;
      const bool on = take.onBars & (1 << bar);
      std::snprintf(line, sizeof line, "BAR %d", bar + 1);
      text(x + 4, 36, line, on ? p.text : p.rule);
      if (!on) {
        text(x + 9, 58, "OFF", p.secondary);
        continue;
      }
      for (int part = 1; part <= 3; ++part) {
        const int y = 47 + (part - 1) * 11;
        if (visible & (1 << (4 * (part - 1) + bar))) mini(bar, part, x, y, 9, p.ink);
        else gfx.fillRect(x + 12, y + 4, 11, 1, p.rule);
      }
      if (target < Song::kMaxPositions) {
        const bool used = GeneratedPhraseSong::takeRowOccupied(song, target);
        occupied |= used;
        std::snprintf(line, sizeof line, "%03d%s", target + 1, used ? "!" : "");
        text(x + 8, 84, line, used ? p.warning : p.cursor);
      } else {
        text(x + 8, 84, "---", p.warning);
      }
      ++target;
    }
    for (int part = 1; part <= 3; ++part)
      text(4, 48 + 11 * (part - 1), names[part], p.secondary);
    text(4, 84, "ROW", p.text);
    text(4, 100, ui.jam ? "ALL ON PARTS" : "OPEN = EMPTY", p.secondary);
    if (target > Song::kMaxPositions) text(112, 100, "PAST SONG END", p.warning);
    else if (occupied) text(112, 100, "! ROW IN USE", p.warning);
    else text(112, 100, "ENTER TO REVIEW", p.secondary);
    footer("ENT NEXT   X DISCARD", "ESC BACK");
    return;
  }

  char genre[13];
  GenreTempoText::upperGenreName(take.recipe.genre, genre, sizeof genre);
  constexpr int labelY = 23;
  text(4, labelY, genre, p.text);
  if (UI::waveformOverlay.enabled) {
    // Keep the trace stable as KEEP changes digit count. Leave a 4px gutter
    // next to both labels and give longer genre names room on the left.
    const int right = 236 - gfx.textWidth("KEEP 12/12") - 4;
    const int left = std::max(4 + gfx.textWidth(genre) + 4, right - 128);
    UI::drawTakeWaveform(gfx, mini_acid_, {left, 17, right - left, 19});
  } else {
    if (!col) std::snprintf(line, sizeof line, "%s", row ? names[row] : "ALL PARTS");
    else if (!row) std::snprintf(line, sizeof line, "BAR %02d", col);
    else std::snprintf(line, sizeof line, "%s %02d", names[row], col);
    text(121 - gfx.textWidth(line) / 2, labelY, line, p.cursor);
  }
  std::snprintf(line, sizeof line, "KEEP %d/%d", __builtin_popcount(kept), __builtin_popcount(enabled));
  text(236 - gfx.textWidth(line), labelY, line, p.secondary);
  gfx.fillRect(4, 37, 232, 1, p.rule);

  constexpr int top = 39, headH = 9, firstRow = top + headH + 2, h = 16;
  const auto& clip = take.clipboard;
  for (int part = 0; part <= 3; ++part) {
    const int y = part ? firstRow + (part - 1) * h : top;
    const bool all = row == part && !col;
    if (all) gfx.fillRect(2, y, 35, part ? h - 2 : headH, p.cursor);
    text(4, y + (part ? 4 : 1), names[part],
         all ? p.background : row == part ? p.cursor : part ? p.text : p.secondary);
  }
  for (int bar = 0; bar < 4; ++bar) {
    const int x = 40 + 50 * bar;
    const bool on = take.onBars & (1 << bar);
    const bool head = on && bar == current;
    if (head) {
      gfx.fillRect(x, top, 46, headH, p.ink);
      for (int i = 0; i < 3; ++i) gfx.fillRect(x + 2 + i, top + 2 + i, 1, 5 - 2 * i, p.background);
    }
    const auto& local = take.bars[bar];
    if (on && (local.level || local.lively)) {
      const char* levels[] = {"=", "P1", "P2", "P3"};
      std::snprintf(line, sizeof line, "%d %s %c", bar + 1, levels[local.level], "=CNL"[local.lively]);
    } else {
      std::snprintf(line, sizeof line, "%02d", bar + 1);
    }
    text(x + (46 - gfx.textWidth(line)) / 2 + (head ? 1 : 0), top + 1, line,
         !on ? p.rule : head ? p.background : p.text);
    if (row == 0 && col == bar + 1) gfx.drawRect(x - 1, top - 1, 48, headH + 2, p.cursor);
    if (clip.armed && clip.source == bar) gfx.fillRect(x + 1, top + headH - 1, 44, 1, p.cursor);
    for (int part = 1; part <= 3; ++part) {
      const int y = firstRow + (part - 1) * h;
      if (!on) {
        if (part == 2) text(x + 14, y + 4, "OFF", p.secondary);
        else gfx.fillRect(x + 17, y + 6, 12, 1, p.rule);
      } else {
        gfx.fillRect(x, y, 46, h - 2, head ? strong : base);
        if (kept & (1 << (4 * (part - 1) + bar))) {
          gfx.drawRect(x + 2, y + 4, 5, 5, p.cursor);
          gfx.fillRect(x + 1, y + 7, 7, 5, p.cursor);
          gfx.fillRect(x + 4, y + 8, 1, 2, p.background);
        }
        for (int i = 0; i < 4; ++i) gfx.fillRect(x + 9 + i * 9, y + 12, 1, 1, p.rule);
        const int playX = x + 9 + stepX(step);
        if (head) gfx.fillRect(playX, y + 1, 1, h - 4, p.divider);
        mini(bar, part, x + 9, y + 2, 11, head ? p.ink : p.text);
        if (head) gfx.fillRect(playX, y + h - 4, 2, 2, p.text);
      }
      if (row == part && col == bar + 1) gfx.drawRect(x - 1, y - 1, 48, h, p.cursor);
    }
  }
  if (clip.armed) {
    std::snprintf(line, sizeof line, "PASTE  %s  BAR %d -> %d", clip.row ? names[clip.row] : "FULL",
                  clip.source + 1, col);
    text(4, 100, line, p.cursor);
    footer("L/R TARGET", "CTRL+V PASTE  ESC BACK");
    return;
  }
  const uint16_t selected = enabled & (col ? 0x111 << (col - 1) : 0xfff) &
                            (row ? 15 << (4 * (row - 1)) : 0xfff);
  text(4, 100, !selected ? "BAR OFF" : (kept & selected) == selected ? "ENT FREE" : "ENT KEEP",
       selected ? p.cursor : p.secondary);
  text(72, 100, "G ROLL", p.text);
  if (col) text(127, 100, selected ? "O OFF" : "O ON", p.secondary);
  text(181, 100, "TAB GENRE", p.secondary);
  footer(ui.jam ? "J PLACE ALL" : "CTRL+C COPY", playing ? "SPACE STOP   ESC DONE" : "SPACE PLAY   ESC DONE");
}
