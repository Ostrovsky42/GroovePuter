// Included by the synth page, after the shared Roll/List drawing primitives.
void seqtrak::Editor::draw(IGfx& gfx) {
  using namespace PhraseNotesView;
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
  const bool retained = !s && displayed_ && displayed_->localPart==part_ &&
      !deviceReader().editUnknown();
  if (retained) s=displayed_.get();
  if (!retained && (!s || revision_ != s->revision)) {
#else
  if (!s || revision_ != s->revision) {
#endif
    std::snprintf(text, sizeof(text), "SEQTRAK  %s", part_ == 2 ? "DX" : part_ ? "S2" : "S1");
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
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        reason = reader.editUnknown() ? "CHECK DEVICE" : "STALE";
#else
        reason = "STALE";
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
  right = "R READ  F EDIT";
  if (hardwareDelta_) { left = "ENTER WRITE"; right = "ESC CANCEL"; }
  if (refreshPending_ && !hardwareDelta_) { left = "CHANGED"; right = "R REFRESH"; }
  if (retained) {
    left = syncing ? (hardwareApplying_ ? "VERIFY" : "SYNC") : "R RETRY  ESC BACK";
    right = syncing ? "ESC CANCEL" : "READ ONLY";
  }
  if (hardwareConfirm_) { left = "ENTER WRITE"; right = "ESC BACK"; }
#endif
  std::snprintf(text, sizeof(text), "SEQTRAK %s P%u %uB+%u",
                part_ == 2 ? "DX"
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
  const char* tag = hardwareDelta_ ? "DRAFT" : refreshPending_ ? "CHANGED" :
                    originKnown_ ? "GRID" : estimated_ ? "AUTO?" : "RAW";
  if (retained) {
    if (syncing) tag = hardwareApplying_ ? "VERIFY" : "SYNC";
    else if (readState==SessionState::Timeout) tag = "TIMEOUT";
    else if (readState==SessionState::Stale) tag = "STALE";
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
  if (import_) {
    const int size = Bank<SynthPattern>::kPatterns;
    std::snprintf(text, sizeof(text), "IMPORT %u NOTES TO %c / %c%d?", unsigned(s->count),
                  'A' + voice_, 'A' + import_->slot / size, 1 + import_->slot % size);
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
  auto noteAt = [&](int i) {
    auto n = event(*s,i,origin_);
#ifdef SEQTRAK_EDIT_SIMULATOR
    if (i == focus_.index && delta_) {
      const auto& d = edit_->after();
#elif defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
    if (i == focus_.index && hardwareDelta_ && hardwareField_<DeviceField::Add) {
      const auto& d = hardwareAfter_;
#endif
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
      n = {(d[0]*128+d[1]-origin_)*16,(d[6]*128+d[7])*16,d[3],d[4]};
    }
#endif
    return n;
  };
  if (list_) {
    drawMelodyRows(gfx,focus_.rows,focus_.top,focus_.row(*s),focus_.index,
                   s->count,s->steps*cell,orange,false,0,0,noteAt,[](int){return false;});
    if (!notice_ && focus_.index>=0
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        && !hardwareDelta_
#endif
        ) {
      const auto n=event(*s,focus_.index,0);
      std::snprintf(text,sizeof(text),"NOTE %d/%u  T%05d",focus_.row(*s)+1,unsigned(s->count),int(n.start/16));
      gfx.drawText(4,y+82,text);
    }
  } else {
    const int anchor = focus_.index < 0 ? 60 : s->raw[focus_.index][3];
    int low = anchor, high = anchor;
    for (unsigned i = 0; i < s->count; ++i) {
      if (focus_.stepFor(*s, i) != focus_.step) continue;
      const int pitch = s->raw[i][3];
      low = std::min(low, pitch);
      high = std::max(high, pitch);
    }
    const int lowest = std::clamp((high - low < 10 ? (high + low) / 2 - 4 : anchor - 5) + pitchScroll_, 0, 118);
    const int start = focus_.step / 16 * bar;
    const auto toX = [&](int pos) { return x(pos, start, 24, b.w - 28); };
    drawMelodyGrid(gfx, lowest, -1, toX, start, bar / 4, focus_.step * cell);
    std::snprintf(text, sizeof(text), "B%d/%d S%d  ENT ADD D DUP BS DEL", focus_.step / 16 + 1, (s->steps + 15) / 16, focus_.step+1);
    gfx.setTextColor(COLOR_LABEL);
    gfx.drawText(4, y + 9, text);
    const int cycle = s->steps * cell;
    gfx.drawRect(23, y + 16, toX(cycle) - 22, 52, orange);
    for (int pass = 0; pass < 2; ++pass)
      for (int i = 0; i < s->count; ++i) {
        const bool chosen = i == focus_.index;
        if (pass != int(chosen)) continue;
        const auto n = noteAt(i);
        if (n.pitch < lowest || n.pitch >= lowest + 10) continue;
        const int rowY = y + 17 + (lowest + 9 - n.pitch) * 5;
        for (int offset : {0, cycle, -cycle}) {
          const int begin = n.start + offset;
          const int end = std::min<int32_t>(begin + n.length, cycle);
          if (end <= start || begin >= start + bar || end <= 0 || begin >= cycle) continue;
          const int a = toX(begin), z = std::max(a + 1, toX(end));
          drawRollNote(gfx,a,z,z,rowY,5,orange,chosen,begin<start);
          if (offset) gfx.fillRect(a, rowY, 1, 5, COLOR_WHITE);
        }
      }
  }
  gfx.setTextColor(COLOR_WHITE);
  if (!s->count) gfx.drawText(4,y+72,"EMPTY  ENTER ADD");
  else if (notice_
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
      && !hardwareDelta_
#endif
      )
    gfx.drawText(4, y + 82, notice_);
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  if (hardwareConfirm_) {
    const auto& d=hardwareAfter_;
    const int step=hardwareField_==DeviceField::Delete ? focus_.stepFor(*s,draftIndex_) : (d[0]*128+d[1]-origin_)/120;
    std::snprintf(text,sizeof(text),"%s STEP %d TICK %d",
                  hardwareField_==DeviceField::Delete ? "DELETE" : "DUPLICATE", step+1,d[0]*128+d[1]);
    gfx.drawText(4,y+82,text);
  }
#endif
  if (focus_.index >= 0) {
    int position;
    const int count = focus_.chord(*s, position);
    const auto n = event(*s, focus_.index, 0);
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
      const char* field = hardwareField_ == DeviceField::Gate ? "G" :
                          hardwareField_ == DeviceField::Pitch ? "N" : hardwareField_==DeviceField::Move ? "T" : "V";
      gfx.drawText(222, y + 72, field);
    }
    if (hardwareDelta_ && hardwareField_<DeviceField::Add) {
      std::snprintf(text,sizeof(text),"PROJECT %u  STEP %d  KEEP STOPPED",unsigned(s->project)+1,focus_.step+1);
      gfx.drawText(4,y+82,text);
      const auto& old = s->raw[focus_.index];
      const auto value = [&](const auto& data) {
        if (hardwareField_==DeviceField::Move) return int(data[0]*128+data[1]);
        return hardwareField_ == DeviceField::Gate ? int(data[6] * 128 + data[7])
               : int(data[hardwareField_ == DeviceField::Pitch ? 3 : 4]);
      };
      const char* nameField = hardwareField_==DeviceField::Move ? "TIME" : hardwareField_ == DeviceField::Gate ? "GATE"
          : hardwareField_ == DeviceField::Pitch ? "PITCH" : "VEL";
      std::snprintf(text, sizeof(text), "%s %s %d>%d", name, nameField,
                    value(old), value(hardwareAfter_));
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
  if (!hardwareDelta_ && !retained && !refreshPending_) {
    UI::publishShellInfo(left, right);
    UI::drawStandardFooter(gfx, "ALT L/R LEN  C NOTE", "V VIEW  I IMPORT");
    return;
  }
#endif
  showKeys(left, right);
}
