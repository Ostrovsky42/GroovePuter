#include "../editor_pattern_routes.h"
#include "src/midi/midi_out_destination.h"
#include "src/midi/clock_diagnostics.h"
#include "src/output/output_ownership.h"
#include "src/platform/cardputer_usb_midi_service.h"
#if defined(ESP32) || defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif
#include "../components/synth_focus.h"
#include "../arrangement_style.h"
#include "synth_midi_page.h"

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
constexpr int kStepCoarse = 5;
constexpr int kStepFine = 1;
constexpr int kStandardTarget = 110;
using Request = GroovePuterMidi::CutoffRequest;
using GroovePuterMidi::kControllers;

// The persistent table also serves TILT and PERFORM. Only change the display order.
constexpr uint8_t kOrder[] = {0, 3, 1, 2, 4, 5, 6, 7, 8, 9, 10};
static_assert(sizeof kOrder == GroovePuterMidi::kControllerCount, "Update MIDI display order");
struct ControllerBank {
  uint8_t ids[GroovePuterMidi::kControllerCount]{};
  int count = 0;
  int selected = 0;

  explicit ControllerBank(int controller) {
    const auto profile = GroovePuterMidi::midiDeviceProfileRuntime().profile();
    for (auto index : kOrder) {
      if (!GroovePuterMidi::controllerOfferedForProfile(index, profile)) continue;
      if (controller == index) selected = count;
      ids[count++] = index;
    }
  }
};

constexpr int kMidiOff = -2;  // -1 is an enabled profile without a DX binding.
int routeFor(int voice) {
  const auto& settings = GroovePuterMidi::midiDeviceProfileRuntime().settings();
  if (!settings.enabled) return kMidiOff;
  if (voice == GroovePuterMidi::kDxControlVoice)
    return GroovePuterUi::editorPatternRoutes().dxChannel;
  using namespace GroovePuterOutput;
  const auto track = voice ? Track::SynthB : Track::SynthA;
  if (!settings.liveEnabled || !allowsMidi(track, SourceClass::Performance)) return kMidiOff;
  const auto routes = GroovePuterMidi::projectMidiPerformanceRoutes(settings);
  if (!routes.complete) return voice ? GroovePuterMidi::kSynthBChannel : GroovePuterMidi::kSynthAChannel;
  return voice ? routes.synthB.channel : routes.synthA.channel;
}

char letter(const UIEvent& e) {
  if (e.scancode >= GROOVEPUTER_A && e.scancode <= GROOVEPUTER_Z)
    return static_cast<char>('a' + e.scancode - GROOVEPUTER_A);
  if (e.ctrl && e.key > 0 && e.key <= 26 && !UIInput::isArrowCode(e.scancode))
    return static_cast<char>('a' + e.key - 1);
  return asciiLower(e.key);
}
}  // namespace

SynthMidiPage::SynthMidiPage(IGfx&, MiniAcid& mini_acid, AudioGuard audio_guard, int voiceIndex)
    : mini_acid_(mini_acid),
      audio_guard_(audio_guard),
      voice_index_(voiceIndex) {
  title_ = voice_index_ == 2 ? "DX MIDI" : (voice_index_ == 0) ? "SYNTH A MIDI" : "SYNTH B MIDI";
}

const std::string& SynthMidiPage::getTitle() const { return title_; }

void SynthMidiPage::closeDetail() {
  dxView_ = DxView::Controls;
  fromOutput_ = false;
  focus_ = 0;
}

int SynthMidiPage::selectedController() {
  const auto profile = GroovePuterMidi::midiDeviceProfileRuntime().profile();
  if (profile_ != static_cast<uint8_t>(profile)) {
    profile_ = static_cast<uint8_t>(profile);
    selected_ = requested_ = -1;
    focus_ = 0;
  }
  const auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  const int current = selected_ < 0 ? channel.controller() : selected_;
  const int cc = GroovePuterMidi::controllerOfferedForProfile(current, profile) ? current : 0;
  if (requestedFor_ != cc ||
      (channel.controller() == cc && channel.known() && channel.value() == requested_))
    requested_ = -1;
  return cc;
}

int SynthMidiPage::valueFor(int controller) const {
  if (requested_ >= 0 && requestedFor_ == controller) return requested_;
  const auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  if (channel.controller() == controller) return channel.known() ? channel.value() : -1;
  return channel.knobValue(controller);
}

void SynthMidiPage::draw(IGfx& gfx) {
  UI::drawStandardHeader(gfx, mini_acid_, title_.c_str());
  LayoutManager::clearContent(gfx);
  if (dxView_ != DxView::Controls) return drawDxOutput(gfx);
  const int controller = selectedController();
  const int route = routeFor(voice_index_);
  const int value = route < 0 ? -1 : valueFor(controller);
  if (route < 0) focus_ = 0;
  if (focus_) return drawSweep(gfx, controller, value);

  UI::SynthFocus view;
  const auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  const auto profile = GroovePuterMidi::midiDeviceProfileRuntime().profile();
  const auto& parameter = kControllers[controller];
  std::snprintf(view.title, sizeof(view.title), "MIDI  %s  CC%02u",
                GroovePuterUi::MidiDeviceProfileUi::shortName(profile), unsigned(parameter.number));
  const char* shortcut = voice_index_ == 2 ? "O OUT  " :
      GroovePuterUi::ExternalDeviceStudio::offered() ? "R REMOTE  " : "";
  if (route < 0) {
    std::snprintf(view.status, sizeof(view.status), "%s%s", shortcut,
                  route == kMidiOff ? "MIDI OFF" : "NO ROUTE");
  } else if (channel.sweeping() && channel.owner() < GroovePuterMidi::kControllerCount) {
    std::snprintf(view.status, sizeof(view.status), "SWP %s  CH%02d",
                  kControllers[channel.owner()].name, route + 1);
  } else {
    std::snprintf(view.status, sizeof(view.status), "%sCH%02d",
                  *shortcut ? shortcut : "ENT SWEEP  ", route + 1);
  }
  const ControllerBank bank(controller);
  view.selected = bank.selected % 4;
  const int first = bank.selected - view.selected;
  for (int i = 0; i < 4 && first + i < bank.count; ++i) {
    const int index = bank.ids[first + i];
    const int n = route < 0 ? -1 : valueFor(index);
    std::snprintf(view.labels[i], sizeof(view.labels[i]), "%s", kControllers[index].name);
    if (n < 0) std::snprintf(view.values[i], sizeof(view.values[i]), "--");
    else std::snprintf(view.values[i], sizeof(view.values[i]), "%d", n);
  }
  if (value >= 0) {
    const int range = parameter.maxValue - parameter.minValue;
    view.level = ((value - parameter.minValue) * 1000 + range / 2) / range;
  }
  UI::drawSynthFocus(gfx, voice_index_, view);
}

void SynthMidiPage::drawSweep(IGfx& gfx, int controller, int value) {
  const auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  UI::publishPanel(UI::Panel::Knobs);
  gfx.setFont(GfxFont::kFont5x7);
  const auto p = UI::arrangementStyle();
  const auto accent = UI::currentStyle == VisualStyle::RETRO_CLASSIC ? p.synth(voice_index_) : p.cursor;
  const bool sweeping = channel.sweeping();
  const int owner = channel.owner();
  const bool foreignSweep = sweeping && owner != controller && owner < GroovePuterMidi::kControllerCount;
  const char* ownerName = kControllers[foreignSweep ? owner : controller].name;
  const uint32_t curve = sweeping ? channel.curve() : 0;
  const int duration = GroovePuterMidi::kDurations[channel.durationIndex()];
  const int bars = curve ? int((curve >> 15) & 63) : duration;
  const int target = GroovePuterMidi::clampForController(controller, target_);
  char info[32];
  std::snprintf(info, sizeof(info), "SWEEP  %s  CC%02u", kControllers[controller].name,
                unsigned(kControllers[controller].number));
  gfx.setTextColor(accent);
  gfx.drawText(5, 20, info);
  if (sweeping)
    std::snprintf(info, sizeof(info), "%s %d/%d BAR%s", ownerName, channel.barsElapsed(), bars,
                  bars == 1 ? "" : "S");
  else if (value >= 0) std::snprintf(info, sizeof(info), "FROM %d", value);
  else std::snprintf(info, sizeof(info), "NO VALUE");
  gfx.setTextColor(p.text);
  gfx.drawText(235 - gfx.textWidth(info), 20, info);

  auto field = [&](int row, const char* label, const char* text) {
    const int cx = 40 + (row - 1) * 80;
    const int w = gfx.textWidth(label);
    if (focus_ == row) gfx.fillRect(cx - w/2 - 4, 34, w + 8, 11, accent);
    gfx.setTextColor(focus_ == row ? p.background : p.secondary);
    gfx.drawText(cx - w/2, 36, label);
    gfx.setTextColor(p.text);
    gfx.drawText(cx - gfx.textWidth(text)/2, 49, text);
  };
  field(1, sweeping ? "NEXT SHAPE" : "SHAPE", channel.returning() ? "RETURN" : "RAMP");
  std::snprintf(info, sizeof(info), "%d", target);
  field(2, sweeping ? "NEXT TARGET" : "TARGET", info);
  std::snprintf(info, sizeof(info), "%d BAR%s", duration, duration == 1 ? "" : "S");
  field(3, sweeping ? "NEXT TIME" : "TIME", info);

  // Keep the running sweep's shape and endpoints intact when editing the next one.
  if (value >= 0 || curve) {
    const int start = curve ? int(curve & 127) : value;
    const int end = curve ? int((curve >> 7) & 127) : target;
    const bool back = curve ? (curve & 16384u) != 0 : channel.returning();
    const int ticks = bars > 8 ? 8 : bars;
    for (int k = 0; k <= ticks; ++k)
      for (int y = 66; y <= 101; y += 5) gfx.drawPixel(8 + 224*k/ticks, y, p.rule);
    auto height = [&](int t) {
      const int pos = back ? (t < 112 ? 2*t : 448-2*t) : t;
      return 100 - (start * (224-pos) + end * pos) * 34 / (127*224);
    };
    const int pos = int(curve >> 21) * 224 / 128;
    for (int i = 1; i <= 224; ++i)
      gfx.drawLine(7+i, height(i-1), 8+i, height(i), curve && i > pos ? p.secondary : accent);
    if (curve) gfx.fillRect(6+pos, height(pos)-2, 5, 5, p.text);
  } else {
    gfx.setTextColor(p.secondary);
    gfx.drawText(87, 77, "SET A VALUE");
  }
  std::snprintf(info, sizeof(info), "STOPS %s", ownerName);
  UI::publishShellInfo(foreignSweep ? "ENT REPLACE" : sweeping ? "ENT STOP" : "ENT START",
                       foreignSweep ? info : "ESC BACK");
}

bool SynthMidiPage::handleDxKey(const UIEvent& event) {
  if (dxView_ == DxView::Cores && UIInput::isConfirm(event)) {
    if (event.repeat) return true;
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
  DxView next;
  switch (letter(event)) {
    case 'o': next = DxView::Output; break;
    case 'm': next = DxView::Memory; break;
    case 'd': next = DxView::Timing; break;
    case 'p': next = DxView::Profile; break;
    case 'k': next = DxView::Kit; break;
    case 'c': next = DxView::Cores; break;
    case 'j': next = DxView::Jobs; break;
    case 't': next = DxView::Clock; break;
    default: return false;
  }
  if (event.repeat) return true;
  if (next == DxView::Output) {
    fromOutput_ = dxView_ != DxView::Output;
    dxView_ = fromOutput_ ? DxView::Output : DxView::Controls;
  } else {
    dxView_ = dxView_ != next ? next : fromOutput_ ? DxView::Output : DxView::Controls;
  }
  return true;
}

bool SynthMidiPage::handleEvent(UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN || event.alt || event.meta) return false;
  if (!event.ctrl && (UIInput::isBack(event) || event.key == 0x7f ||
                      event.scancode == GROOVEPUTER_ESCAPE) && inDetail()) {
    if (!event.repeat) closeDetail();
    return true;
  }
  if (UIInput::isGlobalNav(event)) return false;
  if (voice_index_ == 2 && !event.ctrl && handleDxKey(event)) return true;
  if (dxView_ != DxView::Controls) return false;
  if (voice_index_ != 2 && !event.ctrl && letter(event) == 'r' &&
      GroovePuterUi::ExternalDeviceStudio::offered()) {
    if (!event.repeat) GroovePuterUi::ExternalDeviceStudio::enterMelody(mini_acid_, audio_guard_, voice_index_);
    return true;
  }

  const int controller = selectedController();
  const int nav = UIInput::navCode(event);
  if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
    const int direction = nav == GROOVEPUTER_LEFT ? -1 : 1;
    if (focus_) {
      focus_ = 1 + (focus_ - 1 + direction + 3) % 3;
    } else {
      // Never post kSelectController just to move the cursor. It could replace
      // an edit still in transit in the single-word dispatcher mailbox.
      const ControllerBank bank(controller);
      selected_ = bank.ids[(bank.selected + direction + bank.count) % bank.count];
      requested_ = -1;
    }
    return true;
  }
  const bool reset = event.ctrl && (letter(event) == 'a' || letter(event) == 'r');
  const bool confirm = !event.ctrl && UIInput::isConfirm(event);
  if (!reset && !confirm && nav != GROOVEPUTER_UP && nav != GROOVEPUTER_DOWN) return false;
  if (event.repeat && (confirm || reset)) return true;
  const int route = routeFor(voice_index_);
  if (route < 0) {
    if (!event.repeat) UI::showToast(route == kMidiOff ? "MIDI OFF" : "NO ROUTE  O OUTPUT", 900);
    return true;
  }
  auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  if (reset) {
    if (!focus_) setValue(controller, kControllers[controller].neutral);
    else if (focus_ == 1) channel.request(Request::kSetShape, 0);
    else if (focus_ == 2) target_ = kStandardTarget;
    else channel.request(Request::kSetDuration, GroovePuterMidi::kDefaultDurationIndex);
    return true;
  }
  if (confirm) {
    if (!focus_) focus_ = 1;
    else toggleSweep(controller);
    return true;
  }

  const int direction = nav == GROOVEPUTER_UP ? 1 : -1;
  const int delta = direction * (event.ctrl ? kStepFine : kStepCoarse);
  if (!focus_) {
    int value = valueFor(controller);
    if (value < 0) value = kControllers[controller].neutral;
    setValue(controller, value + delta);
  } else if (focus_ == 1) {
    if (!event.repeat) channel.request(Request::kSetShape, channel.returning() ? 0 : 1);
  } else if (focus_ == 2) {
    const int next = GroovePuterMidi::clampForController(controller, target_) + delta;
    target_ = GroovePuterMidi::clampForController(controller, next < 0 ? 0 : next > 127 ? 127 : next);
  } else {
    const int next = channel.durationIndex() + direction;
    if (next >= 0 && next < GroovePuterMidi::kDurationCount)
      channel.request(Request::kSetDuration, static_cast<uint8_t>(next));
  }
  return true;
}

void SynthMidiPage::setValue(int controller, int value) {
  requestedFor_ = controller;
  requested_ = GroovePuterMidi::clampForController(controller, value < 0 ? 0 : value > 127 ? 127 : value);
  GroovePuterMidi::gCutoffControl[voice_index_].request(Request::kManual, requested_, controller);
}

void SynthMidiPage::toggleSweep(int controller) {
  auto& channel = GroovePuterMidi::gCutoffControl[voice_index_];
  if (channel.sweeping() && channel.owner() == controller) {
    channel.request(Request::kCancelSweep, 0);
    UI::showToast("SWEEP STOPPED", 900);
    return;
  }
  // An unacknowledged edit is not a start point. Replacing it here would
  // discard the user's first value before the dispatcher could hold it.
  if (requested_ >= 0 && requestedFor_ == controller) {
    UI::showToast("WAIT FOR VALUE", 900);
    return;
  }
  if (valueFor(controller) < 0) {
    UI::showToast("SET THE VALUE FIRST", 1200);
    return;
  }
  if (!mini_acid_.isPlaying()) {
    UI::showToast("PLAY FIRST", 1000);
    return;
  }
  channel.request(Request::kStartSweep, GroovePuterMidi::clampForController(controller, target_), controller);
  char toast[32];
  const int bars = GroovePuterMidi::kDurations[channel.durationIndex()];
  std::snprintf(toast, sizeof(toast), "SWEEP %s %d BAR%s",
                channel.returning() ? "RETURN" : "RAMP", bars, bars == 1 ? "" : "S");
  UI::showToast(toast, 900);
}

// O opens live port diagnostics without replacing the CC editor.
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
    UI::publishShellInfo("M BACK", "O OUTPUT");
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
  const int ch = routeFor(voice_index_);
  text(92, 40, ch < 0 ? p.danger : p.text,
       ch == kMidiOff ? "MIDI OFF" : ch == 9 ? "SEQTRAK CH10" : ch == 2 ? "REAPER CH3" : "NO ROUTE");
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
  UI::publishShellInfo("O BACK  D TIMING", "M MEM  C CORES");
}
