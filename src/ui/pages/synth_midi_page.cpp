#include "../editor_pattern_routes.h"
#include "src/midi/midi_out_destination.h"
#include "src/midi/clock_diagnostics.h"
#include "src/platform/cardputer_usb_midi_service.h"
#if defined(ESP32) || defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif
#include "../components/dial_math.h"
#include "../arrangement_style.h"
#include "fonts/Adafruit5x7.h"
#include "synth_midi_page.h"
#include "../seqtrak_editor.h"

#include <cstdio>

#include "src/dsp/miniacid_engine.h"
#include "../layout_manager.h"
#include "../ui_common.h"
#include "../screen_geometry.h"
#include "../ui_colors.h"
#include "../ui_theme.h"
#include "../ui_input.h"
#include "../midi_device_profile_ui.h"
#include "../external_device_studio.h"
#include "src/midi/cutoff_sweep.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/midi_performance_route_projection.h"

namespace {
constexpr int kFocusableRows = 4;   // controller, SWEEP, TARGET, TIME
constexpr int kStepCoarse = 5;
constexpr int kStepFine = 1;
constexpr int kStandardValue = 64;  // fallback when a controller index is unknown
// Vendor-only controls (EQ) are gated by the active device profile capability.
bool controllerOffered(int index) {
  return GroovePuterMidi::controllerOfferedForProfile(
      index, GroovePuterMidi::midiDeviceProfileRuntime().profile());
}
bool remoteOffered() {
  return GroovePuterUi::ExternalDeviceStudio::offered();
}
int offeredCount() {
  int count = 0;
  for (int i = 0; i < GroovePuterMidi::kControllerCount; ++i) if (controllerOffered(i)) ++count;
  return count;
}
int offeredIndex(int position) {
  int seen = 0;
  for (int i = 0; i < GroovePuterMidi::kControllerCount; ++i) {
    if (!controllerOffered(i)) continue;
    if (seen == position) return i;
    ++seen;
  }
  return 0;
}
int offeredPosition(int index) {
  int seen = 0;
  for (int i = 0; i < index && i < GroovePuterMidi::kControllerCount; ++i) if (controllerOffered(i)) ++seen;
  return seen;
}

// Ctrl+A returns the selected controller to its own neutral (64, 0 for sends, 127 for EXPR).
int neutralFor(uint8_t controller) {
  return controller < GroovePuterMidi::kControllerCount
             ? GroovePuterMidi::kControllers[controller].neutral
             : kStandardValue;
}
constexpr int kStandardTarget = 110;

using Channel = GroovePuterMidi::CutoffControlChannel;
using Request = GroovePuterMidi::CutoffRequest;
}  // namespace

SynthMidiPage::SynthMidiPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard, int voiceIndex)
    : gfx_(gfx),
      mini_acid_(mini_acid),
      audio_guard_(audio_guard),
      voice_index_(voiceIndex) {
  title_ = voice_index_ == 2 ? "DX MIDI" : (voice_index_ == 0) ? "SYNTH A MIDI" : "SYNTH B MIDI";
}

const std::string& SynthMidiPage::getTitle() const { return title_; }

void SynthMidiPage::draw(IGfx& gfx) {
  UI::drawStandardHeader(gfx, mini_acid_, title_.c_str());
  LayoutManager::clearContent(gfx);
  if (voice_index_ == 2) return drawDxOutput(gfx);

  const Channel& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  const bool sweeping = channel.sweeping();
  const int barsDone = channel.barsElapsed();
  const bool known = channel.known();
  const int controller = channel.controller() < GroovePuterMidi::kControllerCount ? channel.controller() : 0;
  // The dispatcher has caught up with this page's last request: stop stepping from it.
  if (requested_ >= 0 && known && channel.value() == requested_) requested_ = -1;

  // The sweep belongs to its owner, which may not be the controller shown on row 0.
  const int owner = channel.owner() < GroovePuterMidi::kControllerCount ? channel.owner() : controller;
  const bool foreignSweep = sweeping && owner != controller;
  const char* ownerName = GroovePuterMidi::kControllers[owner].name;

  const auto& profileRuntime = GroovePuterMidi::midiDeviceProfileRuntime();
  const GroovePuterMidi::MidiPerformanceRouteProjection routeProjection =
      GroovePuterMidi::projectMidiPerformanceRoutes(profileRuntime.settings());
  const GroovePuterMidi::MidiDeviceProfile profile = profileRuntime.profile();
  const GroovePuterMidi::MidiMelodicWireRoute& profileRoute = voice_index_ == 0
      ? routeProjection.synthA : routeProjection.synthB;
  uint8_t routeChannel = profileRoute.channel;
  if (!routeProjection.complete) {
    // Custom has no persisted Performance target table. Cardputer's current
    // UsbMidiOutput fallback still uses these established channels.
    routeChannel = voice_index_ == 0 ? GroovePuterMidi::kSynthAChannel
                                     : GroovePuterMidi::kSynthBChannel;
  }
  const char* profileLabel =
      GroovePuterUi::MidiDeviceProfileUi::shortName(profile);
  char route[24]{};
  std::snprintf(route, sizeof(route), "%s CH%02u", profileLabel,
                static_cast<unsigned>(routeChannel + 1u));
  const auto p = UI::arrangementStyle();
  gfx.setTextColor(p.text);
  gfx.drawText(4, 21, route);
  char cc[12];
  std::snprintf(cc, sizeof(cc), "CC%02u", unsigned(GroovePuterMidi::kControllers[controller].number));
  gfx.setTextColor(p.ink);
  gfx.drawText(104, 21, cc);
  gfx.drawLine(93, 20, 93, 28, p.rule);
  auto centered = [&](int cx, int y, const char* str, IGfxColor color) {
    gfx.setTextColor(color);
    gfx.drawText(cx - gfx.textWidth(str) / 2, y, str);
  };
  auto dial = [&](int cx, int cy, int index, int value, bool large) {
    const bool active = index == controller && focus_ == 0;
    const auto color = active ? p.cursor : large ? p.ink : p.secondary;
    const int r = large ? 26 : 18;
    auto dx = [&](int t, int d) { return cx + ((UI::dialSine(80+t)*d + 8192) >> 14); };
    auto dy = [&](int t, int d) { return cy + ((UI::dialSine(48+t)*d + 8192) >> 14); };
    const int level = value < 0 ? -1 : (value * 96 + 63) / 127;
    for (int t = 0; t <= 96; ++t) {
      const auto stroke = t <= level ? color : p.rule;
      if (t) gfx.drawLine(dx(t-1,r),dy(t-1,r),dx(t,r),dy(t,r),stroke);
      if (t % (large ? 4 : 8) == 0) {
        const int edge = r + (t % 24 ? 4 : 6);
        gfx.drawLine(dx(t,r+2),dy(t,r+2),dx(t,edge),dy(t,edge),stroke);
      }
    }
    if (level >= 0) {
      const int a = large ? r-5 : 0;
      gfx.drawLine(dx(level,a),dy(level,a),dx(level,r-2),dy(level,r-2),color);
      gfx.fillRect(dx(level,a)-1,dy(level,a)-1,3,3,color);
    }
    char number[6] = "--";
    if (value >= 0) std::snprintf(number, sizeof(number), "%u", unsigned(uint8_t(value)));
    if (!large) centered(cx,35,number,active ? p.text : p.secondary);
    else {
      int left = cx - gfx.textWidth(number);
      for (const char* c = number; *c; ++c, left += 12) {
        const auto& glyph = adafruit_5x7::kFont5x7[*c - 32];
        for (int col=0; col<5; ++col)
          for (int row=0; row<7; ++row)
            if (glyph[col] & (1 << row)) gfx.fillRect(left+2*col,cy-7+2*row,2,2,p.text);
      }
    }
    const char* label = GroovePuterMidi::kControllers[index].name;
    const int w = gfx.textWidth(label);
    if (active) gfx.fillRect(cx-w/2-3,94,w+6,11,p.cursor);
    centered(cx,96,label,active ? p.background : p.text);
  };

  const uint32_t curve = sweeping ? channel.curve() : 0;
  const int bars = curve ? int((curve >> 15) & 63) : GroovePuterMidi::kDurations[channel.durationIndex()];
  char info[32];
  if (!focus_) {
    const int base = offeredPosition(controller) / 4 * 4;
    const int count = offeredCount();
    for (int i=0; i<4 && base+i<count; ++i) {
      // Preserve the controller list order while pairing cutoff with resonance.
      constexpr int first[] = {0,3,1,2};
      const int index = offeredIndex(base ? base+i : first[i]);
      const int value = index == controller ? (known ? int(channel.value()) : -1) : channel.knobValue(index);
      const int cx = 33+58*i;
      dial(cx,70,index,value,false);
      if (sweeping && index == owner) gfx.fillRect(cx-4,88,9,1,p.ink);
    }
    if (sweeping) std::snprintf(info,sizeof(info),"%s %d/%d",ownerName,barsDone,bars);
    else std::snprintf(info,sizeof(info),"SWEEP %s %dB",channel.returning() ? "RETURN" : "RAMP",bars);
    UI::publishShellInfo("ENT LIST",info);
  } else {
    dial(45,66,controller,known ? int(channel.value()) : -1,true);
    gfx.drawLine(87,35,87,103,p.rule);
    auto field = [&](int row,int y,const char* name,const char* value) {
      const bool hot = focus_ == row;
      const int x = 234-gfx.textWidth(value);
      if (hot) gfx.fillRect(x-3,y-2,237-x,11,p.cursor);
      gfx.setTextColor(p.secondary);
      gfx.drawText(98,y,name);
      gfx.setTextColor(hot ? p.background : p.text);
      gfx.drawText(x,y,value);
    };
    if (sweeping) std::snprintf(info,sizeof(info),"%d/%d BARS",barsDone,bars);
    else std::snprintf(info,sizeof(info),"%s",channel.returning() ? "RETURN" : "RAMP");
    field(1,36,foreignSweep ? ownerName : "SWEEP",info);
    const int target = GroovePuterMidi::clampForController(controller,target_);
    std::snprintf(info,sizeof(info),"%d",target);
    field(2,80,sweeping ? "NEXT TARGET" : "TARGET",info);
    std::snprintf(info,sizeof(info),"%d BARS",GroovePuterMidi::kDurations[channel.durationIndex()]);
    field(3,96,sweeping ? "NEXT TIME" : "TIME",info);
    const int start = curve ? int(curve & 127) : channel.value();
    const int end = curve ? int((curve >> 7) & 127) : target;
    const bool back = curve ? (curve & 16384u) != 0 : channel.returning();
    if (known || curve) {
      const int ticks = bars > 8 ? 8 : bars;
      for (int k=0;k<=ticks;++k)
        for (int y=49;y<=72;y+=5) gfx.drawPixel(99+134*k/ticks,y,p.rule);
      auto height = [&](int t) {
        if (start == end) return 60;
        const int q = back ? (t < 67 ? 2*t : 268-2*t) : t;
        return 69 - (end > start ? q : 134-q)*18/134;
      };
      const int pos = int(curve >> 21)*134/128;
      for (int i=1;i<=134;++i)
        gfx.drawLine(98+i,height(i-1),99+i,height(i),curve && i>pos ? p.secondary : p.ink);
      if (curve) gfx.fillRect(97+pos,height(pos)-2,5,5,p.ink);
    } else centered(166,58,"SET A VALUE",p.secondary);
    if (focus_ == 1) {
      std::snprintf(info,sizeof(info),"STOPS %s",ownerName);
      UI::publishShellInfo(foreignSweep ? "ENT REPLACE" : sweeping ? "ENT CANCEL" : "ENT START",
                           foreignSweep ? info : sweeping ? (channel.returning() ? "NEXT RETURN" : "NEXT RAMP") : "L/R SHAPE");
    } else UI::publishShellInfo(focus_ == 2 ? "L/R TARGET" : "L/R TIME","ESC KNOBS");
  }
  if (popup_.isOpen()) {
    const char* names[GroovePuterMidi::kControllerCount + 1]{};
    int count = 0;
    for (int i = 0; i < GroovePuterMidi::kControllerCount; ++i) {
      if (controllerOffered(i)) names[count++] = GroovePuterMidi::kControllers[i].name;
    }
    if (remoteOffered()) names[count] = "SEQTRAK MELODY";
    popup_.draw(gfx, names);
  }
}

bool SynthMidiPage::handleEvent(UIEvent& ui_event) {
  if (voice_index_ == 2) {
    if (ui_event.event_type != GROOVEPUTER_KEY_DOWN || ui_event.alt || ui_event.ctrl ||
        ui_event.meta) return false;
    const bool memory = ui_event.key == 'm' || ui_event.key == 'M' || ui_event.scancode == GROOVEPUTER_M;
    const bool timing = ui_event.key == 'd' || ui_event.key == 'D' || ui_event.scancode == GROOVEPUTER_D;
    const bool profile = ui_event.key == 'p' || ui_event.key == 'P' || ui_event.scancode == GROOVEPUTER_P;
    const bool kit = ui_event.key == 'k' || ui_event.key == 'K' || ui_event.scancode == GROOVEPUTER_K;
    const bool cores = ui_event.key == 'c' || ui_event.key == 'C' || ui_event.scancode == GROOVEPUTER_C;
    const bool jobs = ui_event.key == 'j' || ui_event.key == 'J' || ui_event.scancode == GROOVEPUTER_J;
    const bool clock = ui_event.key == 't' || ui_event.key == 'T' || ui_event.scancode == GROOVEPUTER_T;
    if (dxView_ == DxView::Cores && (ui_event.key == '\r' || ui_event.key == '\n')) {
      if (ui_event.repeat) return true;
      if (mini_acid_.isPlaying()) {
        UI::showToast("STOP FIRST", 900);
        return true;
      }
      const auto mode = mini_acid_.renderMode();
      const auto next = mode == RenderMode::Detail ? RenderMode::Serial :
                        mode == RenderMode::Serial && mini_acid_.dualAvailable() ?
                        RenderMode::Dual : RenderMode::Detail;
      auto select = [&] { mini_acid_.setRenderMode(next); };
      if (audio_guard_) audio_guard_(select); else select();
      return true;
    }
    if (!memory && !timing && !profile && !kit && !cores && !jobs && !clock) return false;
    const auto next = memory ? DxView::Memory : timing ? DxView::Timing :
                      kit ? DxView::Kit : cores ? DxView::Cores :
                      jobs ? DxView::Jobs : clock ? DxView::Clock : DxView::Profile;
    if (!ui_event.repeat) dxView_ = dxView_ == next ? DxView::Output : next;
    return true;
  }
  if (popup_.isOpen()) {
    // SDL reports Escape by scancode, Cardputer by character.
    if (ui_event.event_type == GROOVEPUTER_KEY_DOWN && ui_event.scancode == GROOVEPUTER_ESCAPE) {
      popup_.close();
      return true;
    }
    const auto result = popup_.handleEvent(ui_event);
    if (result == UI::SelectionPopupResult::Confirmed) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
      if (remoteOffered() && popup_.selectedIndex() == offeredCount()) {
        if (mini_acid_.isPlaying()) UI::showToast("STOP FIRST", 900);
        else seqtrak::editor().enter(mini_acid_,audio_guard_,voice_index_);
        return true;
      }
#endif
      selectController(static_cast<uint8_t>(offeredIndex(popup_.selectedIndex())));
    }
    return true;
  }
  if (focus_ && ui_event.event_type == GROOVEPUTER_KEY_DOWN &&
      (ui_event.scancode == GROOVEPUTER_ESCAPE || ui_event.key == 27)) {
    focus_ = 0;
    return true;
  }
  if (UIInput::isGlobalNav(ui_event)) return false;
  const int nav = UIInput::navCode(ui_event);
  const bool fine = ui_event.ctrl;
  switch (nav) {
    case GROOVEPUTER_UP:
      focus_ = focus_ > 0 ? focus_ - 1 : kFocusableRows - 1;
      return true;
    case GROOVEPUTER_DOWN:
      focus_ = focus_ < kFocusableRows - 1 ? focus_ + 1 : 0;
      return true;
    case GROOVEPUTER_LEFT:
      if (focus_ == 1) toggleShape();
      else if (focus_ == 3) adjustLength(-1);
      else adjust(-1, fine);
      return true;
    case GROOVEPUTER_RIGHT:
      if (focus_ == 1) toggleShape();
      else if (focus_ == 3) adjustLength(1);
      else adjust(1, fine);
      return true;
    default:
      break;
  }
  if (!ui_event.alt && !ui_event.meta && (ui_event.key == '\n' || ui_event.key == '\r')) {
    if (focus_ == 0 && !ui_event.ctrl) { openControllerList(); return true; }
    if (focus_ == 1 && !ui_event.ctrl) { toggleSweep(); return true; }
  }
  // Ctrl+A returns the focused value to its standard setting, as the TB303 knobs do.
  const char key = ui_event.ctrl && ui_event.key >= 1 && ui_event.key <= 26
      ? static_cast<char>('a' + ui_event.key - 1)
      : ui_event.key;
  if (ui_event.ctrl && !ui_event.alt && !ui_event.meta && (key == 'a' || key == 'A')) {
    if (focus_ == 0) {
      const uint8_t controller = GroovePuterMidi::gCutoffControl[voice_index_].controller();
      const int neutral = neutralFor(controller);
      requested_ = neutral;
      GroovePuterMidi::gCutoffControl[voice_index_].request(Request::kManual,
          static_cast<uint8_t>(neutral), controller);
      return true;
    }
    if (focus_ == 2) {
      target_ = kStandardTarget;
      return true;
    }
    return false;
  }
  return false;
}

void SynthMidiPage::openControllerList() {
  const uint8_t current = GroovePuterMidi::gCutoffControl[voice_index_].controller();
  popup_.open("CONTROLLER", offeredCount() + int(remoteOffered()),
              controllerOffered(current) ? offeredPosition(current) : 0);
}

void SynthMidiPage::selectController(uint8_t index) {
  requested_ = -1;
  GroovePuterMidi::gCutoffControl[voice_index_].request(Request::kSelectController, 0, index);
}

void SynthMidiPage::adjustLength(int direction) {
  auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  int next = channel.durationIndex() + direction;
  if (next < 0) next = 0;
  if (next >= GroovePuterMidi::kDurationCount) next = GroovePuterMidi::kDurationCount - 1;
  channel.request(Request::kSetDuration, static_cast<uint8_t>(next));
}

void SynthMidiPage::toggleShape() {
  const bool returning = GroovePuterMidi::gCutoffControl[voice_index_].returning();
  GroovePuterMidi::gCutoffControl[voice_index_].request(Request::kSetShape, returning ? 0 : 1);
}

void SynthMidiPage::adjust(int direction, bool fine) {
  const int step = fine ? kStepFine : kStepCoarse;
  auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  if (focus_ == 0) {
    // Step from the last value this page requested, not from the published one: the
    // dispatcher publishes once per pass, so two quick presses would otherwise step
    // from the same base and add only one step.
    const int base = requested_ >= 0 ? requested_
                   : channel.known() ? channel.value() : neutralFor(channel.controller());
    int next = base + direction * step;
    next = next < 0 ? 0 : next > 127 ? 127 : next;
    // Clamp as the dispatcher will (PAN starts at 1), or the published value never
    // equals the request and later steps keep starting from a stale base.
    next = GroovePuterMidi::clampForController(channel.controller(), static_cast<uint8_t>(next));
    requested_ = next;
    channel.request(Request::kManual, static_cast<uint8_t>(next), channel.controller());
    return;
  }
  if (focus_ == 2) {
    const auto cc = channel.controller();
    const int next = GroovePuterMidi::clampForController(cc, target_) + direction * step;
    target_ = GroovePuterMidi::clampForController(cc, next < 0 ? 0 : next > 127 ? 127 : next);
  }
}

void SynthMidiPage::toggleSweep() {
  auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  // Enter cancels the sweep of the controller on screen. A sweep on another
  // controller is not this row's to cancel: Enter starts one here, which takes over.
  if (channel.sweeping() && channel.owner() == channel.controller()) {
    channel.request(Request::kCancelSweep, 0);
    UI::showToast("SWEEP STOPPED", 900);
    return;
  }
  if (!channel.known()) {
    UI::showToast("SET THE VALUE FIRST", 1200);
    return;
  }
  // The sweep is musical: it needs the transport running and never arms itself.
  if (!mini_acid_.isPlaying()) {
    UI::showToast("PLAY FIRST", 1000);
    return;
  }
  channel.request(Request::kStartSweep, GroovePuterMidi::clampForController(channel.controller(), target_), channel.controller());
  char toast[32];
  std::snprintf(toast, sizeof(toast), "SWEEP %s %d BARS",
                channel.returning() ? "RETURN" : "RAMP",
                GroovePuterMidi::kDurations[channel.durationIndex()]);
  UI::showToast(toast, 900);
}

// DX owns no local synth controllers. Report the actual applied route and
// endpoint health separately so a disconnected cable never hides the binding.
void SynthMidiPage::drawDxOutput(IGfx& gfx) {
  const auto p = UI::themePalette();
  auto text = [&](int x, int y, IGfxColor color, const char* value) {
    gfx.setTextColor(color);
    gfx.drawText(x, y, value);
  };
  gfx.setFont(GfxFont::kFont5x7);
  char label[40];
  if (dxView_ == DxView::Clock) {
    const auto c = GroovePuterMidi::clockDiagnostics().snapshot();
    text(6, 21, p.text, "MIDI CLOCK");
    text(140, 21, p.secondary, "INTERNAL OUT");
    auto count = [&](int y, const char* name, uint32_t n, bool warn = false) {
      text(8, y, p.secondary, name);
      std::snprintf(label, sizeof label, "%u", unsigned(n));
      text(230 - gfx.textWidth(label), y, warn && n ? p.danger : p.text, label);
    };
    count(33, "PLANNED", c.planned);
    count(42, "SENT", c.sent);
    count(51, "USB ACCEPTED", c.usbSent);
    count(60, "TOO LATE", c.stale, true);
    count(69, "REJECTED", c.rejected, true);
    count(78, "QUEUE FULL", c.queueFull, true);
    count(87, "CANCELLED", c.cancelled);
    count(96, "LATE MAX US", c.worstLateUs);
    UI::publishShellInfo("T BACK", "J JOBS  C CORES");
    return;
  }
  if (dxView_ == DxView::Cores || dxView_ == DxView::Jobs) {
    const auto name = [](RenderMode mode) {
      return mode == RenderMode::Serial ? "SERIAL" :
             mode == RenderMode::Dual ? "DUAL" : "DETAIL";
    };
    DspTiming::Snapshot stats{};
    const bool measured = mini_acid_.perfStats.readProfile(stats);
    auto row = [&](int y, const char* title, DspTiming::Stage stage) {
      text(8, y, p.secondary, title);
      auto ms = [&](int x, uint32_t us) {
        std::snprintf(label, sizeof label, "%u.%02u", unsigned(us / 1000), unsigned(us / 10 % 100));
        text(x, y, p.text, label);
      };
      ms(108, stats.average[stage]);
      ms(166, stats.worst[stage]);
    };
    if (dxView_ == DxView::Jobs) {
      text(6, 21, p.text, "DUAL MS");
      if (measured && stats.mode == RenderMode::Dual) {
        text(108, 21, p.secondary, "AVG");
        text(166, 21, p.secondary, "WORST");
        row(33, "DISPATCH", DspTiming::Dispatch);
        row(43, "DRUM VOICES", DspTiming::DrumVoices);
        row(53, "DRUM FX", DspTiming::DrumBus);
        row(63, "RESUME", DspTiming::Resume);
        row(73, "WAIT", DspTiming::JoinWait);
        row(83, "BLOCK", DspTiming::Total);
        if (stats.worstStep) {
          std::snprintf(label, sizeof label, "PEAK %u", unsigned(stats.worstStep));
          text(8, 96, p.active, label);
        }
        if (stats.lateStep) {
          std::snprintf(label, sizeof label, "LATE STEP %u  x%u",
                        unsigned(stats.lateStep), unsigned(stats.lateAtStep));
          text(88, 96, p.secondary, label);
        }
      } else if (!mini_acid_.dualAvailable()) {
        text(8, 48, p.text, "NO WORKER");
        text(8, 65, p.secondary, "SERIAL AND DETAIL AVAILABLE");
        text(8, 79, p.secondary, "PRESS C FOR MODES");
      } else {
        text(8, 48, p.text, measured ? "LAST RUN WAS NOT DUAL" : "NO DUAL RUN");
        text(8, 65, p.secondary, "STOP AND PRESS C");
        text(8, 79, p.secondary, "SELECT DUAL AND PLAY");
      }
      UI::publishShellInfo("J BACK", "T CLOCK  C CORES");
      return;
    }
    const bool playing = mini_acid_.isPlaying();
    text(6, 21, p.secondary, playing ? "ACTIVE" : "NEXT PLAY");
    text(84, 21, p.active, name(mini_acid_.renderMode()));
    text(149, 21, p.secondary, mini_acid_.dualAvailable() ? "DUAL READY" : "NO WORKER");
    if (measured) {
      text(8, 36, p.secondary, playing ? "RUN" : "LAST RUN");
      text(84, 36, p.text, name(stats.mode));
      const auto pct = [&](int y, const char* title, uint32_t value, uint32_t total) {
        text(8, y, p.secondary, title);
        if (!total) { text(166, y, p.text, "N/A"); return; }
        const unsigned tenths = (1000ULL * value + total / 2) / total;
        std::snprintf(label, sizeof label, "%u.%u%%", tenths / 10, tenths % 10);
        text(166, y, p.text, label);
      };
      pct(49, "CORE 0 IDLE", stats.idleTicks, stats.totalTicks);
      if (stats.mode == RenderMode::Dual) {
        pct(61, "FRAMES ON CORE 0", stats.average[DspTiming::ParallelFrames], kBlockFrames);
        text(108, 74, p.secondary, "AVG");
        text(166, 74, p.secondary, "WORST");
        row(85, "DRUM+FX MS", DspTiming::CoreDrums);
        row(96, "WAIT MS", DspTiming::JoinWait);
      } else {
        text(8, 69, p.text, stats.mode == RenderMode::Detail ?
             "K   SHOW DRUM TIMES" : "DRUM DETAIL OFF");
        text(8, 87, p.secondary, "D TIMING    P DSP TIME");
      }
    } else {
      text(8, 43, p.text, "PLAY TO MEASURE");
      text(8, 63, p.secondary, "SERIAL   ONE AUDIO CORE");
      text(8, 76, p.secondary, "DUAL     DRUMS ON CORE 0");
      text(8, 89, p.secondary, "DETAIL   K DRUM TIMES");
    }
    UI::publishShellInfo("C BACK  J JOBS", playing ? "STOP TO CHANGE" : "ENTER MODE");
    return;
  }
  if (dxView_ == DxView::Profile || dxView_ == DxView::Kit) {
    const bool kit = dxView_ == DxView::Kit;
    text(6, 21, p.text, kit ? "KIT MS" : "DSP MS");
    text(108, 21, p.secondary, "AVG");
    text(166, 21, p.secondary, "WORST");
    DspTiming::Snapshot snapshot{};
    if (mini_acid_.perfStats.readProfile(snapshot)) {
      if (kit && snapshot.mode != RenderMode::Detail) {
        text(8, 48, p.text, "KIT TIMING OFF");
        text(8, 66, p.secondary, "STOP AND PRESS C");
        text(8, 80, p.secondary, "SELECT DETAIL AND PLAY");
        UI::publishShellInfo("K BACK", "C CORES");
        return;
      }
      static constexpr const char* names[] = {
        "SYNTH A", "SYNTH B", "DX", "DRUMS", "BUS FX", "OTHER", "BLOCK",
        "KICK", "SNARE", "CLOSED HAT", "OPEN HAT", "MID TOM", "HIGH TOM", "RIM", "CLAP"
      };
      static_assert(sizeof names / sizeof names[0] == DspTiming::CoreDrums, "Missing DSP row");
      const int first = kit ? DspTiming::Kick : DspTiming::SynthA;
      const int last = kit ? DspTiming::CoreDrums : DspTiming::Kick;
      for (int row = first; row < last; ++row) {
        const int y = 33 + (row - first) * (kit ? 9 : 10);
        const bool total = row == DspTiming::Total;
        const bool wait = row == DspTiming::Drums && snapshot.mode == RenderMode::Dual;
        text(8, y, total ? p.text : p.secondary, wait ? "WAIT+LOCAL" : names[row]);
        auto value = [&](int x, uint32_t us) {
          const unsigned fraction = (us % 1000) / (kit ? 10 : 100);
          std::snprintf(label, sizeof label, kit ? "%u.%02u" : "%u.%u", unsigned(us / 1000), fraction);
          text(x, y, total && us > PerfStats::blockBudgetUs ? p.danger : p.text, label);
        };
        value(108, snapshot.average[row]);
        value(166, snapshot.worst[row]);
      }
    } else {
      text(8, 55, p.secondary, "WAITING FOR AUDIO BLOCK");
    }
    if (kit) UI::publishShellInfo("K BACK", "P DSP TIME");
    else UI::publishShellInfo("P BACK", "C CORES");
    return;
  }
  if (dxView_ == DxView::Timing) {
    const auto& stats = mini_acid_.perfStats;
    text(6, 21, p.text, "AUDIO TIMING");
    text(161, 21, p.secondary, mini_acid_.isPlaying() ? "PLAY" : "LAST");
    auto duration = [&](int y, const char* name, uint32_t us) {
      text(8, y, p.secondary, name);
      const uint32_t tenths = us / 100;
      std::snprintf(label, sizeof label, "%u.%u ms", unsigned(tenths / 10), unsigned(tenths % 10));
      text(164, y, p.text, label);
    };
    duration(33, "BLOCK BUDGET", PerfStats::blockBudgetUs);
    duration(43, "RENDER MAX", stats.maxRenderUs);
    duration(53, "START GAP MAX", stats.maxBlockGapUs);
    duration(63, "GATE WAIT MAX", stats.maxGateUs);
    duration(73, "UI GAP MAX", stats.maxUiGapUs);
    std::snprintf(label, sizeof label, "IN GAP  DSP %u  DRAW %u ms",
                  unsigned(stats.uiGapRenderUs / 1000), unsigned(stats.uiGapDrawUs / 1000));
    text(8, 83, p.secondary, label);
    const unsigned late = stats.overBudgetBlocks.load(std::memory_order_relaxed);
    const unsigned total = stats.playbackBlocks.load(std::memory_order_relaxed);
    text(8, 93, p.secondary, "OVER BUDGET");
    if (total && late <= total) {
      const unsigned tenths = (1000ULL * late + total / 2) / total;
      std::snprintf(label, sizeof label, "%u.%u%%", tenths / 10, tenths % 10);
      text(104, 93, p.secondary, late && !tenths ? "<0.1%" : label);
    }
    std::snprintf(label, sizeof label, "%u", late);
    text(164, 93, late ? p.danger : p.text, label);
    UI::publishShellInfo("D BACK", "P DSP TIME");
    return;
  }
  if (dxView_ == DxView::Memory) {
    text(6, 21, p.text, "DX MEMORY");
#if defined(ESP32) || defined(ESP_PLATFORM)
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    const auto& stats = mini_acid_.perfStats;
    auto metric = [&](int y, const char* name, unsigned value) {
      text(8, y, p.secondary, name);
      std::snprintf(label, sizeof label, "%8u", value);
      text(174, y, p.text, label);
    };
    metric(35, "FREE RAM     B", heap_caps_get_free_size(caps));
    metric(49, "MIN SINCE BOOT", heap_caps_get_minimum_free_size(caps));
    metric(63, "LARGEST BLOCK", heap_caps_get_largest_free_block(caps));
    metric(77, "AUDIO CPU    %", static_cast<unsigned>(stats.cpuAudioPctActual));
    metric(91, "UNDERRUNS", stats.audioUnderruns);
#else
    text(8, 49, p.text, "RAM COUNTERS ON CARDPUTER ONLY");
    text(8, 68, p.secondary, "HOST SIMULATION");
#endif
    UI::publishShellInfo("M BACK", "TAB NOTES");
    return;
  }
  const auto ports = snapshotCardputerUsbMidiStatus();
  text(6, 21, p.text, "DX MIDI OUT");
  text(120, 21, mini_acid_.dxAudible() ? p.active : p.danger,
       !mini_acid_.dxAudible() ? "MUTED" : mini_acid_.isPlaying() ? "PLAY" : "STOP");
  gfx.fillRect(6, 32, 228, 1, p.grid);
  text(6, 40, p.secondary, "ROUTE");
#ifdef GROOVEPUTER_DX_SPLIT_BENCH
  text(92, 40, ports.dxCheckOutput ? p.danger : p.text, ports.dxCheckOutput
       ? "CHECK OUTPUT" : ports.dxBenchActive ? "DIN10 USB3" : "BENCH OFF");
#else
  const int ch = GroovePuterUi::editorPatternRoutes().dxChannel;
  text(92, 40, ch < 0 ? p.danger : p.text,
       ch == 9 ? "SEQTRAK CH10" : ch == 2 ? "REAPER CH3" : "NO ROUTE");
#endif
  text(6, 55, p.secondary, "USB");
  text(92, 55, ports.usbOutputEnabled ? p.text : p.secondary,
       !ports.usbOutputEnabled ? "USB OFF" :
       !ports.registered || !ports.started || !ports.mounted ? "USB OFFLINE" :
       ports.suspended ? "USB SLEEP" : ports.stalled ? "USB BLOCKED" : "USB READY");
  text(6, 70, p.secondary, "DIN");
  std::snprintf(label, sizeof label, "DIN %s", ports.dinStatus());
  text(92, 70, ports.dinOutputEnabled ? p.text : p.secondary, label);
  const auto requested = GroovePuterMidi::midiOutDestinationFromStored(
      mini_acid_.sceneManager().midiOutDestination());
  if (ports.registered && (ports.usbOutputEnabled != midiOutUsesUsb(requested) ||
                           ports.dinOutputEnabled != midiOutUsesDin(requested))) {
    std::snprintf(label, sizeof label, "NEXT %s", midiOutDestinationName(requested));
    text(92, 85, p.active, label);
  }
  UI::publishShellInfo("M MEM  D TIME  C CORES", "T CLOCK");
}
