#pragma once
#include "src/midi/seqtrak/session.h"
#include "src/phrase/runtime_phrase_edit.h"
#include "src/dsp/slot_reuse.h"
#include "src/audio/pattern_paging.h"
#include "src/state/melody_promotion.h"
#include "src/ui/ui_core.h"
#include "src/midi/transport_clock_runtime.h"

namespace SeqtrakImport {
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
using GroovePuterMaterial::MaterialReference;
enum class Error {
  None,
  InvalidLength,
  UnknownOrigin,
  InvalidEvent,
  Inexact,
  OutOfBounds,
  InvalidPhrase,
  InvalidAuthority,
  Busy,
  NoSlot,
  Conflict,
  NoStorage,
  ExistingPayload,
  StorageFailure
};
struct Preview {
  Buffer candidate{};
  MaterialReference authority{};
  std::string project{};
  uint32_t sourceSession{}, sourceRevision{}, sourceGeneration{}, pageGeneration{};
  uint64_t slotToken{}, authorityToken{};
  int page{-1}, voice{-1}, slot{-1};
  int32_t origin{};
  uint16_t eventIndex{0xffff};
};
inline Error convert(const seqtrak::Snapshot& source, bool originKnown, int32_t origin, Buffer& out,
                     uint16_t& badIndex) {
  badIndex = 0xffff;
  if (!originKnown) return Error::UnknownOrigin;
  if (source.steps != 16 && source.steps != 32 && source.steps != 64 && source.steps != 128)
    return Error::InvalidLength;
  if (source.isDrum() || source.count > 127) return Error::InvalidEvent;
  Buffer candidate{};
  candidate.count = source.count;
  candidate.lengthTicks = static_cast<uint16_t>(source.steps * 24U);
  for (uint16_t i = 0; i < source.count; ++i) {
    badIndex = i;
    const auto& raw = source.raw[i];
    for (auto b : raw)
      if (b > 127) return Error::InvalidEvent;
    if (raw[2] != 0 || raw[4] == 0) return Error::InvalidEvent;
    const int64_t time = static_cast<int64_t>(raw[0]) * 128 + raw[1] - origin;
    const uint32_t gate = raw[6] * 128U + raw[7];
    if (time < 0 || gate == 0 || time + gate > static_cast<int64_t>(source.steps) * 120)
      return Error::OutOfBounds;
    if (time % 5 || (gate * 16U) % 5U) return Error::Inexact;
    auto& event = candidate.events[i];
    event.startTick = static_cast<uint16_t>(time / 5);
    event.durationSubticks = static_cast<uint16_t>(gate * 16U / 5U);
    event.note = raw[3];
    event.velocity = raw[4];
    event.probability = 100;
    event.flags = 0;
    event.fx = 0;
    event.fxParam = 0;
  }
  if (!RuntimePhraseEdit::validate(candidate)) return Error::InvalidPhrase;
  badIndex = 0xffff;
  out = candidate;
  return Error::None;
}
inline bool authorityValid(const MiniAcid& engine, int voice, MaterialReference ref) {
  if (!ref.id.valid() || voice < 0 || voice >= Scene::kMaterialVoices ||
      ref.address.voice != voice ||
      !GroovePuterMaterial::materialAddressIsResident(ref.address, engine.currentPageIndex()))
    return false;
  const int current =
      songPatternFromPageBankIndex(engine.currentPageIndex(), engine.current303BankIndex(voice),
                                   engine.display303LocalPatternIndex(voice));
  return ref.address.globalSlot == current &&
         GroovePuterMaterial::residentId(engine.sceneManager().currentScene(), voice,
                                         GroovePuterMaterial::residentSlotFor(ref.address)) ==
             ref.id;
}
inline bool stillValid(const MiniAcid& engine, const Preview& p) {
  if (GroovePuterMidi::externalClockOwnsTransport() || engine.isPlaying() || engine.isPageLoading() || engine.currentPageIndex() != p.page ||
      PatternPagingService::currentProjectName() != p.project ||
      !authorityValid(engine, p.voice, p.authority))
    return false;
  const Scene& scene = engine.sceneManager().currentScene();
  return p.slot >= 0 && p.slot < kPatternsPerPage && SlotReuse::slotIsFree(scene, p.page, p.slot) &&
         SlotReuse::holders(engine, scene, p.slot) == 0 &&
         GroovePuterMaterial::slotContentToken(scene, p.slot) == p.slotToken &&
         GroovePuterMaterial::slotContentToken(
             scene, GroovePuterMaterial::residentSlotFor(p.authority.address)) == p.authorityToken;
}
inline Error preview(MiniAcid& engine, const AudioGuard& guard, int voice,
                     const seqtrak::Snapshot& source, bool originKnown, int32_t origin,
                     MaterialReference authority, Preview& out) {
  Preview p{};
  Error error = convert(source, originKnown, origin, p.candidate, p.eventIndex);
  if (error != Error::None) {
    out.eventIndex = p.eventIndex;
    return error;
  }
  if (!guard) return Error::Busy;
  guard([&] {
    if (GroovePuterMidi::externalClockOwnsTransport() || engine.isPlaying() || engine.isPageLoading()) {
      error = Error::Busy;
      return;
    }
    if (!authorityValid(engine, voice, authority)) {
      error = Error::InvalidAuthority;
      return;
    }
    const Scene& scene = engine.sceneManager().currentScene();
    p.page = engine.currentPageIndex();
    for (int i = 0; i < kPatternsPerPage; ++i)
      if (SlotReuse::slotIsFree(scene, p.page, i) && SlotReuse::holders(engine, scene, i) == 0) {
        p.slot = i;
        break;
      }
    if (p.slot < 0) {
      error = Error::NoSlot;
      return;
    }
    p.voice = voice;
    p.authority = authority;
    p.project = PatternPagingService::currentProjectName();
    p.slotToken = GroovePuterMaterial::slotContentToken(scene, p.slot);
    p.authorityToken = GroovePuterMaterial::slotContentToken(
        scene, GroovePuterMaterial::residentSlotFor(authority.address));
  });
  if (error != Error::None) return error;
  p.pageGeneration = PatternPagingService::activeStorageGeneration(p.page);
  p.origin = origin;
  p.sourceSession = source.sessionId;
  p.sourceRevision = source.revision;
  p.sourceGeneration = source.usbGeneration;
  out = p;
  return Error::None;
}
// Caller guarantees one exclusive control writer throughout commit, including
// disk I/O. Audio is not locked during storage. Without that guarantee a page
// publication can race and is therefore rejected. No work occurs in callback.
inline Error commit(MiniAcid& engine, const AudioGuard& guard, const Preview& p,
                    const seqtrak::Snapshot& source, bool exclusiveControlWriter,
                    MelodyPromotion::FileSystem& fs) {
  if (!guard || !exclusiveControlWriter) return Error::Busy;
  Buffer candidate{};
  uint16_t bad = 0;
  if (source.sessionId != p.sourceSession || source.revision != p.sourceRevision ||
      source.usbGeneration != p.sourceGeneration ||
      convert(source, true, p.origin, candidate, bad) != Error::None ||
      !MelodyPromotion::sameMelody(candidate, p.candidate))
    return Error::Conflict;
  bool valid = false;
  guard([&] { valid = stillValid(engine, p); });
  if (PatternPagingService::activeStorageGeneration(p.page) != p.pageGeneration) valid = false;
  if (!valid) return Error::Conflict;
  if (!fs.available()) return Error::NoStorage;
  const int bank = p.slot / Bank<SynthPattern>::kPatterns,
            pattern = p.slot % Bank<SynthPattern>::kPatterns;
  const GroovePuterMaterial::MaterialAddress address{
      static_cast<uint8_t>(p.voice),
      static_cast<uint8_t>(songPatternFromPageBankIndex(p.page, bank, pattern))};
  const auto pathA =
      MelodyPromotion::slotPath(p.project, address, GroovePuterMaterial::PublicationSlot::SlotA);
  const auto pathB =
      MelodyPromotion::slotPath(p.project, address, GroovePuterMaterial::PublicationSlot::SlotB);
  const auto legacy = MelodyPromotion::finalPath(p.project, address);
  if (fs.exists(pathA.c_str()) || fs.exists(pathB.c_str()) || fs.exists(legacy.c_str()))
    return Error::ExistingPayload;
  const auto id = PatternPagingService::allocateMaterialId();
  if (!id.valid()) return Error::StorageFailure;
  uint32_t generation = 0;
  if (MelodyPromotion::commitMelodyCandidate(fs, p.project, address, candidate, generation) !=
      MelodyPromotion::Error::None) {
    fs.remove(pathA.c_str());
    return Error::StorageFailure;
  }
  guard([&] { valid = stillValid(engine, p); });
  if (PatternPagingService::activeStorageGeneration(p.page) != p.pageGeneration) valid = false;
  if (!valid) {
    fs.remove(pathA.c_str());
    return Error::Conflict;
  }
  Scene& scene = engine.sceneManager().currentScene();
  if (!PatternPagingService::commitPageCandidate(p.page, scene, p.voice, bank, pattern, nullptr,
                                                 GroovePuterMaterial::MaterialKind::Melody, id,
                                                 false)) {
    fs.remove(pathA.c_str());
    return Error::StorageFailure;
  }
  guard([&] {
    PatternPagingService::publishPageCandidateRam(p.page, scene, p.voice, bank, pattern, nullptr,
                                                  GroovePuterMaterial::MaterialKind::Melody, id);
  });
  return Error::None;
}
}  // namespace SeqtrakImport
