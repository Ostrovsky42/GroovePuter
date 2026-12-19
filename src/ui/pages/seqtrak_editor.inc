// Included by the synth page, after the shared Roll/List drawing primitives.
#include "../components/seqtrak_roll_layout.h"
#include "../components/melody_roll_canvas.h"
void seqtrak::Editor::draw(IGfx& gfx) {
  using namespace PhraseNotesView;
  if (!state_) return;
  auto& focus = state_->focus_;
  // The normal shell reads Info. Holding H switches to the hint footer.
  const auto showKeys = [&](const char* left, const char* right) {
    UI::publishShellInfo(left, right);
    UI::drawStandardFooter(gfx, left, right);
  };
  const auto& b = Layout::CONTENT;
  const auto orange = IGfxColor(0xFF8A3D);
  const int y = b.y;
  UI::publishShellFeelOverlay(false);
  gfx.fillRect(b.x, y, b.w, b.h, IGfxColor::Black());
  const auto* s = current();
  char text[64]{};
  gfx.setTextColor(orange);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  const auto readState=deviceReader().status();
  const bool syncing = !s && readState==SessionState::Reading;
  const bool retained = !s && state_->displayed_ && state_->displayed_->localPart==part_ &&
      !deviceReader().editUnknown();
  if (retained) s=state_->displayed_.get();
  if (!retained && (!s || revision_ != s->revision)) {
#else
  if (!s || revision_ != s->revision) {
#endif
    std::snprintf(text, sizeof(text), "SEQTRAK  %s", part_ == 3 ? "SAMPLER" : part_ == 2 ? "DX" : part_ ? "S2" : "S1");
    gfx.drawText(4, y, text);
    char progressText[24]{};
    const char* reason = notice_ ? notice_ : "OFFLINE";
#ifndef SEQTRAK_EDIT_SIMULATOR
    auto& reader = deviceReader();
    switch (reader.status()) {
      case SessionState::Reading:
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        if (hardwareApplying_) { reason = "CHECK / VERIFY"; break; }
#endif
        std::snprintf(progressText, sizeof(progressText), "READ %03u", unsigned(reader.progress()));
        reason = progressText;
        break;
      case SessionState::Timeout:
        reason = "TIMEOUT";
        break;
      case SessionState::TooLarge:
        reason = "TOO LARGE";
        break;
      case SessionState::Unsupported:
        reason = "UNSUPPORTED";
        break;
      case SessionState::Stale:
        // The device reported PLAY: say what to do, not just that the read is stale.
        if (reader.devicePlaying() && !reader.probeLost()) reason = "STOP SEQTRAK";
        else reason = "STALE";
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        if (reader.editUnknown()) reason = "CHECK DEVICE";
#endif
        break;
      default:
        break;
    }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (reader.editUnknown()) reason = "CHECK DEVICE";
#endif
    gfx.drawText(4, y + 24, reason);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (reader.editUnknown()) {
      std::snprintf(text, sizeof(text), "PROJECT %u  %s  PATTERN %u",
                    unsigned(reader.unknownProject()) + 1,
                    reader.unknownPart() == 2 ? "DX" : reader.unknownPart() ? "S2" : "S1",
                    unsigned(reader.unknownSlot()) + 1);
      gfx.drawText(4, y + 40, text);
      gfx.drawText(4, y + 54, "RESULT UNKNOWN");
      showKeys("ENTER READ", "CHECK SEQTRAK");
    } else
#endif
    showKeys("R RETRY", "ESC BACK");
    return;
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  if (lengthProposalSteps_ && !retained && s->revision == lengthProposalRevision_ &&
      deviceReader().status() == SessionState::Ready && !refreshPending_ &&
      !deviceReader().editUnknown() && !(engine_ && engine_->isPlaying())) {
    std::snprintf(text, sizeof(text), "SEQ %s P%u  %u>%u STEPS",
                  part_ == 3 ? "SAMPLER" : part_ == 2 ? "DX" : part_ ? "S2" : "S1",
                  unsigned(s->slot) + 1, unsigned(s->steps), unsigned(lengthProposalSteps_));
    gfx.drawText(4, y + 12, text);
    const char* why = lengthProposalError_ == LengthPreviewError::Ok
        ? ((!originKnown_ && s->count) ? "K ALIGN GRID FIRST" :
           lengthProposalSteps_ == s->steps ? "LENGTH UNCHANGED" : "ENTER WRITE")
        : lengthProposalError_ == LengthPreviewError::NoteOutsidePattern
            ? "NOTE OUTSIDE LENGTH" : "INVALID PATTERN";
    gfx.drawText(4, y + 32, why);
    gfx.drawText(4, y + 48, "L/ALT+L CHANGE  ESC CANCEL");
    showKeys(lengthProposalError_ == LengthPreviewError::Ok &&
                     (originKnown_ || !s->count) && lengthProposalSteps_ != s->steps
                 ? "ENTER WRITE" : "L CHANGE", "ESC CANCEL");
    lengthProposalShown_ = true;
    return;
  }
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
  const char* state = "READ ONLY";
#endif
  const char* left = list_ ? "V ROLL  1-3 PART" : "V LIST  1-3 PART";
  const char* right = "C NOTE  ENTER READ";
#ifdef SEQTRAK_EDIT_SIMULATOR
  state = delta_ ? "DRAFT" : "SIM";
  if (apply_) state = edit_->state() == EditState::Checking ? "CHECK" : "VERIFY";
  left = list_ ? "V ROLL  C NOTE" : "V LIST  C NOTE";
  right = "F FIELD  I IMPORT";
  if (delta_) {
    left = "ENTER APPLY";
    right = "ESC CANCEL";
  }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  left = "1-3 PART 4 DRUM";
  right = "R READ  ALT+E";
  if (hardwareDelta_ || insertDraft_ || noteSettingsOpen_) {
    left = "ENTER WRITE";
    right = "ESC CANCEL";
  }
  if (refreshPending_ && !hardwareDelta_ && !insertDraft_ && !noteSettingsOpen_) {
    left = "CHANGED";
    right = "R REFRESH";
  }
  if (retained) {
    left = syncing ? (hardwareApplying_ ? "VERIFY" : "SYNC") : "R RETRY  ESC BACK";
    right = syncing ? "ESC CANCEL" : "READ ONLY";
  }
  if (hardwareConfirm_) { left = "ENTER WRITE"; right = "ESC BACK"; }
#endif
  std::snprintf(text, sizeof(text), "SEQTRAK %s P%u %uB+%u",
                part_ == 3 ? "SAMPLER" : part_ == 2 ? "DX"
                : part_    ? "S2"
                           : "S1",
                unsigned(s->slot) + 1, unsigned(s->steps / 16),
                unsigned(s->steps % 16));
  gfx.drawText(4, y, text);
#ifdef SEQTRAK_EDIT_SIMULATOR
  gfx.setTextColor(COLOR_WHITE);
  gfx.drawText(166, y, state);
#else
  gfx.setTextColor(COLOR_WHITE);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  const char* tag = insertDraft_ ? "NEW" : hardwareDelta_ ? "DRAFT" : refreshPending_ ? "CHANGED" :
                    originKnown_ ? "GRID" : estimated_ ? "AUTO?" : "RAW";
  if (retained) {
    if (syncing) tag = hardwareApplying_ ? "VERIFY" : "SYNC";
    else if (readState==SessionState::Timeout) tag = "TIMEOUT";
    else if (readState==SessionState::Stale)
      // 60 px from x=180: the full STOP SEQTRAK text is shown on the status line.
      tag = deviceReader().devicePlaying() && !deviceReader().probeLost() ? "STOP SEQ" : "STALE";
    else if (readState==SessionState::Unsupported) tag = "BAD DATA";
    else if (readState==SessionState::TooLarge) tag = "TOO LARGE";
    else tag = "OFFLINE";
  }
  gfx.drawText(180, y, tag);
#else
  gfx.drawText(180, y, "RAW");
#endif
#endif
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
  if (state_->import_) {
    const int size = Bank<SynthPattern>::kPatterns;
    std::snprintf(text, sizeof(text), "IMPORT %u NOTES TO %c / %c%d?", unsigned(s->count),
                  'A' + voice_, 'A' + state_->import_->slot / size, 1 + state_->import_->slot % size);
    gfx.drawText(4, y + 17, text);
    gfx.setTextColor(COLOR_WHITE);
    gfx.drawText(4, y + 34, "FREE SLOT  /  LOCAL COPY");
    gfx.drawText(4, y + 48, "NOTE-OFF VELOCITY OMITTED");
    gfx.drawText(4, y + 62, "LOCAL SOUND MAY DIFFER");
    showKeys("ENTER IMPORT", "ESC BACK");
    return;
  }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  if (calibrating_) {
    gfx.drawText(4, y + 18, "IS SELECTED NOTE ON GRID?");
    std::snprintf(text, sizeof(text), "GRID OFFSET %d TICKS", calibrationOrigin_);
    gfx.drawText(4, y + 34, text);
    gfx.drawText(4, y + 50, "CONFIRM ONLY IF ON GRID");
    showKeys("ENTER ALIGN", "ESC BACK");
    return;
  }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  // The preview is a local snapshot and never replaces the Reader's authority.
  const Snapshot* localBarPreview = !list_ ? barPreview() : nullptr;
  if (localBarPreview) s = localBarPreview;
#endif
  auto noteAt = [&](int i) {
    auto n = event(*s,i,origin_);
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (i == focus.index && delta_) {
      const auto& d = edit_->after();
#elif defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    if (i == focus.index && hardwareDelta_ && hardwareField_<DeviceField::Add) {
      const auto& d = state_->hardwareAfter_;
#endif
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
      n = {(d[0]*128+d[1]-origin_)*16,(d[6]*128+d[7])*16,d[3],d[4]};
    }
#endif
    return n;
  };
  // The cell the Alt+E windows keep clear of: the focused note as it was when the window
  // opened (so a PITCH or TIME draft does not move the window), or the insert column.
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  TimingWindow::Rect noteCell{0, 13, 1, 1};
  // Where an Alt+E window may go: the roll's area (below the header) and the focused note's
  // cell. In the List the area starts right of the row markers and the cell is the focused
  // row, so the row markers stay visible. Tradeoff: the window is placed on the far vertical
  // edge of that area, so with focus on the lowest visible row (the 5th) the far edge is the
  // top, which covers the RAW/DRAFT/VERIFY tag in the header. Keeping the tag visible there
  // would need the window to cover the focused row instead; the row stays clear.
  auto windowPlace = [&](int w, int h) {
    TimingWindow::Rect area{2, 13, 236, 108};
    TimingWindow::Rect cellRect = noteCell;
    if (list_ && s) {
      area = TimingWindow::Rect{64, 13, 172, 108};
      const int visibleRow = std::clamp(focus.row(*s) - int(focus.top), 0, 4);
      cellRect = TimingWindow::Rect{62, y + 12 + visibleRow * 11, 174, 11};
    }
    return TimingWindow::place(area, w, h, cellRect);
  };
#endif
  auto drawNoteSettingsModal = [&]() {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!noteSettingsOpen_ || !s || focus.index < 0 || focus.index >= s->count) return;
    const auto& raw = (hardwareDelta_ && hardwareField_ < DeviceField::Add)
        ? state_->hardwareAfter_ : s->raw[focus.index];
    // See-through: frame only, text on black chips, so the roll behind stays visible.
    // In the SEQTRAK List the window is opaque (the list text is not for seeing through).
    constexpr int mw = TimingWindow::kDeviceW, mh = TimingWindow::kDeviceH;
    const IGfxColor panelColor(0x10141a);
    const IGfxColor chipBg = list_ ? panelColor : IGfxColor::Black();
    const auto win = windowPlace(mw, mh);
    const int mx = win.x, my = win.y;
    if (list_) gfx.fillRect(mx, my, mw, mh, panelColor);
    TimingWindow::frame(gfx, mx, my, mw, mh, orange);
    char name[8];
    formatNoteName(raw[3], name, sizeof(name));
    std::snprintf(text, sizeof(text), "NOTE SETTINGS  %s", name);
    TimingWindow::chipText(gfx, mx + 6, my + 3, text, orange, chipBg);
    static const char* const kLabels[4] = {"PITCH", "GATE", "VEL", "TIME"};
    char vals[4][16]{};
    std::snprintf(vals[0], sizeof(vals[0]), "%s (%u)", name, unsigned(raw[3]));
    std::snprintf(vals[1], sizeof(vals[1]), "%d", int(raw[6]) * 128 + int(raw[7]));
    std::snprintf(vals[2], sizeof(vals[2]), "%u", unsigned(raw[4]));
    formatTimeTicks(int(raw[0]) * 128 + int(raw[1]) - origin_, vals[3], sizeof(vals[3]));
    for (int i = 0; i < 4; ++i) {
      const int ry = my + 13 + i * 9;
      const bool sel = i == noteSettingsField_;
      if (sel) {
        gfx.fillRect(mx + 3, ry - 1, mw - 6, 10, orange);
        gfx.setTextColor(IGfxColor::Black());
        gfx.drawText(mx + 6, ry, kLabels[i]);
        gfx.drawText(mx + mw - 6 - gfx.textWidth(vals[i]), ry, vals[i]);
      } else {
        TimingWindow::chipText(gfx, mx + 6, ry, kLabels[i], COLOR_WHITE, chipBg);
        TimingWindow::chipText(gfx, mx + mw - 6 - gfx.textWidth(vals[i]), ry, vals[i],
                               COLOR_WHITE, chipBg);
      }
    }
#endif
  };
  // Alt+E on an empty step: same panel as NOTE SETTINGS, for the note to insert.
  auto drawNewNoteModal = [&]() {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!newNoteWindowOpen()) return;
    const auto& d = state_->insertDraftData_;
    constexpr int mw = TimingWindow::kDeviceW, mh = TimingWindow::kDeviceH;
    const IGfxColor panelColor(0x10141a);
    const IGfxColor chipBg = list_ ? panelColor : IGfxColor::Black();
    const auto win = windowPlace(mw, mh);
    const int mx = win.x, my = win.y;
    if (list_) gfx.fillRect(mx, my, mw, mh, panelColor);
    TimingWindow::frame(gfx, mx, my, mw, mh, orange);
    char name[8];
    formatNoteName(d.pitch, name, sizeof(name));
    std::snprintf(text, sizeof(text), "NEW NOTE  %s", name);
    TimingWindow::chipText(gfx, mx + 6, my + 3, text, orange, chipBg);
    const char* const kLabels[3] = {"PITCH", "GATE", "VEL"};
    char vals[3][16]{};
    std::snprintf(vals[0], sizeof(vals[0]), "%s (%u)", name, unsigned(d.pitch));
    std::snprintf(vals[1], sizeof(vals[1]), "%u", unsigned(d.gate));
    std::snprintf(vals[2], sizeof(vals[2]), "%u", unsigned(d.velocity));
    for (int i = 0; i < 3; ++i) {
      const int ry = my + 13 + i * 9;
      const bool sel = i == noteSettingsField_;
      if (sel) {
        gfx.fillRect(mx + 3, ry - 1, mw - 6, 10, orange);
        gfx.setTextColor(IGfxColor::Black());
        gfx.drawText(mx + 6, ry, kLabels[i]);
        gfx.drawText(mx + mw - 6 - gfx.textWidth(vals[i]), ry, vals[i]);
      } else {
        TimingWindow::chipText(gfx, mx + 6, ry, kLabels[i], COLOR_WHITE, chipBg);
        TimingWindow::chipText(gfx, mx + mw - 6 - gfx.textWidth(vals[i]), ry, vals[i],
                               COLOR_WHITE, chipBg);
      }
    }
#endif
  };
  const bool playing = engine_ && engine_->isPlaying() && s->steps > 0;
  const uint32_t elapsedTicks = playing ? engine_->transportElapsedTicks() : 0u;
  const int playStep = playing ? int((elapsedTicks / 24u) % uint32_t(s->steps)) : 0;
  const int playCycle = int(s->steps) * cell;
  const int playPosTicks =
      playing ? int((uint64_t(elapsedTicks) * 80u) % uint64_t(playCycle)) : 0;
  if (list_) {
    drawMelodyRows(gfx,focus.rows,focus.top,focus.row(*s),focus.index,
                   s->count,playCycle,orange,false,0,0,noteAt,[](int){return false;});
    // List vertical scrollbar + horizontal full-pattern overview/playhead track.
    if (s->count > 5) {
      constexpr int sbX = 237, sbH = 54;
      const int sbY = y + 12;
      const int thumbH = std::max(6, (5 * sbH) / int(s->count));
      const int maxTop = std::max(1, int(s->count) - 5);
      const int thumbY = sbY + (std::min<int>(focus.top, maxTop) * (sbH - thumbH)) / maxTop;
      gfx.fillRect(sbX, sbY, 2, sbH, IGfxColor(0x292f39));
      gfx.fillRect(sbX, thumbY, 2, thumbH, orange);
    }
    {
      constexpr int ovX = 4, ovW = 232;
      const int ovY = y + 74;
      gfx.fillRect(ovX, ovY, ovW, 2, IGfxColor(0x192432));
      for (int bStep = 16; bStep < int(s->steps); bStep += 16) {
        const int bx = ovX + (bStep * ovW) / int(s->steps);
        gfx.drawLine(bx, ovY - 1, bx, ovY + 2, IGfxColor(0x394552));
      }
      for (unsigned i = 0; i < s->count; ++i) {
        const auto n = noteAt(i);
        const int ns = std::clamp(int(n.start), 0, playCycle - 1);
        const int ne = std::clamp(int(n.start) + std::max(1, int(n.length)), ns + 1, playCycle);
        const int nx = ovX + int((int64_t(ns) * ovW) / playCycle);
        const int nx1 = ovX + int((int64_t(ne) * ovW) / playCycle);
        const bool sounding = playing && n.start <= playPosTicks && playPosTicks < n.start + n.length;
        gfx.fillRect(nx, ovY, std::max(1, nx1 - nx), 2,
                     sounding ? COLOR_WHITE : (int(i) == focus.index ? orange : IGfxColor(0x00d4ff)));
      }
      if (playing) {
        const int px = std::clamp(ovX + int((int64_t(playPosTicks) * (ovW - 1)) / playCycle),
                                  ovX, ovX + ovW - 2);
        gfx.fillRect(px, ovY - 2, 2, 6, COLOR_WHITE);
      }
    }
    if (!notice_ && focus.index>=0
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && !hardwareDelta_
#endif
        ) {
      const auto n=event(*s,focus.index,0);
      if (playing) {
        std::snprintf(text,sizeof(text),"PLAY B%d.%02d  %d/%u T%05d",
                      playStep / 16 + 1, playStep % 16 + 1,
                      focus.row(*s)+1,unsigned(s->count),int(n.start/16));
      } else {
        std::snprintf(text,sizeof(text),"NOTE %d/%u  T%05d",focus.row(*s)+1,unsigned(s->count),int(n.start/16));
      }
      gfx.drawText(4,y+82,text);
    }
  } else {
    using namespace SeqtrakRollLayout;
    constexpr int gridX = kGridX, gridY = kGridY, gridW = kGridWidth;
    constexpr int rowH = kRowHeight, rows = kRows;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    const int zoomBars = rollZoomBars();
    const bool editingDraft = hardwareDelta_ || insertDraft_ || noteSettingsOpen_;
#elif defined(SEQTRAK_EDIT_SIMULATOR)
    constexpr int zoomBars = 1;
    const bool editingDraft = delta_ != 0;
#else
    constexpr int zoomBars = 1;
    constexpr bool editingDraft = false;
#endif
    const int visibleSteps = 16 * zoomBars;
    const int activeStep = (playing && !editingDraft) ? playStep : focus.step;
    const IGfxColor panel(0x10141a), border(0x292f39), beat(0x192432);
    const IGfxColor barline(0x394552), root(0x081018), note(0x00d4ff);
    const IGfxColor attack(0xb8f4ff), selected(0xffb800), white(0xffffff);
    const int anchor =
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        insertDraft_ ? int(state_->insertDraftData_.pitch) :
#endif
        (focus.index < 0 ? 60 : int(noteAt(focus.index).pitch));
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    const bool pinAnchor = insertDraft_ || focus.index >= 0;
#else
    const bool pinAnchor = focus.index >= 0;
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    const int targetId = insertDraft_ ? SeqtrakRollPitchMap::kDraftTarget : focus.index;
#else
    const int targetId = focus.index;
#endif
    const auto geometry = makeRollPitchMap(*s, activeStep, anchor, pinAnchor, targetId, noteAt);
    const auto& pitchMap = geometry.map;
    const auto* rowPitch = pitchMap.pitch;
    const int firstStep = geometry.firstStep;
    const int start = firstStep * cell;
    const int cycle = playCycle;
    const int vertPos = pitchMap.first, vertSpan = pitchMap.total;
    auto rowForPitch = [&](int pitch) { return pitchMap.rowFor(pitch); };
    const auto screenX = [&](int pos) {
      return SeqtrakRollLayout::positionX(pos, firstStep, zoomBars);
    };
    gfx.fillRect(0, 0, 240, 135, IGfxColor::Black());
    gfx.fillRect(0, 0, 240, 12, panel);
    gfx.fillRect(0, 122, 240, 13, panel);
    gfx.drawLine(0, 11, 239, 11, border);
    gfx.drawLine(0, 122, 239, 122, border);
    gfx.setTextColor(white);
    std::snprintf(text, sizeof(text), "%s P%u", part_ == 3 ? "SAMPLER" : part_ == 2 ? "DX" : part_ ? "S2" : "S1", unsigned(s->slot) + 1);
    gfx.drawText(4, 2, text);
    std::snprintf(text, sizeof(text), "Z%d B%d/%d", zoomBars, activeStep / 16 + 1,
                  (s->steps + 15) / 16);
    gfx.drawText(82, 2, text);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (keyLock_) {
      gfx.setTextColor(selected);
      gfx.drawText(154, 2, "KEY");
      gfx.setTextColor(white);
    }
    const char* rollStatus = localBarPreview ? (state_ && state_->pasteReplace_ ? "MELODY PREV" : "LOCAL PREV") : insertDraft_ ? "NEW" : hardwareDelta_ ? "DRAFT" : refreshPending_ ? "CHANGED" :
        originKnown_ ? "GRID" : estimated_ ? "AUTO?" : "RAW";
    if (retained) {
      if (syncing) rollStatus = hardwareApplying_ ? "VERIFY" : "SYNC";
      else if (readState == SessionState::Timeout) rollStatus = "TIMEOUT";
      else if (readState == SessionState::Unsupported) rollStatus = "BAD DATA";
      else if (readState == SessionState::TooLarge) rollStatus = "TOO LARGE";
      else if (readState == SessionState::Stale)
        rollStatus = deviceReader().devicePlaying() && !deviceReader().probeLost() ? "STOP SEQ" : "STALE";
      else rollStatus = "OFFLINE";
    }
    // "MELODY PREV" is wider than the 60 px slot: it ends at the right edge instead.
    const int statusW = gfx.textWidth(rollStatus);
    gfx.drawText(statusW > 60 ? 240 - statusW : 180, 2, rollStatus);
#elif defined(SEQTRAK_EDIT_SIMULATOR)
    gfx.drawText(180, 2, state);
#else
    gfx.drawText(180, 2, "READ ONLY");
#endif
    gfx.setTextColor(COLOR_LABEL);
    for (int n = 0; n < zoomBars; ++n) {
      const int rulerStep = firstStep + n * 16;
      if (rulerStep >= s->steps) break;
      std::snprintf(text, sizeof(text), "%d", rulerStep / 16 + 1);
      gfx.drawText(SeqtrakRollLayout::stepX(rulerStep, firstStep, zoomBars) + 2, 12, text);
    }
    const int tonic = engine_
        ? ((int(engine_->sceneManager().currentScene().generatorParams.scaleRoot) % 12) + 12) % 12
        : -1;
    MelodyRollCanvas::drawGrid(gfx, rowPitch, firstStep, visibleSteps, zoomBars,
        tonic, {white, border, beat, barline, root});
    const auto& digits = MelodyRollCanvas::digits;
    auto tinyGlyph = [&](int x, int y, uint16_t bits) {
      MelodyRollCanvas::tinyGlyph(gfx, x, y, bits, white);
    };
    const int cursorX = SeqtrakRollLayout::stepX(focus.step, firstStep, zoomBars);
    gfx.drawLine(cursorX, gridY, cursorX, 121, IGfxColor(0x78602a));
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    // The Alt+E windows keep clear of this cell (see noteCell): the focused note as it was
    // when the window opened, or the insert column while a NEW NOTE draft is open.
    if (insertDraft_) {
      noteCell = {cursorX, gridY, 1, 121 - gridY};
    } else if (focus.index >= 0 && focus.index < int(s->count)) {
      const auto original = event(*s, focus.index, origin_);
      const int originalRow = rowForPitch(original.pitch);
      const int begin = int(original.start);
      const int barEnd = start + bar * zoomBars;
      if (originalRow >= 0 && begin >= start && begin < barEnd) {
        const int gx0 = std::clamp(screenX(begin), gridX, 239);
        const int gx1 = std::clamp(screenX(std::min(begin + int(original.length), barEnd)),
                                   gx0 + 1, 240);
        noteCell = {gx0, gridY + originalRow * rowH, gx1 - gx0, rowH};
      } else {
        noteCell = {cursorX, gridY, 1, 1};
      }
    }
    // While a draft is open (TIME, LENGTH, PITCH) the original stays as a dim outline
    // under the draft note, which is drawn live at its draft place below.
    if (noteSettingsOpen_ && hardwareDelta_ && hardwareField_ < DeviceField::Add &&
        focus.index >= 0 && focus.index < int(s->count)) {
      const auto original = event(*s, focus.index, origin_);
      const int originalRow = rowForPitch(original.pitch);
      const int begin = int(original.start);
      const int barEnd = start + bar * zoomBars;
      if (originalRow >= 0 && begin >= start && begin < barEnd) {
        const int gx0 = std::clamp(screenX(begin), gridX, 239);
        const int gx1 = std::clamp(screenX(std::min(begin + int(original.length), barEnd)),
                                   gx0 + 1, 240);
        gfx.drawRect(gx0, gridY + originalRow * rowH, gx1 - gx0, 5, IGfxColor(0x5a6470));
      }
    }
#endif
    int aboveWindow = 0;
    int belowWindow = 0;
    for (int pass = 0; pass < 2; ++pass) {
      for (int i = 0; i < s->count; ++i) {
        const bool chosen = i == focus.index;
        if (pass != int(chosen)) continue;
        const auto n = noteAt(i);
        const int rowIdx = rowForPitch(n.pitch);
        const bool visiblePitch = rowIdx >= 0;
        const int rowY = gridY + rowIdx * rowH;
        bool intersectsBar = false;
        for (int offset : {0, cycle, -cycle}) {
          const int begin = n.start + offset;
          const int end = std::min<int32_t>(begin + n.length, cycle);
          if (end <= start || begin >= start + bar * zoomBars || end <= 0 || begin >= cycle) continue;
          intersectsBar = true;
          if (!visiblePitch) break;
          const int x0 = std::clamp(screenX(std::max(begin, start)), gridX, 239);
          const int x1 = std::clamp(screenX(std::min<int32_t>(end, start + bar * zoomBars)), x0 + 1, 240);
          const bool sounding = playing && begin <= playPosTicks && playPosTicks < end;
          MelodyRollNote::drawBody(gfx, x0, rowY, x1 - x0, 5,
              sounding ? white : (chosen ? selected : note), begin >= start,
              sounding ? selected : attack, chosen, sounding ? orange : white);
        }
        if (intersectsBar && !visiblePitch) {
          if (n.pitch > rowPitch[0]) ++aboveWindow;
          else ++belowWindow;
        }
      }
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    bool showBadge = false;
    int badgePitch = 60;
    int badgeStart = 0;
    if (hardwareDelta_ &&
        (hardwareField_ == DeviceField::Move || hardwareField_ == DeviceField::Pitch) &&
        focus.index >= 0 && focus.index < s->count) {
      const auto edited = noteAt(focus.index);
      showBadge = true;
      badgePitch = edited.pitch;
      badgeStart = edited.start;
    } else if (insertDraft_) {
      showBadge = true;
      badgePitch = state_->insertDraftData_.pitch;
      badgeStart = insertDraftStep_ * cell;
    }
    const int badgeRow = showBadge ? rowForPitch(badgePitch) : -1;
    if (badgeRow >= 0) {
      const int rowY = gridY + badgeRow * rowH;
      const int badgeY = rowY < gridY + 2 * rowH ? rowY + 7 : rowY - 9;
      const int badgeX = std::clamp(screenX(badgeStart), gridX, 222);
      char name[8];
      formatNoteName(badgePitch, name, sizeof(name));
      gfx.fillRect(badgeX, badgeY, 18, 7, panel);
      for (int i = 0; name[i] && i < 4; ++i) {
        uint16_t glyph = 0;
        const char c = name[i];
        if (c >= '0' && c <= '9') glyph = digits[c - '0'];
        else switch (c) {
          case 'A': glyph = 0x2bed; break;
          case 'B': glyph = 0x6bae; break;
          case 'C': glyph = 0x7927; break;
          case 'D': glyph = 0x6b6e; break;
          case 'E': glyph = 0x79e7; break;
          case 'F': glyph = 0x79e4; break;
          case 'G': glyph = 0x79af; break;
          case '#': glyph = 0x5f7a; break;
          case '-': glyph = 0x01c0; break;
          default: break;
        }
        tinyGlyph(badgeX + 1 + i * 4, badgeY + 1, glyph);
      }
    }
#endif
    if (aboveWindow > 0 || belowWindow > 0) {
      char more[16];
      gfx.setTextColor(note);
      if (aboveWindow > 0) {
        std::snprintf(more, sizeof(more), "^%d", aboveWindow);
        gfx.drawText(235 - gfx.textWidth(more), gridY + 1, more);
      }
      if (belowWindow > 0) {
        std::snprintf(more, sizeof(more), "v%d", belowWindow);
        gfx.drawText(235 - gfx.textWidth(more), 114, more);
      }
    }
    // Vertical pitch scrollbar (2px) on right edge of Roll.
    {
      constexpr int vsbX = 238, vsbY = gridY, vsbH = 100;
      const int maxLowest = std::max(1, vertSpan - rows);
      const int thumbH = std::max(8, (rows * vsbH) / std::max(rows, vertSpan));
      // Highest pitches are at top rows, so invert vertPos for scrollbar Y.
      const int invPos = std::clamp(maxLowest - vertPos, 0, maxLowest);
      const int thumbY = vsbY + (invPos * (vsbH - thumbH)) / maxLowest;
      gfx.fillRect(vsbX, vsbY, 2, vsbH, border);
      gfx.fillRect(vsbX, thumbY, 2, thumbH, note);
    }
    // Horizontal bar scrollbar / overview strip at y=121..122 across pattern length.
    {
      constexpr int hsbY = 121;
      gfx.fillRect(gridX, hsbY, gridW, 2, border);
      const int totalSteps = std::max(1, int(s->steps));
      const int visEnd = std::min(totalSteps, firstStep + visibleSteps);
      const int tx0 = gridX + (firstStep * gridW) / totalSteps;
      const int tx1 = std::max(tx0 + 4, gridX + (visEnd * gridW) / totalSteps);
      gfx.fillRect(tx0, hsbY, std::min(gridW, tx1 - tx0), 2, orange);
      if (playing) {
        const int px = std::clamp(
            gridX + int((int64_t(playPosTicks) * (gridW - 2)) / playCycle),
            gridX, 238);
        gfx.fillRect(px, hsbY - 1, 2, 3, white);
      }
    }
    if (playing) {
      if (playStep >= firstStep && playStep < firstStep + visibleSteps) {
        const int playX = std::clamp(screenX(playPosTicks), gridX, 237);
        // Draw ruler playhead triangle AND full-height vertical sweep across notes.
        for (int dy = 0; dy < 4; ++dy) {
          const int halfWidth = (3 - dy) * 2 / 3;
          for (int dx = -halfWidth; dx <= halfWidth; ++dx)
            if (playX + dx >= gridX && playX + dx < 240)
              gfx.drawPixel(playX + dx, 14 + dy, white);
        }
        gfx.drawLine(playX, gridY, playX, 120, white);
      }
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (insertDraft_) {
      const int draftRow = rowForPitch(state_->insertDraftData_.pitch);
      if (draftRow >= 0) {
        const int rowY = gridY + draftRow * rowH;
        const int beginBase = insertDraftStep_ * cell;
        const int gateTicks = int(state_->insertDraftData_.gate) * 16;
        for (int offset : {0, cycle, -cycle}) {
          const int begin = beginBase + offset;
          const int end = std::min<int32_t>(begin + gateTicks, cycle);
          if (end <= start || begin >= start + bar * zoomBars || end <= 0 || begin >= cycle) continue;
          const int x0 = std::clamp(screenX(std::max(begin, start)), gridX, 239);
          const int x1 = std::clamp(screenX(std::min<int32_t>(end, start + bar * zoomBars)), x0 + 1, 240);
          gfx.fillRect(x0, rowY, x1 - x0, 5, IGfxColor(0x1e3a4a));
          gfx.drawRect(x0, rowY, x1 - x0, 5, white);
        }
      }
    }
#endif
    gfx.setTextColor(white);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (insertDraft_) {
      char name[8];
      formatNoteName(state_->insertDraftData_.pitch, name, sizeof(name));
      std::snprintf(text, sizeof(text), "NEW %s G%u V%u ENT", name,
                    unsigned(state_->insertDraftData_.gate), unsigned(state_->insertDraftData_.velocity));
      gfx.drawText(4, 125, text);
    } else
#endif
    if (focus.index >= 0) {
      const auto n = noteAt(focus.index);
      char name[8];
      formatNoteName(n.pitch, name, sizeof(name));
      int chordPosition = 0;
      const int chordCount = focus.chord(*s, chordPosition);
      if (chordCount)
        std::snprintf(text, sizeof(text), "%s %d/%d G%d V%d",
                      name, chordPosition, chordCount, int(n.length / 16), int(n.velocity));
      else
        std::snprintf(text, sizeof(text), "%s B%d.%02d G%d V%d", name,
                      focus.step / 16 + 1, focus.step % 16 + 1, int(n.length / 16), int(n.velocity));
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      std::snprintf(text + std::strlen(text), sizeof(text) - std::strlen(text),
                    " +%u", unsigned(gateStepTicks()));
#endif
#ifdef SEQTRAK_EDIT_SIMULATOR
      if (delta_) {
        const auto value = [&](const auto& data) {
          return field_ == EditField::Gate ? int(data[6] * 128 + data[7]) :
              int(data[field_ == EditField::Pitch ? 3 : 4]);
        };
        std::snprintf(text, sizeof(text), "%s %d > %d", name,
                      value(edit_->before()), value(edit_->after()));
      }
#elif defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
      if (hardwareDelta_ && hardwareField_ < DeviceField::Add) {
        const auto& old = s->raw[focus.index];
        const auto value = [&](const auto& data) {
          if (hardwareField_ == DeviceField::Move) return int(data[0] * 128 + data[1]);
          return hardwareField_ == DeviceField::Gate ? int(data[6] * 128 + data[7]) :
              int(data[hardwareField_ == DeviceField::Pitch ? 3 : 4]);
        };
        const char* field = hardwareField_ == DeviceField::Move ? "TIME" :
            hardwareField_ == DeviceField::Gate ? "GATE" :
            hardwareField_ == DeviceField::Pitch ? "PITCH" : "VEL";
        if (hardwareField_ == DeviceField::Move) {
          char before[16], after[16];
          formatTimeTicks(int(old[0] * 128 + old[1]) - origin_, before, sizeof(before));
          formatTimeTicks(int(state_->hardwareAfter_[0] * 128 + state_->hardwareAfter_[1]) - origin_,
                          after, sizeof(after));
          std::snprintf(text, sizeof(text), "%s %s %s>%s", name, field, before, after);
        } else {
          std::snprintf(text, sizeof(text), "%s %s %d>%d", name, field,
                        value(old), value(state_->hardwareAfter_));
        }
      }
#endif
      gfx.drawText(4, 125, text);
    } else {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      // Empty step: show the length the next Enter, N or Alt+E inserts.
      const uint16_t gate = part_ < 4 ? state_->insertDefaults_[part_].gate : 120;
      const char* label = newNoteLengthName(gate);
      if (label) {
        std::snprintf(text, sizeof(text), "B%d.%02d  ENTER ADD  NEW %s", focus.step / 16 + 1,
                      focus.step % 16 + 1, label);
      } else {
        std::snprintf(text, sizeof(text), "B%d.%02d  ENTER ADD  NEW %uT", focus.step / 16 + 1,
                      focus.step % 16 + 1, unsigned(gate));
      }
#else
      std::snprintf(text, sizeof(text), "B%d.%02d  ENTER ADD", focus.step / 16 + 1, focus.step % 16 + 1);
#endif
      gfx.drawText(4, 125, text);
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (localBarPreview) {
      gfx.fillRect(0, 123, 240, 12, panel);
      if (state_->pasteReplace_) {
        // Melody replace: OLD/NEW (or DEL/ADD progress) with S/D on the left, the key on the right.
        char left[32]{}, right[16]{};
        melodyPasteFooter(left, sizeof(left), right, sizeof(right));
        gfx.drawText(4, 125, left);
        gfx.drawText(236 - gfx.textWidth(right), 125, right);
      } else {
        gfx.drawText(4, 125, state_->pasteWriting_ ? "WRITING... ESC STOP" : "ENTER WRITE  ESC CANCEL");
      }
    } else if (hardwareConfirm_) {
      gfx.fillRect(0, 123, 240, 12, panel);
      char target[8];
      formatNoteName(state_->hardwareAfter_[3], target, sizeof(target));
      const int targetStep = hardwareField_ == DeviceField::Delete ?
          focus.stepFor(*s, draftIndex_) : (state_->hardwareAfter_[0] * 128 + state_->hardwareAfter_[1] - origin_) / 120;
      std::snprintf(text, sizeof(text), "%s %s S%d T%d ENT",
                    hardwareField_ == DeviceField::Delete ? "DELETE" : "DUPLICATE",
                    target, targetStep + 1, state_->hardwareAfter_[0] * 128 + state_->hardwareAfter_[1]);
      gfx.drawText(4, 125, text);
    } else if (retained && !(state_ && notice_ && notice_ == state_->problem_)) {
      // The melody summary stays on this line only while it is the notice; any later
      // notice replaces it and the read-only hint returns.
      gfx.fillRect(0, 123, 240, 12, panel);
      gfx.drawText(4, 125, "READ ONLY  R READ");
    } else if (noteSettingsOpen_ || newNoteWindowOpen()) {
      // The Alt+E window's keys: the window is only a frame, so they go on this line.
      gfx.fillRect(0, 123, 240, 12, panel);
      gfx.drawText(4, 125, notice_ ? notice_
          : newNoteWindowOpen() ? "ENT INSERT  ESC CANCEL" : "ENT WRITE  ESC CANCEL");
    } else if (notice_) {
      gfx.fillRect(0, 123, 240, 12, panel);
      gfx.drawText(4, 125, notice_);
    } else if (lengthProposalSteps()) {
      gfx.fillRect(0, 123, 240, 12, panel);
      const char* proposal = lengthProposalError() == LengthPreviewError::Ok
          ? "ENTER TO APPLY" : lengthProposalError() == LengthPreviewError::NoteOutsidePattern
          ? "NOTE OUTSIDE" : "INVALID PATTERN";
      std::snprintf(text, sizeof(text), "%u STEPS  %s", unsigned(lengthProposalSteps()), proposal);
      gfx.drawText(4, 125, text);
    }
    if (UI::isHintOverlayActive() && !noteSettingsOpen_) {
      gfx.fillRect(0, 110, 240, 25, panel);
      gfx.drawLine(0, 110, 239, 110, border);
      gfx.setTextColor(COLOR_LABEL);
      gfx.drawText(4, 113, "C-C/V BAR J ZOOM G GATE L LEN M KEY");
      gfx.drawText(4, 124, "N NEW  A-E EDIT  A-L/R GATE  Q HEAR");
    }
    drawNoteSettingsModal();
    drawNewNoteModal();
#else
    if (notice_) {
      gfx.fillRect(0, 123, 240, 12, panel);
      gfx.drawText(4, 125, notice_);
    }
    if (UI::isHintOverlayActive()) {
      gfx.fillRect(0, 110, 240, 25, panel);
      gfx.drawLine(0, 110, 239, 110, border);
      gfx.setTextColor(COLOR_LABEL);
      gfx.drawText(4, 113, "1-3 PART  V LIST  C NOTE  R READ");
      gfx.drawText(4, 124, "L/R STEP  A-U/D SCROLL  ESC BACK");
    }
#endif
    return;
  }
  gfx.setTextColor(COLOR_WHITE);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  if (insertDraft_) {
    char name[8];
    formatNoteName(state_->insertDraftData_.pitch, name, sizeof(name));
    std::snprintf(text, sizeof(text), "NEW %s S%d G%u ENT", name,
                  insertDraftStep_ + 1, unsigned(state_->insertDraftData_.gate));
    gfx.drawText(4, y + 72, text);
    if (notice_) gfx.drawText(4, y + 82, notice_);
    showKeys(left, right);
    return;
  }
#endif
  if (!s->count) gfx.drawText(4,y+72,"EMPTY  ENTER ADD");
  else if (notice_
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      && !hardwareDelta_
#endif
      )
    gfx.drawText(4, y + 82, notice_);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  if (hardwareConfirm_) {
    const auto& d=state_->hardwareAfter_;
    const int step=hardwareField_==DeviceField::Delete ? focus.stepFor(*s,draftIndex_) : (d[0]*128+d[1]-origin_)/120;
    std::snprintf(text,sizeof(text),"%s STEP %d TICK %d",
                  hardwareField_==DeviceField::Delete ? "DELETE" : "DUPLICATE", step+1,d[0]*128+d[1]);
    gfx.drawText(4,y+82,text);
  }
#endif
  if (focus.index >= 0) {
    int position;
    const int count = focus.chord(*s, position);
    const auto n = event(*s, focus.index, 0);
    char name[8];
    formatNoteName(n.pitch, name, sizeof(name));
    std::snprintf(text, sizeof(text), "%s %d/%d V%u G%d", name, position, count,
                  unsigned(n.velocity), int(n.length / 16));
#ifdef SEQTRAK_EDIT_SIMULATOR
    const char* field = field_ == EditField::Gate    ? "GATE"
                        : field_ == EditField::Pitch ? "PITCH"
                                                     : "VEL";
    if (delta_) {
      auto value = [&](const auto& d) {
        return field_ == EditField::Gate ? d[6] * 128 + d[7]
                                         : int(d[field_ == EditField::Pitch ? 3 : 4]);
      };
      std::snprintf(text, sizeof(text), "%s %d/%d %s %d > %d", name, position, count, field,
                    value(edit_->before()), value(edit_->after()));
    } else
      std::snprintf(text + std::strlen(text), sizeof(text) - std::strlen(text), "  [%s]", field);
#endif
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!hardwareDelta_) {
      gfx.drawText(222, y + 72, "G");
    }
    if (hardwareDelta_ && hardwareField_<DeviceField::Add) {
      std::snprintf(text,sizeof(text),"PROJECT %u  STEP %d  KEEP STOPPED",unsigned(s->project)+1,focus.step+1);
      gfx.drawText(4,y+82,text);
      const auto& old = s->raw[focus.index];
      const auto value = [&](const auto& data) {
        if (hardwareField_==DeviceField::Move) return int(data[0]*128+data[1]);
        return hardwareField_ == DeviceField::Gate ? int(data[6] * 128 + data[7])
               : int(data[hardwareField_ == DeviceField::Pitch ? 3 : 4]);
      };
      const char* nameField = hardwareField_==DeviceField::Move ? "TIME" : hardwareField_ == DeviceField::Gate ? "GATE"
          : hardwareField_ == DeviceField::Pitch ? "PITCH" : "VEL";
      if (hardwareField_ == DeviceField::Move) {
        char before[16], after[16];
        formatTimeTicks(int(old[0]*128+old[1]) - origin_, before, sizeof(before));
        formatTimeTicks(int(state_->hardwareAfter_[0]*128+state_->hardwareAfter_[1]) - origin_,
                        after, sizeof(after));
        std::snprintf(text, sizeof(text), "%s %s %s>%s", name, nameField, before, after);
      } else {
        std::snprintf(text, sizeof(text), "%s %s %d>%d", name, nameField,
                      value(old), value(state_->hardwareAfter_));
      }
    }
#endif
    gfx.drawText(4, y + 72, text);
#ifndef SEQTRAK_EDIT_SIMULATOR
    const unsigned gate = unsigned(n.length / 16);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!hardwareDelta_) {
#endif
      formatPhraseLength(gate,text,sizeof(text),480);
      gfx.drawText(126, y + 72, text);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    }
#endif
#endif
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  drawNoteSettingsModal();
  if (!hardwareDelta_ && !noteSettingsOpen_ && !retained && !refreshPending_) {
    UI::publishShellInfo(left, right);
    UI::drawStandardFooter(gfx, "ALT L/R LEN  C NOTE", "V VIEW  I IMPORT");
    return;
  }
  // The window's keys go to the footer, so the window itself is only a frame and labels.
  if (noteSettingsOpen_ || newNoteWindowOpen()) {
    const char* keys = newNoteWindowOpen() ? "ENT INSERT  ESC CANCEL" : "ENT WRITE  ESC CANCEL";
    showKeys(notice_ ? notice_ : keys, "");
    return;
  }
#endif
  showKeys(left, right);
}
