// A loop becomes ordinary linked SONG cells. Freeze the addresses shown in
// the preview, and re-check the playback sources before publishing a row.
namespace {
bool emptyLoopTarget(const Song& song, int row) {
  const auto& pos = song.positions[row];
  if (pos.dx || song.stepsOverrideAt(0, row) || song.stepsOverrideAt(1, row)) return false;
  for (const int id : pos.patterns) if (id != -1) return false; // includes WAIT and Voice
  return true;
}
}

const char* SongPage::readLoop(LoopCapture& result) const {
  const auto& engine = mini_acid_;
  if (engine.songModeEnabled()) return "ALT+M: PATTERN FIRST";
  if (engine.isPageLoading() || engine.targetPageIndex() >= 0 || pending_open_.active ||
      engine.draftFirstSlot() >= 0) return "SONG BUSY";
  if (engine.pairPlayActive(2)) return "END DX PAIR FIRST";
  result.slot = engine.activeSongSlot();
  result.enabled = engine.liveControlActiveMask();
  const auto& scene = engine.sceneManager().currentScene();
  const int page = engine.currentPageIndex();
  for (int v = 0; v < 2; ++v) {
    if (engine.pairPlayActive(v) || engine.hasPendingMaterial(v) || engine.isGoQueued(v) ||
        engine.acceptedMelodyAuditionActive(v)) return "FINISH PAIR / NEXT FIRST";
    if (!(result.enabled & (1 << v))) continue;
    if (engine.hasUnsavedWorkingMelody(v) || engine.hasModifiedWorking303Pattern(v))
      return "SAVE SYNTH EDITS FIRST";
    const int bank = engine.current303BankIndex(v), slot = engine.current303PatternIndex(v);
    const bool saved = engine.isMelodySlot(v, bank, slot);
    const bool melody = engine.currentSequencedSource(v) == MiniAcid::SequencedSource::Phrase;
    if (melody && !saved) return "SAVE MELODY FIRST";
    if (melody) {
      const auto* notes = engine.readableWorkingMelody(v);
      if (!notes) return "MELODY NOT READY";
      if (!notes->count) continue;
      result.melody |= 1 << v;
    } else {
      const auto& pattern = engine.sceneManager().getSynthPattern(v, slot);
      bool present = false;
      for (const auto& step : pattern.steps) present |= step.note >= 0;
      if (!present) continue;
      if (saved) result.steps |= 1 << v;
    }
    result.id[v] = songPatternFromPageBankIndex(page, bank, slot);
  }
  if (result.enabled & (1 << 10)) {
    const int dx = engine.isPlaying() ? engine.dxPlayingPattern() : scene.dx.selected + 1;
    if (dx < 1 || dx > 16) return "WAIT FOR DX BAR";
    if (const auto* notes = scene.dxMelodies.active(dx - 1)) {
      if (notes->count) { result.dx = dx; result.melody |= 4; }
    } else {
      for (const auto& step : scene.dx.patterns[dx - 1].steps)
        if (step.note) { result.dx = dx; break; }
    }
  }
  const int drum = engine.currentDrumPatternIndex();
  const auto& kit = engine.sceneManager().getDrumPatternSet(drum);
  for (int v = 0; v < DrumPatternSet::kVoices && result.id[2] < 0; ++v) {
    if (!(result.enabled & (1 << (2 + v)))) continue;
    for (const auto& step : kit.voices[v].steps)
      if (step.hit) {
        result.id[2] = songPatternFromPageBankIndex(page, engine.currentDrumBankIndex(), drum);
        break;
      }
  }
  if (!result.dx && result.id[0] < 0 && result.id[1] < 0 && result.id[2] < 0)
    return "EMPTY OR MUTED LOOP";
  return nullptr;
}

bool SongPage::startCapture() {
  LoopCapture next;
  if (const auto* error = readLoop(next)) { showToast(error, 1000); return true; }
  const Song& song = mini_acid_.song();
  // An empty bar inside the arrangement can be intentional silence. Start
  // after its end; only an explicit move can fill an interior rest.
  int row = song.length == 1 && emptyLoopTarget(song, 0) ? 0 : song.length;
  if (row == Song::kMaxPositions) row = cursorRow();
  next.row = row;
  capture_ = next;
  pending_cell_generation_.valid = false;
  showToast("", 0);
  return true;
}

bool SongPage::handleCapture(const UIEvent& e) {
  if (e.event_type != GROOVEPUTER_KEY_DOWN) return true;
  if (UIInput::isBack(e) || e.scancode == GROOVEPUTER_ESCAPE || e.key == '`') {
    capture_.row = -1;
    return true;
  }
  if (e.ctrl || e.alt || e.meta) return true;
  const int move = UIInput::isDown(e) ? 1 : UIInput::isUp(e) ? -1 :
                   UIInput::isRight(e) ? 8 : UIInput::isLeft(e) ? -8 : 0;
  if (move) capture_.row = clampCursorRow(capture_.row + move);
  if (e.repeat || !UIInput::isConfirm(e)) return true;
  LoopCapture live;
  const auto* error = readLoop(live);
  if (error || live.slot != capture_.slot || live.enabled != capture_.enabled ||
      live.dx != capture_.dx || live.melody != capture_.melody || live.steps != capture_.steps ||
      !std::equal(live.id, live.id + 3, capture_.id)) {
    capture_.row = -1;
    showToast(error ? error : "LOOP CHANGED: C TO REVIEW", 1200);
    return true;
  }
  const int row = capture_.row;
  if (!emptyLoopTarget(mini_acid_.song(), row)) {
    showToast("ROW IN USE: MOVE OR ESC", 900);
    return true;
  }
  if (!commitSongMutation([&](Song& song) {
        song.length = std::max(song.length, row + 1);
        for (int i = 0; i < 3; ++i) song.positions[row].patterns[i] = live.id[i];
        song.positions[row].dx = live.dx;
        for (int v = 0; v < 2; ++v) song.setStepsOverride(v, row, (live.steps & (1 << v)) != 0);
      }, live.slot)) {
    showToast("SONG BUSY", 900);
    return true;
  }
  clearSelection();
  capture_.row = -1;
  moveCursorToRow(row);
  showToast("LOOP LINKED  D REPEAT  CTRL+Z UNDO", 1300);
  return true;
}

void SongPage::drawCapture(IGfx& gfx) {
  const auto p = UI::arrangementStyle();
  gfx.setFont(GfxFont::kFont5x7);
  gfx.fillRect(Layout::CONTENT.x, Layout::CONTENT.y, Layout::CONTENT.w, Layout::CONTENT.h, p.background);
  auto text = [&](int x, int y, const char* label, IGfxColor ink) {
    gfx.setTextColor(ink);
    gfx.drawText(x, y, label);
  };
  const bool free = emptyLoopTarget(mini_acid_.song(), capture_.row);
  char buf[40];
  std::snprintf(buf, sizeof buf, "LOOP > SONG %c    ROW %03d", 'A' + capture_.slot, capture_.row + 1);
  text(5, 18, buf, p.text);
  text(175, 18, free ? "FREE" : "IN USE", free ? p.live : p.warning);
  const char* labels[] = {"A", "B", "DX", "DRUMS"};
  for (int i = 0; i < 4; ++i) {
    const int y = 33 + i * 14;
    const int id = i == 2 ? capture_.dx - 1 : capture_.id[i == 3 ? 2 : i];
    const auto ink = i == 3 ? p.drums : p.synth(i);
    gfx.fillRect(3, y - 2, 234, 11, p.cellOff);
    text(6, y, labels[i], ink);
    if (id < 0) {
      const uint16_t mask[] = {1, 2, 1 << 10, 0x3fc};
      text(52, y, capture_.enabled & mask[i] ? "EMPTY > REST" : "MUTE > REST", p.secondary);
      continue;
    }
    if (i == 2) std::snprintf(buf, sizeof buf, "%02d", id + 1);
    else std::snprintf(buf, sizeof buf, "P%d %c%d", songPatternPage(id) + 1,
                       'A' + songPatternBank(id), songPatternIndexInBank(id) + 1);
    text(52, y, buf, p.text);
    text(110, y, capture_.melody & (1 << i) ? "MELODY" : "STEPS", p.text);
    text(175, y, "LINK", ink);
  }
  // Match the seven visible lanes. PERC 1 can have just one of its
  // two backing voices muted in a legacy project.
  char muted[] = "-------";
  for (int i = 0; i < GroovePuterUi::kDrumLaneCount; ++i) {
    const int track = GroovePuterUi::projectRowTrack(3 + i);
    const int mask = GroovePuterUi::projectTrackMask(track);
    const int active = capture_.enabled & mask;
    if (active != mask) muted[i] = active ? '*' : GroovePuterUi::projectMuteKey(track);
  }
  std::snprintf(buf, sizeof buf, "DRUM MUTES  %s  PROJECT-WIDE", muted);
  text(5, 88, buf, p.secondary);
  text(5, 100, free ? "UP/DN ROW   ENTER LINK   ESC CANCEL" :
                      "ROW IN USE   UP/DN MOVE   ESC CANCEL", free ? p.text : p.warning);
  UI::publishShellInfo("ARROWS MOVE  L/R 8 ROWS", free ? "ENTER LINK" : "ESC CANCEL");
}
