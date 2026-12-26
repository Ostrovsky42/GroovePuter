void TB303ParamsPage::drawSoundBank(IGfx& gfx) {
  const auto p = UI::arrangementStyle();
  UI::publishPanel(UI::Panel::More);
  const int bound=mini_acid_.boundSound(voice_index_);
  const char* modes[]={"FOLLOW","LOCK","LIVE"};
  char text[42];
  gfx.setTextColor(p.ink);
  std::snprintf(text,sizeof(text),"SOUND %c     %02u / 16    %s",
                voice_index_?'B':'A',sound_slot_+1,modes[int(mini_acid_.soundMode(voice_index_))]);
  gfx.drawText(7,20,text);
  gfx.drawLine(6,31,233,31,p.rule);
  gfx.fillRect(6,35,228,14,p.cursor);
  gfx.setTextColor(p.background);
  std::snprintf(text,sizeof(text),"%s  %s",sound_naming_?"STORE AS":"< SLOT >",
                sound_naming_?sound_label_:mini_acid_.soundName(sound_slot_));
  gfx.drawText(11,38,text);
  gfx.setTextColor(p.text);
  if (bound<0) std::snprintf(text,sizeof(text),"MATERIAL   UNBOUND");
  else std::snprintf(text,sizeof(text),"MATERIAL   %02d %s",bound+1,mini_acid_.soundName(bound));
  gfx.drawText(7,54,text);
  gfx.drawText(7,69,sound_naming_?"TYPE NAME    ENTER STORE":"S STORE SOUND    M MODE");
  gfx.drawText(7,82,sound_naming_?"ESC CANCEL":"ENTER BIND  X UNBIND  C CLEAR LIVE");
  if (mini_acid_.soundError(voice_index_)) {
    gfx.setTextColor(p.warning);
    gfx.drawText(7,96,"SOUND NOT READY");
  }
  UI::publishShellInfo(sound_naming_?"ENTER STORE":"L/R SLOT","ESC BACK");
  UI::drawStandardFooter(gfx,sound_naming_?"[ENT]STORE":"[L/R]SLOT","[ESC]BACK");
}

bool TB303ParamsPage::handleSoundBank(const UIEvent& e) {
  if (e.alt || e.ctrl || (e.meta && !UIInput::navCode(e))) return false;
  if (e.repeat && !UIInput::navCode(e)) return true;
  if (sound_naming_ && (e.key==8 || e.key==127)) {
    const auto len=std::strlen(sound_label_);
    if (len) sound_label_[len-1]=0;
    return true;
  }
  if (UIInput::isBack(e) || e.key==96 || e.scancode==GROOVEPUTER_ESCAPE) {
    if (sound_naming_) sound_naming_=false;
    else sound_open_=false;
    return true;
  }
  const int key=std::toupper(static_cast<unsigned char>(e.key));
  bool ok=true;
  if (sound_naming_) {
    if (UIInput::isConfirm(e)) {
      if (!sound_label_[0]) std::snprintf(sound_label_,sizeof(sound_label_),"SOUND %02u",sound_slot_+1);
      withAudioGuard([&] { ok=mini_acid_.storeSound(voice_index_,sound_slot_,sound_label_); });
      if (ok) { sound_naming_=false; UI::showToast("SOUND STORED",800); }
    } else if (std::isalnum(key) || key=='-') {
      auto len=std::strlen(sound_label_);
      if (len<12) { sound_label_[len]=char(key); sound_label_[len+1]=0; }
    }
  } else if (UIInput::isLeft(e) || UIInput::isRight(e)) {
    sound_slot_=(sound_slot_+(UIInput::isRight(e)?1:15))%16;
  } else if (key=='S') {
    sound_label_[0]=0;
    sound_naming_=true;
  } else if (key=='M') {
    withAudioGuard([&] {
      ok=mini_acid_.setSoundMode(voice_index_,SoundMode((int(mini_acid_.soundMode(voice_index_))+1)%3));
    });
  } else if (key=='C') {
    withAudioGuard([&] { mini_acid_.clearSoundLive(voice_index_); });
  } else if (key=='X' || UIInput::isConfirm(e)) {
    const int slot=key=='X'?-1:sound_slot_;
    if (slot>=0 && std::strcmp(mini_acid_.soundName(slot),"-")==0) {
      UI::showToast("STORE A SOUND FIRST",1100);
      return true;
    }
    auto ticket=mini_acid_.prepareSoundBind(voice_index_,slot);
    withAudioGuard([&] { ok=mini_acid_.commitSoundBind(ticket); });
  }
  if (!ok) UI::showToast("SOUND NOT READY",1100);
  return true;
}
