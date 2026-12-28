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
  const auto skin = UI::arrangementStyle();
  const auto voice = skin.track(ownerVoice_);
  const int y = b.y;
  UI::publishShellFeelOverlay(false);
  gfx.fillRect(b.x, y, b.w, b.h, skin.background);
  const auto* s = current();
  char text[64]{};
  gfx.setTextColor(skin.text);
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
                    reader.unknownPart() == 3 ? "SAMPLER" :
                    reader.unknownPart() == 2 ? "DX" : reader.unknownPart() ? "S2" : "S1",
                    unsigned(reader.unknownSlot()) + 1);
      gfx.drawText(4, y + 40, text);
      gfx.drawText(4, y + 54, "RESULT UNKNOWN");
      if (state_->interrupted_)
        gfx.drawText(4, y + 68, "CHECK SAME UNIT / ENTER READ");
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
    if ((originKnown_ || !s->count) && (lengthProposalError_ == LengthPreviewError::Ok ||
        lengthProposalError_ == LengthPreviewError::NoteOutsidePattern)) {
      std::snprintf(text, sizeof(text), "REMOVE %u  CUT %u  ADD 0",
                    unsigned(lengthImpact_.removed), unsigned(lengthImpact_.shortened));
      gfx.drawText(4, y + 48, text);
    }
    gfx.drawText(4, y + 64, "L/ALT+L CHANGE  ESC CANCEL");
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
  const char* partLabel = part_ == 3 ? "SAMPLER" : part_ == 2 ? "DX" : part_ ? "S2" : "S1";
  if (list_) {
    std::snprintf(text, sizeof(text), "SQ %s P%u   %u STEPS",
                  partLabel, unsigned(s->slot) + 1, unsigned(s->steps));
  } else {
    std::snprintf(text, sizeof(text), "SEQTRAK %s P%u %uB+%u", partLabel,
                  unsigned(s->slot) + 1, unsigned(s->steps / 16), unsigned(s->steps % 16));
  }
  gfx.drawText(4, y, text);
#ifdef SEQTRAK_EDIT_SIMULATOR
  gfx.setTextColor(skin.text);
  gfx.drawText(list_ ? 236 - gfx.textWidth(state) : 166, y, state);
#else
  gfx.setTextColor(skin.text);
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
    gfx.setTextColor(skin.text);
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
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  // Only the list uses a floating window. Keep its row labels unobstructed.
  auto windowPlace = [&](int w, int h) {
    const int row = std::clamp(focus.row(*s) - int(focus.top), 0, 4);
    return TimingWindow::place({64, 13, 172, 108}, w, h, {62, y + 12 + row * 11, 174, 11});
  };
#endif
  auto drawNoteSettingsModal = [&]() {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!noteSettingsOpen_ || !s || focus.index < 0 || focus.index >= s->count) return;
    const auto& raw = (hardwareDelta_ && hardwareField_ < DeviceField::Add)
        ? state_->hardwareAfter_ : s->raw[focus.index];
    constexpr int mw = TimingWindow::kDeviceW, mh = TimingWindow::kDeviceH;
    const auto panelColor = skin.cellOff;
    const IGfxColor chipBg = list_ ? panelColor : IGfxColor::Black();
    const auto win = windowPlace(mw, mh);
    const int mx = win.x, my = win.y;
    if (list_) gfx.fillRect(mx, my, mw, mh, panelColor);
    TimingWindow::frame(gfx, mx, my, mw, mh, skin.divider);
    char name[8];
    formatNoteName(raw[3], name, sizeof(name));
    std::snprintf(text, sizeof(text), "NOTE SETTINGS  %s", name);
    TimingWindow::chipText(gfx, mx + 6, my + 3, text, skin.text, chipBg);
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
        gfx.fillRect(mx + 3, ry - 1, mw - 6, 10, skin.cursor);
        gfx.setTextColor(IGfxColor::Black());
        gfx.drawText(mx + 6, ry, kLabels[i]);
        gfx.drawText(mx + mw - 6 - gfx.textWidth(vals[i]), ry, vals[i]);
      } else {
        TimingWindow::chipText(gfx, mx + 6, ry, kLabels[i], skin.text, chipBg);
        TimingWindow::chipText(gfx, mx + mw - 6 - gfx.textWidth(vals[i]), ry, vals[i],
                               skin.text, chipBg);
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
    const auto panelColor = skin.cellOff;
    const IGfxColor chipBg = list_ ? panelColor : IGfxColor::Black();
    const auto win = windowPlace(mw, mh);
    const int mx = win.x, my = win.y;
    if (list_) gfx.fillRect(mx, my, mw, mh, panelColor);
    TimingWindow::frame(gfx, mx, my, mw, mh, skin.divider);
    char name[8];
    formatNoteName(d.pitch, name, sizeof(name));
    std::snprintf(text, sizeof(text), "NEW NOTE  %s", name);
    TimingWindow::chipText(gfx, mx + 6, my + 3, text, skin.text, chipBg);
    const char* const kLabels[3] = {"PITCH", "GATE", "VEL"};
    char vals[3][16]{};
    std::snprintf(vals[0], sizeof(vals[0]), "%s (%u)", name, unsigned(d.pitch));
    std::snprintf(vals[1], sizeof(vals[1]), "%u", unsigned(d.gate));
    std::snprintf(vals[2], sizeof(vals[2]), "%u", unsigned(d.velocity));
    for (int i = 0; i < 3; ++i) {
      const int ry = my + 13 + i * 9;
      const bool sel = i == noteSettingsField_;
      if (sel) {
        gfx.fillRect(mx + 3, ry - 1, mw - 6, 10, skin.cursor);
        gfx.setTextColor(IGfxColor::Black());
        gfx.drawText(mx + 6, ry, kLabels[i]);
        gfx.drawText(mx + mw - 6 - gfx.textWidth(vals[i]), ry, vals[i]);
      } else {
        TimingWindow::chipText(gfx, mx + 6, ry, kLabels[i], skin.text, chipBg);
        TimingWindow::chipText(gfx, mx + mw - 6 - gfx.textWidth(vals[i]), ry, vals[i],
                               skin.text, chipBg);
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
    const auto layout = MelodyListView::layout(b);
    focus.top = PhraseNotesView::scroll(focus.top, focus.row(*s), s->count);
    MelodyListView::draw(gfx, layout, focus.rows, focus.top, focus.index,
                         s->count, playCycle, voice, false, false, 0, noteAt,
                         [](int){return false;}, playing ? playPosTicks : -1, &skin);
    gfx.setTextColor(skin.secondary);
    if (!notice_ && focus.index>=0
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && !hardwareDelta_ && !hardwareConfirm_ && !insertDraft_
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
      gfx.drawText(4, layout.detail, text);
    }
  } else {
    using SeqtrakCompactRoll::Canvas;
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
    const int activeStep = (playing && !editingDraft) ? playStep : focus.step;
    const auto white = skin.text;
    const auto panel = skin.background;
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    const bool settings = newNoteWindowOpen() || (noteSettingsOpen_ && focus.index >= 0 && focus.index < s->count);
    const bool velocity = settings && noteSettingsField_ == 2;
#else
    constexpr bool settings = false, velocity = false;
#endif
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
    // A manually scrolled view may have hidden the focused pitch before Alt+E.
    if (settings) rollView_.targetId = -1;
    const auto geometry = makeRollPitchMap(*s, activeStep, anchor, pinAnchor, targetId, noteAt);
    const auto& pitchMap = geometry.map;
    const int firstStep = geometry.firstStep;
    const int start = firstStep * cell;
    const int cycle = playCycle;
    const MelodyRollGeometry::Window window{start, bar * zoomBars, cycle, cell,
                                            focus.step * cell, playing ? playPosTicks : -1};
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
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
#elif defined(SEQTRAK_EDIT_SIMULATOR)
    const char* rollStatus = state;
#else
    const char* rollStatus = "READ ONLY";
#endif
    const bool linked = linkedRollVisible();
    if (linked) {
      const auto theme = UI::themePalette();
      const int tonic = engine_ ? ProjectKey::pitchClass(
          engine_->sceneManager().currentScene().generatorParams.scaleRoot) : -1;
      const MelodyRollCanvas::Frame frame{window, pitchMap, focus.index, tonic,
          {theme.text, theme.grid, theme.gridDim, theme.secondary, theme.panel},
          voice, skin.background, skin.cursor, skin.divider, {}, skin.live};
      gfx.fillRect(0, 0, 240, 135, theme.background);
      const char* partName = part_ == 3 ? "SMP" : partLabel;
      std::snprintf(text, sizeof(text), "%s P%u Z%d B%d/%d %s%s", partName,
                    unsigned(s->slot) + 1, zoomBars, activeStep / 16 + 1, (s->steps + 15) / 16,
                    playing ? "PLAY " : "", rollStatus);
      UI::UiStatusSnapshot status{};
      status.context = ownerVoice_ == 1 ? UI::UiStatusContext::SynthB : UI::UiStatusContext::SynthA;
      if (gfx.textWidth(text) > 124)
        std::snprintf(text, sizeof(text), "%s P%u %s%s", partName, unsigned(s->slot) + 1,
                      playing ? "PLAY " : "", rollStatus);
      UI::drawArrangementHeader(gfx, status, "SEQTRAK MELODY", text);
      gfx.drawLine(3, 123, 236, 123, skin.divider);
      gfx.setTextColor(skin.secondary);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (keyLock_) gfx.drawText(215, 125, "KEY");
      else {
        std::snprintf(text, sizeof(text), "+%u", unsigned(gateStepTicks()));
        gfx.drawText(215, 125, text);
      }
#endif
      MelodyRollCanvas::grid(gfx, frame);
      for (int i = 0; i < zoomBars && firstStep + i * 16 < s->steps; ++i) {
        const int number = firstStep / 16 + i + 1;
        const int x = window.x(start + i * bar) + 2;
        if (number >= 10)
          MelodyRollCanvas::tinyGlyph(gfx, x, 16, MelodyRollCanvas::digits[number / 10], skin.secondary);
        MelodyRollCanvas::tinyGlyph(gfx, x + (number >= 10 ? 4 : 0), 16,
                                    MelodyRollCanvas::digits[number % 10], skin.secondary);
      }
      const auto overflow = MelodyRollCanvas::draw(gfx, frame, s->count, noteAt);
      MelodyRollCanvas::indicators(gfx, frame, overflow);
    } else {
      gfx.fillRect(b.x, b.y, b.w, b.h, panel);
      const Canvas canvas{gfx, skin, window, pitchMap, velocity, voice};
      gfx.setTextColor(skin.cursor);
      std::snprintf(text, sizeof(text), "SQ %s P%u", part_ == 3 ? "SMP" : partLabel, unsigned(s->slot) + 1);
      gfx.drawText(4, 17, text);
      gfx.setTextColor(white);
      std::snprintf(text, sizeof(text), "Z%d B%d/%d", zoomBars, activeStep / 16 + 1, (s->steps + 15) / 16);
      gfx.drawText(66, 17, text);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (!keyLock_) {
        std::snprintf(text, sizeof(text), "+%u", unsigned(gateStepTicks()));
        gfx.setTextColor(skin.secondary);
        gfx.drawText(137, 17, text);
      } else {
        gfx.setTextColor(skin.cursor);
        gfx.drawText(140, 17, "KEY");
        gfx.setTextColor(white);
      }
#endif
      gfx.setTextColor(skin.secondary);
      gfx.drawText(236 - gfx.textWidth(rollStatus), 17, rollStatus);
      canvas.grid(zoomBars, !settings);
      bool above = false, below = false;
      for (int i = 0; i < s->count; ++i)
        if (i != focus.index) canvas.note(noteAt(i), Canvas::Layer::Note, above, below);
      if (focus.index >= 0 && focus.index < s->count) {
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        if (hardwareDelta_ && hardwareField_ < DeviceField::Add)
          canvas.note(event(*s, focus.index, origin_), Canvas::Layer::Original, above, below);
#endif
        canvas.note(noteAt(focus.index), Canvas::Layer::Focus, above, below);
      }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      if (insertDraft_) {
        const auto& d = state_->insertDraftData_;
        canvas.note({insertDraftStep_ * cell, int(d.gate) * 16, d.pitch, d.velocity},
                    Canvas::Layer::Insert, above, below);
      }
#endif
      gfx.setTextColor(skin.secondary);
      if (above && !settings) gfx.drawText(230, 26, "^");
      if (below && !settings) gfx.drawText(223, 26, "v");
    }
    const int detailY = linked ? 125 : 96;
    const auto clearDetail = [&] {
      gfx.fillRect(0, detailY - 2, 240, linked ? 12 : 15, panel);
    };
    showKeys(left, right);
    gfx.setTextColor(white);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (settings) {
      const bool adding = newNoteWindowOpen();
      const auto& d = state_->insertDraftData_;
      const auto n = adding ? PhraseNotesView::Note{insertDraftStep_ * cell, int(d.gate) * 16, d.pitch, d.velocity}
                            : noteAt(focus.index);
      char pitch[8], gate[12], vel[8], timing[16];
      formatNoteName(n.pitch, pitch, sizeof(pitch));
      std::snprintf(gate, sizeof(gate), "%d", int(n.length / 16));
      std::snprintf(vel, sizeof(vel), "%u", unsigned(n.velocity));
      formatTimeTicks(n.start / 16, timing, sizeof(timing));
      std::snprintf(text, sizeof(text), "%s  %s", adding ? "NEW NOTE" : "NOTE SETTINGS", pitch);
      gfx.setTextColor(skin.cursor);
      gfx.drawText(4, 26, text);
      const char* labels[] = {"PITCH", "GATE", "VEL", "TIME"};
      const char* values[] = {pitch, gate, vel, timing};
      for (int i = 0; i < (adding ? 3 : 4); ++i) {
        const int x = 4 + i * 55;
        const bool hot = i == noteSettingsField_;
        if (hot) gfx.fillRect(x - 2, 90, 49, 10, skin.cursor);
        gfx.setTextColor(hot ? skin.background : skin.secondary);
        gfx.drawText(x, 91, labels[i]);
        gfx.setTextColor(hot ? skin.cursor : skin.text);
        gfx.drawText(x, 101, values[i]);
      }
      if (!adding && hardwareDelta_) {
        const auto old = event(*s, focus.index, origin_);
        char original[16];
        if (noteSettingsField_ == 3) formatTimeTicks(old.start / 16, original, sizeof(original));
        else std::snprintf(original, sizeof(original), "%d",
                           noteSettingsField_ == 0 ? old.pitch : noteSettingsField_ == 1 ? old.length / 16 : old.velocity);
        char midiPitch[5];
        std::snprintf(midiPitch, sizeof(midiPitch), "%u", unsigned(n.pitch));
        std::snprintf(text, sizeof(text), "%s %s>%s", labels[noteSettingsField_], original,
                      noteSettingsField_ == 0 ? midiPitch : values[noteSettingsField_]);
        gfx.setTextColor(skin.secondary);
        if (gfx.textWidth(text) <= 120) gfx.drawText(234 - gfx.textWidth(text), 26, text);
      }
      const char* action = adding ? "ENT INSERT  ESC CANCEL" : "ENT WRITE  ESC CANCEL";
      showKeys(notice_ ? notice_ : action, "");
      return;
    }
    if (insertDraft_) {
      char name[8];
      formatNoteName(state_->insertDraftData_.pitch, name, sizeof(name));
      std::snprintf(text, sizeof(text), "NEW %s G%u V%u ENT", name,
                    unsigned(state_->insertDraftData_.gate), unsigned(state_->insertDraftData_.velocity));
      gfx.drawText(4, detailY, text);
    } else
#endif
    if (focus.index >= 0) {
      const auto n = noteAt(focus.index);
      char name[8];
      formatNoteName(n.pitch, name, sizeof(name));
      int chordPosition = 0;
      const int chordCount = focus.chord(*s, chordPosition);
      if (chordCount > 1)
        std::snprintf(text, sizeof(text), "%s %d/%d  STEP %02d  G%d V%d",
                      name, chordPosition, chordCount, focus.step % 16 + 1, int(n.length / 16), int(n.velocity));
      else
        std::snprintf(text, sizeof(text), "%-4s STEP %02d   GATE %-5d  VEL %d",
                      name, focus.step % 16 + 1, int(n.length / 16), int(n.velocity));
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
      gfx.drawText(4, detailY, text);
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
      gfx.drawText(4, detailY, text);
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (localBarPreview) {
      clearDetail();
      if (state_->pasteReplace_) {
        // Melody replace: OLD/NEW (or DEL/ADD progress) with S/D on the left, the key on the right.
        char left[32]{}, right[16]{};
        melodyPasteFooter(left, sizeof(left), right, sizeof(right));
        gfx.drawText(4, detailY, left);
        gfx.drawText(236 - gfx.textWidth(right), detailY, right);
      } else {
        std::snprintf(text, sizeof(text), "ADD %u  %s", unsigned(state_->pasteTotal_),
                      state_->pasteWriting_ ? "WRITING... ESC STOP" : "ENTER WRITE  ESC CANCEL");
        gfx.drawText(4, detailY, text);
      }
    } else if (hardwareConfirm_) {
      clearDetail();
      char target[8];
      formatNoteName(state_->hardwareAfter_[3], target, sizeof(target));
      const int targetStep = hardwareField_ == DeviceField::Delete ?
          focus.stepFor(*s, draftIndex_) : (state_->hardwareAfter_[0] * 128 + state_->hardwareAfter_[1] - origin_) / 120;
      std::snprintf(text, sizeof(text), "%s %s S%d T%d ENT",
                    hardwareField_ == DeviceField::Delete ? "DELETE" : "DUPLICATE",
                    target, targetStep + 1, state_->hardwareAfter_[0] * 128 + state_->hardwareAfter_[1]);
      gfx.drawText(4, detailY, text);
    } else if (retained && !(state_ && notice_ && notice_ == state_->problem_)) {
      // The melody summary stays on this line only while it is the notice; any later
      // notice replaces it and the read-only hint returns.
      clearDetail();
      gfx.drawText(4, detailY, "READ ONLY  R READ");
    } else if (notice_) {
      clearDetail();
      gfx.drawText(4, detailY, notice_);
    } else if (lengthProposalSteps()) {
      clearDetail();
      const char* proposal = lengthProposalError() == LengthPreviewError::Ok
          ? "ENTER TO APPLY" : lengthProposalError() == LengthPreviewError::NoteOutsidePattern
          ? "NOTE OUTSIDE" : "INVALID PATTERN";
      std::snprintf(text, sizeof(text), "%u STEPS  %s", unsigned(lengthProposalSteps()), proposal);
      gfx.drawText(4, detailY, text);
    }
    if (UI::isHintOverlayActive()) {
      gfx.fillRect(0, linked ? 110 : 93, 240, linked ? 25 : 16, panel);
      gfx.setTextColor(skin.secondary);
      gfx.drawText(4, linked ? 113 : 94, "C-C/V BAR J ZOOM G GATE L LEN M KEY");
      if (linked) gfx.drawText(4, 124, "N NEW  A-E EDIT  A-L/R GATE  Q HEAR");
      else UI::drawStandardFooter(gfx, "N NEW  A-E EDIT", "A-L/R GATE  Q HEAR");
    }
#else
    if (notice_) {
      clearDetail();
      gfx.drawText(4, detailY, notice_);
    }
#endif
    return;
  }
  gfx.setTextColor(skin.text);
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
#ifndef SEQTRAK_EDIT_SIMULATOR
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (!hardwareDelta_)
#endif
    {
      char length[22];
      formatPhraseLength(unsigned(n.length / 16), length, sizeof(length), 480);
      std::snprintf(text, sizeof(text), "%s  %s  V%u G%d", name, length,
                    unsigned(n.velocity), int(n.length / 16));
      if (count > 1) {
        char chord[16];
        std::snprintf(chord, sizeof(chord), "%d/%d", position, count);
        if (gfx.textWidth(text) + gfx.textWidth(chord) <= 226)
          gfx.drawText(236 - gfx.textWidth(chord), y + 72, chord);
      }
    }
#endif
    gfx.drawText(4, y + 72, text);
  }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  drawNoteSettingsModal();
  if (!hardwareDelta_ && !noteSettingsOpen_ && !retained && !refreshPending_) {
    UI::publishShellInfo(left, right);
    UI::drawStandardFooter(gfx, "ALT L/R LEN  C NOTE", calibrated_ ? "V VIEW  I IMPORT" : "I IMPORT");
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
