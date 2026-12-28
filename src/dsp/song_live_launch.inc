// Part of miniacid_engine.cpp. No I/O, allocation or clock reset on launch.
namespace MatrixSlots = GroovePuterRhythm::LiveSongArrangementDetail;
namespace MatrixPublication = GroovePuterRhythm::QuantizedGenerationDetail;

int MiniAcid::livePhraseVoice_() const {
  for (int i=0; i<NUM_303_VOICES; ++i) {
    if (currentSequencedSource(i)!=SequencedSource::Phrase) continue;
    const auto* phrase = playbackMelody_(i);
    if (phrase && phrase->lengthTicks) return i;
  }
  return -1;
}

const char* MiniAcid::liveBoundaryName(SongLive::LaunchWhen when) const {
  using SongLive::LaunchWhen;
  if (!songMode_) return "END";
  if (when == LaunchWhen::Now) return "NOW";
  if (when == LaunchWhen::Beat) return "BEAT";
  if (when == LaunchWhen::Bar) return "BAR";
  const int voice = livePhraseVoice_();
  return voice < 0 ? "ROW END" : voice ? "PHRASE B" : "PHRASE A";
}

void MiniAcid::finishLiveLaunch_(SongLive::Result result) {
  MatrixSlots::releaseLiveSlot(MatrixSlots::liveSlot(*this));
  matrixRow_.store(-1, std::memory_order_release);
  matrixSerial_.store(0, std::memory_order_release);
  matrixResult_.store(result, std::memory_order_release);
  SongPageTransition::imminent.store(false, std::memory_order_release);
}

void MiniAcid::cancelLiveLaunch() {
  if (liveQueuedRow() >= 0) finishLiveLaunch_(SongLive::Result::Cancelled);
}

void MiniAcid::endLiveWindow() {
  cancelLiveLaunch();
  // The user's loop was never overwritten. Preserve the phase of the sounding row.
  matrixLoop_ = false;
}

SongLive::Result MiniAcid::requestLiveLaunch(int row, int first, int count,
                                            SongLive::LaunchWhen when) {
  using namespace SongLive;
  const int length = sceneManager_.songLengthAtSlot(songPlaybackSlot_);
  if (first < 0 || first >= length || count < 1 || count > 8 || first+count > length ||
      row < first || row >= first+count || when > LaunchWhen::End || draftMask_ ||
      isPageLoading() || songRowIsPause_(row)) return Result::NotReady;
  const int page = songRowRequiredPage_(row);
  for (SongTrack track : {SongTrack::SynthA, SongTrack::SynthB, SongTrack::Drums}) {
    const int id = songPatternAtSlot(songPlaybackSlot_,row,track);
    if (id >= 0 && songPatternPage(id) != page) return Result::NotReady;
  }
  if (!songMode_) when = LaunchWhen::End;
  const View view{uint8_t(first),uint8_t(count),when};
  if (!playing) {
    cancelLiveLaunch();
    if (!songMode_) setSongMode(true);
    setSongPosition(row);
    matrixWindow_ = view;
    matrixLoop_ = true;
    matrixResult_.store(Result::Positioned);
    return Result::Positioned;
  }
  if (goQueued_[0] || goQueued_[1] || workingMelodyUnsaved_(0) ||
      workingMelodyUnsaved_(1)) return Result::Busy;
  cancelLiveLaunch();
  const auto lease = MatrixPublication::acquireWriteLease();
  if (lease.slot < 0) return Result::Busy;
  auto& pending = MatrixPublication::g_slots[lease.slot];
  pending.owner = this;
  pending.target = {};
  pending.bpm = -3.0f;
  pending.committedRevision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  auto& metadata = MatrixSlots::g_songActivation[lease.slot];
  metadata = {};
  metadata.kind = MatrixSlots::SongActivationKind::LiveLaunch;
  metadata.sourcePlaybackSlot = songPlaybackSlot_;
  metadata.baseRevision = pending.committedRevision;
  auto& request = metadata.launch;
  request.view = view;
  request.row = row;
  request.pattern = !songMode_;
  request.serial = ++matrixSequence_;
  if (!request.serial) request.serial = ++matrixSequence_;
  const auto clock = GroovePuterMidi::projectTransportTimeline().snapshot();
  request.epoch = clock.valid && clock.playing ? clock.transportEpoch : 0;
  request.page = currentPageIndex();
  const auto& feel = sceneManager_.currentScene().feel;
  request.swing = feel.swingPct;
  request.mask = feel.swingMask;
  request.gate = genreManager_.getGrooveRecipe().gateLengthRatio;
  request.bars = normalizedSongPatternBars(feel.patternBars);
  const uint32_t grid = when == LaunchWhen::Now ? 24u : when == LaunchWhen::Beat ? 96u : 384u;
  uint32_t remaining = grid - currentTick_ % grid;
  if (when == LaunchWhen::Phrase || when == LaunchWhen::End) {
    const int voice = when == LaunchWhen::Phrase ? livePhraseVoice_() : -1;
    if (voice >= 0) {
      const auto length = playbackMelody_(voice)->lengthTicks;
      remaining = length - phraseRelativeTick_(voice, currentTick_, length);
    } else {
      remaining = 384u - ((currentTick_ - matrixPhase_) % 384u);
      if (songBarIndex_ >= 0 && request.bars > songBarIndex_ + 1)
        remaining += (request.bars - songBarIndex_ - 1) * 384u;
    }
  }
  request.due = currentTick_ + remaining;
  // A matrix slot has its own PPQN deadline. A stale BAR_START hook must
  // neither consume it as G nor disturb a phrase spanning several bars.
  genreManager_.setPendingCommitHook(nullptr);
  MatrixPublication::publishWriteSlot(lease.slot);
  matrixSerial_.store(request.serial, std::memory_order_release);
  matrixResult_.store(Result::Queued, std::memory_order_release);
  matrixRow_.store(row, std::memory_order_release);
  return Result::Queued;
}

bool MiniAcid::consumeLiveLaunch_(uint32_t tick) {
  using namespace SongLive;
  const auto& transport = GroovePuterMidi::transportClockRuntime();
  if (transport.source() == GroovePuterMidi::TransportClockSource::SeqtrakExternal &&
      transport.snapshot().externalState == GroovePuterMidi::ExternalClockLockState::Lost) {
    cancelLiveLaunch();
    return false;
  }
  const int slot = MatrixSlots::liveSlot(*this);
  if (slot < 0) { finishLiveLaunch_(Result::Cancelled); return false; }
  const auto& metadata = MatrixSlots::g_songActivation[slot];
  const auto& r = metadata.launch;
  const int32_t left = int32_t(r.due - tick);
  if (left > 0) {
    if (left == 12 && nextSongRequiredPage() >= 0)
      SongPageTransition::imminent.store(true,std::memory_order_release);
    return false;
  }
  const auto& feel = sceneManager_.currentScene().feel;
  const auto clock = GroovePuterMidi::projectTransportTimeline().snapshot();
  bool valid = left == 0 && playing && !draftMask_ && !isPageLoading() &&
      r.pattern == !songMode_ && metadata.sourcePlaybackSlot == songPlaybackSlot_ &&
      r.serial == liveLaunchSerial() && r.page == currentPageIndex() &&
      (!r.epoch || (clock.playing && clock.transportEpoch == r.epoch)) &&
      metadata.baseRevision == GroovePuterState::sceneRevisionSnapshot().currentRevision &&
      r.swing == feel.swingPct && r.mask == unsigned(feel.swingMask) &&
      r.bars == normalizedSongPatternBars(feel.patternBars) &&
      r.gate == genreManager_.getGrooveRecipe().gateLengthRatio &&
      r.row < sceneManager_.songLengthAtSlot(songPlaybackSlot_) &&
      !goQueued_[0] && !goQueued_[1] &&
      !workingMelodyUnsaved_(0) && !workingMelodyUnsaved_(1);
  if (valid) {
    const int page = songRowRequiredPage_(r.row);
    if (page >= 0 && page != currentPageIndex()) {
      valid = SongPageTransition::tryCommit(*this,page,true);
    } else if (page >= 0) {
      valid = SongPageTransition::tryResident(*this,page);
    }
  }
  if (!valid) {
    // At a row end the failed launch still owns this boundary. Let the normal
    // bar handler wrap the current row without selecting its successor.
    if (songMode_ && !draftMask_ && (tick - matrixPhase_) % 384u == 0 &&
        nextSongCycleBoundary(songBarIndex_, feel.patternBars).advanceRow) {
      songBarIndex_ = -1;
    }
    finishLiveLaunch_(Result::NotReady);
    return false;
  }
  const int row = r.row;
  matrixWindow_ = r.view;
  finishLiveLaunch_(Result::Started);
  if (!songMode_) setSongMode(true);
  matrixLoop_ = true;
  matrixPhase_ = tick % 384u;
  songBarIndex_ = -1;
  waitingForRehearsal_ = rehearsalAcknowledged_ = false;
  sceneManager_.setSongPosition(row);
  applySongPositionSelection();
  for (int i=0; i<NUM_303_VOICES; ++i) songPhaseResetPending_[i] = true;
  for (auto& drum : retrigDrums_) drum = {};
  return true;
}

bool MiniAcid::canQueueSongMelody(int voice) const {
  return !userOwnsNext_(voice) && !goQueued_[voice] && !workingMelodyUnsaved_(voice)
      && pendingMaterial_[voice].melody != nullptr;
}

int MiniAcid::preparationSongRow() const {
  const int row = liveQueuedRow();
  return row >= 0 ? row : nextSongRowFrom_(sceneManager_.getSongPosition());
}
