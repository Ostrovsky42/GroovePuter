#pragma once
#include "src/platform/gp_breadcrumb.h"
#include "src/midi/seqtrak/config.h"

#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#include <algorithm>
#include <cstdint>
#include <cstdio>

#include "screen_geometry.h"
#include "arrangement_style.h"
#include "components/track_row.h"
#include "seqtrak_drums.h"
#include "seqtrak_editor.h"
#include "src/midi/seqtrak/quick_midi.h"
#include "ui_common.h"
#include "ui_input.h"

namespace seqtrak {

enum class StudioView : uint8_t { Hub = 0, Melody = 1, Drums = 2 };

class Studio {
 public:
  static constexpr uint8_t kChannelCount = 11;
  static constexpr uint8_t kVisibleRows = 8;

  bool hubOpen() const { return hubOpen_; }
  bool anyOpen() const {
    if (hubOpen_ || editor().open()) return true;
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (drumPatterns().open()) return true;
#endif
    return false;
  }
  StudioView lastView() const { return lastView_; }
  int ownerVoice() const { return editor().open() ? editor().ownerVoice() : ownerVoice_; }

  void openView(StudioView view, MiniAcid& engine, AudioGuard guard, int voice,
                int channel = -1, const GroovePuterUi::EditorOrigin* origin = nullptr) {
    GP_MARK_LIGHT(SeqtrakOpen, static_cast<int>(view));
    if (samplerHeldKey_) {
      quickMidi().releaseAudition();
      samplerHeldKey_ = 0;
    }
    if (!Editor::offered()) {
      UI::showToast("SELECT SEQTRAK PROFILE", 1300);
      return;
    }
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    drumPatterns().endAudition();  // a view change ends hearing (and its transport)
#endif
    if (engine.isPlaying()) {
      UI::showToast("STOP FIRST", 900);
      return;
    }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().editUnknown()) {
      const StudioView target =
          deviceReader().unknownIsDrum() ? StudioView::Drums : StudioView::Melody;
      if (view != target) {
        UI::showToast(deviceReader().unknownIsDrum() ? "CHECK SEQTRAK DRUMS"
                                                     : "CHECK SEQTRAK MELODY",
                      1400);
        if (target == StudioView::Melody && !editor().open()) {
          hubOpen_ = false;
          editor().enter(engine, guard, voice);
        } else if (target == StudioView::Drums && !drumPatterns().open()) {
          hubOpen_ = false;
          drumPatterns().enter(false);
        }
        return;
      }
    }
#endif
#ifndef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (view == StudioView::Drums) {
      UI::showToast("DRUMS VIEW DISABLED", 1000);
      return;
    }
#endif
    ownerVoice_ = (voice == 1) ? 1 : 0;
    hubOpen_ = false;
    samplerHeldKey_ = 0;
    returnToMelodyOnDrumsClose_ = false;
    if (view != StudioView::Melody) editor().close();
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (view != StudioView::Drums) drumPatterns().close();
#endif
    lastView_ = view;
    if (view == StudioView::Hub) {
      hubOpen_ = true;
      if (channel >= 0 && channel < kChannelCount) selectTrack(channel);
      volumeSetMask_ = 0;
      muteSetMask_ = 0;
      armedControl_ = 0;
      notice_ = nullptr;
      return;
    }
    if (view == StudioView::Melody) {
      if (channel >= 7 && channel <= 9)
        editor().enterPart(engine, guard, voice, channel - 7, origin);
      else
        editor().enter(engine, guard, voice);
      return;
    }
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (channel >= 0 && channel < 7)
      drumPatterns().enterLane(false, channel, origin ? origin->step() : -1);
    else
      drumPatterns().enter(false);
#endif
  }

  void openDrumsFromMelody(MiniAcid& engine, AudioGuard guard, int voice) {
    openView(StudioView::Drums, engine, guard, voice);
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (drumPatterns().open()) returnToMelodyOnDrumsClose_ = true;
#endif
  }

  void closeAll() {
    GP_MARK_LIGHT(SeqtrakClose, 0);
    samplerHeldKey_ = 0;
    hubOpen_ = false;
    returnToMelodyOnDrumsClose_ = false;
    pendingCcKind_ = 0;
    armedControl_ = 0;
    volumeSetMask_ = 0;
    muteSetMask_ = 0;
    notice_ = nullptr;
    quickMidi().cancelPending();
    editor().close();
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    drumPatterns().close();
#endif
  }

  bool cycleView(int dir, MiniAcid& engine, AudioGuard guard, int voice) {
    int cur = 0;
    if (hubOpen_) cur = 0;
    else if (editor().open()) cur = 1;
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    else if (drumPatterns().open()) cur = 2;
#endif
#if defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT) || defined(SEQTRAK_EDIT_SIMULATOR)
    if (cur == 1 && !editor().canSwitchToDrums()) {
      UI::showToast("FINISH MELODY EDIT", 1000);
      return true;
    }
#endif
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (cur == 2 && !drumPatterns().canSwitchView()) {
      UI::showToast("FINISH DRUM EDIT", 1000);
      return true;
    }
#endif
    const int stepDir = (dir >= 0) ? 1 : -1;
    int next = (cur + 3 + stepDir) % 3;
#ifndef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (next == 2) next = (next + 3 + stepDir) % 3;
#endif
    openView(static_cast<StudioView>(next), engine, guard, voice);
    return true;
  }

  void tick(MiniAcid& engine, bool playing, uint32_t now) {
    (void)engine;
    (void)playing;
    (void)now;
    if (!anyOpen()) return;
    if (!Editor::offered()) {
      closeAll();
      return;
    }
    serviceHubStatus();
  }

  void tickActive(bool playing, uint32_t now, uint32_t playElapsedTicks = 0) {
    if (!anyOpen()) return;
    if (!Editor::offered()) {
      closeAll();
      return;
    }
    serviceHubStatus();
    if (hubOpen_) return;
    if (editor().open()) {
      editor().tick(playing, now);
      editor().serviceImport();
      return;
    }
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (drumPatterns().open()) {
      drumPatterns().tick(playing, now, playElapsedTicks);
    }
#else
    (void)playElapsedTicks;
#endif
  }

  void drawActive(IGfx& gfx, bool playing = false, uint32_t playElapsedTicks = 0) {
    if (hubOpen_) {
      drawHub(gfx, playing, playElapsedTicks);
      return;
    }
    if (editor().open()) {
      editor().draw(gfx);
      return;
    }
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (drumPatterns().open()) {
      drumPatterns().draw(gfx);
    }
#endif
  }

  void tickAndDraw(IGfx& gfx, MiniAcid& engine, bool playing, uint32_t now) {
    const uint32_t elapsed = playing ? engine.transportElapsedTicks() : 0u;
    tickActive(playing, now, elapsed);
    if (anyOpen()) drawActive(gfx, playing, elapsed);
  }

  bool handleDrums(const UIEvent& e, MiniAcid& engine, AudioGuard guard, int voice) {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (!drumPatterns().open()) return false;
    AuditionHost host;
    host.engine = &engine;
    host.guard = guard;
    drumPatterns().handle(e, &host);
    if (!drumPatterns().open() && returnToMelodyOnDrumsClose_) {
      returnToMelodyOnDrumsClose_ = false;
      if (!engine.isPlaying() && Editor::offered()) {
        openView(StudioView::Melody, engine, guard, voice);
      }
    }
    return true;
#else
    (void)e; (void)engine; (void)guard; (void)voice;
    return false;
#endif
  }

  void drawHub(IGfx& gfx, bool playing = false, uint32_t playElapsedTicks = 0) {
    static constexpr const char* kChannelLabels[kChannelCount] = {
        "CH01 KICK",   "CH02 SNARE", "CH03 CLAP",   "CH04 HAT1",
        "CH05 HAT2",   "CH06 PERC1", "CH07 PERC2",  "CH08 SYNTH 1",
        "CH09 SYNTH 2", "CH10 DX",   "CH11 SAMPLER",
    };
    const auto& b = Layout::CONTENT;
    const auto skin = UI::arrangementStyle();
    UI::publishShellFeelOverlay(false);
    gfx.fillRect(b.x, b.y, b.w, b.h, skin.background);
    gfx.setTextColor(skin.cursor);
    gfx.drawText(5, b.y, "HUB");
    gfx.drawLine(4, b.y + 9, b.w - 6, b.y + 9, skin.rule);

    const char* badge = notice_;
    if (!badge) {
#ifdef SEQTRAK_EDIT_SIMULATOR
      badge = "SIM";
#elif defined(GROOVEPUTER_SEQTRAK_DEVICE_EDIT)
      badge = "USB";
#else
      badge = "READ ONLY";
#endif
    }
    // Long confirmation messages take precedence over the column headings.
    const int badgeX = b.w - 4 - gfx.textWidth(badge);
    if (badgeX >= 173) {
      gfx.setTextColor(skin.secondary);
      gfx.drawText(105, b.y, "MUTE");
      gfx.drawText(150, b.y, "VOL");
    }
    if (playing && badgeX >= 98) {
      constexpr int x = 35, width = 60;
      const int step = int((playElapsedTicks / 24u) % 16u);
      gfx.fillRect(x, b.y + 3, width, 2, skin.rule);
      gfx.fillRect(x, b.y + 3, (step + 1) * width / 16, 2, skin.ink);
      gfx.fillRect(x + step * (width - 2) / 15, b.y + 2, 2, 4, skin.cursor);
    }
    gfx.setTextColor(skin.text);
    gfx.drawText(badgeX, b.y, badge);

    for (uint8_t row = 0; row < kVisibleRows; ++row) {
      const uint8_t ch = static_cast<uint8_t>(scroll_ + row);
      if (ch >= kChannelCount) break;
      const int y = b.y + 12 + row * 10;
      const bool selected = ch == selectedTrack_;

      const uint16_t bit = uint16_t(1u << ch);
      const bool muteKnown = muteSetMask_ & bit;
      const bool volumeKnown = volumeSetMask_ & bit;
      char value[5] = "--";
      if (volumeKnown) std::snprintf(value, sizeof(value), "%u", unsigned(vol_[ch]));
      const char* mute = muteKnown ? (muted_[ch] ? "ON" : "OFF") : selected ? "--" : nullptr;
      TrackRow::Row data{kChannelLabels[ch], volumeKnown || selected ? value : nullptr, selected};
      data.mute = mute;
      data.muted = muteKnown && muted_[ch];
      TrackRow::draw(gfx, {3, y, 165, 10}, data, skin);
      if (volumeKnown) {
        gfx.fillRect(176, y + 3, 55, 1, skin.rule);
        if (vol_[ch]) gfx.fillRect(176, y + 3, (55 * vol_[ch] + 126) / 127, 1,
                                   selected ? skin.cursor : skin.ink);
      }
    }

    // Vertical channel scrollbar (8 visible of 11 channels).
    {
      constexpr int vsbW = 2;
      const int vsbX = b.w - 3;
      const int vsbY = b.y + 12;
      const int vsbH = kVisibleRows * 10 - 2;
      const int maxScroll = int(kChannelCount - kVisibleRows);
      const int thumbH = (int(kVisibleRows) * vsbH) / int(kChannelCount);
      const int thumbY = vsbY + (int(scroll_) * (vsbH - thumbH)) / maxScroll;
      gfx.fillRect(vsbX, vsbY, vsbW, vsbH, IGfxColor(0x292f39));
      gfx.fillRect(vsbX, thumbY, vsbW, thumbH, skin.secondary);
    }

    const uint16_t selectedBit = uint16_t(1u << selectedTrack_);
    // Only a requested value is known locally. Never imply device readback.
    const bool hasVolume = volumeSetMask_ & selectedBit;
    const bool hasMute = muteSetMask_ & selectedBit;
    const char* status = hasVolume && hasMute ? "REQUESTED" :
                         hasVolume ? "VOL REQUESTED" : hasMute ? "MUTE REQUESTED" : "NO CC DATA";
    UI::publishShellInfo(status, selectedTrack_ == 10 ? "1-7 PADS M SQ MUTE" : "ENT OPEN M SQ MUTE");
    UI::drawStandardFooter(gfx, "U/D CH  L/R,-/= VOL",
                           selectedTrack_ == 10 ? "1-7 PADS  M MUTE" : "ENT OPEN  M MUTE");
  }

  bool handleHub(UIEvent& e, MiniAcid& engine, AudioGuard guard, int voice) {
    if (e.event_type == GROOVEPUTER_KEY_UP) {
      if (samplerHeldKey_ && e.key == samplerHeldKey_) {
        quickMidi().releaseAudition();
        samplerHeldKey_ = 0;
      }
      return true;
    }
    if (e.event_type != GROOVEPUTER_KEY_DOWN) return true;
    if (e.scancode == GROOVEPUTER_ESCAPE || e.key == 27 || e.key == 8 ||
        e.key == 127 || e.key == 96 || UIInput::seqtrakShortcut(e)) {
      closeAll();
      return true;
    }
    if (!e.alt && !e.ctrl && !e.meta && (e.key == '[' || e.key == ']')) {
      return cycleView(e.key == ']' ? 1 : -1, engine, guard, voice);
    }
    if (selectedTrack_ == 10 && !e.alt && !e.ctrl && !e.meta &&
        e.key >= '1' && e.key <= '7') {
      if (e.repeat) return true;
      if (!quickMidi().wireReady()) {
        notice_ = "SAMPLER NO USB";
      } else {
        quickMidi().requestAudition(10, uint8_t(60 + e.key - '1'), 100, 0);
        samplerHeldKey_ = e.key;
        notice_ = "SAMPLER NOTE QUEUED";
      }
      return true;
    }
    const int nav = UIInput::navCode(e);
    if (!e.alt && !e.ctrl && !e.meta &&
        (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN)) {
      if (samplerHeldKey_) {
        quickMidi().releaseAudition();
        samplerHeldKey_ = 0;
      }
      selectTrack((selectedTrack_ + (nav == GROOVEPUTER_DOWN ? 1 : kChannelCount - 1)) %
                  kChannelCount);
      notice_ = nullptr;
      armedControl_ = 0;
      return true;
    }
    if (!e.alt && !e.ctrl && !e.meta && (e.key == '\n' || e.key == '\r')) {
      if (samplerHeldKey_) { quickMidi().releaseAudition(); samplerHeldKey_ = 0; }
      if (selectedTrack_ < 7) {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
        if (engine.isPlaying()) {
          UI::showToast("STOP FIRST", 900);
          return true;
        }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
        if (deviceReader().editUnknown()) {
          const StudioView target =
              deviceReader().unknownIsDrum() ? StudioView::Drums : StudioView::Melody;
          UI::showToast(deviceReader().unknownIsDrum() ? "CHECK SEQTRAK DRUMS"
                                                       : "CHECK SEQTRAK MELODY",
                        1400);
          openView(target, engine, guard, voice);
          return true;
        }
#endif
        hubOpen_ = false;
        lastView_ = StudioView::Drums;
        drumPatterns().enterLane(engine.isPlaying(), selectedTrack_);
#else
        notice_ = "DRUMS DISABLED";
        UI::showToast(notice_, 900);
#endif
        return true;
      }
      if (selectedTrack_ <= 9) {
        if (engine.isPlaying()) {
          UI::showToast("STOP FIRST", 900);
          return true;
        }
        hubOpen_ = false;
        lastView_ = StudioView::Melody;
        editor().enterPart(engine, guard, voice, uint8_t(selectedTrack_ - 7));
        return true;
      }
      if (engine.isPlaying()) {
        UI::showToast("STOP FIRST", 900);
        return true;
      }
      hubOpen_ = false;
      lastView_ = StudioView::Melody;
      editor().enterPart(engine, guard, voice, 3);
      return true;
    }
    const bool volUp =
        !e.alt && !e.meta &&
        (nav == GROOVEPUTER_RIGHT || e.key == '=' || e.key == '+');
    const bool volDn =
        !e.alt && !e.meta &&
        (nav == GROOVEPUTER_LEFT || e.key == '-' || e.key == '_');
    if (volUp || volDn) {
      const uint16_t bit = uint16_t(1u << selectedTrack_);
      if (!quickMidi().wireReady()) {
        armedControl_ = 0;
        recordCcStatus(selectedTrack_, 1);
        return true;
      }
      const int step = (e.ctrl ? 1 : 5) * (volUp ? 1 : -1);
      const int value = std::clamp(int(vol_[selectedTrack_]) + step, 0, 127);
      const uint8_t arm = volUp ? (e.ctrl ? 3 : 1) : (e.ctrl ? 4 : 2);
      if (!(volumeSetMask_ & bit) && armedControl_ != arm) {
        if (!e.repeat) {
          armedControl_ = arm;
          std::snprintf(noticeBuf_, sizeof(noticeBuf_), "SET V%d? PRESS AGAIN", value);
          notice_ = noticeBuf_;
          UI::showToast(noticeBuf_, 1200);
        }
        return true;
      }
      if (!(volumeSetMask_ & bit) && e.repeat) return true;
      armedControl_ = 0;
      if (!quickMidi().requestCc(selectedTrack_, 7, static_cast<uint8_t>(value)))
        return ccBusy();
      vol_[selectedTrack_] = static_cast<uint8_t>(value);
      volumeSetMask_ |= bit;
      recordCcStatus(selectedTrack_, 1);
      return true;
    }
    if (!e.alt && !e.ctrl && !e.meta &&
        (e.key == 'm' || e.key == 'M' || e.scancode == GROOVEPUTER_M)) {
      const uint16_t bit = uint16_t(1u << selectedTrack_);
      if (!quickMidi().wireReady()) {
        armedControl_ = 0;
        recordCcStatus(selectedTrack_, 2);
        return true;
      }
      if (!(muteSetMask_ & bit) && armedControl_ != 5) {
        if (!e.repeat) {
          armedControl_ = 5;
          notice_ = "SET MUTE ON? AGAIN";
          UI::showToast(notice_, 1200);
        }
        return true;
      }
      if (!(muteSetMask_ & bit) && e.repeat) return true;
      armedControl_ = 0;
      const bool mute = !(muteSetMask_ & bit) || !muted_[selectedTrack_];
      if (!quickMidi().requestCc(selectedTrack_, 23, mute ? 127 : 0))
        return ccBusy();
      muted_[selectedTrack_] = mute;
      muteSetMask_ |= bit;
      recordCcStatus(selectedTrack_, 2);
      return true;
    }
    return true;
  }

 private:
  void selectTrack(uint8_t track) {
    selectedTrack_ = track;
    if (track < scroll_) scroll_ = track;
    if (track >= scroll_ + kVisibleRows) scroll_ = track - kVisibleRows + 1;
  }

  bool ccBusy() {
    notice_ = "MIDI BUSY - RETRY";
    UI::showToast(notice_, 1000);
    return true;
  }

  void recordCcStatus(uint8_t track, uint8_t kind) {
    const char* label = (kind == 1) ? "VOL" : "MUTE";
    pendingCcTrack_ = track;
    if (!quickMidi().wireReady()) {
      volumeSetMask_ = 0;
      muteSetMask_ = 0;
      armedControl_ = 0;
      pendingCcKind_ = 0;
      std::snprintf(noticeBuf_, sizeof(noticeBuf_), "CH%02u %s NO USB",
                    unsigned(track) + 1, label);
    } else {
      pendingCcKind_ = kind;
      std::snprintf(noticeBuf_, sizeof(noticeBuf_), "CH%02u %s QUEUED",
                    unsigned(track) + 1, label);
    }
    notice_ = noticeBuf_;
    UI::showToast(noticeBuf_, 800);
  }

  void serviceHubStatus() {
    if (pendingCcKind_ == 0 || pendingCcTrack_ >= kChannelCount) return;
    const char* label = (pendingCcKind_ == 1) ? "VOL" : "MUTE";
    if (!quickMidi().wireReady()) {
      volumeSetMask_ = 0;
      muteSetMask_ = 0;
      armedControl_ = 0;
      std::snprintf(noticeBuf_, sizeof(noticeBuf_), "CH%02u %s NO USB",
                    unsigned(pendingCcTrack_) + 1, label);
      notice_ = noticeBuf_;
      pendingCcKind_ = 0;
    }
  }

  char samplerHeldKey_{};
  bool hubOpen_{false};
  bool returnToMelodyOnDrumsClose_{false};
  StudioView lastView_{StudioView::Hub};
  uint8_t selectedTrack_{7};
  uint8_t scroll_{0};
  uint8_t vol_[kChannelCount]{100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100};
  bool muted_[kChannelCount]{};
  uint8_t ownerVoice_{0};
  uint8_t pendingCcTrack_{0xff};
  uint8_t pendingCcKind_{0};
  uint16_t volumeSetMask_{0};
  uint16_t muteSetMask_{0};
  uint8_t armedControl_{0};
  const char* notice_{nullptr};
  char noticeBuf_[24]{};
};

static_assert(sizeof(Studio) <= 128, "seqtrak::Studio must remain <= 128 bytes");

inline Studio& studio() {
  static Studio instance;
  return instance;
}

}  // namespace seqtrak
#endif
