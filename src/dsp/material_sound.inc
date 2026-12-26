// Control-side operations run under the normal audio mutation gate. Only
// followSound and soundManual are called by the sequencer.
namespace {
int overrideIndex(SynthEngineType from, SynthEngineType to, int knob) {
  if (from == to) return knob;
  if (from == SynthEngineType::TB303 && to == SynthEngineType::WAVEMORPH)
    return knob == 3 ? 0 : knob == 4 ? 1 : knob == 5 ? 3 : -1;
  if (from == SynthEngineType::WAVEMORPH && to == SynthEngineType::TB303)
    return knob == 0 ? 3 : knob == 1 ? 4 : knob == 3 ? 5 : -1;
  return -1;
}
}

int MiniAcid::soundAddress_(int v) const {
  if (unsigned(v)>=2) return -1;
  if (pairPlay_[v].active && !songMode_)
    return songPatternFromPageBankIndex(currentPageIndex(),current303BankIndex(v),
                                        pairPlay_[v].base+pairPlay_[v].phase);
  const int slot=display303PatternIndex(v);
  return slot>=0 && slot<kMaxPatterns && songPatternPage(slot)==currentPageIndex()?slot:-1;
}

int MiniAcid::boundSound(int v) const {
  const int slot=soundAddress_(v);
  if (slot<0 || !sounds_) return -1;
  return sounds_->parts[v].lookup(slot,
      sceneManager_.currentScene().materialSlots[v][slot%kPatternsPerPage].id.value);
}

const char* MiniAcid::soundName(int slot) const {
  if (!sounds_ || unsigned(slot)>=16 || !sounds_->bank[slot].state.paramCount) return "-";
  return sounds_->bank[slot].name;
}

SoundMode MiniAcid::soundMode(int v) const {
  return sounds_ && unsigned(v)<2 ? sounds_->parts[v].mode : SoundMode::Follow;
}

bool MiniAcid::soundError(int v) const {
  return soundLoadError_ || (sounds_ && unsigned(v)<2 && sounds_->parts[v].error);
}

bool MiniAcid::storeSound(int v, int slot, const char* name) {
  if (unsigned(v)>=2 || unsigned(slot)>=16 || !name || !*name || !synthVoices_[v]) return false;
  if (!sounds_) sounds_.reset(new (std::nothrow) MaterialSounds{});
  if (!sounds_) return false;
  const auto state=synthVoices_[v]->getState();
  if (!state.paramCount) return false;
  for (auto& part : sounds_->parts) {
    for (auto link : part.links) if (link == slot+1) {
      if (!part.prepare(state.engineType,sampleRateValue)) return false;
      break;
    }
  }
  auto& patch=sounds_->bank[slot];
  char label[13]{};
  std::snprintf(label,sizeof(label),"%.12s",name);
  std::memcpy(patch.name,label,sizeof(label));
  patch.state=state;
  return true;
}

MiniAcid::SoundBind MiniAcid::prepareSoundBind(int v, int slot) {
  SoundBind ticket;
  const int address=soundAddress_(v);
  if (!sounds_ || address<0 || slot < -1 || slot>=16) return ticket;
  ticket.original=sceneManager_.currentScene().materialSlots[v][address%kPatternsPerPage].id;
  if (slot>=0) {
    const auto& state=sounds_->bank[slot].state;
    if (!state.paramCount) return ticket;
    // Disk I/O and construction stay outside the publication gate.
    if (!ticket.original.valid()) {
      ticket.fresh=PatternPagingService::allocateMaterialId();
      if (!ticket.fresh.valid()) return ticket;
    }
    if (synthVoices_[v]->engineType()!=state.engineType) {
      ticket.standby.reset(new (std::nothrow) SwappableSynthVoice(sampleRateValue,state.engineType));
      if (!ticket.standby || !ticket.standby->activeVoice() ||
          ticket.standby->engineType()!=state.engineType) return ticket;
    }
  }
  ticket.voice=v;
  ticket.slot=slot;
  ticket.address=address;
  return ticket;
}

bool MiniAcid::commitSoundBind(SoundBind& ticket) {
  const int v=ticket.voice, slot=ticket.slot, address=ticket.address;
  if (!sounds_ || unsigned(v)>=2 || address<0 || slot < -1 || slot>=16 ||
      address!=soundAddress_(v)) return false;
  auto& part=sounds_->parts[v];
  auto& id=sceneManager_.currentScene().materialSlots[v][address%kPatternsPerPage].id;
  if (id!=ticket.original) return false;
  if (slot>=0) {
    const auto& patch=sounds_->bank[slot].state;
    if (!patch.paramCount) return false;
    if (synthVoices_[v]->engineType()!=patch.engineType) {
      bool ready=false;
      for (auto& spare : part.pool) if (spare && spare->engineType()==patch.engineType) ready=true;
      if (!ready && ticket.standby && ticket.standby->engineType()==patch.engineType)
        for (auto& spare : part.pool) if (!spare) {
          spare.swap(ticket.standby);
          ready=true;
          break;
        }
      if (!ready) return false;
    }
    if (!id.valid()) {
      if (!ticket.fresh.valid()) return false;
      PatternPagingService::invalidateResidentPage();
      id=ticket.fresh;
    }
  }
  part.ids[address]=id.value;
  part.links[address]=slot+1;
  part.lastSlot=-1;
  if (!playing) followSound(v);
  return true;
}

bool MiniAcid::bindSound(int v, int slot) {
  auto ticket=prepareSoundBind(v,slot);
  return commitSoundBind(ticket);
}

void MiniAcid::copySoundLink(int v,int from,int to) {
  if (!sounds_ || unsigned(v)>=2 || unsigned(from)>=16 || unsigned(to)>=16) return;
  auto& part=sounds_->parts[v];
  const auto& slots=sceneManager_.currentScene().materialSlots[v];
  const auto offset=currentPageIndex()*kPatternsPerPage;
  if (offset<0 || offset>=kMaxPatterns) return;
  const auto id=slots[to].id.value;
  if (id && part.ids[offset+to]==id) return; // Redo keeps any independent binding.
  const int link=part.lookup(offset+from,slots[from].id.value)+1;
  part.ids[offset+to]=link?id:0;
  part.links[offset+to]=id?link:0;
}

bool MiniAcid::setSoundMode(int v,SoundMode mode) {
  if (unsigned(v)>=2 || unsigned(mode)>2) return false;
  if (!sounds_) sounds_.reset(new (std::nothrow) MaterialSounds{});
  if (!sounds_) return false;
  auto& part=sounds_->parts[v];
  if (part.mode==mode) return true;
  if (mode==SoundMode::Live) part.base=synthVoices_[v]->getState();
  part.mode=mode;
  clearSoundLive(v);
  return true;
}

void MiniAcid::clearSoundLive(int v) {
  if (!sounds_ || unsigned(v)>=2) return;
  auto& part=sounds_->parts[v];
  // An unbound slot or LOCK has no incoming patch to replace LIVE values.
  if (part.overrides && (part.mode==SoundMode::Lock || boundSound(v)<0) &&
      part.base.engineType == synthVoices_[v]->engineType()) {
    for (int i=0;i<part.base.paramCount;++i) {
      const int src=overrideIndex(part.manual.engineType,part.base.engineType,i);
      if (src<0 || !(part.overrides & (1u<<src))) continue;
      if (part.base.engineType==SynthEngineType::TB303 && i>=4 && i<=5)
        static_cast<TB303Voice*>(synthVoices_[v]->activeVoice())->setParameterNormalized(
            TB303ParamId(i),part.base.params[i]);
      else if (i<synthVoices_[v]->parameterCount())
        synthVoices_[v]->setParameterNormalized(i,part.base.params[i]);
    }
  }
  part.overrides=0;
  part.lastSlot=-1;
  if (!playing) followSound(v);
}

void MiniAcid::markSoundManual(int v,int knob) {
  if (soundMode(v)!=SoundMode::Live || unsigned(knob)>=16) return;
  auto& part=sounds_->parts[v];
  const auto state=synthVoices_[v]->getState();
  if (knob>=state.paramCount) return;
  if (part.manual.engineType!=state.engineType) {
    SynthVoiceState remapped=state;
    uint16_t mask=0;
    for (int i=0;i<state.paramCount;++i) {
      const int old=overrideIndex(part.manual.engineType,state.engineType,i);
      if (old>=0 && (part.overrides & (1u<<old))) {
        remapped.params[i]=part.manual.params[old];
        mask |= 1u<<i;
      }
    }
    part.manual=remapped;
    part.overrides=mask;
  }
  part.manual.params[knob]=state.params[knob];
  part.overrides |= 1u<<knob;
}

bool MiniAcid::soundManual(int v,int knob) const {
  if (soundMode(v)!=SoundMode::Live || unsigned(knob)>=16) return false;
  const auto& part=sounds_->parts[v];
  const int i=overrideIndex(part.manual.engineType,synthVoices_[v]->engineType(),knob);
  return i>=0 && (part.overrides & (1u<<i));
}

void MiniAcid::followSound(int v) {
  if (!sounds_ || unsigned(v)>=2 || !synthVoices_[v]) return;
  auto& part=sounds_->parts[v];
  if (part.mode==SoundMode::Lock) return;
  const int address=soundAddress_(v);
  if (address<0) { part.lastSlot=-1; return; }
  const auto id=sceneManager_.currentScene().materialSlots[v][address%kPatternsPerPage].id.value;
  if (part.lastSlot==address && part.lastId==id) return;
  const int slot=part.lookup(address,id);
  if (slot>=0) {
    const auto& patch=sounds_->bank[slot].state;
    auto& voice=synthVoices_[v];
    if (voice->engineType()!=patch.engineType) {
      for (auto& spare : part.pool) {
        if (!spare || spare->engineType()!=patch.engineType) continue;
        voice->release();
        // Reset the actual synth, not the wrapper, whose reset frees pending engines.
        spare->activeVoice()->reset();
        voice.swapPrepared(spare);
        voice->setMode(sceneManager_.getMode());
        const auto& feel=sceneManager_.currentScene().feel;
        voice->setLoFiAmount(feel.lofiEnabled?feel.lofiAmount/100.f:0.f);
        break;
      }
      if (voice->engineType()!=patch.engineType) { part.error=true; return; }
    }
    part.base=patch;
    for (int i=0;i<patch.paramCount;++i) {
      const int source=overrideIndex(part.manual.engineType,patch.engineType,i);
      const float value=source>=0 && (part.overrides & (1u<<source))
          ? part.manual.params[source] : patch.params[i];
      if (patch.engineType==SynthEngineType::TB303 && i>=4 && i<=5)
        static_cast<TB303Voice*>(voice->activeVoice())->setParameterNormalized(TB303ParamId(i),value);
      else if (i<voice->parameterCount()) voice->setParameterNormalized(i,value);
    }
  }
  part.error=false;
  part.lastSlot=address;
  part.lastId=id;
}

std::string MiniAcid::saveSoundBank() const {
  return sounds_?sounds_->encode():std::string{};
}

bool MiniAcid::loadSoundBank(const std::string& data) {
  if (data.empty()) { sounds_.reset(); soundLoadError_=false; return true; }
  std::unique_ptr<MaterialSounds> candidate(new (std::nothrow) MaterialSounds{});
  if (!candidate || !candidate->decode(data,sampleRateValue)) return false;
  sounds_=std::move(candidate);
  soundLoadError_=false;
  for (int v=0;v<2;++v) {
    sounds_->parts[v].base=synthVoices_[v]->getState();
    followSound(v);
  }
  return true;
}
