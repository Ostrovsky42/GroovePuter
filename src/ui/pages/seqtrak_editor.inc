// Included by the synth page, after the shared Roll/List drawing primitives.
void seqtrak::Editor::draw(IGfx& gfx) {
  using namespace PhraseNotesView;
  const auto& b = Layout::CONTENT;
  const auto orange = IGfxColor(0xFF8A3D);
  const int y = b.y;
  UI::publishShellFeelOverlay(false);
  gfx.fillRect(b.x, y, b.w, b.h, IGfxColor::Black());
  const auto* s = current();
  char text[64]{};
  gfx.setTextColor(orange);
  if (!s || revision_ != s->revision) {
    gfx.drawText(4, y, "SEQTRAK  S1");
    const char* reason = notice_ ? notice_ : "OFFLINE";
#ifndef SEQTRAK_EDIT_SIMULATOR
    auto& reader = deviceReader();
    switch (reader.status()) {
      case SessionState::Reading:
        std::snprintf(text, sizeof(text), "READ %03u", unsigned(reader.progress()));
        reason = text;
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
        reason = "STALE";
        break;
      default:
        break;
    }
#endif
    gfx.drawText(4, y + 24, reason);
    UI::drawStandardFooter(gfx, "ENTER RETRY", "ESC BACK");
    return;
  }
  const char* state = "READ ONLY";
  const char* left = "C NOTE";
  const char* right = "ENTER READ  ESC EXIT";
#ifdef SEQTRAK_EDIT_SIMULATOR
  state = delta_ ? "DRAFT" : "SIM";
  if (apply_) state = edit_->state() == EditState::Checking ? "CHECK" : "VERIFY";
  if (confirm_) state = "APPLY?";
  if (discard_) state = "DISCARD?";
  left = list_ ? "V ROLL  C NOTE" : "V LIST  C NOTE";
  right = "F FIELD  I IMPORT";
  if (delta_) {
    left = "ENTER APPLY";
    right = "ESC CANCEL";
  }
  if (discard_ || confirm_) {
    left = "ENTER YES";
    right = "ESC BACK";
  }
#endif
  std::snprintf(text, sizeof(text), "SEQTRAK %s P%u   %s",
                part_ == 2 ? "DX"
                : part_    ? "S2"
                           : "S1",
                unsigned(s->slot) + 1, state);
  gfx.drawText(4, y, text);
#ifdef SEQTRAK_EDIT_SIMULATOR
  if (import_) {
    const int size = Bank<SynthPattern>::kPatterns;
    std::snprintf(text, sizeof(text), "IMPORT %u NOTES TO %c / %c%d?", unsigned(s->count),
                  'A' + voice_, 'A' + import_->slot / size, 1 + import_->slot % size);
    gfx.drawText(4, y + 17, text);
    gfx.setTextColor(COLOR_WHITE);
    gfx.drawText(4, y + 34, "FREE SLOT  /  LOCAL COPY");
    gfx.drawText(4, y + 48, "NOTE-OFF VELOCITY OMITTED");
    gfx.drawText(4, y + 62, "LOCAL SOUND MAY DIFFER");
    UI::drawStandardFooter(gfx, "ENTER IMPORT", "ESC BACK");
    return;
  }
#endif
  if (!s->count)
    gfx.drawText(4, y + 29, "EMPTY");
  else if (list_) {
    const int selected = focus_.row(*s);
    focus_.top = scroll(focus_.top, selected, s->count);
    for (int r = 0; r < 5 && r + focus_.top < s->count; ++r) {
      const int id = focus_.rows[r + focus_.top];
      const auto n = event(*s, id, 0);
      const int rowY = y + 12 + r * 11;
      const bool chosen = focus_.index == id;
      drawMelodyListHighlight(gfx, rowY, chosen, false);
      char name[8];
      formatNoteName(n.pitch, name, sizeof(name));
      std::snprintf(text, sizeof(text), "%03d %-4s T%05d G%05d V%03u", id + 1, name,
                    int(n.start / 16), int(n.length / 16), unsigned(n.velocity));
      gfx.setTextColor(chosen ? COLOR_WHITE : orange);
      gfx.drawText(5, rowY + 1, text);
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
    const int lowest = std::clamp(high - low < 10 ? (high + low) / 2 - 4 : anchor - 5, 0, 118);
    const int start = focus_.step / 16 * bar;
    const auto toX = [&](int pos) { return x(pos, start, 24, b.w - 28); };
    drawMelodyGrid(gfx, lowest, -1, toX, start, bar / 4, focus_.step * cell);
    std::snprintf(text, sizeof(text), "BAR %d/%d", focus_.step / 16 + 1, (s->steps + 15) / 16);
    gfx.setTextColor(COLOR_LABEL);
    gfx.drawText(4, y + 9, text);
    const int cycle = s->steps * cell;
    gfx.drawRect(23, y + 16, toX(cycle) - 22, 52, orange);
    for (int pass = 0; pass < 2; ++pass)
      for (int i = 0; i < s->count; ++i) {
        const bool chosen = i == focus_.index;
        if (pass != int(chosen)) continue;
        auto n = event(*s, i, origin_);
#ifdef SEQTRAK_EDIT_SIMULATOR
        if (chosen && delta_) {
          const auto& d = edit_->after();
          n.pitch = d[3];
          n.length = (d[6] * 128 + d[7]) * 16;
        }
#endif
        if (n.pitch < lowest || n.pitch >= lowest + 10) continue;
        const int rowY = y + 17 + (lowest + 9 - n.pitch) * 5;
        for (int offset : {0, cycle, -cycle}) {
          const int begin = n.start + offset;
          const int end = std::min<int32_t>(begin + n.length, cycle);
          if (end <= start || begin >= start + bar || end <= 0 || begin >= cycle) continue;
          const int a = toX(begin), z = std::max(a + 1, toX(end));
          drawMelodyBlock(gfx, a, z, rowY, 5, orange);
          if (chosen) gfx.drawRect(a - 1, rowY - 1, z - a + 2, 7, COLOR_WHITE);
          if (offset) gfx.fillRect(a, rowY, 1, 5, COLOR_WHITE);
        }
      }
  }
  gfx.setTextColor(COLOR_WHITE);
  if (notice_)
    gfx.drawText(4, y + 72, notice_);
  else if (focus_.index >= 0) {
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
    gfx.drawText(4, y + 72, text);
  }
  UI::drawStandardFooter(gfx, left, right);
}
