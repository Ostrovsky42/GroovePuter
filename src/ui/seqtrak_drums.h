#pragma once
#include "src/midi/seqtrak/config.h"

#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
#include "ui_input.h"
#include "ui_common.h"
#include "screen_geometry.h"
#include "src/midi/seqtrak/reader.h"
#include "src/midi/midi_device_profile_runtime.h"
#include <algorithm>
#include <cstdio>
#include <memory>

namespace seqtrak {
// Read-only modal. No Scene, local drum bank, edit transaction or separate USB queue.
class DrumPatterns {
 public:
  bool open() const { return open_; }
  static bool offered() {
    return GroovePuterMidi::midiDeviceProfileRuntime().profile() ==
           GroovePuterMidi::MidiDeviceProfile::SeqtrakNative;
  }
  void enter(bool playing) {
    if (!offered()) { UI::showToast("SELECT SEQTRAK PROFILE", 1300); return; }
    if (playing) { UI::showToast("STOP FIRST", 900); return; }
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (deviceReader().editUnknown()) { UI::showToast("CHECK SEQTRAK MELODY", 1400); return; }
#endif
    changed_ = false;
    open_ = true;
    pending_ = true;
    tick(false, millis());
  }
  void close() {
    if (!open_) return;
    open_ = false;
    displayed_.reset();
    deviceReader().close();
  }
  void tick(bool playing, uint32_t) {
    if (!open_) return;
    if (playing || !offered()) { close(); return; }
    auto& reader = deviceReader();
#ifdef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
    if (reader.editUnknown()) { close(); return; }
#endif
    const auto state = reader.status();
    if (state == SessionState::Reading) return;
    if (state == SessionState::Ready && reader.takeRefresh()) changed_ = true;
    if (pending_ && reader.requestDrum(lane_)) {
      pending_ = changed_ = false;
      return;
    }
    if (const auto* s = current()) {
      if (!displayed_) displayed_.reset(new (std::nothrow) Snapshot);
      if (displayed_ && displayed_->revision != s->revision) {
        if (displayed_->revision && (s->slot != displayed_->slot ||
            s->project != displayed_->project || s->usbGeneration != displayed_->usbGeneration))
          step_ = 0;
        *displayed_ = *s;
      }
      step_ = std::min<int>(step_, s->steps - 1);
    }
  }
  bool handle(const UIEvent& e) {
    if (e.event_type != GROOVEPUTER_KEY_DOWN) return true;
    if (UIInput::seqtrakShortcut(e) || e.key == 27 || e.key == 8 || e.key == 127 || e.key == 96 ||
        e.scancode == GROOVEPUTER_ESCAPE) { close(); return true; }
    if (e.meta || e.alt) return true;
    const int nav = UIInput::navCode(e);
    if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
      if (const auto* s = current())
        step_ = std::clamp(step_ + (nav == GROOVEPUTER_LEFT ? -1 : 1) * (e.ctrl ? 16 : 1),
                           0, int(s->steps) - 1);
    } else if (!e.ctrl) {
      int next = lane_;
      if (e.key >= '1' && e.key <= '7') next = e.key - '1';
      else if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN)
        next = (lane_ + (nav == GROOVEPUTER_UP ? 6 : 1)) % 7;
      else if (e.key != 'r' && e.key != 'R') return true;
      if (next != lane_) {
        positions_[lane_] = static_cast<uint8_t>(step_);
        step_ = positions_[next];
        displayed_.reset();
      }
      lane_ = static_cast<uint8_t>(next);
      pending_ = true;
    }
    return true;
  }
  void draw(IGfx& gfx) const {
    static constexpr const char* names[] = {"KICK","SNARE","CLAP","HAT 1","HAT 2","PERC 1","PERC 2"};
    const auto& b = Layout::CONTENT;
    const auto orange = IGfxColor(0xff8a3d);
    const int y = b.y;
    char line[48];
    UI::publishShellFeelOverlay(false);
    gfx.fillRect(b.x,y,b.w,b.h,IGfxColor::Black());
    gfx.setTextColor(orange);
    std::snprintf(line,sizeof(line),"SEQTRAK  %u %s",unsigned(lane_)+1,names[lane_]);
    gfx.drawText(4,y+1,line);
    gfx.setTextColor(COLOR_WHITE);
    gfx.drawText(174,y+1,"READ ONLY");
    UI::publishShellInfo(changed_ ? "CHANGED  R REFRESH" : "1-7 TRACK  R REFRESH","ESC BACK");
    UI::drawStandardFooter(gfx,"U/D TRACK L/R STEP","CTRL L/R BAR");
    const auto* s = current();
    if (!s) {
      const auto state = deviceReader().status();
      if (pending_ || state == SessionState::Reading) {
        std::snprintf(line,sizeof(line),"READING  %u",pending_ ? 0u : unsigned(deviceReader().progress()));
        gfx.drawText(4,y+33,line);
        return;
      }
      const Address a = deviceReader().lastRequest();
      const char* reason = state==SessionState::Unsupported ?
          (a==drumTypeAddress(lane_) ? "NOT DRUM" : "BAD DATA") :
          state==SessionState::Timeout ? "TIMEOUT" :
          state==SessionState::Stale ? "STALE" : "USB OUT?";
      if (a.high)
        std::snprintf(line,sizeof(line),"%s %02X %02X %02X  R RETRY",reason,
                      unsigned(a.high),unsigned(a.middle),unsigned(a.low));
      else std::snprintf(line,sizeof(line),"%s  R RETRY",reason);
      if (!displayed_ || displayed_->globalPart != lane_ || state==SessionState::Unsupported) {
        gfx.drawText(4,y+33,line);
        gfx.drawText(4,y+46,"1-7 TRACK  ESC BACK");
        return;
      }
      s = displayed_.get();
      UI::publishShellInfo(line,"CACHED");
    }
    const int step = std::min<int>(step_,s->steps-1);
    const int start = step / 64 * 64;
    std::snprintf(line,sizeof(line),"PROJECT %u  P%u  STEP %d/%u",unsigned(s->project)+1,
                  unsigned(s->slot)+1,step+1,unsigned(s->steps));
    gfx.drawText(4,y+13,line);
    for (int row=0; row<4 && start+row*16<s->steps; ++row) {
      const int first = start+row*16;
      const int top = y+27+row*12;
      gfx.setTextColor(COLOR_LABEL);
      std::snprintf(line,sizeof(line),"%d",first/16+1);
      gfx.drawText(4,top,line);
      for (int col=0; col<16 && first+col<s->steps; ++col) {
        const int i=first+col;
        const int x=19+col*13+(col/4)*3;
        gfx.fillRect(x,top,10,8,COLOR_GRAY);
        if (s->hit(i)) {
          const int h=1+s->raw[i][1]*7/127;
          gfx.fillRect(x,top+8-h,10,h,orange);
        }
        if (i==step) gfx.drawRect(x-1,top-1,12,10,COLOR_WHITE);
      }
    }
    const auto& d=s->raw[step];
    if (s->hit(step))
      std::snprintf(line,sizeof(line),"N%u V%u G%u RET%u TIME%u",unsigned(d[0]),unsigned(d[1]),
                    unsigned(d[4]*128+d[5]),unsigned(d[2]),unsigned(d[3]));
    else std::snprintf(line,sizeof(line),"STEP %d  REST",step+1);
    gfx.setTextColor(COLOR_WHITE);
    gfx.drawText(4,y+80,line);
  }
 private:
  const Snapshot* current() const {
    const auto* s = deviceReader().drumView();
    return !pending_ && s && s->globalPart==lane_ ? s : nullptr;
  }
  // Lazy cache is released on exit or lane switch. Only drawn on failure.
  std::unique_ptr<Snapshot> displayed_;
  uint8_t positions_[kDrumLanes]{};
  int step_{};
  uint8_t lane_{};
  bool open_{}, pending_{}, changed_{};
};
inline DrumPatterns& drumPatterns() { static DrumPatterns screen; return screen; }
} // namespace seqtrak
#endif
