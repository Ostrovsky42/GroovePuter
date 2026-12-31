// SONG edits use pattern references. A linked repeat needs only a new row.
// A variation first prepares private slots and verifies Melody payloads, then
// publishes those slots and their references together in the Song undo edit.
namespace {
// Use the fourth bit of the existing copy receipt. DX is project-wide,
// never a page address or the legacy patterns[3] (Voice) lane.
constexpr int kCopyDx = 3;
bool blankDxSlot(const Scene& scene, int slot) {
  if (scene.dxMelodies.slots[slot] || (scene.dxMelodies.enabled & (1u << slot))) return false;
  const DxStep blank{};
  for (const auto& step : scene.dx.patterns[slot].steps)
    if (step.note || step.velocity != blank.velocity || step.gate != blank.gate) return false;
  return true;
}

struct SongRowCopy {
  int dxFrom = -1, dxTo = -1;
  std::shared_ptr<DxMelodyBank::Buffer> dxMelody;

  int src[3]{-1,-1,-1};
  int dst[3]{-1,-1,-1};
  GroovePuterMaterial::MaterialSlotDescriptor descriptors[2]{};
  PhraseRuntime::RuntimePatternEventBuffer events[2]{};
  std::string written[2];
  bool reusePayload[2]{};

  // Undo can leave a file that is still needed by a saved generation. Reuse
  // an unbound address only when the notes already match, without writing it.
  static bool identicalPayload(const std::string& project, uint8_t voice, int from, int to) {
    std::unique_ptr<MelodyPromotion::Buffer[]> buffers(
        new (std::nothrow) MelodyPromotion::Buffer[2]{});
    auto& fs = MelodyPromotion::defaultFileSystem();
    return buffers &&
        MelodyPromotion::loadMaterial(fs, project, {voice, static_cast<uint8_t>(from)}, buffers[0]) &&
        MelodyPromotion::loadMaterial(fs, project, {voice, static_cast<uint8_t>(to)}, buffers[1]) &&
        MelodyPromotion::sameMelody(buffers[0], buffers[1]);
  }

  bool published = false;

  ~SongRowCopy() {
    if (!published) {
      for (const auto& path : written)
        if (!path.empty()) MelodyPromotion::defaultFileSystem().remove(path.c_str());
    }
  }

  const char* prepare(MiniAcid& engine, const SongPosition& row, int onlyTrack) {
    using namespace SongPatternMaterializer;
    using namespace GroovePuterMaterial;
    const auto& scene = engine.sceneManager().currentScene();
    const int page = engine.currentPageIndex();
    const auto& project = PatternPagingService::currentProjectName();
    auto& fs = MelodyPromotion::defaultFileSystem();
    int firstUndo = -1, undoBars = 0;
    SlotReuse::undoReceiptRange(firstUndo, undoBars);
    if (row.dx && (onlyTrack < 0 || onlyTrack == kCopyDx)) {
      if (row.dx > 16) return "BAD DX SLOT";
      if (engine.pairPlayActive(2)) return "END DX PAIR FIRST";
      if (onlyTrack == kCopyDx && dxReferenceCount(scene, row.dx) < 2) return "ALREADY UNIQUE";
      dxFrom = row.dx - 1;
      if (onlyTrack < 0 && blankDxSlot(scene, dxFrom) && row.patterns[0] < 0 &&
          row.patterns[1] < 0 && row.patterns[2] < 0) return "EMPTY DX ROW";
      for (int s = 0; s < 16; ++s) {
        if (s == scene.dx.selected || !blankDxSlot(scene, s) || dxReferenceCount(scene, s + 1))
          continue;
        dxTo = s;
        break;
      }
      if (dxTo < 0) return "NO FREE DX SLOT";
      // Like Scene snapshots, DX Melody uses copy-on-write on its first edit.
      dxMelody = scene.dxMelodies.slots[dxFrom];
    }
    int identities = 0;
    for (int t = 0; t < 3; ++t) {
      if (onlyTrack >= 0 && onlyTrack != t) continue;
      const auto track = editableTrackForIndex(t);
      const int original = row.patterns[t];
      if (original < 0) continue;
      if (songPatternPage(original) != page) return "OPEN SOURCE PAGE FIRST";
      if (t < 2 && (engine.hasUnsavedWorkingMelody(t) ||
                    engine.hasModifiedWorking303Pattern(t))) return "SAVE SYNTH EDITS FIRST";
      if (onlyTrack >= 0 && globalPatternReferenceCount(scene, track, original) == 1)
        return "ALREADY UNIQUE";
      src[t] = localSlotFromGlobalPattern(original);
      if (src[t] < 0) return "BAD SOURCE SLOT";
      if (t < 2) {
        descriptors[t] = scene.materialSlots[t][src[t]];
        if (descriptors[t].kind == MaterialKind::Melody && !fs.available()) return "SD REQUIRED";
        if (descriptors[t].id.valid() || descriptors[t].kind == MaterialKind::Melody)
          ++identities;
      }

      // Search per instrument. A full bass bank must not prevent a drum fill.
      for (int local = 0; local < kPatternsPerPage; ++local) {
        const int global = songPatternFromPageBankIndex(page, local / 8, local % 8);
        if (local == src[t] || (local >= firstUndo && local < firstUndo + undoBars) ||
            !slotContentIsEmpty(scene, track, local) || slotIsSongGenerated(scene, track, local) ||
            globalPatternIsReferenced(scene, track, global) || engine.reuseEngineHolders(local)) continue;
        if (t < 2) {
          if (!scene.materialSlots[t][local].isFree()) continue;
          if (descriptors[t].kind == MaterialKind::Melody) {
            const MaterialAddress addr{static_cast<uint8_t>(t), static_cast<uint8_t>(global)};
            if (fs.exists(MelodyPromotion::slotPath(project, addr, PublicationSlot::SlotA).c_str()) ||
                fs.exists(MelodyPromotion::slotPath(project, addr, PublicationSlot::SlotB).c_str()) ||
                fs.exists(MelodyPromotion::finalPath(project, addr).c_str())) {
              if (!identicalPayload(project, addr.voice, original, global)) continue;
              reusePayload[t] = true;
            }
          }
        }
        dst[t] = local;
        break;
      }
      if (dst[t] < 0) return t == 0 ? "NO FREE SYNTH A SLOT" :
                            t == 1 ? "NO FREE SYNTH B SLOT" : "NO FREE DRUM SLOT";
      if (t < 2 && (!engine.canPublishPreparedPatternRuntimeEvents(t, dst[t]/8, dst[t]%8) ||
                    !engine.preparePatternRuntimeEvents(t, synthPatternAtLocalSlot(scene, track, src[t]),
                                                        events[t]))) return "SYNTH NOT READY";
    }

    MaterialIdReservation ids{};
    if (identities) {
      ids = PatternPagingService::reserveMaterialIds(identities);
      if (!ids.valid()) return "SLOT ID WRITE FAILED";
    }
    int next = 0;
    for (int t = 0; t < 2; ++t) {
      if (dst[t] < 0) continue;
      const bool melody = descriptors[t].kind == MaterialKind::Melody;
      if (melody || descriptors[t].id.valid()) descriptors[t].id = ids.idAt(next++);
      if (!melody || reusePayload[t]) continue;
      std::unique_ptr<MelodyPromotion::Buffer> notes(new (std::nothrow) MelodyPromotion::Buffer{});
      if (!notes) return "NO MEMORY";
      const auto voice = static_cast<uint8_t>(t);
      const MaterialAddress from{voice, static_cast<uint8_t>(row.patterns[t])};
      const MaterialAddress to{voice, static_cast<uint8_t>(
          songPatternFromPageBankIndex(page, dst[t]/8, dst[t]%8))};
      if (!MelodyPromotion::loadMaterial(fs, project, from, *notes)) return "MELODY READ FAILED";
      // Both generations were checked absent, so this write owns only A.
      written[t] = MelodyPromotion::slotPath(project, to, PublicationSlot::SlotA);
      uint32_t generation = 0;
      if (MelodyPromotion::commitMelodyCandidate(fs, project, to, *notes, generation) !=
          MelodyPromotion::Error::None) return "MELODY COPY FAILED";
    }
    return nullptr;
  }

  // Undo restores strictly blank slots, including Melody descriptors.
  // Keep the SD payload intact for Redo and for an earlier explicit Save.
  bool prepareToggle(MiniAcid& engine, const GroovePuterUndo::SongUndoPayload& receipt,
                     bool redo) {
    using namespace SongPatternMaterializer;
    const auto& scene = engine.sceneManager().currentScene();
    const auto& previous = redo ? engine.song() : receipt.before;
    const auto& copied = redo ? receipt.before : engine.song();
    const int row = receipt.copy.row;
    const int original = row - (copied.length != previous.length);
    if (receipt.copy.tracks & (1 << kCopyDx)) {
      dxFrom = previous.positions[original].dx - 1;
      dxTo = copied.positions[row].dx - 1;
      if (dxFrom < 0 || dxFrom >= 16 || dxTo < 0 || dxTo >= 16 || dxTo == dxFrom ||
          engine.pairPlayActive(2) || (redo && !blankDxSlot(scene, dxTo))) return false;
      if (redo) dxMelody = scene.dxMelodies.slots[dxFrom];
    }
    for (int t = 0; t < 3; ++t) {
      if (!(receipt.copy.tracks & (1 << t))) continue;
      const auto track = editableTrackForIndex(t);
      src[t] = localSlotFromGlobalPattern(previous.positions[original].patterns[t]);
      dst[t] = localSlotFromGlobalPattern(copied.positions[row].patterns[t]);
      if (src[t] < 0 || dst[t] < 0 || src[t] == dst[t]) return false;
      if (redo && !slotContentIsEmpty(scene, track, dst[t])) return false;
      if (t == 2) continue;
      if (engine.hasModifiedWorking303Pattern(t) || engine.hasUnsavedWorkingMelody(t))
        return false;
      descriptors[t].kind = scene.materialSlots[t][src[t]].kind;
      descriptors[t].id.value = receipt.copy.ids[t];
      if (redo && !scene.materialSlots[t][dst[t]].isFree()) return false;
      if (redo && descriptors[t].kind == GroovePuterMaterial::MaterialKind::Melody &&
          !identicalPayload(PatternPagingService::currentProjectName(), static_cast<uint8_t>(t),
                            previous.positions[original].patterns[t], copied.positions[row].patterns[t]))
        return false;
      const auto& input = synthPatternAtLocalSlot(scene, track, redo ? src[t] : dst[t]);
      const SynthPattern blank{};
      if (!engine.canPublishPreparedPatternRuntimeEvents(t, dst[t]/8, dst[t]%8) ||
          !engine.preparePatternRuntimeEvents(t, redo ? input : blank, events[t])) return false;
    }
    return true;
  }

  void publish(MiniAcid& engine, bool clear = false) {
    using namespace SongPatternMaterializer;
    Scene& scene = engine.sceneManager().currentScene();
    for (int t = 0; t < 2; ++t) {
      if (dst[t] < 0) continue;
      const auto track = editableTrackForIndex(t);
      auto& out = synthPatternAtLocalSlot(scene, track, dst[t]);
      if (clear) out = SynthPattern{};
      else out = synthPatternAtLocalSlot(scene, track, src[t]);
      out.steps[0].unused &= ~kSongGeneratedOwnershipBit;
      scene.materialSlots[t][dst[t]] = clear ? GroovePuterMaterial::MaterialSlotDescriptor{} : descriptors[t];
      if (!clear) engine.copySoundLink(t,src[t],dst[t]);
      engine.publishPreparedPatternRuntimeEvents(t, dst[t]/8, dst[t]%8, events[t]);
    }
    if (dst[2] >= 0) {
      auto& out = drumPatternAtLocalSlot(scene, dst[2]);
      if (clear) out = DrumPatternSet{};
      else out = drumPatternAtLocalSlot(scene, src[2]);
      out.voices[0].steps[0].unused &= ~kSongGeneratedOwnershipBit;
    }
    if (dxTo >= 0) {
      scene.dx.patterns[dxTo] = clear ? DxPattern{} : scene.dx.patterns[dxFrom];
      scene.dxMelodies.slots[dxTo].swap(dxMelody);
      const auto flag = 1u << dxTo;
      if (!clear && scene.dxMelodies.active(dxFrom)) scene.dxMelodies.enabled |= flag;
      else scene.dxMelodies.enabled &= ~flag;
    }
    published = true;
  }
};
}  // namespace

bool SongPage::copySongRow(bool unique, bool detach) {
  const auto refuse = [&](const char* msg) { showToast(msg, 1200); return true; };
  if (has_selection_) return refuse("ONE ROW: CLEAR SELECTION");
  if (mini_acid_.isPageLoading() || mini_acid_.targetPageIndex() >= 0 ||
      mini_acid_.draftFirstSlot() >= 0 || pending_open_.active) return refuse("SONG BUSY");
  const int row = cursorRow();
  const Song& source = mini_acid_.song();
  if (row < 0 || row >= source.length || cursorOnPlayheadLabel() || cursorOnModeButton())
    return refuse("PICK A SONG ROW");
  if (!detach && source.length >= Song::kMaxPositions) return refuse("SONG FULL");
  const SongPosition original = source.positions[row];
  bool valid = false;
  const auto lane = laneForColumn(cursorTrack(), valid);
  const int track = lane.dx ? kCopyDx : SongPatternMaterializer::editableTrackIndex(lane.track);
  if (detach && (!valid || track < 0)) return refuse("PICK A / B / DX / DRUMS");
  if (detach && (lane.dx ? !original.dx : original.patterns[track] < 0)) return refuse("EMPTY CELL");
  if (!detach && !original.dx && !formRowHasMaterial(source, row)) return refuse("EMPTY ROW");
  if (unique && !detach && original.patterns[3] >= 0) return refuse("VOICE: USE LINK OR CTRL+U");
  const int originalLength = source.length;
  const int target = detach ? row : row + 1;
  std::unique_ptr<SongRowCopy> copy;
  if (unique) {
    if (mini_acid_.isPlaying()) return refuse("STOP FIRST");
    copy.reset(new (std::nothrow) SongRowCopy{});
    if (!copy) return refuse("NO MEMORY");
    if (const char* error = copy->prepare(mini_acid_, original, detach ? track : -1))
      return refuse(error);
  }

  GroovePuterUndo::SongCopyUndo undo{};
  undo.row = target;
  undo.loopStart = mini_acid_.loopStartRow();
  undo.loopEnd = mini_acid_.loopEndRow();
  if (copy) for (int t = 0; t < 3; ++t) {
    if (copy->dst[t] < 0) continue;
    if (t < 2) undo.ids[t] = copy->descriptors[t].id.value;
    undo.tracks |= 1 << t;
  }
  if (copy && copy->dxTo >= 0) undo.tracks |= 1 << kCopyDx;
  const bool committed = commitSongWithMaterial([&](Song& song) {
    if (!detach) {
      GroovePuterUndo::SongEdit::insertRow(song, target);
      song.positions[target] = original;
      for (int t = 0; t < 2; ++t) song.setStepsOverride(t, target, song.stepsOverrideAt(t, row));
    }
    if (copy) for (int t = 0; t < 3; ++t) {
      const int slot = copy->dst[t];
      if (slot >= 0) song.positions[target].patterns[t] =
          songPatternFromPageBankIndex(mini_acid_.currentPageIndex(), slot/8, slot%8);
    }
    if (copy && copy->dxTo >= 0) song.positions[target].dx = copy->dxTo + 1;
  }, -1, [&]() {
    if (copy) copy->publish(mini_acid_);
    if (!detach && mini_acid_.loopModeEnabled() && row <= undo.loopEnd &&
        undo.loopEnd < originalLength &&
        mini_acid_.activeSongSlot() == mini_acid_.songPlaybackSlot()) {
      mini_acid_.setLoopRange(undo.loopStart + (row < undo.loopStart), undo.loopEnd + 1);
    }
  }, undo);
  if (!committed) return refuse("SONG BUSY");
  pending_cell_generation_.valid = false;
  moveCursorToRow(target);
  char message[40];
  std::snprintf(message, sizeof(message), "%s %s %d  CTRL+Z UNDO",
                unique ? "UNIQUE" : "LINKED", detach ? "CELL" : "ROW", target + 1);
  showToast(message, 1100);
  return true;
}
