#pragma once

// Included by song_page.cpp. LIVE is a view of the playback song; the edit
// slot, JOIN, selection and user loop remain untouched.
void SongPage::closeLiveMatrix() {
  if (!matrixOpen_) return;
  withRuntimeAudioGuard([&] { mini_acid_.endLiveWindow(); });
  matrixOpen_ = false;
}

bool SongPage::handleLiveMatrix(UIEvent& e) {
  using namespace SongLive;
  if (e.event_type != GROOVEPUTER_KEY_DOWN) return false;
  if (e.alt || e.ctrl || (e.meta && !UIInput::navCode(e)) || e.key == ' ') return false;
  if (e.repeat && !UIInput::navCode(e)) return true;
  auto& scene = mini_acid_.sceneManager().currentScene();
  const int length = mini_acid_.sceneManager().songLengthAtSlot(mini_acid_.songPlaybackSlot());
  const char key = normalizedSongR4Key(e);
  if (!matrixOpen_) {
    matrixView_ = scene.liveView;
    matrixView_.normalize(length);
    matrixCursor_ = 0;
    matrixOpen_ = true;
    return true;
  }
  if (UIInput::isBack(e) || e.key == 96 || e.scancode == GROOVEPUTER_ESCAPE || key == 'z') {
    if (mini_acid_.liveQueuedRow() >= 0 && key != 'z') {
      withRuntimeAudioGuard([&]{ mini_acid_.cancelLiveLaunch(); });
    } else closeLiveMatrix();
    return true;
  }
  if (UIInput::isConfirm(e)) {
    Result result;
    withRuntimeAudioGuard([&] {
      result = mini_acid_.requestLiveLaunch(matrixView_.first + matrixCursor_, matrixView_.first,
                                            matrixView_.count, matrixView_.when);
    });
    if (result == Result::Busy) UI::showToast("SONG BUSY",900);
    if (result == Result::NotReady) UI::showToast("NOT READY",900);
    return true;
  }
  if (UIInput::navCode(e)) {
    const int delta = UIInput::isLeft(e) || UIInput::isUp(e) ? -1 : 1;
    matrixCursor_ = (matrixCursor_ + delta + matrixView_.count) % matrixView_.count;
    return true;
  }
  const unsigned before = matrixView_.encode();
  if (UIInput::isTab(e)) matrixView_.when = LaunchWhen((int(matrixView_.when) + 1) % 4);
  if (key == 'a' && matrixView_.first) --matrixView_.first;
  if (key == 'd' && matrixView_.first + matrixView_.count < length) ++matrixView_.first;
  if (key == 's' && matrixView_.count > 1) --matrixView_.count;
  if (key == 'w' && matrixView_.count < 8) ++matrixView_.count;
  matrixView_.normalize(length);
  matrixCursor_ = std::min(matrixCursor_,int(matrixView_.count)-1);
  if (matrixView_.encode() != before) {
    withRuntimeAudioGuard([&] {
      mini_acid_.cancelLiveLaunch();
      scene.liveView = matrixView_;
      GroovePuterState::markSceneMutated();
    });
  }
  return true;
}

void SongPage::drawLiveMatrix(IGfx& gfx) {
  const auto p = UI::arrangementStyle();
  LayoutManager::clearContent(gfx);
  const int song = mini_acid_.songPlaybackSlot();
  const int active = mini_acid_.songModeEnabled() ? mini_acid_.currentSongPosition() : -1;
  const int queued = mini_acid_.liveQueuedRow();
  matrixView_.normalize(mini_acid_.sceneManager().songLengthAtSlot(song));
  matrixCursor_ = std::min(matrixCursor_,int(matrixView_.count)-1);
  const int width = 198 / matrixView_.count;
  constexpr const char* labels[kSongColumnCount] = {"A","B","DX","DRUMS","VOICE"};
  auto laneY = [](int lane) { return 46 + 9 * lane; };
  char text[32];
  gfx.setTextColor(p.ink);
  std::snprintf(text,sizeof(text),"LIVE %c",int('A'+song));
  gfx.drawText(5,18,text);
  gfx.setTextColor(p.live);
  if (active >= 0) std::snprintf(text,sizeof(text),"%s %03d",mini_acid_.isPlaying()?"PLAY":"FROM",active+1);
  gfx.drawText(54,18,active >= 0 ? text : "PATTERN");
  gfx.setTextColor(p.warning);
  if (queued >= 0) {
    std::snprintf(text,sizeof(text),"Q %03d",queued+1);
    gfx.drawText(117,18,text);
  } else if (mini_acid_.liveLaunchResult()==SongLive::Result::NotReady) {
    gfx.drawText(114,18,"NOT READY");
  }
  const char* boundary = mini_acid_.liveBoundaryName(matrixView_.when);
  gfx.setTextColor(p.ink);
  gfx.drawText(235-gfx.textWidth(boundary),18,boundary);
  gfx.drawLine(4,29,235,29,p.rule);
  for (int i=0;i<kSongColumnCount;++i) {
    gfx.setTextColor(songLaneInk(p, kSongColumns[i]));
    gfx.drawText(4,laneY(i),labels[i]);
  }
  for (int i=0;i<matrixView_.count;++i) {
    const int row = matrixView_.first + i;
    const int x = 38 + width*i;
    const bool selected = i == matrixCursor_;
    const auto bg = row == active ? p.cellBeat : p.cellOff;
    gfx.fillRect(x,32,width-2,61,bg);
    if (selected) gfx.fillRect(x,32,width-2,11,p.cursor);
    gfx.setTextColor(selected ? p.background : row == active ? p.live : p.text);
    std::snprintf(text,sizeof(text),"%02d",row+1);
    gfx.drawText(x+(width-2-gfx.textWidth(text))/2,34,text);
    if (row == active) gfx.fillRect(x,43,width-2,2,p.live);
    if (row == queued) gfx.fillRect(x,92,width-2,2,p.warning);
    for (int t=0;t<kSongColumnCount;++t) {
      const auto lane = kSongColumns[t];
      const int pat = gridPatternAt(mini_acid_, song, row, lane);
      if (pat >= 0) std::snprintf(text,sizeof(text),"%02d",pat+1);
      gfx.setTextColor(pat < 0 ? p.secondary : songLaneInk(p, lane));
      const char* label = pat == -2 ? "P" : pat < 0 ? "-" : text;
      gfx.drawText(x+(width-2-gfx.textWidth(label))/2,laneY(t),label);
    }
  }
  gfx.setTextColor(p.secondary);
  gfx.drawText(5,98,"A/D MOVE    S/W SIZE    TAB TIME");
  UI::publishShellInfo("ENTER LAUNCH", queued >= 0 ? "ESC CANCEL" : "ESC BACK");
  UI::drawStandardFooter(gfx,"[ENT]LAUNCH",queued >= 0 ? "[ESC]CANCEL" : "[ESC]BACK");
}
