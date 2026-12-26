#pragma once
#include "src/dsp/miniacid_engine.h"
#include "src/audio/audio_mutation_gate.h"
#include "src/midi/external_note_queue.h"
#include "src/midi/midi_learn.h"

#include "performance_keyboard.h"
#include "src/state/scene_revision.h"
#include "src/state/generation_shape_state.h"
#include "src/state/generation_request_state.h"

namespace LiveLearn {
inline PerformanceKeyboard* keyboard=nullptr;
constexpr uint8_t strums[]={0,8,16,24,36};
inline int scale7(int value,int maximum) {
    return maximum>0 ? (value*127+maximum/2)/maximum : 0;
}
inline int readBank(MiniAcid& e,uint8_t voice,uint8_t p) {
    using namespace GroovePuterState;
    auto& s=e.sceneManager().currentScene();
    if(p>=16 && !keyboard) return -1;
    switch(p){
        case 5:return scale7(int(generationLiveliness()),2);
        case 6:return scale7(liveChaos,100);
        case 7:return scale7(int(currentGenerationLevel()),2);
        case 8:return scale7((e.pendingLiveSwing>=0?e.pendingLiveSwing:s.feel.swingPct)-50,25);
        case 9:case 10:return int(e.getTrackVolume(VoiceId(p-9))*127/1.5f+.5f);
        case 11:return int(e.liveDrumLevel*127/1.5f+.5f);
        case 12:return int(e.tempoDelay(voice).mixValue()*127+.5f);
        case 13:return int(e.tempoDelay(voice).feedbackValue()*127/.95f+.5f);
        case 14:return int(s.drumFX.reverbMix*127+.5f);
        case 15:return scale7(s.feel.driveAmount,100);
        case 16:return scale7(int(keyboard->arpRate()),int(PerformanceRate::Count)-1);
        case 17:return scale7(keyboard->gatePercent()-5,95);
        case 18:
            if(!keyboard->arpeggiatorEnabled())
                for(int i=0;i<5;i++) if(strums[i]==keyboard->strumMs()) return scale7(i,4);
            return -1;
        case 19:return scale7(keyboard->ratchetCount()-1,3);
        case 20:return scale7(keyboard->euclideanPulses(),keyboard->euclideanLength());
        case 21:return scale7(keyboard->euclideanLength()-1,15);
        case 22:return scale7(keyboard->euclideanRotation(),keyboard->euclideanLength()-1);
        case 23:return scale7(keyboard->liveProbability(),100);
        default:return -1;
    }
}
inline void writeBank(MiniAcid& e,uint8_t voice,uint8_t p,uint8_t v) {
    using namespace GroovePuterState;
    auto& s=e.sceneManager().currentScene();
    auto scale=[v](int n){return (n*v+63)/127;};
    float x=v/127.f;
    switch(p){
        case 5:setGenerationLiveliness(GenerationLiveliness(thirds(v)));break;
        case 6:liveChaos=scale(100);break;
        case 7:setGenerationLevel(GroovePuterRhythm::RealizationLevel(thirds(v)));break;
        case 8:if(e.isPlaying()) e.pendingLiveSwing=50+scale(25);
               else {s.feel.swingPct=50+scale(25);e.pendingLiveSwing=-1;e.rebuildPatternRuntimeEventBank();} break;
        case 9:case 10:e.setTrackVolume(VoiceId(p-9),1.5f*x);break;
        case 11:e.liveDrumLevel=1.5f*x;break;
        case 12:e.tempoDelay(voice).setMix(x);break;
        case 13:e.tempoDelay(voice).setFeedback(.95f*x);break;
        case 14:s.drumFX.reverbMix=x;e.updateDrumReverbMix(x);break;
        case 15:s.feel.driveAmount=scale(100);e.applyTextureFromScene_();break;
        case 16:keyboard->setArpRate(PerformanceRate(scale(int(PerformanceRate::Count)-1)));break;
        case 17:keyboard->setGatePercent(5+scale(95));break;
        case 18:keyboard->setLiveStrum(strums[scale(4)]);break;
        case 19:keyboard->setLiveRatchet(1+scale(3));break;
        case 20:keyboard->setLiveEuclidean(scale(keyboard->euclideanLength()),keyboard->euclideanRotation());break;
        case 21:keyboard->setEuclideanLength(1+scale(15));break;
        case 22:keyboard->setLiveEuclidean(keyboard->euclideanPulses(),scale(keyboard->euclideanLength()-1));break;
        case 23:keyboard->setLiveProbability(scale(100));break;
    }
}
// Knob indices are engine-specific. Never fall through to a different sound parameter.
inline int parameterIndex(MiniAcid& engine, uint8_t voice, uint8_t param) {
    if (voice > 1 || param >= 4) return -1;
    const auto name = engine.currentSynthEngineName(voice);
    if (name == "TB303") return param;
    constexpr int wave[] = {3,4,-1,5};
    return name == "WAVEMORPH" ? wave[param] : -1;
}
inline int readParameter(MiniAcid& engine, uint8_t voice, uint8_t param) {
    if (param>kMaster) return readBank(engine,voice,param);
    if (param == kMaster)
        return int(engine.miniParameter(MiniAcidParamId::MainVolume).normalized()*127.f+.5f);
    const int index = parameterIndex(engine, voice, param);
    if (index < 0 || index >= engine.synthParameterCount(voice)) return -1;
    return int(engine.synthParameter(voice,index).normalized()*127.f+.5f);
}

struct ParamAddress { uint8_t voice, param; };
enum class ChangeOrigin { MidiLearn, Local, Automation };

inline bool applyLiveParameter(MiniAcid& engine, ParamAddress address, uint8_t value7,
                               ChangeOrigin origin, AudioMutationGate* gate = nullptr) {
    if (value7 > 127 || address.voice > 1) return false;
    const bool master = address.param == kMaster;
    // receive() verifies the current session and explicit local confirmation.
    if (master && (origin != ChangeOrigin::MidiLearn || state().masterLocked())) return false;
    const int index = parameterIndex(engine, address.voice, address.param);
    const bool bank=address.param>kMaster;
    if (bank && readBank(engine,address.voice,address.param)<0) return false;
    if (!bank && !master && (index < 0 || index >= engine.synthParameterCount(address.voice))) return false;
    // Only the parameter write needs the audio gate. Never hold it for NVS.
    if (gate) gate->lockControl();
    if(origin==ChangeOrigin::MidiLearn && address.param>=12 && address.param<=15) FxBank::ramp.left=0;
    if (bank) writeBank(engine,address.voice,address.param,value7);
    else if (master) engine.setLiveMasterVolume(value7 / 127.f);
    else if (origin != ChangeOrigin::Automation || !engine.soundManual(address.voice,index)) {
        engine.set303ParameterNormalized(static_cast<TB303ParamId>(index),
                                         value7 / 127.f, address.voice);
        if (origin != ChangeOrigin::Automation) engine.markSoundManual(address.voice,index);
    }
    if (gate) gate->unlockControl();
    return true;
}

inline FxBank::Patch captureSpace(MiniAcid& e){
    FxBank::Patch p;
    for(int j=0;j<6;++j)p.v[j]=readBank(e,j/2==1,j<4?12+j%2:10+j);
    p.flags=e.is303DelayEnabled(0) | (e.is303DelayEnabled(1)<<1) |
            (e.sceneManager().currentScene().feel.driveEnabled<<2);
    return p;
}
inline void serviceSpace(MiniAcid& e,AudioMutationGate* gate){
    auto& f=FxBank::ramp;
    if(!f.left)return;
    if(gate)gate->lockControl();
    const auto p=captureSpace(e);
    auto next=f.target;
    for(int i=0;i<6;i++) next.v[i]=p.v[i]+(int(f.target.v[i])-p.v[i])/f.left;
    // Ramp wet levels to zero before a bypass, then restore the stored dry setting.
    if(f.left>1)for(int i=0;i<3;i++) {
        const int k=i==2?5:i*2;
        if(!(f.target.flags&(1<<i)))next.v[k]=p.v[k]*(f.left-2)/(f.left-1);
        else if(!(p.flags&(1<<i)))next.v[k]=0;
    }
    const int enabled=f.left>1?(p.flags|next.flags):next.flags;
    for(int i=0;i<2;i++) e.set303DelayEnabled(i,enabled&(1<<i));
    e.sceneManager().currentScene().feel.driveEnabled=enabled&4;
    for(int j=0;j<6;j++)writeBank(e,j/2==1,j<4?12+j%2:10+j,next.v[j]);
    --f.left;
    if(gate)gate->unlockControl();
}
inline void serviceMotion(MiniAcid& e, GroovePuterMidi::ProjectTransportBlockSnapshot pos,
                          AudioMutationGate* gate=nullptr) {
    auto& r=KnobMotion::recorder();
    // Project swing on the control task, after the bar starts and before
    // the first swung offbeat. Never rebuild all synth patterns inside DSP.
    if(e.pendingSwingProjection.exchange(false)){
        if(gate)gate->lockControl();
        if(!e.rebuildPatternRuntimeEventBank())e.pendingSwingProjection.store(true);
        if(gate)gate->unlockControl();
    }
    serviceSpace(e,gate);
    r.service(pos,[&](uint8_t voice,uint8_t param,uint8_t value){
        return applyLiveParameter(e,{voice,param},value,ChangeOrigin::Automation,gate);
    });
    if(r.dirty){GroovePuterState::markSceneMutated();r.dirty=false;}
}
inline bool deliver(MiniAcid& engine, const GroovePuterMidi::ExternalNoteQueue::Event& e,
                    AudioMutationGate* gate = nullptr) {
    if (!e.controlChange || !e.hasInputIdentity) return false;
    const auto& id = e.input;
    return state().receive(id.source,id.generation,id.cable,id.channel,e.controller,
        e.velocity,e.stampUs,
        [&](uint8_t voice,uint8_t param){return readParameter(engine,voice,param);},
        [&](uint8_t voice,uint8_t param,uint8_t value){
            if(applyLiveParameter(engine, {voice,param}, value, ChangeOrigin::MidiLearn, gate)){
                auto& r=KnobMotion::recorder();
                r.manual(voice,param,value,e.captureTick==UINT32_MAX?r.now:e.captureTick);
            }
        });
}
}
