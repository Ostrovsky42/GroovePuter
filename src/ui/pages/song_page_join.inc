// K auditions two adjacent SONG rows. Keep the panels in playback order,
// with one shared pitch range per synth so a jump across the seam is visible.
void SongPage::drawJoin(IGfx& gfx) {
  UI::publishPanel(UI::Panel::Join);
  const auto p = UI::arrangementStyle();
  const auto base = p.cellOff;
  const auto strong = p.cellBeat;
  const auto& manager = mini_acid_.sceneManager();
  const auto& scene = manager.currentScene();
  const int slot = mini_acid_.songPlaybackSlot();
  const auto& song = scene.songs[slot];
  const bool reverse = manager.isSongReverseAtSlot(slot);
  const int first = mini_acid_.loopStartRow(), last = mini_acid_.loopEndRow();
  const int rows[] = {reverse ? last : first, reverse ? first : last};
  const int current = mini_acid_.songPlayheadPosition();
  const int bars = mini_acid_.cycleBarCount(), bar = mini_acid_.cycleBarIndex();
  const int step = std::clamp(mini_acid_.currentStep(), 0, 15);
  const int page = mini_acid_.currentPageIndex();

  // Read only resident step patterns. A Melody slot can still contain an
  // unrelated step pattern, so resolve the row's STEPS override first.
  const SynthPattern* patterns[2][2]{};
  int low[] = {127, 127}, high[] = {-1, -1};
  for (int side = 0; side < 2; ++side) {
    const int row = rows[side];
    for (int v = 0; v < 2; ++v) {
      const int id = song.positions[row].patterns[v];
      if (mini_acid_.songCellMaterialKind(v, id, row) != MiniAcid::SongCellMaterialKind::Pattern)
        continue;
      const auto& banks = v ? scene.synthBBanks : scene.synthABanks;
      const auto& pattern = banks[songPatternBank(id)].patterns[songPatternIndexInBank(id)];
      patterns[side][v] = &pattern;
      for (const auto& event : pattern.steps) {
        if (event.note < 0) continue;
        low[v] = std::min(low[v], int(event.note));
        high[v] = std::max(high[v], int(event.note));
      }
    }
  }

  gfx.setFont(GfxFont::kFont5x7);
  gfx.fillRect(Layout::CONTENT.x, Layout::CONTENT.y, Layout::CONTENT.w, Layout::CONTENT.h,
               p.background);
  auto text = [&](int x, int y, const char* label, IGfxColor color) {
    gfx.setTextColor(color);
    gfx.drawText(x, y, label);
  };
  text(4, 19, "JOIN", p.cursor);
  text(4, 38, "DRUM", p.secondary);
  text(4, 59, "BASS", p.secondary);
  text(4, 80, "LEAD", p.secondary);
  char label[32];
  constexpr int width = 96, cell = width / 16;
  for (int side = 0; side < 2; ++side) {
    const int x = 35 + side * 105, row = rows[side];
    const bool live = current == row;
    std::snprintf(label, sizeof label, "ROW %02d", row + 1);
    if (live) {
      gfx.fillRect(x, 17, 51, 11, p.live);
      for (int i = 0; i < 3; ++i) gfx.fillRect(x + 3 + i, 20 + i, 1, 5 - 2 * i, p.background);
    }
    text(x + 9, 19, label, live ? p.background : p.secondary);
    const int span = std::min(34, bars * 12);
    for (int i = 0; i < bars; ++i) {
      const int left = x + 92 - span + span * i / bars;
      gfx.fillRect(left, 21, span * (i + 1) / bars - span * i / bars - 2, 3,
                   live && bar == i ? p.live : p.rule);
    }

    const int px = x + cell * step;
    if (live) {
      gfx.fillRect(px, 30, 1, 64, p.live);
      gfx.fillRect(px, 30, 5, 2, p.live);
      gfx.fillRect(px, 92, 5, 2, p.live);
    }
    for (int lane = 0; lane < 3; ++lane) {
      const int y = 32 + lane * 21;
      const int track = lane == 0 ? int(SongTrack::Drums) : lane - 1;
      const auto ink = p.track(track);
      const int id = song.positions[row].patterns[track];
      gfx.fillRect(x, y, width, 18, live ? strong : base);
      auto caption = [&](const char* name, IGfxColor color) {
        text(x + (width - gfx.textWidth(name)) / 2, y + 5, name, color);
      };
      if (id < 0) {
        caption(id == -2 ? "WAIT" : "--", id == -2 ? p.warning : p.rule);
        continue;
      }
      if (lane && !mini_acid_.isTrackActive(track)) {
        caption("MUTE", p.secondary);
        continue;
      }
      if (lane && live) {
        const auto state = mini_acid_.songVoiceDisplayState(track);
        if (state == MiniAcid::SongVoiceDisplayState::Held ||
            state == MiniAcid::SongVoiceDisplayState::Awaiting ||
            state == MiniAcid::SongVoiceDisplayState::LoadFailed) {
          caption(songVoiceStateLabel(state), p.warning);
          continue;
        }
      }
      if (songPatternPage(id) != page || (lane && !patterns[side][track])) {
        formatSongPatternLabel(mini_acid_, static_cast<SongTrack>(track), id,
                               label, sizeof label, row);
        caption(label, ink);
        continue;
      }
      for (int beat = 1; beat < 4; ++beat) gfx.fillRect(x + beat * 24, y, 1, 18, p.rule);
      if (!lane) {
        const auto& kit = scene.drumBanks[songPatternBank(id)].patterns[songPatternIndexInBank(id)];
        for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
          const auto hit = mini_acid_.isTrackActive(2 + v) ? ink : p.rule;
          const int dy = 14 - v * 12 / (DrumPatternSet::kVoices - 1);
          for (int i = 0; i < DrumPattern::kSteps; ++i)
            if (kit.voices[v].steps[i].hit) gfx.fillRect(x + cell * i + 1, y + dy, 4, 2, hit);
        }
      } else {
        const auto& pattern = *patterns[side][track];
        const int range = high[track] - low[track];
        for (int i = 0; i < SynthPattern::kSteps; ++i) {
          const int note = pattern.steps[i].note;
          if (note < 0) continue;
          const int dy = range > 0 ? (note - low[track]) * 11 / range : 5;
          gfx.fillRect(x + cell * i + 1, y + 13 - dy, 5, 3, ink);
        }
      }
      // Leave captions legible when the playhead crosses an address or MUTE.
      if (live) gfx.fillRect(px, y, 1, 18, p.live);
    }
  }
  gfx.fillRect(134, 30, 1, 64, p.divider);
  for (int i = 0; i < 4; ++i) gfx.fillRect(134 + i, 19 + i, 1, 7 - 2 * i, p.ink);
  std::snprintf(label, sizeof label, "SONG %c", 'A' + slot);
  text(4, 99, label, p.text);
  if (song.positions[first].dx || song.positions[last].dx) {
    for (int side = 0; side < 2; ++side) {
      const int number = song.positions[rows[side]].dx;
      if (number && number <= 16)
        std::snprintf(label, sizeof label, "DX %c%02d",
                      scene.dxMelodies.active(number - 1) ? 'M' : 'P', number);
      else std::snprintf(label, sizeof label, "DX --");
      text(53 + side * 80, 99, mini_acid_.dxAudible() ? label : "DX MUTE", p.synth(2));
    }
  } else UI::drawTakeWaveform(gfx, mini_acid_, {49, 95, 128, 13});
  std::snprintf(label, sizeof label, "BAR %d/%d", (current == rows[1] ? bars : 0) + bar + 1,
                bars * 2);
  text(236 - gfx.textWidth(label), 99, label, p.secondary);

  char back[28];
  if (!preview_.song) std::snprintf(back, sizeof back, "ESC TO PATTERN");
  else if (preview_.loop)
    std::snprintf(back, sizeof back, "ESC TO LOOP %02d-%02d", preview_.start + 1, preview_.end + 1);
  else
    std::snprintf(back, sizeof back, "ESC TO SONG");
  std::snprintf(label, sizeof label, "JOIN %d>%d K END", rows[0] + 1, rows[1] + 1);
  UI::publishShellInfo(label, back);
  UI::publishShellFooter("K / SPACE END JOIN", back);
}
