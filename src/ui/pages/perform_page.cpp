#include "perform_page.h"
#include "../generation_access.h"
#include "src/platform/cardputer_ble_midi.h"
#include "../midi_learn_view.h"
#include "src/midi/midi_learn.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/midi_pattern_startup_routes.h"
#include "src/input/live_parameter.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#include "../arrangement_style.h"
#include "../components/music_visuals.h"
#include "../ui_input.h"
#include "../perform_key_header.h"
#include "src/midi/smf_player_service.h"
#include "src/output/output_mode_runtime.h"
#include "src/output/output_ownership.h"
#include "src/state/scene_revision.h"
#include "src/state/material_version.h"
#include "src/platform/cardputer_midi_settings_session.h"
#include "src/platform/cardputer_usb_role_runtime.h"
#include "../midi_input_ui.h"
#include "src/input/call_response_listener.h"
#include "src/input/looper.h"
#include "src/input/looper_melody_export.h"
#include "src/input/looper_project.h"
#include "src/state/generation_shape_state.h"
#include "synth_sequencer_page.h"
#include "../undo_ux.h"
#include "src/performance/performance_macro_cc.h"
#ifdef GROOVEPUTER_TILT
#include "src/midi/effect_layers.h"
#include "src/input/tilt_axis.h"
#endif

namespace {
// Show the same lanes as UsbMidiOutput, even while a different profile is
// pending a restart. SDL can run without a published Cardputer startup map.
GroovePuterOutput::Mode describeKeyboardOutput(char* text, size_t size, const PerformanceKeyboard& keyboard, bool localDx) {
    using namespace GroovePuterMidi;
    using namespace GroovePuterOutput;
    const auto target = keyboard.target();
    Track track{};
    if (target == MusicalEventTarget::Dx && localDx) {
        std::snprintf(text, size, "303 + MIDI");
        return Mode::Layer;
    }
    const auto output = trackForTarget(target, track)
        ? (hasExplicitMode(track) ? mode(track) : Mode::Midi) : Mode::Midi;
    if (output == Mode::Internal) {
        std::snprintf(text, size, "INTERNAL");
        return output;
    }

    MidiPatternStartupRoutes startup{};
    if (!midiPatternStartupRouteRuntime().snapshot(startup)) {
        const auto live = projectMidiPerformanceRoutes(midiDeviceProfileRuntime().settings());
        startup.performanceRoutesComplete = live.complete;
        startup.performanceSynthA = live.synthA;
        startup.performanceSynthB = live.synthB;
        startup.performanceDx = live.dx;
        startup.performanceDrums = live.drums;
    }
    if (!startup.performanceRoutesComplete) {
        // Legacy custom profiles use the keyboard's original channel map.
        if (target == MusicalEventTarget::Drums)
            std::snprintf(text, size, "%s CH1-7", modeName(output));
        else
            std::snprintf(text, size, "%s CH%u", modeName(output), unsigned(keyboard.targetMidiChannel()));
        return output;
    }
    unsigned first = 17, last = 0;
    const auto include = [&](const auto& lane) {
        if (!lane.enabled) return;
        const unsigned channel = unsigned(lane.channel) + 1;
        first = std::min(first, channel);
        last = std::max(last, channel);
    };
    switch (target) {
        case MusicalEventTarget::SynthA: include(startup.performanceSynthA); break;
        case MusicalEventTarget::SynthB: include(startup.performanceSynthB); break;
        case MusicalEventTarget::Dx: include(startup.performanceDx); break;
        case MusicalEventTarget::Drums:
            for (const auto& lane : startup.performanceDrums) include(lane);
            break;
    }
    if (!last) std::snprintf(text, size, "%s", output == Mode::Layer ? "INT MIDI OFF" : "MIDI OFF");
    else if (first == last) std::snprintf(text, size, "%s CH%u", modeName(output), first);
    else std::snprintf(text, size, "%s CH%u-%u", modeName(output), first, last);
    return output;
}

struct InputRouteEditor {
    bool open{};
    GroovePuterMidi::MidiInputRoutingConfig draft{};
    uint8_t port{}, row{};

    void begin() {
        draft = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
        draft.multi = true;
        open = true;
        port = row = 0;
    }

    bool handle(const UIEvent& e) {
        using namespace GroovePuterMidi;
        if (e.event_type != GROOVEPUTER_KEY_DOWN || e.ctrl || e.alt ||
            (e.meta && !UIInput::navCode(e)) || e.key == ' ') return false;
        if (e.repeat && !UIInput::navCode(e)) return true;
        if (UIInput::isBack(e) || e.key == 96 || e.scancode == GROOVEPUTER_ESCAPE) open = false;
        else if (UIInput::isTab(e)) port ^= 1;
        else if (UIInput::isUp(e) || UIInput::isDown(e))
            row = (row + (UIInput::isUp(e) ? 15 : 1)) % 16;
        else if (UIInput::isLeft(e) || UIInput::isRight(e)) {
            static constexpr RouteMask choices[] = {
                RouteOff, RouteA, RouteB, RouteAB, RouteDrums, RoutePerform, RouteCC
            };
            auto& r = draft.routes[port][row];
            for (unsigned i = 0; i < 7; ++i) if (choices[i] == r) {
                r = choices[(i + (UIInput::isRight(e) ? 1 : 6)) % 7];
                break;
            }
        } else if (e.key == 'p' || e.key == 'P') draft.example(port);
        else if (UIInput::isConfirm(e)) {
            if (GroovePuterPlatform::setCardputerMidiInputRoutingConfig(draft)) open = false;
            else UI::showToast("MIDI input save failed", 1400);
        }
        return true;
    }

    static const char* name(GroovePuterMidi::RouteMask route) {
        using namespace GroovePuterMidi;
        switch (route) {
            case RouteA: return "A";
            case RouteB: return "B";
            case RouteAB: return "A+B";
            case RouteDrums: return "DRUMS";
            case RoutePerform: return "PERFORM";
            case RouteCC: return "CC ONLY";
            default: return "OFF";
        }
    }

    void draw(IGfx& gfx) const {
        auto p = UI::arrangementStyle();
        LayoutManager::clearContent(gfx);
        gfx.setTextColor(p.ink);
        gfx.drawText(5, 17, port ? "MULTI  BLE" : "MULTI  USB");
        gfx.drawText(111, 17, "TAB PORT   P EXAMPLE");
        for (int i = 0; i < 16; ++i) {
            int x = i < 8 ? 5 : 124, y = 29 + 10 * (i % 8);
            if (row == i) gfx.fillRect(x-1, y-1, 112, 10, p.cursor);
            gfx.setTextColor(row == i ? p.background : p.text);
            char line[24];
            std::snprintf(line, sizeof(line), "CH%02d  %s", i+1, name(draft.routes[port][i]));
            gfx.drawText(x, y, line);
        }
    }
} routeEditor;

uint8_t learnRow = 0, shownBank=255;
uint8_t draftParam = 0;

void selectLearnRow(uint8_t row) {
    shownBank=LiveLearn::state().bank();
    learnRow = row % 4;
    draftParam = LiveLearn::state().binding(learnRow).param;
}

struct SpaceEditor {
    bool open=false,renaming=false,store=false;
    int from=-1;
    char name[13]{};
    void close(){*this=SpaceEditor{};}
    bool handle(MiniAcid& e,const UIEvent& key){
        auto& bank=e.sceneManager().currentScene().liveFx;
        if(key.event_type!=GROOVEPUTER_KEY_DOWN || key.alt || key.ctrl)return false;
        if(key.repeat && !UIInput::navCode(key))return true;
        auto& i=bank.selected;
        auto& slot=bank.slots[i];
        if((UIInput::isBack(key) && (!renaming || key.key!=8)) || key.scancode==GROOVEPUTER_ESCAPE || key.key==96){
            if(renaming || from>=0 || store){renaming=store=false;from=-1;}
            else close();
            return true;
        }
        if(renaming){
            int n=std::strlen(name);
            if(UIInput::isConfirm(key)){
                if(bank.rename(i,name)){renaming=false;GroovePuterState::markSceneMutated();}
            }else if(key.key==8 || key.key==127){if(n)name[n-1]=0;}
            else if(key.key>=32 && key.key<=126 && n<12){name[n]=key.key;name[n+1]=0;}
            return true;
        }
        if(UIInput::isConfirm(key)){
            if(from>=0){bank.copy(from,i);from=-1;}
            else if(store){bank.store(i,LiveLearn::captureSpace(e));store=false;}
            else if(slot.used)FxBank::ramp={slot.patch,12};
            else return true;
            GroovePuterState::markSceneMutated();
        }else if(UIInput::isUp(key) || UIInput::isDown(key) || UIInput::isLeft(key) || UIInput::isRight(key)){
            i=(i+(UIInput::isUp(key)?7:UIInput::isDown(key)?1:4))%8;store=false;
        }else if(key.key=='s'){store=true;from=-1;}
        else if(key.key=='c' && slot.used){from=i;store=false;}
        else if(key.key=='n' && slot.used){renaming=true;name[0]=0;store=false;from=-1;}
        return true;
    }
    void draw(IGfx& gfx,MiniAcid& e){
        const auto p=UI::arrangementStyle();
        LayoutManager::clearContent(gfx);
        auto& b=e.sceneManager().currentScene().liveFx;
        gfx.setTextColor(p.ink);gfx.drawText(6,19,"FX BANK     A+B  DRUMS  DRIVE");
        for(int i=0;i<8;i++){
            int x=6+116*(i/4),y=35+14*(i%4);
            if(i==b.selected)gfx.fillRect(x-2,y-2,111,12,p.cursor);
            gfx.setTextColor(i==b.selected?p.background:p.text);
            char line[20];std::snprintf(line,sizeof(line),"%d  %s",i+1,b.slots[i].used?b.slots[i].name:"--");
            gfx.drawText(x,y,line);
        }
        gfx.setTextColor(p.warning);char msg[40];
        if(renaming)std::snprintf(msg,sizeof(msg),"NAME: %s_",name);
        else if(from>=0)std::snprintf(msg,sizeof(msg),"COPY %d TO %d? ENTER",from+1,b.selected+1);
        else std::snprintf(msg,sizeof(msg),"%s",store?"STORE FX? ENTER":"S STORE    C COPY    N NAME");
        gfx.drawText(6,96,msg);
    }
} spaces;
bool motionClear=false;
bool handleLearn(const UIEvent& e) {
    if (e.event_type != GROOVEPUTER_KEY_DOWN || e.ctrl || e.alt ||
        (e.meta && !UIInput::navCode(e)) || e.key == ' ') return false;
    if (e.repeat && !UIInput::navCode(e)) return true;
    auto& s = LiveLearn::state();
    const auto input = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
    auto& r=KnobMotion::recorder();
    if(motionClear){
        if(UIInput::isConfirm(e)) r.clear();
        motionClear=false;return true;
    }
    if(!s.waiting()){
        if(e.key=='r' || e.key=='d'){
            if(r.armed || r.rec)r.cancel();
            else{
                uint8_t ids[4];
                for(int i=0;i<4;i++)ids[i]=s.binding(i).param;
                r.arm(r.bars,s.target(),ids,e.key=='r'?15:1<<learnRow);
            }
            return true;
        }
        if(e.key=='l' && !r.rec && !r.armed){
            r.bars=r.bars==8?1:r.bars*2;
            char label[22];std::snprintf(label,sizeof(label),"REC LENGTH %u BAR",r.bars);
            UI::showToast(label,800);return true;
        }
        if(e.key=='u'){r.undo();return true;}
        if(e.key=='c'){motionClear=true;return true;}
        if(e.key=='v'){r.full=false;r.play=!r.play;r.resetOutput();return true;}
    }
    if (UIInput::isBack(e) || e.key == 96 || e.scancode == GROOVEPUTER_ESCAPE) {
        if (s.waiting()) s.cancel();
        else GroovePuterUi::learnVisible = false;
        selectLearnRow(learnRow);
    } else if (s.waiting()) {
        if (s.confirming() && UIInput::isConfirm(e)) {
            s.confirm();
            selectLearnRow(learnRow);
        }
    } else if (UIInput::isUp(e) || UIInput::isDown(e)) {
        selectLearnRow(learnRow + (UIInput::isUp(e) ? 3 : 1));
    } else if (UIInput::isLeft(e) || UIInput::isRight(e)) {
        // Stage the choice until a CC arrives. Browsing never erases a mapping.
        if(!s.bank()) draftParam=(draftParam+(UIInput::isLeft(e)?4:1))%5;
        else {
            int k=0;
            while(k<3 && LiveLearn::defaults[s.bank()*4+k]!=draftParam) ++k;
            draftParam=LiveLearn::defaults[s.bank()*4+(k+(UIInput::isLeft(e)?3:1))%4];
        }
    } else if(e.key=='b' || e.key=='B'){
        s.setBank((s.bank()+1)%6);
        selectLearnRow(learnRow);
    } else if (UIInput::isTab(e)) {
        s.setTarget(1 - s.target());
    } else if (e.key == 'p' || e.key == 'P') {
        s.setGroove(!s.groove(), (CardputerBle::session() & 1u) ? 3 : 1, input.channel);
        selectLearnRow(learnRow);
    } else if (e.key == 'x' || e.key == 'X') {
        s.clear(learnRow);
        selectLearnRow(learnRow);
    } else if (UIInput::isConfirm(e) && input.enabled) {
        s.arm(learnRow, micros(), draftParam);
    }
    return true;
}

void drawLearn(IGfx& gfx, MiniAcid& engine) {
    const auto p = UI::arrangementStyle();
    auto& s = LiveLearn::state();
    static constexpr const char* names[] = {"CUTOFF", "RESONANCE", "ENV AMT", "DECAY", "MASTER",
        "DENSITY","CHAOS","VARIATION","SWING","SYN A","SYN B","DRUMS","DELAY","FEEDBACK","REVERB","DRIVE",
        "ARP RATE","GATE","STRUM","RATCHET","HITS","STEPS","ROTATION","PROB"};
    if(shownBank!=s.bank()) selectLearnRow(learnRow);
    LayoutManager::clearContent(gfx);
    gfx.setTextColor(p.ink);
    gfx.drawText(6,19,"LEARN");
    gfx.drawText(45,19,LiveLearn::bankName(s.bank()));
    gfx.drawText(95, 19, s.groove() ? "GROOVEFM" : "CUSTOM");
    gfx.drawText(195, 19, s.target() ? "SYN B" : "SYN A");
    gfx.drawLine(5, 29, 234, 29, p.rule);
    for (int i = 0; i < 4; ++i) {
        const auto& b = s.binding(i);
        const bool selected = i == learnRow;
        const auto param = selected ? draftParam : b.param;
        const bool mapped = b.cc != LiveLearn::kNone && b.param == param;
        const int y = 34 + i * 15;
        if (selected) gfx.fillRect(4, y-2, 232, 12, p.cursor);
        gfx.setTextColor(selected ? p.background : p.text);
        char label[20];
        std::snprintf(label, sizeof(label), "K%d", i+1);
        gfx.drawText(9, y, label);
        if (mapped) std::snprintf(label, sizeof(label), "CC%-3u %s%02u", b.cc, b.source==3?"BT":"CH",b.channel+1);
        gfx.drawText(30, y, mapped ? label : "--    --");
        gfx.drawText(104, y, names[param]);
        const int value = LiveLearn::readParameter(engine, s.target(), param);
        std::snprintf(label, sizeof(label), "%03d", value);
        if(param==5)std::snprintf(label,sizeof(label),"%s",GroovePuterState::generationLivelinessName(GroovePuterState::generationLiveliness()));
        if(param==7)std::snprintf(label,sizeof(label),"P%d",1+int(GroovePuterState::currentGenerationLevel()));
        if(param==8)std::snprintf(label,sizeof(label),"%d%%",50+(value*25+63)/127);
        if(param==6 || param==15 || param==23)std::snprintf(label,sizeof(label),"%d%%",(value*100+63)/127);
        if(LiveLearn::keyboard && param>=16 && param<=22){
            auto& k=*LiveLearn::keyboard;
            switch(param){
                case 16:std::snprintf(label,sizeof(label),"%.6s",k.arpRateName());break;
                case 17:std::snprintf(label,sizeof(label),"%d%%",k.gatePercent());break;
                case 18:std::snprintf(label,sizeof(label),"%dms",k.strumMs());break;
                case 19:std::snprintf(label,sizeof(label),"x%d",k.ratchetCount());break;
                case 20:std::snprintf(label,sizeof(label),"%d",k.euclideanPulses());break;
                case 21:std::snprintf(label,sizeof(label),"%d",k.euclideanLength());break;
                case 22:std::snprintf(label,sizeof(label),"%d",k.euclideanRotation());break;
            }
        }
        const bool locked = param == LiveLearn::kMaster && (!mapped || s.masterLocked());
        gfx.drawText(173, y, locked ? "LOCK" : value < 0 ? "N/A" : label);
        const int direction = mapped ? s.direction(i) : 0;
        if (direction) gfx.drawText(211, y, direction > 0 ? "UP" : "DN");
        else if (((param==12 || param==13) && !engine.is303DelayEnabled(s.target())) ||
            (param==15 && !engine.sceneManager().currentScene().feel.driveEnabled)) gfx.drawText(210,y,"OFF");
    }
    auto& r=KnobMotion::recorder();
    char info[42];
    std::snprintf(info,sizeof(info),"%s %uB %u  R REC L LEN D ROW U UNDO",r.full?"FULL":r.rec?"REC":r.armed?"ARM":r.play?"PLAY":"STOP",r.bars,r.rec?r.work.count:r.take.count);
    const bool enabled = GroovePuterPlatform::cardputerMidiInputRoutingConfig().enabled;
    gfx.setTextColor(*s.prompt() || !enabled ? p.warning : p.secondary);
    gfx.drawText(6, 97, motionClear?"CLEAR MOTION? ENTER / ESC":
                      (r.full || r.armed || r.rec || r.take.count) && !s.waiting()?info:*s.prompt() ? s.prompt() : !enabled ? "MIDI IN OFF - ESC TO ENABLE"
                      : s.bank()==1 ? "B BANK  K1-3 NEXT G  SWING BAR" : "B BANK TAB A/B P PROFILE R REC F FX");
}

constexpr const char* kToolContextNames[] = {
    "KEY", "CHORD", "ARP", "RHYTHM", "INPUT", "LOOP", "MACRO",
};
constexpr GroovePuterPerformance::Macros::Control kMacroControls[] = {
    GroovePuterPerformance::Macros::Control::Energy,
    GroovePuterPerformance::Macros::Control::Space,
    GroovePuterPerformance::Macros::Control::Mutation,
    GroovePuterPerformance::Macros::Control::Tension,
};

int macroValue(const GroovePuterPerformance::Macros::State& state,
                   GroovePuterPerformance::Macros::Control control) {
    switch (control) {
        case GroovePuterPerformance::Macros::Control::Tension: return state.tension;
        case GroovePuterPerformance::Macros::Control::Energy: return state.energy;
        case GroovePuterPerformance::Macros::Control::Space: return state.space;
        case GroovePuterPerformance::Macros::Control::Mutation: return state.mutation;
    }
    return 0;
}
// Same order as the keyboard's chord cycle; labels follow it one to one.
constexpr const PerformanceChordMode* kChordPopupModes = PerformanceKeyboard::kChordDisplayOrder;
constexpr std::size_t kChordPopupCount = PerformanceKeyboard::kChordDisplayCount;
constexpr const char* kChordPopupLabels[] = {
    "OFF", "SCALE3", "SCALE7", "5TH", "MIN", "MAJ",
    "MIN7", "MEM", "SUS2", "SUS4", "7", "MAJ7",
};
static_assert(sizeof(kChordPopupLabels) / sizeof(kChordPopupLabels[0]) == kChordPopupCount,
              "chord popup labels follow the display order");

// PLAY AS and LEAD STYLE shape notes only when SEND TO = PERFORM (the PERFORM keyboard
// interprets them); a direct SYN A/SYN B/DRUMS target plays the pitches as received.
bool inputRolesApply() {
    return GroovePuterPlatform::cardputerMidiInputRoutingConfig().hasPerformRoute();
}

const char* roleName(GroovePuterPerformance::PerformanceRole role) {
    switch (role) {
        case GroovePuterPerformance::PerformanceRole::Raw: return "RAW";
        case GroovePuterPerformance::PerformanceRole::Bass: return "BASS";
        case GroovePuterPerformance::PerformanceRole::Lead: return "LEAD";
        case GroovePuterPerformance::PerformanceRole::Chord: return "CHORD";
        case GroovePuterPerformance::PerformanceRole::Arp: return "ARP";
        case GroovePuterPerformance::PerformanceRole::Count: break;
    }
    return "RAW";
}

const char* leadModeName(GroovePuterPerformance::LeadMode mode) {
    switch (mode) {
        case GroovePuterPerformance::LeadMode::Raw: return "RAW";
        case GroovePuterPerformance::LeadMode::Scale: return "SCALE";
        case GroovePuterPerformance::LeadMode::Chord: return "CHORD";
        case GroovePuterPerformance::LeadMode::VoiceLead: return "VOICE";
        case GroovePuterPerformance::LeadMode::Count: break;
    }
    return "RAW";
}

const char* arpSourceName(GroovePuterPerformance::ArpPitchSource source) {
    switch (source) {
        case GroovePuterPerformance::ArpPitchSource::Held: return "HELD";
        case GroovePuterPerformance::ArpPitchSource::Memory: return "MEMORY";
        case GroovePuterPerformance::ArpPitchSource::Harmony: return "HARMONY";
        case GroovePuterPerformance::ArpPitchSource::Role: return "ROLE";
        case GroovePuterPerformance::ArpPitchSource::Count: break;
    }
    return "HELD";
}

const char* harmonyPolicyName(GroovePuterPerformance::HarmonyChangePolicy policy) {
    switch (policy) {
        case GroovePuterPerformance::HarmonyChangePolicy::Follow: return "FOLLOW";
        case GroovePuterPerformance::HarmonyChangePolicy::Hold: return "HOLD";
        case GroovePuterPerformance::HarmonyChangePolicy::Restart: return "RESTART";
        case GroovePuterPerformance::HarmonyChangePolicy::Count: break;
    }
    return "FOLLOW";
}

bool strumIsAudible(const PerformanceKeyboard& keyboard) {
    return !keyboard.arpeggiatorEnabled() &&
           keyboard.chordMode() != PerformanceChordMode::Off;
}

// The live scale binding (bare LEFT/RIGHT, and , .) already changes the scale;
// the toast names the scale just selected. Keys are not changed here.
void cycleScaleWithToast(PerformanceKeyboard& keyboard, int direction) {
    keyboard.cycleScale(direction);
    char toast[32];
    std::snprintf(toast, sizeof(toast), "SCALE: %s", keyboard.scaleName());
    UI::showToast(toast, 800);
}

bool rotationIsAudible(const PerformanceKeyboard& keyboard) {
    const uint8_t pulses = keyboard.euclideanPulses();
    const uint8_t length = keyboard.euclideanLength();
    return pulses > 0 && pulses < length;
}

const char* arpOrderLabel(PerformanceArpDirection direction) {
    switch (direction) {
        case PerformanceArpDirection::Up: return "UP";
        case PerformanceArpDirection::Down: return "DOWN";
        case PerformanceArpDirection::UpDown: return "UPDOWN";
        case PerformanceArpDirection::DownUp: return "DOWNUP";
        case PerformanceArpDirection::AsPlayed: return "AS PLAYED";
        case PerformanceArpDirection::Random: return "RANDOM";
        case PerformanceArpDirection::Count: break;
    }
    return "UP";
}

using GroovePuterLooper::Looper;
using InRow = PerformInputRow;
constexpr uint8_t ir(InRow row) { return performInputRow(row); }

using LoopRow = PerformLoopRow;
constexpr uint8_t lr(LoopRow row) { return performLoopRow(row); }

// INPUT screen line of a focusable row: one heading line above each group.
constexpr uint8_t inputLine(uint8_t row) {
    return static_cast<uint8_t>(row + 1u + (row >= PerformPage::kPartnerRowFirst ? 1u : 0u)
                                + (row >= PerformPage::kTiltRowFirst ? 1u : 0u));
}
constexpr uint8_t kInputLineCount = static_cast<uint8_t>(inputLine(PerformPage::kInputRowCount - 1u) + 1u);

#ifdef GROOVEPUTER_TILT
// Names for the tilt rows (see kTiltChoiceMax for the numbers).
inline const char* tiltChoiceName(uint8_t choice) {
    switch (choice) {
        case 1: return "CUTOFF";
        case 2: return "REVERB";
        case 3: return "DELAY";
        case 5: return "ATTACK";
        case 6: return "RELEASE";
        case 7: return "VOLUME";
        case 8: return "PAN";
        default: return "NONE";
    }
}
// ALL shares the angle, but each synth can send a different CC value.
inline void formatTiltAxis(char* out, size_t size, uint8_t choice, float deg) {
    const int whole = static_cast<int>(deg >= 0.0f ? deg + 0.5f : deg - 0.5f);
    const int index = GroovePuterTilt::tiltControllerIndex(choice);
    const int voice = GroovePuterTilt::targetVoice(GroovePuterTilt::gController.target());
    const char* name = tiltChoiceName(choice);
    if (index < 0 || voice < 0) {
        std::snprintf(out, size, "%s %+d DEG", name, whole);
        return;
    }
    const int wire = GroovePuterMidi::layerWireValue(static_cast<uint8_t>(voice),
                                                     static_cast<uint8_t>(index));
    if (wire < 0) std::snprintf(out, size, "%s %+d > --", name, whole);
    else std::snprintf(out, size, "%s %+d > %d", name, whole, wire);
}
// Sensitivity steps, full scale in degrees: 60, 45, 30, 20, 12.
inline const char* tiltSensName(uint8_t index) {
    switch (index) {
        case 0: return "60 DEG";
        case 1: return "45 DEG";
        case 3: return "20 DEG";
        case 4: return "12 DEG";
        default: return "30 DEG";
    }
}
#endif

constexpr uint8_t kLoopLineCount = PerformPage::kLoopRowCount;  // no headings on the LOOP tab

using PartnerMode = GroovePuterCallResponse::CallResponseListener::Mode;
using PartnerReplace = GroovePuterCallResponse::CallResponseListener::LoopReplace;

// The PARTNER's repeating mode is Mode::Loop inside; the musician sees RIFF
// (LOOP is the separate LOOPER below it).
const char* helperModeName(const GroovePuterCallResponse::CallResponseListener& partner) {
    return partner.mode() == PartnerMode::Loop ? "RIFF" : partner.modeName();
}

const char* riffVariationName(uint8_t evolve) {
    switch (evolve) {
        case 0: return "EXACT";
        case 1: return "ENDING";
        case 2: return "DEVELOP";
        default: return "FREE";
    }
}

const char* newRiffIfName(PartnerReplace rule) {
    switch (rule) {
        case PartnerReplace::Any: return "1 NOTE";
        case PartnerReplace::Half: return "HALF";
        default: return "3 NOTES";
    }
}

// Toast for a refused or finished LOOPER action; done = text for Result::Done.
void showLooperToast(Looper::Result result, const char* done) {
    const char* text = done;
    switch (result) {
        case Looper::Result::Done: break;
        case Looper::Result::HoldLocked: text = "LOOP: HOLD, B TO RELEASE"; break;
        case Looper::Result::PartnerActive: text = "LOOP: HELPER OFF FIRST"; break;
        case Looper::Result::Empty: text = "LOOP: EMPTY, Z TO REC"; break;
        case Looper::Result::NothingToUndo: text = "LOOP: NOTHING TO UNDO"; break;
        case Looper::Result::NothingToHold: text = "LOOP: NOTHING TO HOLD"; break;
        case Looper::Result::Recording: text = "LOOP: AFTER THE REC PASS"; break;
        case Looper::Result::NoRoom: text = "LOOP: NO ROOM TO REPEAT"; break;
        case Looper::Result::Ignored: text = nullptr; break;
    }
    if (text) UI::showToast(text, 1000);
}

const char* strumDirectionLabel(PerformanceStrumDirection direction) {
    switch (direction) {
        case PerformanceStrumDirection::LowToHigh: return "UP";
        case PerformanceStrumDirection::HighToLow: return "DOWN";
        case PerformanceStrumDirection::AsPlayed: return "AS PLAYED";
        case PerformanceStrumDirection::Count: break;
    }
    return "UP";
}
}  // namespace

void PerformPage::openChordModePopup() {
    uint8_t selected = 0;
    for (std::size_t i = 0; i < kChordPopupCount; ++i) {
        if (kChordPopupModes[i] == keyboard_.chordMode()) { selected = static_cast<uint8_t>(i); break; }
    }
    chordModePopup_.open("CHORD MODE", static_cast<uint8_t>(kChordPopupCount), selected);
}

void PerformPage::applyChordModePopup() {
    const uint8_t selected = chordModePopup_.selectedIndex();
    if (selected >= kChordPopupCount) return;
    keyboard_.setChordMode(kChordPopupModes[selected]);
    char toast[32];
    std::snprintf(toast, sizeof(toast), "CHORD: %s", kChordPopupLabels[selected]);
    UI::showToast(toast, 900);
}

PerformPage::PerformPage(IGfx& gfx,
                         MiniAcid& miniAcid,
                         PerformanceKeyboard& keyboard,
                         AudioGuard audioGuard)
    : miniAcid_(miniAcid), keyboard_(keyboard), audioGuard_(audioGuard) {
    (void)gfx;
    LiveLearn::keyboard=&keyboard_;
}

const char* PerformPage::noteName(int midiNote) {
    static const char* names[] = {
        "C", "C#", "D", "D#", "E", "F",
        "F#", "G", "G#", "A", "A#", "B"};
    if (midiNote < 0) return "--";
    return names[midiNote % 12];
}

uint8_t PerformPage::rowCountForContext() const {
    switch (selectedContext_) {
        case PerformanceToolContext::Key: return 6;
        case PerformanceToolContext::Chord: return 6;
        case PerformanceToolContext::Arp: return 6;
        case PerformanceToolContext::Rhythm: return 6;
        // PerformInputRow: MIDI IN, LOOPER and its settings, PARTNER (HELPER and
        // its settings; phase 10: GENRE and LENGTH stay hidden at AUTO and
        // 100 %, see docs/design/CALL_RESPONSE_PHASE10_MENU.md).
        // The LOOPER is a separate object next to the PARTNER; the two share
        // one ResponsePlayer and never play together. The group headings are
        // drawn only and are not rows.
        case PerformanceToolContext::Input: return kInputRowCount;
        // The looper: nine rows, six visible, scrolling (TO MELODY is the last).
        case PerformanceToolContext::Loop: return kLoopRowCount;
        case PerformanceToolContext::Macro: return 6;   // four macros, CC LINK, RESET ALL
        case PerformanceToolContext::Count: break;
    }
    return 1;
}

uint8_t PerformPage::currentRow() const {
    return selectedRow_[static_cast<int>(selectedContext_)];
}

void PerformPage::moveContext(int direction) {
    int next = static_cast<int>(selectedContext_) + (direction >= 0 ? 1 : -1);
    const int count = static_cast<int>(PerformanceToolContext::Count);
    while (next < 0) next += count;
    while (next >= count) next -= count;
    selectedContext_ = static_cast<PerformanceToolContext>(next);
    // Each context remembers its own row so switching back lands where the
    // musician left off instead of jumping to the top.
}

void PerformPage::moveRow(int direction) {
    const int count = static_cast<int>(rowCountForContext());
    int next = static_cast<int>(currentRow()) + (direction >= 0 ? 1 : -1);
    while (next < 0) next += count;
    while (next >= count) next -= count;
    selectedRow_[static_cast<int>(selectedContext_)] = static_cast<uint8_t>(next);
}

void PerformPage::cycleOutput(int direction) {
    GroovePuterOutput::Track track = GroovePuterOutput::Track::SynthA;
    if (!GroovePuterOutput::trackForTarget(keyboard_.target(), track)) {
        keyboard_.panic();
        const bool enable = !miniAcid_.dxLocalEnabled();
        auto apply = [&] { miniAcid_.setDxLocalEnabled(enable); };
        if (audioGuard_) audioGuard_(apply); else apply();
        UI::showToast(miniAcid_.dxLocalEnabled() ? "DX 303 + MIDI" :
                      (enable ? "DX: NO MEMORY" : "DX: MIDI ONLY"), 900);
        return;
    }

    const GroovePuterOutput::Mode current = GroovePuterOutput::mode(track);
    GroovePuterOutput::Mode next;
    if (direction >= 0) {
        next = GroovePuterOutput::cycleMode(current);
    } else {
        if (current == GroovePuterOutput::Mode::Internal) {
            next = GroovePuterOutput::Mode::Layer;
        } else if (current == GroovePuterOutput::Mode::Layer) {
            next = GroovePuterOutput::Mode::Midi;
        } else {
            next = GroovePuterOutput::Mode::Internal;
        }
    }

    // Release sounding notes on previous output route before applying updated route
    keyboard_.panic();

    const bool changed =
        GroovePuterOutput::applyModeWithLocalCleanup(miniAcid_, track, next);
    if (changed) {
        GroovePuterState::markSceneMutated();
    }

    char toast[48];
    std::snprintf(toast, sizeof(toast), "%s OUT: %s",
                  keyboard_.targetName(),
                  GroovePuterOutput::modeName(next));
    UI::showToast(toast, 1000);
}

void PerformPage::adjustInput(int direction) {
    namespace InputUi = GroovePuterUi::MidiInputUi;
    const auto current = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
    auto next = current;
    switch (currentRow()) {
        case ir(InRow::MidiIn): next = InputUi::stepEnabled(current); break;
        case ir(InRow::ListenChannel): next = InputUi::stepChannel(current, direction); break;
        case ir(InRow::SendTo):
            if (current.multi) { routeEditor.begin(); return; }
            next = InputUi::stepTarget(current, direction);
            break;
        default: return;
    }
    if (!GroovePuterPlatform::setCardputerMidiInputRoutingConfig(next))
        UI::showToast("MIDI input save failed", 1400);
    else if (!next.enabled) LiveLearn::state().disconnect();
}

void PerformPage::adjustSelectedValue(int direction) {
    if (direction == 0) return;
    const uint8_t row = currentRow();
    const bool chordActive = keyboard_.chordMode() != PerformanceChordMode::Off;
    const bool arpEnabled = keyboard_.arpeggiatorEnabled();

    switch (selectedContext_) {
        case PerformanceToolContext::Key:
            switch (row) {
                case 0: keyboard_.cycleRoot(direction); break;
                case 1: keyboard_.cycleScale(direction); break;
                case 2: keyboard_.shiftOctave(direction); break;
                case 3: keyboard_.adjustVelocity(direction); break;
                case 4: keyboard_.cycleTarget(direction); break;
                case 5: cycleOutput(direction); break;
                default: break;
            }
            return;

        case PerformanceToolContext::Chord:
            switch (row) {
                case 0:
                    keyboard_.cycleChordMode(direction);
                    break;
                case 1:
                    if (chordActive) keyboard_.cycleChordInversion(direction);
                    break;
                case 2:
                    if (chordActive) {
                        keyboard_.setChordSpread(direction > 0
                            ? PerformanceSpread::Wide : PerformanceSpread::Close);
                    }
                    break;
                case 3:
                    if (chordActive && !arpEnabled) {
                        keyboard_.setVoiceLeading(direction > 0
                            ? PerformanceVoiceLeading::Nearest
                            : PerformanceVoiceLeading::Off);
                    }
                    break;
                case 5:
                    if (keyboard_.target() != MusicalEventTarget::Drums) {
                        keyboard_.setVoiceMode(direction > 0
                            ? PerformanceVoiceMode::Poly
                            : PerformanceVoiceMode::Mono);
                    }
                    break;
                default:
                    break;
            }
            return;

        case PerformanceToolContext::Arp:
            switch (row) {
                case 0: keyboard_.setArpeggiatorEnabled(direction > 0); break;
                case 1: keyboard_.setArpPitchSource(static_cast<GroovePuterPerformance::ArpPitchSource>(
                    (static_cast<uint8_t>(keyboard_.arpPitchSource()) +
                     (direction > 0 ? 1u : 3u)) % 4u)); break;
                case 2: if (arpEnabled) keyboard_.cycleArpDirection(direction); break;
                case 3: if (arpEnabled) keyboard_.cycleArpOctaves(direction); break;
                case 4: if (arpEnabled) keyboard_.setLatchEnabled(direction > 0); break;
                case 5: keyboard_.setHarmonyChangePolicy(static_cast<GroovePuterPerformance::HarmonyChangePolicy>(
                    (static_cast<uint8_t>(keyboard_.harmonyChangePolicy()) +
                     (direction > 0 ? 1u : 2u)) % 3u)); break;
                default: break;
            }
            return;

        case PerformanceToolContext::Rhythm:
            switch (row) {
                case 0: keyboard_.cycleArpRate(direction); break;
                case 1: keyboard_.cycleGate(direction); break;
                case 2: keyboard_.cycleRatchet(direction); break;
                case 3: keyboard_.cycleEuclideanPulses(direction); break;
                case 4:
                    if (rotationIsAudible(keyboard_)) keyboard_.rotateEuclidean(direction);
                    break;
                case 5:
                    if (strumIsAudible(keyboard_)) keyboard_.cycleStrum(direction);
                    break;
                default:
                    break;
            }
            return;

        case PerformanceToolContext::Input:
            switch (row) {
                case ir(InRow::MidiIn): case ir(InRow::ListenChannel): case ir(InRow::SendTo):
                    adjustInput(direction);
                    break;
                case ir(InRow::PlayAs):
                    keyboard_.setPerformanceRole(static_cast<GroovePuterPerformance::PerformanceRole>(
                        (static_cast<uint8_t>(keyboard_.performanceRole()) +
                         (direction > 0 ? 1u : 4u)) % 5u));
                    break;
                case ir(InRow::LeadStyle):
                    if (keyboard_.performanceRole() == GroovePuterPerformance::PerformanceRole::Lead)
                        keyboard_.setLeadMode(static_cast<GroovePuterPerformance::LeadMode>(
                            (static_cast<uint8_t>(keyboard_.leadMode()) +
                             (direction > 0 ? 1u : 3u)) % 4u));
                    break;
                case ir(InRow::Helper):
                    cyclePartnerMode(direction);
                    break;
                case ir(InRow::ReplyBars): case ir(InRow::ReplyChannel): case ir(InRow::FreezeRiff):
                case ir(InRow::Variation): case ir(InRow::NewRiffIf):
                    cyclePartnerSetting(row, direction);
                    break;
                case ir(InRow::TiltTargetRow): case ir(InRow::TiltSensRow):
                case ir(InRow::TiltXRow): case ir(InRow::TiltYRow): case ir(InRow::TiltZRow):
                case ir(InRow::TiltZeroRow):
                    cycleTiltSetting(row, direction);
                    break;
                default:
                    break;
            }
            return;
        case PerformanceToolContext::Loop:
            switch (row) {
                case lr(LoopRow::ToMelody):
                    if (exportVoiceNow() < 2) {
                        exportTarget_ = static_cast<int8_t>(exportVoiceNow() == 1 ? 0 : 1);
                        exportArmed_ = false;
                    }
                    break;
                case lr(LoopRow::RecordSource):
                    cycleLooperSetting(LooperSetting::RecordSource, direction);
                    break;
                case lr(LoopRow::CountIn): {
                    auto& loop = GroovePuterLooper::looper();
                    loop.setCountIn(!loop.countIn());
                    break;
                }
                case lr(LoopRow::Click): {
                    auto& loop = GroovePuterLooper::looper();
                    loop.setClick(!loop.click());
                    break;
                }
                case lr(LoopRow::LoopBars):
                    cycleLooperSetting(LooperSetting::LoopBars, direction);
                    break;
                case lr(LoopRow::LoopChannel):
                    cycleLooperSetting(LooperSetting::LoopChannel, direction);
                    break;
                case lr(LoopRow::NoteLength):
                    cycleLooperSetting(LooperSetting::NoteLength, direction);
                    break;
                case lr(LoopRow::Quantize):
                    cycleLooperSetting(LooperSetting::Quantize, direction);
                    break;
                case lr(LoopRow::HoldLayer):
                    cycleLooperSetting(LooperSetting::HoldLayer, direction);
                    break;
                case lr(LoopRow::Layer):
                    cycleLooperSetting(LooperSetting::Layer, direction);
                    break;
                case lr(LoopRow::MuteLayer):
                    cycleLooperSetting(LooperSetting::MuteLayer, direction);
                    break;
                default:
                    break;
            }
            return;
        case PerformanceToolContext::Macro: {
            if (row == 4) {
                // CC LINK: OFF -> A -> B -> ALL (arrows step through the same cycle).
                using namespace GroovePuterPerformance::MacroCc;
                const Link current = static_cast<Link>(gLinkMode);
                gLinkMode = static_cast<uint8_t>(direction > 0 ? nextLink(current)
                                                              : nextLink(nextLink(nextLink(current))));
                char text[32];
                std::snprintf(text, sizeof(text), "CC LINK: %s", linkName(static_cast<Link>(gLinkMode)));
                UI::showToast(text, 850);
                return;
            }
            if (row >= 5) return;
            auto state = miniAcid_.performanceMacroState();
            const auto control = kMacroControls[row];
            int next = static_cast<int>(macroValue(state, control)) +
                       (direction > 0 ? 5 : -5);
            if (next < GroovePuterPerformance::Macros::kValueMin)
                next = GroovePuterPerformance::Macros::kValueMin;
            if (next > GroovePuterPerformance::Macros::kValueMax)
                next = GroovePuterPerformance::Macros::kValueMax;
            state.set(control, next);
            miniAcid_.setPerformanceMacroState(state);
            return;
        }
        case PerformanceToolContext::Count:
            return;
    }
}

void PerformPage::toggleSelectedValue() {
    char toast[64];
    const uint8_t row = currentRow();
    const bool chordActive = keyboard_.chordMode() != PerformanceChordMode::Off;
    const bool arpEnabled = keyboard_.arpeggiatorEnabled();

    switch (selectedContext_) {
        case PerformanceToolContext::Key:
            if (row == 4) {
                keyboard_.cycleTarget(1);
            } else if (row == 5) {
                cycleOutput(1);
            }
            return;

        case PerformanceToolContext::Chord:
            if (row == 0) {
                openChordModePopup();
                return;
            }
            if (row == 2 && chordActive) {
                keyboard_.toggleChordSpread();
                return;
            }
            if (row == 3 && chordActive && !arpEnabled) {
                keyboard_.toggleVoiceLeading();
                return;
            }
            if (row == 4) {
                if (keyboard_.heldCount() >= 2 && keyboard_.captureChordMemory()) {
                    std::snprintf(toast, sizeof(toast), "MEMORY: %u NOTES",
                                  static_cast<unsigned>(keyboard_.chordMemorySize()));
                } else if (keyboard_.chordMemorySize() > 0) {
                    keyboard_.clearChordMemory();
                    std::snprintf(toast, sizeof(toast), "MEMORY: CLEARED");
                } else {
                    std::snprintf(toast, sizeof(toast), "MEMORY: HOLD 2+ NOTES");
                }
                UI::showToast(toast, 900);
                return;
            }
            if (row == 5 && keyboard_.target() != MusicalEventTarget::Drums) {
                keyboard_.toggleVoiceMode();
                return;
            }
            return;

        case PerformanceToolContext::Arp:
            if (row == 0) {
                keyboard_.toggleArpeggiator();
            } else if (row == 1) {
                keyboard_.setArpPitchSource(static_cast<GroovePuterPerformance::ArpPitchSource>(
                    (static_cast<uint8_t>(keyboard_.arpPitchSource()) + 1u) % 4u));
            } else if (row == 4 && arpEnabled) {
                keyboard_.toggleLatch();
            } else if (row == 5) {
                keyboard_.setHarmonyChangePolicy(static_cast<GroovePuterPerformance::HarmonyChangePolicy>(
                    (static_cast<uint8_t>(keyboard_.harmonyChangePolicy()) + 1u) % 3u));
            }
            return;

        case PerformanceToolContext::Rhythm:
            if (row == 3) {
                keyboard_.cycleEuclideanLength(1);
            } else if (row == 5 && strumIsAudible(keyboard_)) {
                keyboard_.cycleStrumDirection(1);
            }
            return;

        case PerformanceToolContext::Input:
            if (row == ir(InRow::MidiIn)) {
                selectLearnRow(0);
                GroovePuterUi::learnVisible = true;
            } else if (row == ir(InRow::ListenChannel)) {
                routeEditor.begin();
            } else if (row == ir(InRow::SendTo)) {
                auto next = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
                next.stepEntry = !next.stepEntry;
                if (!GroovePuterPlatform::setCardputerMidiInputRoutingConfig(next))
                    UI::showToast("MIDI input save failed", 1400);
            } else if (row == ir(InRow::PlayAs)) {
                keyboard_.setPerformanceRole(static_cast<GroovePuterPerformance::PerformanceRole>(
                    (static_cast<uint8_t>(keyboard_.performanceRole()) + 1u) % 5u));
            } else if (row == ir(InRow::LeadStyle)) {
                if (keyboard_.performanceRole() == GroovePuterPerformance::PerformanceRole::Lead)
                    keyboard_.setLeadMode(static_cast<GroovePuterPerformance::LeadMode>(
                        (static_cast<uint8_t>(keyboard_.leadMode()) + 1u) % 4u));
            } else if (row == ir(InRow::Helper)) {
                cyclePartnerMode(1);
            } else if (row > kPartnerRowFirst && row <= kPartnerRowLast) {
                cyclePartnerSetting(row, 1);
            } else {
                adjustInput(1);
            }
            return;
        case PerformanceToolContext::Loop:
            if (row == lr(LoopRow::Looper)) {
                looperKey('z');  // ENTER on LOOPER = Z
            } else if (row == lr(LoopRow::ToMelody)) {
                exportLooperToMelody();
            } else {  // REC, LOOP BARS, LOOP CH, NOTE LENGTH, HOLD LAYER, LAYER, MUTE LAYER
                adjustSelectedValue(1);
            }
            return;
        case PerformanceToolContext::Macro: {
            if (row == 4) {
                using namespace GroovePuterPerformance::MacroCc;
                gLinkMode = static_cast<uint8_t>(nextLink(static_cast<Link>(gLinkMode)));
                char text[32];
                std::snprintf(text, sizeof(text), "CC LINK: %s", linkName(static_cast<Link>(gLinkMode)));
                UI::showToast(text, 850);
                return;
            }
            auto state = miniAcid_.performanceMacroState();
            if (row < 4) {
                state.set(kMacroControls[row], 0);
                miniAcid_.setPerformanceMacroState(state);
                static constexpr const char* names[] = {
                    "TENSION", "ENERGY", "SPACE", "MUTATION"};
                std::snprintf(toast, sizeof(toast), "%s: 0%%", names[row]);
            } else if (row == 5) {
                miniAcid_.setPerformanceMacroState(
                    GroovePuterPerformance::Macros::State{});
                std::snprintf(toast, sizeof(toast), "MACROS: NEUTRAL");
            } else {
                return;
            }
            UI::showToast(toast, 850);
            return;
        }
        case PerformanceToolContext::Count:
            return;
    }
}

// PARTNER settings rows (session only, not saved). </> and ENTER both cycle.
// Phase 10: GENRE and LENGTH have no row; the listener keeps AUTO and 100 %.
void PerformPage::cyclePartnerSetting(uint8_t row, int direction) {
    if (UI::rejectLegacyGeneration()) return;
    auto& partner = GroovePuterCallResponse::callResponseListener();
    switch (row) {
        case ir(InRow::ReplyBars): partner.cycleAnswerBars(direction); break;
        case ir(InRow::ReplyChannel): partner.cycleAnswerChannel(direction); break;
        case ir(InRow::FreezeRiff):
            if (partner.mode() == PartnerMode::Loop)
                partner.setLoopHold(!partner.loopHold());
            break;
        case ir(InRow::Variation):
            if (partner.mode() == PartnerMode::Loop)
                partner.cycleLoopEvolve(direction);
            break;
        case ir(InRow::NewRiffIf):
            if (partner.mode() == PartnerMode::Loop)
                partner.cycleLoopReplace(direction);
            break;
        default: break;
    }
}

// TARGET is session-only. Sensitivity and the three axis assignments are saved.
void PerformPage::cycleTiltSetting(uint8_t row, int direction) {
#ifdef GROOVEPUTER_TILT
    using namespace GroovePuterTilt;
    char toast[40];
    if (row == ir(InRow::TiltTargetRow)) {
        gController.setTarget(nextTarget(gController.target(), direction));
        std::snprintf(toast, sizeof(toast), "TILT TARGET: %s", targetName(gController.target()));
        UI::showToast(toast, 800);
        return;
    }
    if (row == ir(InRow::TiltZeroRow)) {
        gZeroRequested = true;
        UI::showToast("TILT: ZERO SET HERE", 900);
        return;
    }
    if (row == ir(InRow::TiltSensRow)) {
        uint8_t index = gSensIndex;
        if (direction >= 0) {
            index = index >= 4 ? 0 : static_cast<uint8_t>(index + 1);
        } else {
            index = index == 0 ? 4 : static_cast<uint8_t>(index - 1);
        }
        gSensIndex = index;
        gSaveRequested = true;
        std::snprintf(toast, sizeof(toast), "TILT SENS: %s", tiltSensName(index));
        UI::showToast(toast, 800);
        return;
    }
    // X, Y, Z: NONE, CUTOFF, REVERB, DELAY, ATTACK, RELEASE, VOLUME, PAN (RESO is out).
    const uint8_t axis = row == ir(InRow::TiltXRow) ? 0 : (row == ir(InRow::TiltYRow) ? 1 : 2);
    uint8_t choice = gAxisChoice[axis];
    if (choice > GroovePuterTilt::kTiltChoiceMax || choice == 4) choice = 0;   // 4 = old RESO
    if (direction >= 0) {
        choice = choice >= GroovePuterTilt::kTiltChoiceMax ? 0 : static_cast<uint8_t>(choice + 1);
        if (choice == 4) choice = 5;   // skip the removed RESO
    } else {
        choice = choice == 0 ? GroovePuterTilt::kTiltChoiceMax : static_cast<uint8_t>(choice - 1);
        if (choice == 4) choice = 3;
    }
    gAxisChoice[axis] = choice;
    gSaveRequested = true;
    static const char* const kAxisName[3] = {"X", "Y", "Z"};
    std::snprintf(toast, sizeof(toast), "TILT %s: %s", kAxisName[axis], tiltChoiceName(choice));
    UI::showToast(toast, 800);
#else
    (void)row;
    (void)direction;
    UI::showToast("TILT: NOT IN THIS BUILD", 900);
#endif
}

// PARTNER mode row. The PARTNER and the LOOPER share one ResponsePlayer:
// the LOOPER refuses Z/C while the PARTNER is on, and turning the PARTNER on
// stops a sounding LOOPER first (its notes are kept, C plays it again once
// the PARTNER is OFF).
void PerformPage::cyclePartnerMode(int direction) {
    if (UI::rejectLegacyGeneration()) return;
    auto& partner = GroovePuterCallResponse::callResponseListener();
    const bool wasEnabled = partner.enabled();
    auto& loop = GroovePuterLooper::looper();
    if (!wasEnabled && loop.state() != Looper::State::Idle &&
        loop.state() != Looper::State::Stopped) {
        (void)loop.panicStop();
        UI::showToast("LOOP: STOPPED, HELPER ON", 1000);
    }
    partner.cycleMode(direction);
}

// LOOPER settings rows (session only, not saved). </> and ENTER both cycle;
// HOLD is B, LAYER is M. BARS keeps the notes (longer repeats, shorter cuts, V).
void PerformPage::cycleLooperSetting(LooperSetting setting, int direction) {
    auto& loop = GroovePuterLooper::looper();
    switch (setting) {
        case LooperSetting::RecordSource:
            if (!loop.setRecordSound(!loop.recordSound()))
                UI::showToast("LOOP: STOP REC TO CHANGE", 1600);
            break;
        case LooperSetting::LoopBars: {
            if (!loop.empty() && loop.target() == MusicalEventTarget::Drums) {
                UI::showToast("DRUM PATTERN: 1 BAR", 1000);
                break;
            }
            const bool notes = !loop.empty();
            const Looper::Result result = loop.cycleBars(direction);
            char toast[32];
            std::snprintf(toast, sizeof(toast), "LOOP: %u BAR%s%s", static_cast<unsigned>(loop.bars()),
                          loop.bars() == 1 ? "" : "S", notes ? " (V UNDO)" : "");
            if (notes || result != Looper::Result::Done) showLooperToast(result, toast);
            break;
        }
        case LooperSetting::LoopChannel:
            if ((loop.empty() ? keyboard_.target() : loop.target()) != MusicalEventTarget::Drums)
                loop.cycleChannel(direction);
            break;
        case LooperSetting::NoteLength: loop.cycleLength(direction); break;
        case LooperSetting::Quantize: {
            const int value = loop.quantizePercent() + (direction > 0 ? 10 : -10);
            loop.setQuantizePercent(value > 100 ? 0 : value < 0 ? 100 : value);
            exportArmed_ = false;
            break;
        }
        case LooperSetting::HoldLayer: looperKey('b'); break;
        case LooperSetting::Layer: looperKey('m'); break;
        case LooperSetting::MuteLayer: {
            const Looper::Result result = loop.toggleMute();
            char toast[32];
            std::snprintf(toast, sizeof(toast), "LOOP: LAYER %u %s",
                          static_cast<unsigned>(loop.activeLayer() + 1u),
                          loop.layerMuted(loop.activeLayer()) ? "MUTED" : "ON");
            showLooperToast(result, toast);
            break;
        }
    }
}

// Target synth of TO MELODY: the A/B picked on the row (LEFT/RIGHT), or the
// the default input target only if the loop has no recorded target.
int PerformPage::exportVoiceNow() const {
    const auto& loop = GroovePuterLooper::looper();
    if (!loop.empty()) {
        if (loop.target() == MusicalEventTarget::Dx) return 2;
        if (loop.target() == MusicalEventTarget::Drums) return 3;
        if (exportTarget_ < 0) return loop.target() == MusicalEventTarget::SynthB ? 1 : 0;
    }
    if (exportTarget_ == 0 || exportTarget_ == 1) return exportTarget_;
    return GroovePuterState::melodyTargetVoice() == 1 ? 1 : 0;
}

// TO MELODY: the unmuted layers of the loop become the Working Melody of the
// synth picked on the row (default loop target), as played (no Smart Play). ENTER shows what would be taken,
// ENTER again within kExportConfirmMs takes it: one Undo step, nothing is saved
// (ALT+ENTER on the synth page saves). Main loop only; the converter and the
// 1284-byte buffer live only for the press (new, nothrow: no memory = a toast).
void PerformPage::exportLooperToMelody() {
    auto& loop = GroovePuterLooper::looper();
    const int voice = exportVoiceNow();
    const char synth = static_cast<char>('A' + voice);
    exportArmed_ = exportArmed_ && (millis() - exportArmedMs_ <= kExportConfirmMs);
    if (loop.empty()) {
        exportArmed_ = false;
        UI::showToast("LOOP: EMPTY, Z TO REC", 1000);
        return;
    }
    // As GRAB: an unsaved Working Melody in the target is never overwritten.
    if (miniAcid_.isPageLoading() || (voice >= 2 && miniAcid_.isPlaying())) {
        exportArmed_ = false;
        UI::showToast("STOP TRANSPORT TO TRANSFER", 1300);
        return;
    }
    if (voice < 2 && SynthSequencerPage::voiceHasUnsavedEdits(miniAcid_, voice)) {
        exportArmed_ = false;
        char unsaved[40];
        std::snprintf(unsaved, sizeof(unsaved), "SAVE OR DISCARD %c FIRST", synth);
        UI::showToast(unsaved, 1400);
        return;
    }
    std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> melody(
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
    if (!melody) {
        exportArmed_ = false;
        UI::showToast("TO MELODY: NO MEMORY", 1200);
        return;
    }
    const auto result = GroovePuterLooper::loopToMelody(
        loop.layer(), loop.passSteps(), loop.bars(), loop.muteMask(), *melody);
    if (result != GroovePuterLooper::MelodyExportResult::Ok) {
        exportArmed_ = false;
        const char* text = "TO MELODY FAILED";
        if (result == GroovePuterLooper::MelodyExportResult::Empty) text = "TO MELODY: ALL LAYERS MUTED";
        else if (result == GroovePuterLooper::MelodyExportResult::Overflow) text = "TO MELODY: TOO MANY NOTES";
        UI::showToast(text, 1200);
        return;
    }
    auto& manager = miniAcid_.sceneManager();
    const int slot = voice == 3 ? GroovePuterLooper::drumSlot(manager) :
                     voice == 2 ? manager.currentScene().dx.selected :
                     songPatternFromPageBankIndex(manager.currentPageIndex(),
                         miniAcid_.current303BankIndex(voice), miniAcid_.current303PatternIndex(voice));
    if (slot < 0 || (voice == 2 && slot >= 16)) {
        exportArmed_ = false;
        UI::showToast("LOOP: INVALID DESTINATION", 1200);
        return;
    }
    std::unique_ptr<DrumPatternSet> drums;
    if (voice == 3) {
        drums.reset(new (std::nothrow) DrumPatternSet());
        if (!drums || !GroovePuterLooper::makeDrumTake(*melody, *drums)) {
            exportArmed_ = false;
            UI::showToast(drums ? "DRUMS: ONE HIT PER CELL" : "DRUMS: NO MEMORY", 1500);
            return;
        }
    }
    const auto revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
    const uint8_t bars = loop.bars();
    const auto fingerprint = GroovePuterMaterial::versionForMelody(*melody);
    const bool confirm = exportArmed_ && exportScene_ == SceneManager::replaceGeneration() &&
                         exportTake_ == fingerprint && exportSlot_ == slot && exportRevision_ == revision && exportVoice_ == voice && exportBars_ == bars &&
                         exportMuteMask_ == loop.muteMask();
    char toast[40];
    if (!confirm) {
        exportArmed_ = true;
        exportArmedMs_ = millis();
        exportSlot_ = static_cast<int16_t>(slot);
        exportRevision_ = revision;
        exportVoice_ = static_cast<int8_t>(voice);
        exportBars_ = bars;
        exportMuteMask_ = loop.muteMask();
        exportScene_ = SceneManager::replaceGeneration();
        exportTake_ = fingerprint;
        if (voice >= 2)
            std::snprintf(toast, sizeof(toast), "REPLACE %s %d? ENTER", voice == 2 ? "DX MELODY" : "DRUMS", slot + 1);
        else std::snprintf(toast, sizeof(toast), "REPLACE MELODY %c WITH LOOP? ENTER", synth);
        UI::showToast(toast, kExportConfirmMs);
        return;
    }
    exportArmed_ = false;
    if (voice >= 2) {
        const auto guard = [&](auto fn) { if (audioGuard_) audioGuard_(fn); else fn(); };
        const bool done = voice == 2 ?
            GroovePuterLooper::keepDxTake(miniAcid_, slot, std::move(melody), guard) :
            GroovePuterLooper::keepDrumTake(manager, slot, *drums, guard);
        if (done) (void)loop.panicStop();
        UI::showToast(done ? (voice == 2 ? "DX MELODY SET  SAVE PROJECT" : "DRUMS SET  SAVE PROJECT")
                           : "LOOP: TRANSFER FAILED", 1600);
        return;
    }
    using Done = SynthSequencerPage::ReplaceOneUndoResult;
    const Done done = SynthSequencerPage::replaceMelodyOneUndo(miniAcid_, audioGuard_, voice, *melody);
    if (done == Done::Done) {
        (void)loop.panicStop();
        std::snprintf(toast, sizeof(toast), "MELODY %c <- LOOP  CTRL+Z ON SYNTH %c", synth, synth);
    } else if (done == Done::NoMemory) {
        std::snprintf(toast, sizeof(toast), "TO MELODY: NO MEMORY");
    } else {
        std::snprintf(toast, sizeof(toast), "TO MELODY %c FAILED", synth);
    }
    UI::showToast(toast, 1800);
}

// The live LOOPER keys (also from the tools layer and the LOOPER row).
bool PerformPage::looperKey(char key) {
    auto& loop = GroovePuterLooper::looper();
    using State = Looper::State;
    switch (key) {
        case 'z': {
            const State before = loop.state();
            const bool starts = before == State::Idle || before == State::Play ||
                                before == State::Stopped;
            if (starts && !loop.hold() && !GroovePuterCallResponse::callResponseListener().enabled()) {
                if (!loop.setTarget(keyboard_.target())) {
                    UI::showToast("DUB: SELECT THE LOOP TRACK", 1300);
                    return true;
                }
                if (before == State::Idle) {
                    exportTarget_ = -1;
                    if (loop.target() == MusicalEventTarget::Drums) loop.setBars(1);
                }
            }
            const Looper::Result result = loop.recDub();
            const char* done = "LOOP: DUB";
            switch (loop.state()) {
                case State::Armed:
                    done = loop.countIn() ? "LOOP: COUNT IN 1 BAR" :
                        loop.clockSource() == GroovePuterLooper::LoopClock::Source::Transport
                        ? "LOOP: REC AT NEXT BAR" : "LOOP: PLAY A NOTE TO REC";
                    break;
                case State::Idle: done = "LOOP: REC CANCELLED"; break;
                case State::Record: done = loop.dubArmed() ? "LOOP: THEN DUB" : "LOOP: THEN PLAY"; break;
                case State::Play: done = "LOOP: DUB END"; break;
                default: break;
            }
            showLooperToast(result, done);
            return true;
        }
        case 'c': {
            const Looper::Result result = loop.playStop();
            showLooperToast(result, loop.state() == State::Play ? "LOOP: PLAY" : "LOOP: STOP");
            return true;
        }
        case 'v': {
            const bool recording = loop.state() == State::Record;
            const Looper::Result result = loop.undo();
            showLooperToast(result, recording ? "LOOP: REC CANCELLED" : "LOOP: UNDO PASS");
            return true;
        }
        case 'b': {
            const Looper::Result result = loop.toggleHold();
            char toast[32];
            std::snprintf(toast, sizeof(toast), "LOOP: L%u HOLD %s",
                          static_cast<unsigned>(loop.activeLayer() + 1u), loop.hold() ? "ON" : "OFF");
            showLooperToast(result, loop.holdArmed() && !loop.hold() ? "LOOP: HOLD AFTER REC" : toast);
            return true;
        }
        case 'm': {
            // M: the other layer becomes active (REC/DUB, HOLD, CLEAR, MUTE go there).
            const Looper::Result result = loop.nextLayer();
            const uint8_t layer = loop.activeLayer();
            char toast[32];
            std::snprintf(toast, sizeof(toast), "LOOP: LAYER %u%s%s", static_cast<unsigned>(layer + 1u),
                          loop.layerHold(layer) ? " HOLD" : "", loop.layerMuted(layer) ? " MUTED" : "");
            showLooperToast(result, toast);
            return true;
        }
        case '\b': {
            const Looper::Result result = loop.clear();
            showLooperToast(result, loop.empty() && loop.canUndo() ? "LOOP: CLEARED (V UNDO)"
                                                                     : "LOOP: REC CANCELLED");
            return true;
        }
        default:
            return false;
    }
}

void PerformPage::onExit() {
    exportArmed_ = false;
    routeEditor.open = false;
    if (GroovePuterUi::midiLearnOpen()) {
        spaces.close();motionClear=false;
        LiveLearn::state().cancel();
        GroovePuterUi::learnVisible = false;
    }
    GroovePuterLooper::looper().onPageExit();
}

const char* PerformPage::selectedRowHint() const {
    const bool chordActive = keyboard_.chordMode() != PerformanceChordMode::Off;
    const bool arpEnabled = keyboard_.arpeggiatorEnabled();
    const bool drums = keyboard_.target() == MusicalEventTarget::Drums;
    const uint8_t row = currentRow();

    switch (selectedContext_) {
        case PerformanceToolContext::Key:
            switch (row) {
                case 0: return "</> ROOT NOTE";
                case 1: return "</> SCALE";
                case 2: return "LEFT/RIGHT  OCTAVE -2..+2";
                case 3: return "</> VELOCITY (EXT KEYS: SCALE)";
                case 4: return "</> OR \\: TARGET INSTRUMENT";
                case 5:
                    return keyboard_.target() == MusicalEventTarget::Dx
                        ? "ALT+O: LOCAL 303 + MIDI / MIDI"
                        : "</> OR ENTER: INTERNAL / MIDI / LAYER";
                default: return "";
            }

        case PerformanceToolContext::Chord:
            switch (row) {
                case 0: return "ENTER: LIST  </> STEP";
                case 1: return chordActive ? "</> INVERSION" : "N/A: SET CHORD MODE";
                case 2: return chordActive ? "</> OR ENTER: CLOSE/WIDE" : "N/A: SET CHORD MODE";
                case 3:
                    if (!chordActive) return "N/A: SET CHORD MODE";
                    if (arpEnabled) return "N/A: ARP PLAYS SINGLE NOTES";
                    return "</> OR ENTER: OFF/NEAREST";
                case 4:
                    if (keyboard_.heldCount() >= 2) return "ENTER CAPTURE HELD NOTES";
                    if (keyboard_.chordMemorySize() > 0) return "ENTER CLEAR MEMORY";
                    return "HOLD 2+ NOTES, THEN ENTER";
                case 5:
                    return drums ? "N/A: DRUMS ARE ALWAYS 7 LANES"
                                 : "</> OR ENTER: MONO/POLY RECEIVER";
                default: return "";
            }

        case PerformanceToolContext::Arp:
            if (row == 0) return "</> OR ENTER: ON/OFF (CLEARS STRUM)";
            switch (row) {
                case 1:
                    if (keyboard_.arpPitchSource() == GroovePuterPerformance::ArpPitchSource::Memory &&
                        keyboard_.chordMemorySize() == 0) return "MEMORY EMPTY: CAPTURE IN CHORD";
                    if ((keyboard_.arpPitchSource() == GroovePuterPerformance::ArpPitchSource::Harmony ||
                         keyboard_.arpPitchSource() == GroovePuterPerformance::ArpPitchSource::Role) &&
                        !keyboard_.performanceHarmonyAvailable()) return "NO HARMONY: HELD STILL WORKS";
                    return "</> ARP PITCH SOURCE";
                case 2: return arpEnabled ? "</> NOTE ORDER" : "N/A: ENABLE ARP FIRST";
                case 3: return arpEnabled ? "</> OCTAVE RANGE 1..4" : "N/A: ENABLE ARP FIRST";
                case 4: return arpEnabled ? "</> OR ENTER: HOLD AFTER RELEASE" : "N/A: ENABLE ARP FIRST";
                case 5: return "</> HARMONY  FOLLOW / HOLD / RESTART";
                default: return "";
            }

        case PerformanceToolContext::Rhythm:
            switch (row) {
                case 0: return "</> STEP CLOCK, APPLIES NEXT STEP";
                case 1: return "</> NOTE LENGTH PER STEP";
                case 2: return "</> REPEATS PER STEP (CLEARS STRUM)";
                case 3: return "</> PULSES  ENTER LENGTH";
                case 4:
                    return rotationIsAudible(keyboard_)
                        ? "</> PATTERN ROTATION"
                        : "N/A: SET PULSES BETWEEN 1 AND LEN-1";
                case 5:
                    if (arpEnabled) return "N/A: ARP PLAYS SINGLE NOTES";
                    if (!chordActive) return "N/A: SET CHORD MODE";
                    return "</> STRUM MS  ENTER DIRECTION";
                default: return "";
            }

        case PerformanceToolContext::Input: {
#ifndef GROOVEPUTER_TILT
            if (row >= kTiltRowFirst && row <= kTiltRowLast) return "TILT: NOT IN THIS BUILD";
#endif
            // One hint line (<= 38 characters at 6 px): what the setting gives;
            // only the non-standard keys (Z, C, V, B, M, ENTER twice) are named.
            const bool riff = GroovePuterCallResponse::callResponseListener().mode() == PartnerMode::Loop;
            switch (row) {
                case ir(InRow::MidiIn): return "L/R ON/OFF   ENTER MIDI LEARN";
                case ir(InRow::ListenChannel): return "L/R SIMPLE   ENTER MULTI ROUTES";
                case ir(InRow::SendTo): return "ENTER PLAY/STEP FOR MELODY";
                case ir(InRow::PlayAs):
                    if (!inputRolesApply()) return "SET SEND TO = PERFORM";
                    if (keyboard_.performanceRole() == GroovePuterPerformance::PerformanceRole::Bass &&
                        !keyboard_.performanceHarmonyAvailable())
                        return "NO HARMONY: USING KEY SCALE";
                    return "SHAPES NEW LIVE NOTES ONLY";
                case ir(InRow::LeadStyle):
                    if (!inputRolesApply()) return "SET SEND TO = PERFORM";
                    if (keyboard_.performanceRole() != GroovePuterPerformance::PerformanceRole::Lead)
                        return "N/A: SET PLAY AS TO LEAD";
                    if (keyboard_.leadMode() != GroovePuterPerformance::LeadMode::Raw &&
                        !keyboard_.performanceHarmonyAvailable())
                        return "NO HARMONY: USING KEY SCALE";
                    return "HOW LEAD NOTES FIT THE HARMONY";
                case ir(InRow::Helper): return GroovePuterState::legacyGenerationAllowed()
                    ? "MIDI REPLIES TO WHAT YOU PLAY" : UI::kGenerationOffMessage;
                case ir(InRow::ReplyBars): return "LENGTH OF CALL AND REPLY";
                case ir(InRow::ReplyChannel): return "DX ROUTE: SAME CH AS PERFORM DX";
                case ir(InRow::FreezeRiff):
                    return riff ? "ON: KEEP RIFF  OFF: NEW AT NEXT BAR" : "N/A: SET HELPER TO RIFF";
                case ir(InRow::Variation):
                    return riff ? "HOW MUCH THE RIFF CHANGES" : "N/A: SET HELPER TO RIFF";
                case ir(InRow::NewRiffIf):
                    return riff ? "NOTES YOU PLAY TO START A NEW RIFF" : "N/A: SET HELPER TO RIFF";
                case ir(InRow::TiltTargetRow): return "TILT MIDI CC: A / B / DX / ALL";
                case ir(InRow::TiltSensRow): return "TILT: DEGREES OF TILT FOR FULL SCALE";
                case ir(InRow::TiltXRow): return "X AXIS CONTROL  NONE = OFF";
                case ir(InRow::TiltYRow): return "Y AXIS CONTROL  NONE = OFF";
                case ir(InRow::TiltZRow): return "GYRO TURN CONTROL  NONE = OFF";
                case ir(InRow::TiltZeroRow): return "ENTER ZERO X, Y, Z AT THIS POSE";
                default: return "";
            }
        }

        case PerformanceToolContext::Loop:
            switch (row) {
                case lr(LoopRow::Looper):
                    return GroovePuterCallResponse::callResponseListener().enabled()
                        ? "LOOP BUSY  INPUT > HELPER > OFF"
                        : "Z REC/DUB  C PLAY/STOP  V UNDO";
                case lr(LoopRow::RecordSource): return "KEYS: INPUT NOTES  SOUND: PLAYED NOTES";
                case lr(LoopRow::LoopBars): return GroovePuterLooper::looper().empty()
                    ? "LOOP LENGTH IN BARS" : "LONGER REPEATS THE NOTES  V UNDO";
                case lr(LoopRow::CountIn): return "ONE BAR BEFORE RECORDING";
                case lr(LoopRow::Click): return "MONITOR ONLY  NEVER RECORDED";
                case lr(LoopRow::LoopChannel): return "TARGET OR MIDI CH 1-16";
                case lr(LoopRow::NoteLength): return "SHORTER LOOP NOTES ON PLAYBACK";
                case lr(LoopRow::Quantize): return "0% AS PLAYED  100% SNAP TO 1/16";
                case lr(LoopRow::HoldLayer): return "B: HOLD LAYER, NO REC/UNDO/CLEAR";
                case lr(LoopRow::Layer): return "M: LAYER FOR REC/DUB, HOLD, CLEAR";
                case lr(LoopRow::MuteLayer): return "SILENCE THIS LAYER AT ONCE";
                case lr(LoopRow::ToMelody): return exportVoiceNow() == 3
                    ? "REPLACE DRUM PATTERN: ENTER TWICE" : "LOOP TO MELODY: ENTER TWICE";
                default: return "";
            }

        case PerformanceToolContext::Macro:
            if (row < 4) return "ARROWS +/-5%  ENTER RESET VALUE";
            if (row == 4) return "MACROS SEND CC  OFF / A / B / ALL";
            if (row == 5) return "ENTER: RESET ALL FOUR MACROS";
            return "";

        case PerformanceToolContext::Count:
            break;
    }
    return "";
}

bool PerformPage::handleToolKey(const UIEvent& event) {
    switch (UIInput::navCode(event)) {
        case GROOVEPUTER_UP:
            moveRow(-1);
            return true;
        case GROOVEPUTER_DOWN:
            moveRow(1);
            return true;
        case GROOVEPUTER_LEFT:
            adjustSelectedValue(-1);
            return true;
        case GROOVEPUTER_RIGHT:
            adjustSelectedValue(1);
            return true;
        default:
            break;
    }

    switch (event.key) {
        case '\r':
        case '\n':
            toggleSelectedValue();
            return true;
        // The Cardputer arrow keycaps are the ; , . / keys. The firmware sends
        // the arrow scancode and the printed character as two events, so the
        // characters must be swallowed here or every arrow press would also
        // change the scale through the live PERFORM bindings.
        case ';': case ':':
        case ',': case '<':
        case '.': case '>':
        case '/': case '?':
            return true;
        case '9': {
            // Compatibility shortcut. Voice-mode transition semantics, including
            // cleanup, remain entirely owned by PerformanceKeyboard.
            keyboard_.toggleVoiceMode();
            char toast[48];
            std::snprintf(toast, sizeof(toast), "VOICE: %s / RECEIVER",
                          keyboard_.voiceModeName());
            UI::showToast(toast, 900);
            return true;
        }
        default:
            return false;
    }
}

void PerformPage::drawToolTabs(IGfx& gfx, int y) {
    // The centre always names the current tab. Its neighbours are the actual
    // Backspace and Tab destinations, including at the two ends of the cycle.
    const auto p = UI::arrangementStyle();
    constexpr int count = static_cast<int>(PerformanceToolContext::Count);
    const int current = static_cast<int>(selectedContext_);
    const int right = Layout::CONTENT.w - Layout::CONTENT_PAD_X;
    gfx.drawLine(Layout::COL_1, y + 10, right - 1, y + 10, p.rule);
    for (int offset = -1; offset <= 1; ++offset) {
        const char* name = kToolContextNames[(current + offset + count) % count];
        const int w = gfx.textWidth(name);
        const int x = 99 + offset * 65 - w / 2;
        gfx.setTextColor(offset == 0 ? p.ink : p.secondary);
        gfx.drawText(x, y, name);
        if (offset == 0) gfx.drawLine(x - 4, y + 10, x + w + 3, y + 10, p.ink);
    }
    char index[8];
    std::snprintf(index, sizeof(index), "%d/%d", current + 1, count);
    gfx.setTextColor(p.secondary);
    gfx.drawText(right - gfx.textWidth(index), y, index);
}

void PerformPage::drawToolsLayer(IGfx& gfx) {
    // The display repaints the whole frame every update, so this surface is
    // always drawn in full. Partial repaint would leave labels blank after the
    // first frame.
    LayoutManager::clearContent(gfx);

    const auto p = UI::arrangementStyle();
    constexpr int labelX = Layout::COL_1 + 1;
    constexpr int valueX = 98;
    constexpr int rowH = 11;
    constexpr int firstY = Layout::CONTENT.y + 17;
    constexpr int right = Layout::CONTENT.w - Layout::CONTENT_PAD_X;
    constexpr int valueW = right - valueX - 3;
    const uint8_t selected = currentRow();
    constexpr uint8_t kVisibleRows = 6;
    // INPUT draws a group heading line above MIDI IN and HELPER; LOOP has nine
    // rows and no headings. The window scrolls by screen lines so the selected
    // row is always visible.
    const bool inputContext = selectedContext_ == PerformanceToolContext::Input;
    const bool loopContext = selectedContext_ == PerformanceToolContext::Loop;
    const bool macroContext = selectedContext_ == PerformanceToolContext::Macro;
    auto lineOf = [&](uint8_t row) -> uint8_t {
        if (inputContext) return inputLine(row);
        return macroContext ? static_cast<uint8_t>(row + 1u) : row;
    };
    const uint8_t totalLines = inputContext ? kInputLineCount
        : (loopContext ? kLoopLineCount : (macroContext ? 7u : kVisibleRows));
    const uint8_t selectedLine = lineOf(selected);
    const uint8_t firstVisibleRow = selectedLine >= kVisibleRows
        ? static_cast<uint8_t>(selectedLine - kVisibleRows + 1u) : 0u;
    const bool drums = keyboard_.target() == MusicalEventTarget::Drums;
    const bool chordActive = keyboard_.chordMode() != PerformanceChordMode::Off;
    const bool arpEnabled = keyboard_.arpeggiatorEnabled();
    char value[48];

    drawToolTabs(gfx, Layout::CONTENT.y + 3);

    // A group heading ("--- HELPER ---"): drawn, never selected.
    auto drawHeading = [&](uint8_t line, const char* heading) {
        if (line < firstVisibleRow || line >= firstVisibleRow + kVisibleRows) return;
        gfx.setTextColor(p.ink);
        gfx.drawText(labelX, firstY + (line - firstVisibleRow) * rowH, heading);
    };

    if (macroContext) drawHeading(0, "TEMP / PATTERN, PHRASE, SONG");

    auto drawRow = [&](uint8_t row, const char* label, const char* rowValue,
                       bool available) {
        const uint8_t line = lineOf(row);
        if (line < firstVisibleRow || line >= firstVisibleRow + kVisibleRows) return;
        const int y = firstY + (line - firstVisibleRow) * rowH;
        const bool isSelected = row == selected;
        gfx.setTextColor(isSelected ? p.text : p.secondary);
        gfx.drawText(labelX, y, label);
        if (isSelected) {
            const int width = std::min(valueW, gfx.textWidth(rowValue)) + 5;
            if (available) gfx.fillRect(valueX - 3, y - 2, width, rowH, p.cursor);
            else gfx.drawRect(valueX - 3, y - 2, width, rowH, p.cursor);
        }
        gfx.setTextColor(!available ? p.secondary : (isSelected ? p.background : p.text));
        Widgets::drawClippedText(gfx, valueX, y, valueW, rowValue);
    };

    switch (selectedContext_) {
        case PerformanceToolContext::Key:
            drawRow(0, "ROOT", keyboard_.rootName(), true);
            drawRow(1, "SCALE", keyboard_.scaleName(), true);
            std::snprintf(value, sizeof(value), "%+d",
                          static_cast<int>(keyboard_.octaveShift()));
            drawRow(2, "OCTAVE", value, true);
            std::snprintf(value, sizeof(value), "%u",
                          static_cast<unsigned>(keyboard_.velocity()));
            drawRow(3, "VELOCITY", value, true);
            drawRow(4, "TARGET", keyboard_.targetName(), true);
            if (keyboard_.target() == MusicalEventTarget::Dx) {
                drawRow(5, "OUT", miniAcid_.dxLocalEnabled() ? "303 + MIDI" : "MIDI", true);
            } else {
                GroovePuterOutput::Track track = GroovePuterOutput::Track::SynthA;
                if (GroovePuterOutput::trackForTarget(keyboard_.target(), track)) {
                    drawRow(5, "OUT",
                            GroovePuterOutput::hasExplicitMode(track) ? GroovePuterOutput::modeName(GroovePuterOutput::mode(track)) : "MIDI",
                            true);
                } else {
                    drawRow(5, "OUT", "MIDI", false);
                }
            }
            break;

        case PerformanceToolContext::Chord: {
            drawRow(0, "MODE", keyboard_.chordModeName(), true);
            if (chordActive) {
                std::snprintf(value, sizeof(value), "%u",
                              static_cast<unsigned>(keyboard_.chordInversion()));
                drawRow(1, "INVERSION", value, true);
                drawRow(2, "SPREAD", keyboard_.chordSpreadName(), true);
            } else {
                drawRow(1, "INVERSION", "N/A", false);
                drawRow(2, "SPREAD", "N/A", false);
            }
            if (chordActive && !arpEnabled) {
                drawRow(3, "LEADING",
                        keyboard_.voiceLeading() == PerformanceVoiceLeading::Nearest
                            ? "NEAREST" : "OFF", true);
            } else {
                drawRow(3, "LEADING", "N/A", false);
            }
            if (keyboard_.chordMemorySize() == 0) {
                drawRow(4, "MEMORY", "EMPTY", true);
            } else {
                std::snprintf(value, sizeof(value), "%u NOTES",
                              static_cast<unsigned>(keyboard_.chordMemorySize()));
                drawRow(4, "MEMORY", value, true);
            }
            drawRow(5, "VOICE", drums ? "N/A" : keyboard_.voiceModeName(), !drums);
            break;
        }

        case PerformanceToolContext::Arp: {
            const bool latched = arpEnabled && keyboard_.latchEnabled();
            drawRow(0, "ARP", !arpEnabled ? "OFF" : (latched ? "LATCHED" : "ON"), true);
            const auto pitchSource = keyboard_.arpPitchSource();
            const bool memoryReady = keyboard_.chordMemorySize() > 0;
            const bool harmonySource = pitchSource == GroovePuterPerformance::ArpPitchSource::Harmony ||
                                       pitchSource == GroovePuterPerformance::ArpPitchSource::Role;
            const bool harmonyReady = keyboard_.performanceHarmonyAvailable();
            const char* sourceValue = arpSourceName(pitchSource);
            if (pitchSource == GroovePuterPerformance::ArpPitchSource::Memory && !memoryReady)
                sourceValue = "EMPTY";
            else if (harmonySource && !harmonyReady)
                sourceValue = "NO HARM";
            drawRow(1, "SOURCE", sourceValue,
                    pitchSource == GroovePuterPerformance::ArpPitchSource::Held ||
                    (pitchSource == GroovePuterPerformance::ArpPitchSource::Memory && memoryReady) ||
                    (harmonySource && harmonyReady));
            drawRow(2, "ORDER", arpEnabled ? arpOrderLabel(keyboard_.arpDirection()) : "N/A", arpEnabled);
            std::snprintf(value, sizeof(value), "%u",
                          static_cast<unsigned>(keyboard_.arpOctaves()));
            drawRow(3, "OCTAVES", arpEnabled ? value : "N/A", arpEnabled);
            drawRow(4, "LATCH", !arpEnabled ? "N/A" : (latched ? "ON" : "OFF"), arpEnabled);
            drawRow(5, "HARMONY", harmonyPolicyName(keyboard_.harmonyChangePolicy()), true);
            break;
        }

        case PerformanceToolContext::Rhythm:
            // RATE and GATE drive the shared step clock used by ARP, RATCHET and
            // EUCLID alike, so they live here and stay editable with ARP off.
            if (keyboard_.activeRate() != keyboard_.arpRate()) {
                std::snprintf(value, sizeof(value), "%s NEXT",
                              keyboard_.arpRateName());
                drawRow(0, "RATE", value, true);
            } else {
                drawRow(0, "RATE", keyboard_.arpRateName(), true);
            }
            std::snprintf(value, sizeof(value), "%u%%",
                          static_cast<unsigned>(keyboard_.gatePercent()));
            drawRow(1, "GATE", value, true);
            if (keyboard_.ratchetCount() <= 1) {
                drawRow(2, "RATCHET", "OFF", true);
            } else {
                std::snprintf(value, sizeof(value), "x%u",
                              static_cast<unsigned>(keyboard_.ratchetCount()));
                drawRow(2, "RATCHET", value, true);
            }
            if (keyboard_.euclideanPulses() == 0) {
                std::snprintf(value, sizeof(value), "OFF  LEN %u",
                              static_cast<unsigned>(keyboard_.euclideanLength()));
            } else {
                std::snprintf(value, sizeof(value), "%u/%u",
                              static_cast<unsigned>(keyboard_.euclideanPulses()),
                              static_cast<unsigned>(keyboard_.euclideanLength()));
            }
            drawRow(3, "EUCLID", value, true);
            if (keyboard_.euclideanPulses() > 0 && lineOf(3) >= firstVisibleRow) {
                // 16-step strip right of the digits: a filled square is a hit, a
                // small dot a rest, the running step is boxed (the current pulse of
                // the shared step clock modulo the length).
                const uint8_t length = std::min<uint8_t>(keyboard_.euclideanLength(),
                                                         PerformanceKeyboard::kEuclideanSteps);
                const uint8_t cursor = length ? static_cast<uint8_t>(keyboard_.musicalPulseOrdinal() % length) : 0;
                const int stripX = right - PerformanceKeyboard::kEuclideanSteps * 5;
                const int stripY = firstY + (lineOf(3) - firstVisibleRow) * rowH + 1;
                for (uint8_t step = 0; step < length; ++step) {
                    const int cellX = stripX + step * 5;
                    const bool hit = PerformKeyHeader::euclidStepHit(
                        step, keyboard_.euclideanPulses(), keyboard_.euclideanLength(),
                        keyboard_.euclideanRotation());
                    if (hit) gfx.fillRect(cellX, stripY, 4, 5, p.ink);
                    else gfx.fillRect(cellX + 1, stripY + 2, 2, 1, p.secondary);
                    if (step == cursor) gfx.drawRect(cellX - 1, stripY - 2, 6, 9, p.divider);
                }
            }
            if (rotationIsAudible(keyboard_)) {
                std::snprintf(value, sizeof(value), "%u",
                              static_cast<unsigned>(keyboard_.euclideanRotation()));
                drawRow(4, "ROTATE", value, true);
            } else {
                drawRow(4, "ROTATE", "N/A", false);
            }
            if (!strumIsAudible(keyboard_)) {
                drawRow(5, "STRUM", "N/A", false);
            } else if (keyboard_.strumMs() == 0) {
                drawRow(5, "STRUM", "OFF", true);
            } else {
                std::snprintf(value, sizeof(value), "%s %ums",
                              strumDirectionLabel(keyboard_.strumDirection()),
                              static_cast<unsigned>(keyboard_.strumMs()));
                drawRow(5, "STRUM", value, true);
            }
            break;

        case PerformanceToolContext::Input: {
            namespace InputUi = GroovePuterUi::MidiInputUi;
            const auto input = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
            drawHeading(0, "--- MIDI IN ---");
            drawRow(ir(InRow::MidiIn), "MIDI IN", InputUi::enabledName(input.enabled), true);
            InputUi::formatChannel(input, value, sizeof(value));
            drawRow(ir(InRow::ListenChannel), "LISTEN CH", value, true);
            std::snprintf(value, sizeof(value), "%s %s", input.multi ? "MULTI" : InputUi::targetName(input.target),
                          input.stepEntry ? "STEP" : "PLAY");
            drawRow(ir(InRow::SendTo), "SEND TO", value, true);
            const bool rolesApply = inputRolesApply();
            drawRow(ir(InRow::PlayAs), "PLAY AS",
                    rolesApply ? roleName(keyboard_.performanceRole()) : "N/A", rolesApply);
            const bool lead = rolesApply &&
                keyboard_.performanceRole() == GroovePuterPerformance::PerformanceRole::Lead;
            drawRow(ir(InRow::LeadStyle), "LEAD STYLE", lead ? leadModeName(keyboard_.leadMode()) : "N/A", lead);

            // PARTNER: HELPER is the listener mode (RIFF = Mode::Loop).
            const auto& partner = GroovePuterCallResponse::callResponseListener();
            drawHeading(inputLine(kPartnerRowFirst) - 1u, "--- HELPER ---");
            drawRow(ir(InRow::Helper), "HELPER", helperModeName(partner),
                    GroovePuterState::legacyGenerationAllowed());
            const bool partnerOn = partner.enabled();
            std::snprintf(value, sizeof(value), "%u BAR%s",
                          static_cast<unsigned>(partner.answerBars()),
                          partner.answerBars() == 1 ? "" : "S");
            drawRow(ir(InRow::ReplyBars), "REPLY BARS", value, partnerOn);
            // Phase 10: no GENRE row (AUTO = project genre) and no LENGTH row
            // (100 %); the listener setters stay for tests and a later return.
            if (partner.answerChannel() == 0) {
                std::snprintf(value, sizeof(value), "DX ROUTE");
            } else {
                std::snprintf(value, sizeof(value), "CH%u",
                              static_cast<unsigned>(partner.answerChannel()));
            }
            drawRow(ir(InRow::ReplyChannel), "REPLY CH", value, partnerOn);
            const bool riff = partner.mode() == PartnerMode::Loop;
            drawRow(ir(InRow::FreezeRiff), "FREEZE RIFF",
                    !riff ? "N/A" : (!partner.hasLoopPhrase() ? "WAIT" : (partner.loopHold() ? "ON" : "OFF")),
                    riff && partner.hasLoopPhrase());
            drawRow(ir(InRow::Variation), "VARIATION", riff ? riffVariationName(partner.loopEvolve()) : "N/A", riff);
            drawRow(ir(InRow::NewRiffIf), "NEW RIFF IF", riff ? newRiffIfName(partner.loopReplace()) : "N/A", riff);

            // TILT: the offsets the apostrophe switches on. Each axis picks its controller.
            drawHeading(inputLine(kTiltRowFirst) - 1u, "--- TILT ---");
#ifdef GROOVEPUTER_TILT
            drawRow(ir(InRow::TiltTargetRow), "TILT TARGET",
                    GroovePuterTilt::targetName(GroovePuterTilt::gController.target()), true);
            std::snprintf(value, sizeof(value), "%s", tiltSensName(GroovePuterTilt::gSensIndex));
            drawRow(ir(InRow::TiltSensRow), "TILT SENS", value, true);
            // Each axis row shows its controller and the live angle from the zero.
            formatTiltAxis(value, sizeof(value), GroovePuterTilt::gAxisChoice[0],
                           GroovePuterTilt::gController.angleDeg(0));
            drawRow(ir(InRow::TiltXRow), "TILT X", value, true);
            formatTiltAxis(value, sizeof(value), GroovePuterTilt::gAxisChoice[1],
                           GroovePuterTilt::gController.angleDeg(1));
            drawRow(ir(InRow::TiltYRow), "TILT Y", value, true);
            formatTiltAxis(value, sizeof(value), GroovePuterTilt::gAxisChoice[2],
                           GroovePuterTilt::gController.angleDeg(2));
            drawRow(ir(InRow::TiltZRow), "TILT Z", value, true);
            drawRow(ir(InRow::TiltZeroRow), "TILT ZERO", "SET HERE", true);
#else
            drawRow(ir(InRow::TiltTargetRow), "TILT TARGET", "N/A", false);
            drawRow(ir(InRow::TiltSensRow), "TILT SENS", "N/A", false);
            drawRow(ir(InRow::TiltXRow), "TILT X", "N/A", false);
            drawRow(ir(InRow::TiltYRow), "TILT Y", "N/A", false);
            drawRow(ir(InRow::TiltZRow), "TILT Z", "N/A", false);
            drawRow(ir(InRow::TiltZeroRow), "TILT ZERO", "N/A", false);
#endif

            break;
        }

        case PerformanceToolContext::Loop: {
            const auto& partner = GroovePuterCallResponse::callResponseListener();
            const bool partnerOn = partner.enabled();
            const auto& loop = GroovePuterLooper::looper();
            formatLooperState(value, sizeof(value));
            drawRow(lr(LoopRow::Looper), "LOOPER", partnerOn ? "HELPER ON" : value, !partnerOn);
            drawRow(lr(LoopRow::RecordSource), "REC", loop.recordSound() ? "SOUND" : "KEYS", true);
            drawRow(lr(LoopRow::CountIn), "COUNT IN", loop.countIn() ? "1 BAR" : "OFF",
                    loop.state() != Looper::State::Armed);
            drawRow(lr(LoopRow::Click), "CLICK", loop.click() ? "ON" : "OFF", true);
            std::snprintf(value, sizeof(value), "%u BAR%s",
                          static_cast<unsigned>(loop.bars()), loop.bars() == 1 ? "" : "S");
            drawRow(lr(LoopRow::LoopBars), "LOOP BARS", value,
                    loop.holdMask() == 0 && loop.state() != Looper::State::Record);
            if (loop.channel() == 0) {
                std::snprintf(value, sizeof(value), "TARGET");
            } else {
                std::snprintf(value, sizeof(value), "CH%u", static_cast<unsigned>(loop.channel()));
            }
            drawRow(lr(LoopRow::LoopChannel), "LOOP CH", value, true);
            std::snprintf(value, sizeof(value), "%u%%", static_cast<unsigned>(loop.lengthPercent()));
            drawRow(lr(LoopRow::NoteLength), "NOTE LENGTH", value, true);
            std::snprintf(value, sizeof(value), "%u%%", static_cast<unsigned>(loop.quantizePercent()));
            drawRow(lr(LoopRow::Quantize), "QUANTIZE", value, true);
            const bool layerEmpty = loop.layerNoteCount(loop.activeLayer()) == 0;
            drawRow(lr(LoopRow::HoldLayer), "HOLD LAYER",
                    layerEmpty && !loop.hold() ? "N/A" : (loop.hold() ? "ON" : "OFF"), !layerEmpty);
            std::snprintf(value, sizeof(value), "%u  (%u NOTES)", static_cast<unsigned>(loop.activeLayer() + 1u),
                          static_cast<unsigned>(loop.layerNoteCount(loop.activeLayer())));
            drawRow(lr(LoopRow::Layer), "LAYER", value, loop.state() != Looper::State::Record);
            drawRow(lr(LoopRow::MuteLayer), "MUTE LAYER", loop.layerMuted(loop.activeLayer()) ? "ON" : "OFF", true);
            const int destination = exportVoiceNow();
            if (destination == 2) std::snprintf(value, sizeof(value), "DX %u",
                static_cast<unsigned>(miniAcid_.sceneManager().currentScene().dx.selected) + 1);
            else if (destination == 3) std::snprintf(value, sizeof(value), "PATT %d",
                GroovePuterLooper::drumSlot(miniAcid_.sceneManager()) + 1);
            else std::snprintf(value, sizeof(value), "SYN %c", static_cast<char>('A' + destination));
            drawRow(lr(LoopRow::ToMelody), destination == 3 ? "TO DRUMS" : "TO MELODY",
                    loop.empty() ? "N/A" : value, !loop.empty());
            break;
        }

        case PerformanceToolContext::Macro: {
            const auto state = miniAcid_.performanceMacroState();
            static constexpr const char* labels[] = {
                "ENERGY", "SPACE", "MUTATION", "TENSION"};
            for (uint8_t row = 0; row < 4; ++row) {
                std::snprintf(value, sizeof(value), "%+d%%",
                    macroValue(state, kMacroControls[row]));
                drawRow(row, labels[row], value, true);
            }
            drawRow(4, "CC LINK", GroovePuterPerformance::MacroCc::linkName(
                        static_cast<GroovePuterPerformance::MacroCc::Link>(
                            GroovePuterPerformance::MacroCc::gLinkMode)), true);
            drawRow(5, "RESET ALL", "ENTER", true);
            break;
        }

        case PerformanceToolContext::Count:
            break;
    }

    // Keep the scroll thumb outside even the longest live TILT values.
    if (totalLines > kVisibleRows) {
        const int trackY = firstY - 2;
        const int trackH = kVisibleRows * rowH;
        const int barX = right + 1;
        const int thumbH = std::max(4, trackH * kVisibleRows / totalLines);
        const int span = totalLines - kVisibleRows;
        const int thumbY = trackY + (trackH - thumbH) * firstVisibleRow / span;
        gfx.fillRect(barX, trackY, 1, trackH, p.rule);
        gfx.fillRect(barX, thumbY, 2, thumbH, p.ink);
    }

    gfx.drawLine(Layout::COL_1, firstY + kVisibleRows * rowH - 1, right - 1,
                 firstY + kVisibleRows * rowH - 1, p.rule);
    gfx.setTextColor(p.secondary);
    Widgets::drawClippedText(gfx, Layout::COL_1, LayoutManager::lineY(7) - 2,
                             Layout::CONTENT.w - 2 * Layout::CONTENT_PAD_X,
                             selectedRowHint());
    chordModePopup_.draw(gfx, kChordPopupLabels);
}

bool PerformPage::handleEvent(UIEvent& event) {
    if (routeEditor.open) return routeEditor.handle(event);
    if (GroovePuterUi::midiLearnOpen()) {
        if(spaces.open)return spaces.handle(miniAcid_,event);
        if(event.event_type==GROOVEPUTER_KEY_DOWN && !event.ctrl && !event.alt &&
           event.key=='f' && !LiveLearn::state().waiting()){
            spaces.open=true;motionClear=false;return true;
        }
        return handleLearn(event);
    }
    // Ctrl+Z: the LOOPER's undo when it has one, otherwise passed on (the
    // global "UNDO: EMPTY / NOT HERE" toast stays as before).
    if (GroovePuterUndoUx::isUndoEvent(event)) {
        if (!GroovePuterLooper::looper().canUndo()) return false;
        return looperKey('v');
    }
    if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;
    if (chordModePopup_.isOpen()) {
        const UI::SelectionPopupResult result = chordModePopup_.handleEvent(event);
        if (result == UI::SelectionPopupResult::Confirmed) applyChordModePopup();
        return true;
    }
    // The Cardputer keycaps label the arrows as Fn alternates, so arrows are
    // accepted with Fn (meta) held while the tools layer is open. Every other
    // modifier combination passes through to the global shortcuts.
    const bool toolsArrow = toolsLayerVisible_ && !event.ctrl && !event.alt &&
                            UIInput::navCode(event) != 0;
    const bool isAltO = event.alt && !event.ctrl && !event.meta &&
                        (event.key == 'o' || event.key == 'O' ||
                         event.scancode == GROOVEPUTER_O);
    if (isAltO) {
        cycleOutput(1);
        return true;
    }
    if ((event.ctrl || event.alt || event.meta) && !toolsArrow) return false;

    const bool tabPressed =
        event.key == '\t' || event.scancode == GROOVEPUTER_TAB;
    if (tabPressed) {
        if (!toolsLayerVisible_) {
            // Reopen where the musician left off; the tab bar itself explains
            // the contexts, so no toast is needed over the fresh surface.
            toolsLayerVisible_ = true;
        } else {
            // The Cardputer has no Shift key: Tab cycles forward, Backspace
            // steps back. Shift+Tab stays as a desktop-emulator alias only.
            moveContext(1);
        }
        return true;
    }

    if (toolsLayerVisible_ && event.key == '\b') {
        moveContext(-1);
        return true;
    }

    if (toolsLayerVisible_ &&
        (event.key == 0x1B || event.key == '`' ||
         event.scancode == GROOVEPUTER_ESCAPE)) {
        toolsLayerVisible_ = false;
        return true;
    }

    if (toolsLayerVisible_ && handleToolKey(event)) return true;

    // The Cardputer arrow keycaps are ; , . / and, since #465, deliver ONLY the arrow scancode (the
    // printed character is suppressed centrally). The live scale bindings below were written for the
    // characters, so without this the LEFT/RIGHT arrows stopped changing the scale on the live page.
    if (!event.ctrl && !event.alt && !event.meta) {
        switch (UIInput::navCode(event)) {
            case GROOVEPUTER_LEFT:
                cycleScaleWithToast(keyboard_, -1);
                return true;
            case GROOVEPUTER_RIGHT:
                cycleScaleWithToast(keyboard_, 1);
                return true;
            default:
                break;
        }
    }

    switch (event.key) {
#ifdef GROOVEPUTER_TILT
        case '\'':
            // Experimental tilt control: loop() owns the sensor and the mode; the page
            // only asks. The live surface only (the tools layer keeps its own keys).
            if (toolsLayerVisible_) return false;
            GroovePuterTilt::gToggleRequested = true;
            return true;
#endif
        case 'n':
        case 'N':
            keyboard_.toggleNoteMode();
            UI::showToast(keyboard_.noteModeEnabled()
                              ? "NOTE MODE: ON"
                              : "NOTE MODE: OFF",
                          900);
            return true;
        case '\\': {
            keyboard_.cycleTarget(1);
            char toast[48], output[16];
            describeKeyboardOutput(output, sizeof(output), keyboard_, miniAcid_.dxLocalEnabled());
            std::snprintf(toast, sizeof(toast), "TARGET: %s [%s]", keyboard_.targetName(), output);
            UI::showToast(toast, 1000);
            return true;
        }
        case ',':
        case '<':
            cycleScaleWithToast(keyboard_, -1);
            return true;
        case '.':
        case '>':
            cycleScaleWithToast(keyboard_, 1);
            return true;
        case '-':
            keyboard_.shiftOctave(-1);
            return true;
        case '=':
        case '+':
            keyboard_.shiftOctave(1);
            return true;
        case 'x':
        case 'X': {
            GroovePuterCallResponse::callResponseListener().silence();
            (void)GroovePuterLooper::looper().panicStop();  // the layer is kept
            keyboard_.panic();
            char toast[40];
            std::snprintf(toast, sizeof(toast), "PANIC: PARTNER SILENT, LOOP STOPPED");
            UI::showToast(toast, 1000);
            return true;
        }
        // LOOPER (live surface and tools layer): Z REC/DUB, C PLAY/STOP,
        // V UNDO, B HOLD. Del = CLEAR on the live surface only (in the tools
        // layer Backspace is "previous context").
        case 'z': case 'Z': return looperKey('z');
        case 'c': case 'C': return looperKey('c');
        case 'v': case 'V': return looperKey('v');
        case 'b': case 'B': return looperKey('b');
        case 'm': case 'M': return looperKey('m');
        case '\b':
        case 0x7F:
            if (toolsLayerVisible_) return false;
            return looperKey('\b');
        default:
            return false;
    }
}

void PerformPage::drawHeader(IGfx& gfx) {
    UI::drawStandardHeader(gfx, miniAcid_, "PERFORM");
}

void PerformPage::drawContent(IGfx& gfx) {
    keyboard_.setTempoBpm(miniAcid_.bpm());

    if (toolsLayerVisible_) {
        UI::publishPanel(UI::Panel::Tools);
        if (routeEditor.open) routeEditor.draw(gfx);
        else if(spaces.open) spaces.draw(gfx,miniAcid_);
        else if (GroovePuterUi::midiLearnOpen()) drawLearn(gfx, miniAcid_);
        else drawToolsLayer(gfx);
        return;
    }

    UI::publishPanel(UI::Panel::Perform);
    LayoutManager::clearContent(gfx);

    const int active = keyboard_.activeNote();
    const int activeVelocity = keyboard_.activeVelocity();
    const bool drums = keyboard_.target() == MusicalEventTarget::Drums;
    const bool noteMode = keyboard_.noteModeEnabled();
    const bool directPoly = keyboard_.directPolyphonyEnabled();
    const bool stepTools = keyboard_.arpeggiatorEnabled() ||
                           keyboard_.ratchetCount() > 1 ||
                           keyboard_.euclideanPulses() > 0;
    char line[72];

    const auto p = UI::arrangementStyle();
    constexpr int right = Layout::CONTENT.w - Layout::CONTENT_PAD_X;
    constexpr int top = Layout::CONTENT.y + 3;
    // The keyboard and loop can feed different destinations. This first row
    // describes the keyboard only, including the external receiver mode.
    const auto mode = describeKeyboardOutput(line, sizeof(line), keyboard_, miniAcid_.dxLocalEnabled());
    gfx.setTextColor(p.ink);
    gfx.drawText(Layout::COL_1, top, keyboard_.targetName());
    gfx.setTextColor(p.text);
    gfx.drawText(61, top, line);
    if (!drums) {
        gfx.setTextColor(p.secondary);
        gfx.drawText(141, top, keyboard_.voiceModeName());
    }
    const char* noteStatus = noteMode ? "NOTE ON" : "NOTE OFF";
    gfx.setTextColor(noteMode ? p.ink : p.warning);
    gfx.drawText(right - gfx.textWidth(noteStatus), top, noteStatus);
    gfx.drawLine(Layout::COL_1, top + 10, right - 1, top + 10, p.rule);

    if (drums) {
        std::snprintf(line, sizeof(line), "7 LANES  HELD %u",
                      static_cast<unsigned>(keyboard_.heldCount()));
    } else {
        PerformKeyHeader::KeyHeaderInput keyLine;
        keyLine.root = keyboard_.rootName();
        keyLine.scale = keyboard_.scaleName();
        keyLine.octaveShift = static_cast<int>(keyboard_.octaveShift());
        keyLine.chord = keyboard_.chordModeName();
        keyLine.arp = keyboard_.arpeggiatorEnabled() ? keyboard_.arpDirectionName() : nullptr;
        keyLine.ratchet = keyboard_.ratchetCount();
        keyLine.euclidPulses = keyboard_.euclideanPulses();
        keyLine.euclidLength = keyboard_.euclideanLength();
        keyLine.strumMs = keyboard_.strumMs();
        PerformKeyHeader::formatKeyHeader(line, sizeof(line), keyLine,
                                          static_cast<std::size_t>((Layout::CONTENT.w - 8) / 6));
    }
    gfx.setTextColor(p.text);
    Widgets::drawClippedText(gfx, Layout::COL_1, top + 13, right - Layout::COL_1, line);
    // Longer chord/arp readouts own this space before the velocity setting.
    if (gfx.textWidth(line) + 50 <= right - Layout::COL_1) {
        std::snprintf(line, sizeof(line), "VEL %u", static_cast<unsigned>(keyboard_.velocity()));
        gfx.setTextColor(p.secondary);
        gfx.drawText(right - gfx.textWidth(line), top + 13, line);
    }

    if (GroovePuterLooper::looper().takeTooManyNotice())
        UI::showToast("LOOP: TOO MANY NOTES", 1000);
    else if (GroovePuterLooper::looper().takeFullNotice())
        UI::showToast("LOOP: FULL, NOTES DROPPED", 1000);
    drawLooperStrip(gfx, top + 23);

    constexpr int visualY = top + 36;
    constexpr int visualH = 43;
    constexpr int visualW = right - Layout::COL_1;
    if (drums) {
        MusicVisuals::drawDrumPads(gfx, Layout::COL_1, visualY,
                                   visualW, visualH, keyboard_);
    } else {
        MusicVisuals::drawPiano(gfx, Layout::COL_1, visualY,
                                visualW, visualH, keyboard_);
    }

    const GroovePuterMidi::ISmfPlayerService* player =
        GroovePuterMidi::smfPlayerService();
    const GroovePuterMidi::SmfPlayerSnapshot playerState =
        player ? player->snapshot() : GroovePuterMidi::SmfPlayerSnapshot{};
    const bool usbBlocked = std::strncmp(playerState.message,
                                         "USB MIDI BLOCKED", 16) == 0;
    const bool outputReopened = std::strcmp(playerState.message,
                                            GroovePuterMidi::kSmfOutputReopened) == 0;

    const int statusY = LayoutManager::lineY(7) - 2;
    if (usbBlocked || outputReopened) {
        gfx.setTextColor(p.warning);
        gfx.drawText(Layout::COL_1, statusY, playerState.message);
        return;
    }

    const auto activity = GroovePuterMidi::inputActivity();
    if (activity.mask) {
        gfx.setTextColor(p.ink);
        PerformKeyHeader::formatInputActivity(line, sizeof(line), activity.channel,
            activity.note, InputRouteEditor::name(activity.mask), activity.count);
        gfx.drawText(Layout::COL_1, statusY, line);
        return;
    }
    if (keyboard_.latchEnabled() && !keyboard_.heldCount() && keyboard_.latchedCount()) {
        gfx.setTextColor(p.ink);
        std::snprintf(line, sizeof(line), "LATCH %u  HELD 0", unsigned(keyboard_.latchedCount()));
        gfx.drawText(Layout::COL_1, statusY, line);
        return;
    }
    const auto& loop = GroovePuterLooper::looper();
    if (loop.channel() == 0) std::snprintf(line, sizeof(line), "LOOP > DX MIDI");
    else std::snprintf(line, sizeof(line), "LOOP > MIDI CH%u", static_cast<unsigned>(loop.channel()));
    const int routeX = right - gfx.textWidth(line);
    gfx.setTextColor(p.secondary);
    gfx.drawText(routeX, statusY, line);

    const auto input = GroovePuterPlatform::cardputerMidiInputRoutingConfig();
    if (!noteMode) {
        gfx.setTextColor(p.warning);
        std::snprintf(line, sizeof(line), "N ENABLE NOTES");
    } else if (drums && keyboard_.heldCount() > 0) {
        gfx.setTextColor(p.ink);
        std::snprintf(line, sizeof(line), "PAD ACTIVE  VEL %d", activeVelocity);
    } else if (active >= 0) {
        gfx.setTextColor(p.ink);
        std::snprintf(line, sizeof(line), "%s%d  N%d  H%u  V%d",
                      noteName(active), active / 12 - 1, active,
                      static_cast<unsigned>(keyboard_.heldCount()), activeVelocity);
    } else if (input.enabled) {
        std::snprintf(line, sizeof(line), "IN > %s%s",
                      input.multi ? "MULTI" : GroovePuterUi::MidiInputUi::targetName(input.target),
                      input.multi || input.target == GroovePuterMidi::MidiInputTarget::Perform ? "" : " DIRECT");
    } else if (miniAcid_.isPlaying() && !drums &&
               (stepTools || mode != GroovePuterOutput::Mode::Internal)) {
        std::snprintf(line, sizeof(line), "%s",
                      stepTools ? "LIVE SYNC" : (directPoly ? "POLY EXT" : "MONO EXT"));
    } else {
        std::snprintf(line, sizeof(line), "MIDI IN OFF");
    }
    Widgets::drawClippedText(gfx, Layout::COL_1, statusY, routeX - Layout::COL_1 - 6, line);
}

void PerformPage::drawFooter(IGfx& gfx) {
    if(spaces.open){
        UI::publishShellInfo("ENT LOAD / OK","ESC BACK");
        UI::drawStandardFooter(gfx,"ENT LOAD / OK","ESC BACK");return;
    }
    if (routeEditor.open) {
        UI::publishShellInfo("L/R ROUTE  ENT SAVE", "ESC CANCEL");
        UI::drawStandardFooter(gfx, "L/R ROUTE  ENT SAVE", "ESC CANCEL");
        return;
    }
    if (GroovePuterUi::midiLearnOpen()) {
        const bool waiting = LiveLearn::state().waiting();
        UI::publishShellInfo(waiting ? "MIDI LEARN" : "ENT LEARN  X CLEAR", waiting ? "ESC CANCEL" : "ESC BACK");
        UI::drawStandardFooter(gfx, waiting ? "MIDI LEARN" : "[ENT]LEARN [X]CLEAR",
                              waiting ? "[ESC]CANCEL" : "[ESC]BACK");
        return;
    }
    if (toolsLayerVisible_) {
        if (chordModePopup_.isOpen()) {
            UI::publishShellInfo("ENTER SELECT", "ESC BACK");
        } else {
            UI::publishShellInfo("TAB NEXT  BS PREV", "ESC LIVE");
        }
        UI::drawStandardFooter(gfx,
                               "[TAB]CTX [U/D]ROW [L/R]VAL",
                               "[ENT]ACTION [ESC]LIVE");
        return;
    }
    // Live surface: the footer follows the LOOPER state (LOOPER_DESIGN §1.4).
    const auto& loop = GroovePuterLooper::looper();
    const bool undo = loop.canUndo();
    if (loop.hold()) {
        UI::publishShellInfo("B HOLD OFF  M LAYER", "C PLAY/STOP");
        UI::drawStandardFooter(gfx, "[B]HOLD OFF [M]LAYER", "[C]PLAY/STOP [X]PANIC");
        return;
    }
    switch (loop.state()) {
        case Looper::State::Armed:
            UI::publishShellInfo("Z CANCEL",
                loop.stepsToRecord() >= 0
                    ? "WAIT FOR BAR" : "PLAY A NOTE");
            UI::drawStandardFooter(gfx,
                loop.stepsToRecord() >= 0
                    ? "[Z]CANCEL  WAIT FOR BAR" : "[Z]CANCEL  PLAY A NOTE",
                "[X]PANIC");
            return;
        case Looper::State::Record:
            UI::publishShellInfo(loop.dubArmed() ? "Z THEN PLAY" : "Z THEN DUB",
                                 "V CANCEL  C STOP");
            UI::drawStandardFooter(gfx, loop.dubArmed() ? "[Z]THEN PLAY [V]CANCEL"
                                                        : "[Z]THEN DUB [V]CANCEL",
                                   "[C]STOP [X]PANIC");
            return;
        case Looper::State::Play:
            UI::publishShellInfo(undo ? "Z DUB  C STOP  V UNDO" : "Z DUB  C STOP", "TAB TOOLS");
            UI::drawStandardFooter(gfx, "[Z]DUB [C]STOP [B]HOLD",
                                   undo ? "[V]UNDO [DEL]CLR [M]LYR" : "[DEL]CLEAR [M]LAYER");
            return;
        case Looper::State::Overdub:
            UI::publishShellInfo(undo ? "Z END DUB  V UNDO" : "Z END DUB", "C STOP");
            UI::drawStandardFooter(gfx, undo ? "[Z]END DUB [V]UNDO" : "[Z]END DUB",
                                   "[B]HOLD [C]STOP");
            return;
        case Looper::State::Stopped:
            UI::publishShellInfo(undo ? "C PLAY  Z DUB  V UNDO" : "C PLAY  Z DUB", "TAB TOOLS");
            UI::drawStandardFooter(gfx, "[C]PLAY [Z]DUB [M]LAYER",
                                   undo ? "[V]UNDO [DEL]CLEAR" : "[DEL]CLEAR");
            return;
        case Looper::State::Idle:
            break;
    }
    UI::publishShellInfo(undo ? "V UNDO  M LAYER" : "\\ TARGET  ALT+O OUT", "TAB TOOLS");
    UI::drawStandardFooter(gfx,
                           undo ? "[Z]REC [V]UNDO Tab Tools" : "[Z]REC Tab Tools [\\]TGT",
                           "[-/+]OCT [N]NOTE [X]PANIC");
}

void PerformPage::formatLooperState(char* out, std::size_t size) const {
    const auto& loop = GroovePuterLooper::looper();
    const double position = loop.passPositionNow();
    const unsigned bar = position >= 0.0
        ? static_cast<unsigned>(position / GroovePuterLooper::kStepsPerBar) + 1u : 1u;
    const unsigned bars = loop.bars();
    switch (loop.state()) {
        case Looper::State::Record:
            std::snprintf(out, size, "REC %u/%u%s", bar > bars ? bars : bar, bars,
                          loop.holdArmed() ? ">HOLD" : (loop.dubArmed() ? ">DUB" : ""));
            return;
        case Looper::State::Play:
            std::snprintf(out, size, "PLAY %u/%u%s", bar > bars ? bars : bar, bars,
                          loop.hold() ? " HOLD" : "");
            return;
        default:
            std::snprintf(out, size, "%s%s", loop.stateName(), loop.hold() ? " HOLD" : "");
            return;
    }
}

// The two lanes share the live loop clock. No notes are synthesized for an
// empty pass, so the first recording starts on a clean ruler.
void PerformPage::drawLooperStrip(IGfx& gfx, int y) {
    const auto& loop = GroovePuterLooper::looper();
    const auto p = UI::arrangementStyle();
    const char* label = "LOOP";
    IGfxColor color = p.secondary;
    switch (loop.state()) {
        case Looper::State::Idle: break;
        case Looper::State::Armed:
            label = "ARM";
            color = ((millis() / 250u) & 1u) == 0u ? p.warning : p.secondary;
            break;
        case Looper::State::Record:
            UI::publishShellRecording();
            label = loop.holdArmed() ? "REC>H" : "REC";
            color = p.live;
            break;
        case Looper::State::Overdub:
            UI::publishShellRecording();
            label = "DUB";
            color = p.live;
            break;
        case Looper::State::Play: label = "PLAY"; color = p.live; break;
        case Looper::State::Stopped: label = "STOP"; break;
    }
    gfx.setTextColor(color);
    gfx.drawText(Layout::COL_1, y + 1, label);
    const uint8_t activeLayer = loop.activeLayer();
    char layerLabel[16];
    std::snprintf(layerLabel, sizeof(layerLabel), "L%u%s%s",
                  static_cast<unsigned>(activeLayer + 1),
                  loop.hold() ? " HOLD" : "", loop.layerMuted(activeLayer) ? " MUTE" : "");
    const int layerX = Layout::COL_1 + gfx.textWidth(label) + 6;
    gfx.setTextColor(loop.layerMuted(activeLayer) ? p.warning : p.text);
    gfx.drawText(layerX, y + 1, layerLabel);

    char counter[12];
    IGfxColor counterColor = p.secondary;
    const double toRecord = loop.stepsToRecord();
    if (loop.state() == Looper::State::Armed) {
        if (toRecord >= 0.0) {
            std::snprintf(counter, sizeof(counter), "WAIT %u",
                          static_cast<unsigned>(std::ceil(toRecord / 4.0)));
        } else {
            std::snprintf(counter, sizeof(counter), "WAIT");
        }
        counterColor = p.warning;
    } else if (loop.full()) {
        std::snprintf(counter, sizeof(counter), "FULL");
        counterColor = p.warning;
    } else {
        if (loop.state() == Looper::State::Idle && loop.empty()) {
            // Nothing recorded yet: show the first recording hint.
            std::snprintf(counter, sizeof(counter), "%s",
                          GroovePuterCallResponse::callResponseListener().enabled() ? "HELPER ON" : "Z REC");
        } else {
            std::snprintf(counter, sizeof(counter), "%u/%u",
                          static_cast<unsigned>(loop.noteCount()),
                          static_cast<unsigned>(GroovePuterLooper::kLoopCapacity));
            // Something to undo (V): the counter is brighter, no letter.
            if (loop.canUndo()) counterColor = COLOR_TEXT;
        }
        if (loop.layer().slotCount() + 4u >= GroovePuterLooper::kLoopCapacity) counterColor = p.warning;
    }
    const int right = Layout::CONTENT.x + Layout::CONTENT.w - Layout::CONTENT_PAD_X;
    const int counterW = gfx.textWidth(counter);
    gfx.setTextColor(counterColor);
    gfx.drawText(right - counterW, y + 1, counter);

    const int barX = layerX + gfx.textWidth(layerLabel) + 6;
    const int barW = right - counterW - 6 - barX;
    constexpr int barH = 10;
    if (barW < 16) return;
    gfx.drawLine(barX, y + barH - 1, barX + barW - 1, y + barH - 1, p.rule);
    gfx.fillRect(barX, y + 1, 1, barH - 1, p.divider);
    gfx.fillRect(barX + barW - 1, y + 1, 1, barH - 1, p.divider);
    const int steps = loop.passSteps();
    const int innerW = barW - 2;
    auto stepX = [&](double step) { return barX + 1 + static_cast<int>(step * innerW / steps); };
    // Beat marks only while a beat is at least 6 px wide. BARS 8 on the
    // ~150 px strip (~1.2 px per step): bar marks only, the middle one (bar 5)
    // full height.
    const bool beatMarks = innerW * 4 >= steps * 6;
    for (int beat = 4; beat < steps; beat += 4) {
        const bool bar = beat % GroovePuterLooper::kStepsPerBar == 0;
        if (!bar && !beatMarks) continue;
        const bool half = steps > 64 && beat == steps / 2;
        gfx.fillRect(stepX(beat), bar ? (half ? y : y + 1) : y + barH - 3, 1,
                     bar ? (half ? barH : barH - 2) : 2, p.rule);
    }
    const double position = loop.passPositionNow();
    // The moving one-pixel line must not obscure the second lane with a fill.
    // Two lanes of note ticks: layer 1 on top, layer 2 below. The active
    // layer is bright (the undoable pass brightest), the other one label
    // grey, a muted layer dim.
    const auto& layer = loop.layer();
    for (uint8_t i = 0; i < layer.slotCount(); ++i) {
        const auto& note = layer.note(i);
        if (note.shadow()) continue;
        const uint8_t lane = note.layer() & 1u;
        IGfxColor tick = p.rule;
        if (!loop.layerMuted(lane)) {
            tick = lane != activeLayer ? p.secondary : (note.isNew() ? p.text : p.ink);
        }
        // The onset is in ticks (6 to a step): a triplet line is placed as played.
        gfx.fillRect(stepX(static_cast<double>(loop.layer().projectedOnset(note, loop.passSteps())) / GroovePuterLooper::kTicksPerStep),
                     y + 2 + lane * 3, 1, 2, tick);
    }
    if (position >= 0.0) gfx.fillRect(stepX(position), y, 1, barH, p.live);
}
