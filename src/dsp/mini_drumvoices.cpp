#include "sp12_drum_rom_tables.h"
#include <math.h>
#include "mini_drumvoices.h"
#include "audio_wavetables.h"

// Fast conversion factor: 0..1 float phase -> 0..UINT32_MAX fixed phase
static constexpr float kPhaseToUint32 = 4294967296.0f;

// Kick phases are wrapped to [0, 1) before conversion. Scale to 2^31 first:
// even if float rounding reaches that boundary, the cast remains defined.
// The wavetable reads only the top ten bits, so dropping one low bit is inert.
// Unsigned harmonic multiplication then wraps modulo one cycle by definition.
static inline uint32_t kickPhaseToUint32(float phase) {
  return static_cast<uint32_t>(phase * 2147483648.0f) << 1u;
}

static inline float fast_tanh(float x) {
  if (x < -3.0f) return -1.0f;
  if (x > 3.0f) return 1.0f;
  float x2 = x * x;
  return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

LoFiDrumFX::LoFiDrumFX() : noiseState_(12345) {}

void LoFiDrumFX::setEnabled(bool enabled) { enabled_ = enabled; }
void LoFiDrumFX::setAmount(float amount) { amount_ = amount; }
void LoFiDrumFX::setSampleRate(float sampleRate) { sampleRate_ = sampleRate; }

float LoFiDrumFX::process(float input, DrumVoiceType voice) {
  if (!enabled_ || amount_ <= 0.001f) return input;
  
  float output = input;
  
  // 1. Bit reduction
  int bits = 12 - (int)(amount_ * 6.0f);
  output = bitcrush(output, bits);
  
  // 2. Soft saturation
  output = fastTanh(output * (1.0f + amount_ * 0.5f));
  
  // 3. Highpass (subtle)
  output = hipass_.process(output, 60.0f + amount_ * 100.0f, sampleRate_);
  
  // 4. Vinyl noise (very quiet)
  output += vinyl() * 0.01f * amount_;
  
  // 5. Drift
  output *= (1.0f + drift() * 0.002f * amount_);
  
  return output;
}

float LoFiDrumFX::bitcrush(float input, int bits) {
  float levels = powf(2.0f, (float)bits);
  return floorf(input * levels + 0.5f) / levels;
}

inline float LoFiDrumFX::fastTanh(float x) {
  if (x < -3.0f) return -1.0f;
  if (x > 3.0f) return 1.0f;
  float x2 = x * x;
  return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

float LoFiDrumFX::vinyl() {
  noiseState_ = noiseState_ * 1664525 + 1013904223;
  float noise = ((noiseState_ >> 16) & 0x7FFF) / 32768.0f - 0.5f;
  if ((noiseState_ & 0xFF) < 2) noise *= 4.0f; // occasional pop
  return noise;
}

float LoFiDrumFX::drift() {
  driftPhase_ += 0.0002f;
  if (driftPhase_ > 1.0f) driftPhase_ -= 1.0f;
  return (driftPhase_ < 0.5f) ? (driftPhase_ * 4.0f - 1.0f) : (3.0f - driftPhase_ * 4.0f);
}

TR808DrumSynthVoice::TR808DrumSynthVoice(float sampleRate)
  : sampleRate(sampleRate),
    invSampleRate(0.0f) {
  setSampleRate(sampleRate);
  reset();
}

void TR808DrumSynthVoice::reset() {
  kickPhase = 0.0f;
  kickEnvAmp = 0.0f;
  kickEnvPitch = 0.0f;
  kickActive = false;
  kickAccentGain = 1.0f;
  kickAccentDistortion = false;
  kickAmpDecay = 0.9985f;
  kickBaseFreq = 45.0f;
  kickSubPhase = 0.0f;
  kickSubDecay = 0.0f;
  kickClickAmp = 0.0f;
  noiseState = 12345;

  snareEnvAmp = 0.0f;
  snareToneEnv = 0.0f;
  snareActive = false;
  snareBp = 0.0f;
  snareLp = 0.0f;
  snareTonePhase = 0.0f;
  snareTonePhase2 = 0.0f;
  snareAccentGain = 1.0f;
  snareToneGain = 1.0f;
  snareAccentDistortion = false;

  hatEnvAmp = 0.0f;
  hatToneEnv = 0.0f;
  hatActive = false;
  hatHp = 0.0f;
  hatPrev = 0.0f;
  hatPhaseA = 0.0f;
  hatPhaseB = 0.0f;
  hatAccentGain = 1.0f;
  hatBrightness = 1.0f;
  hatAccentDistortion = false;

  openHatEnvAmp = 0.0f;
  openHatToneEnv = 0.0f;
  openHatActive = false;
  openHatHp = 0.0f;
  openHatPrev = 0.0f;
  openHatPhaseA = 0.0f;
  openHatPhaseB = 0.0f;
  openHatAccentGain = 1.0f;
  openHatBrightness = 1.0f;
  openHatAccentDistortion = false;

  midTomPhase = 0.0f;
  midTomEnv = 0.0f;
  midTomActive = false;
  midTomAccentGain = 1.0f;
  midTomAccentDistortion = false;

  highTomPhase = 0.0f;
  highTomEnv = 0.0f;
  highTomActive = false;
  highTomAccentGain = 1.0f;
  highTomAccentDistortion = false;

  rimPhase = 0.0f;
  rimEnv = 0.0f;
  rimActive = false;
  rimAccentGain = 1.0f;
  rimAccentDistortion = false;

  clapEnv = 0.0f;
  clapActive = false;
  clapTime = 0.0f;
  clapAccentGain = 1.0f;
  clapAccentDistortion = false;
  // Initialize optimized clap state
  clapEnv1 = 0.0f;
  clapEnv2 = 0.0f;
  clapEnv3 = 0.0f;
  clapWait2 = 0;
  clapWait3 = 0;
  clapDecayCoef = 0.0f;
  for (auto& filters : clapFilters) {
    filters.bandpass.reset();
    filters.lowpass.reset();
  }

  cymbalEnv = 0.0f;
  cymbalToneEnv = 0.0f;
  cymbalActive = false;
  cymbalHp = 0.0f;
  cymbalPrev = 0.0f;
  cymbalPhaseA = 0.0f;
  cymbalPhaseB = 0.0f;
  cymbalAccentGain = 1.0f;
  cymbalBrightness = 1.0f;
  cymbalAccentDistortion = false;

  accentDistortion.setEnabled(true);
  accentDistortion.setDrive(3.0f);

  params[static_cast<int>(DrumParamId::MainVolume)] = Parameter("vol", "", 0.0f, 1.0f, 0.8f, 1.0f / 128);
}

void TR808DrumSynthVoice::setSampleRate(float sampleRateHz) {
  if (sampleRateHz <= 0.0f) sampleRateHz = 44100.0f;
  sampleRate = sampleRateHz;
  invSampleRate = 1.0f / sampleRate;
  lofi.setSampleRate(sampleRate);
  // Only these two settings occur. Changing accent at a step boundary must
  // not pay for exp, sin, cos and filter divisions in the audio callback.
  updateClapFilters(clapFilters[0], 0.0f);
  updateClapFilters(clapFilters[1], 0.2f);
}

void TR808DrumSynthVoice::triggerKick(bool accent, uint8_t velocity) {
  kickActive = true;
  kickPhase = 0.0f;
  float vel = velocity / 100.0f;
  kickEnvAmp = (accent ? 1.4f : 1.2f) * vel;
  kickEnvPitch = 1.0f;
  kickAccentGain = accent ? 1.15f : 1.0f;
  kickAccentDistortion = accent;
  kickAmpDecay = accent ? 0.99965f : 0.9995f;
  kickBaseFreq = accent ? 38.0f : 45.0f;
  kickSubPhase = 0.0f;
  kickSubDecay = 1.0f;
  kickClickAmp = (accent ? 0.5f : 0.4f) * vel;
}

void TR808DrumSynthVoice::triggerSnare(bool accent, uint8_t velocity) {
  snareActive = true;
  float vel = velocity / 100.0f;
  snareEnvAmp = (accent ? 1.4f : 1.0f) * vel;
  snareToneEnv = accent ? 1.35f : 1.0f;
  snareTonePhase = 0.0f;
  snareTonePhase2 = 0.0f;
  snareAccentGain = accent ? 1.15f : 1.0f;
  snareToneGain = accent ? 1.2f : 1.0f;
  snareAccentDistortion = accent;
}

void TR808DrumSynthVoice::triggerHat(bool accent, uint8_t velocity) {
  hatActive = true;
  float vel = velocity / 100.0f;
  hatEnvAmp = (accent ? 0.7f : 0.5f) * vel;
  hatToneEnv = 1.0f;
  hatPhaseA = 0.0f;
  hatPhaseB = 0.25f;
  hatAccentGain = accent ? 1.4f : 1.0f;
  hatBrightness = accent ? 1.45f : 1.0f;
  hatAccentDistortion = accent;
  // closing the hat chokes any ringing open-hat tail
  openHatEnvAmp *= 0.3f;
}

void TR808DrumSynthVoice::triggerOpenHat(bool accent, uint8_t velocity) {
  openHatActive = true;
  float vel = velocity / 100.0f;
  openHatEnvAmp = (accent ? 0.9975f : 0.86f) * vel;
  openHatToneEnv = 1.0f;
  openHatPhaseA = 0.0f;
  openHatPhaseB = 0.37f;
  openHatAccentGain = accent ? 1.15f : 1.0f;
  openHatBrightness = accent ? 1.05f : 0.9f;
  openHatAccentDistortion = accent;
}

void TR808DrumSynthVoice::triggerMidTom(bool accent, uint8_t velocity) {
  midTomActive = true;
  float vel = velocity / 100.0f;
  midTomEnv = 1.0f * vel;
  midTomPhase = 0.0f;
  midTomAccentGain = accent ? 1.45f : 1.0f;
  midTomAccentDistortion = accent;
}

void TR808DrumSynthVoice::triggerHighTom(bool accent, uint8_t velocity) {
  highTomActive = true;
  float vel = velocity / 100.0f;
  highTomEnv = 1.0f * vel;
  highTomPhase = 0.0f;
  highTomAccentGain = accent ? 1.45f : 1.0f;
  highTomAccentDistortion = accent;
}

void TR808DrumSynthVoice::triggerRim(bool accent, uint8_t velocity) {
  rimActive = true;
  float vel = velocity / 100.0f;
  rimEnv = 1.0f * vel;
  rimPhase = 0.0f;
  rimAccentGain = accent ? 1.4f : 1.0f;
  rimAccentDistortion = accent;
}

void TR808DrumSynthVoice::triggerClap(bool accent, uint8_t velocity) {
  clapActive = true;
  float vel = velocity / 100.0f;
  clapEnv = 1.0f * vel;
  (void)frand();  // Keep the shared noise generator in phase on every attack.
  clapTime = 0.0f;
  clapAccentGain = accent ? 1.45f : 1.0f;
  clapAccentDistortion = accent;
  
  // Optimized Clap State Setup
  // Bursts at 0, 8ms, 15ms.
  // 8ms = 0.008 * sampleRate
  clapEnv1 = 1.0f * vel; // First burst immediately
  clapEnv2 = 0.0f;
  clapEnv3 = 0.0f;
  clapWait2 = (int)(0.008f * sampleRate); // ~176 samples @ 22k
  clapWait3 = (int)(0.015f * sampleRate); // ~330 samples @ 22k
  
  // A rate change updates the next attack, not a ringing burst's decay.
  auto& filters = clapFilters[accent];
  clapDecayCoef = filters.decay;
  filters.bandpass.reset();
  filters.lowpass.reset();
}

void TR808DrumSynthVoice::triggerCymbal(bool accent, uint8_t velocity) {
  cymbalActive = true;
  float vel = velocity / 100.0f;
  cymbalEnv = (accent ? 0.85f : 0.7f) * vel;
  cymbalToneEnv = 1.0f;
  cymbalPhaseA = 0.0f;
  cymbalPhaseB = 0.35f;
  cymbalAccentGain = accent ? 1.25f : 1.0f;
  cymbalBrightness = accent ? 1.4f : 1.0f;
  cymbalAccentDistortion = accent;
}

// With -Os the ESP32 otherwise calls both helpers for every active
// voice, including the common path with no accent distortion.
inline __attribute__((always_inline)) float TR808DrumSynthVoice::frand() {
  noiseState = noiseState * 1664525u + 1013904223u;
  return ((noiseState >> 16) & 0x7FFF) / 16384.0f - 1.0f;
}

inline __attribute__((always_inline)) float TR808DrumSynthVoice::applyAccentDistortion(float input, bool accent) {
  if (!accent) {
    return input;
  }
  return accentDistortion.process(input);
}

void TR808DrumSynthVoice::updateClapFilters(ClapFilters& filters, float accentAmount) {
  auto& clapBandpass = filters.bandpass;
  auto& clapLowpass = filters.lowpass;
  const float decayTime = 0.009f * (1.0f + 0.5f * accentAmount);
  filters.decay = expf(-1.0f / (decayTime * sampleRate));

  float bpFreq = 1200.0f + 700.0f * accentAmount;
  float bpQ = 0.6f;
  float bpW0 = 2.0f * 3.14159265f * bpFreq * invSampleRate;
  float bpAlpha = sinf(bpW0) / (2.0f * bpQ);
  float bpCos = cosf(bpW0);

  float bpB0 = bpAlpha;
  float bpB1 = 0.0f;
  float bpB2 = -bpAlpha;
  float bpA0 = 1.0f + bpAlpha;
  float bpA1 = -2.0f * bpCos;
  float bpA2 = 1.0f - bpAlpha;

  clapBandpass.a0 = bpB0 / bpA0;
  clapBandpass.a1 = bpB1 / bpA0;
  clapBandpass.a2 = bpB2 / bpA0;
  clapBandpass.b1 = bpA1 / bpA0;
  clapBandpass.b2 = bpA2 / bpA0;

  float lpFreq = 4500.0f + 2000.0f * accentAmount;
  float lpQ = 0.7f;
  float lpW0 = 2.0f * 3.14159265f * lpFreq * invSampleRate;
  float lpAlpha = sinf(lpW0) / (2.0f * lpQ);
  float lpCos = cosf(lpW0);

  float lpB0 = (1.0f - lpCos) * 0.5f;
  float lpB1 = 1.0f - lpCos;
  float lpB2 = (1.0f - lpCos) * 0.5f;
  float lpA0 = 1.0f + lpAlpha;
  float lpA1 = -2.0f * lpCos;
  float lpA2 = 1.0f - lpAlpha;

  clapLowpass.a0 = lpB0 / lpA0;
  clapLowpass.a1 = lpB1 / lpA0;
  clapLowpass.a2 = lpB2 / lpA0;
  clapLowpass.b1 = lpA1 / lpA0;
  clapLowpass.b2 = lpA2 / lpA0;
}

float TR808DrumSynthVoice::processKick() {
  if (!kickActive)
    return 0.0f;

  // Longer amp tail with faster pitch drop for a punchy thump
  kickEnvAmp *= kickAmpDecay;
  kickEnvPitch *= 0.997f;
  if (kickEnvAmp < 0.0008f) {
    kickActive = false;
    return 0.0f;
  }

  float pitchFactor = kickEnvPitch * kickEnvPitch;
  float f = kickBaseFreq + 170.0f * pitchFactor;
  kickPhase += f * invSampleRate;
  if (kickPhase >= 1.0f)
    kickPhase -= 1.0f;

  // Optimized Sine:
  const uint32_t fixedKickPhase = kickPhaseToUint32(kickPhase);
  float body = Wavetable::lookupSine(fixedKickPhase);
  // transient is 3x freq
  float transient = Wavetable::lookupSine(fixedKickPhase * 3u) * pitchFactor * 0.25f;
  
  // === SUB LAYER (NEW) ===
  float subFreq = kickBaseFreq * 0.5f;
  kickSubPhase += subFreq * invSampleRate;
  if (kickSubPhase >= 1.0f) kickSubPhase -= 1.0f;
  float sub = Wavetable::lookupSine(kickPhaseToUint32(kickSubPhase));
  kickSubDecay *= 0.9992f;
  sub *= kickSubDecay * kickSubDecay;
  
  // === MIX & SATURATION (NEW) ===
  float mixed = (body * 0.65f + sub * 0.35f);
  // Fast tanh saturation
  float driven = mixed * (2.8f + 0.6f * kickEnvAmp);
  // Optimize Saturation (replace division)
  // Simple soft clipper: x * (1.5 - 0.5 * x^2) for x in -1..1 range approx?
  // Or Padé optimized: x * (27 + x^2) / (27 + 9*x^2) contains division.
  // Division is costly (~15-30 cycles). sinf is (~100 cycles). 
  // Let's use a cubic approximation for tanh(x): x - x^3/3 (valid for small x)
  // Or just use std::clamp for speed if acceptable.
  // The original sound relies on soft saturation. 
  // Let's rewrite the Padé to multiply by reciprocal if possible, 
  // or use a cheaper polynomial: f(x) = 1.5x - 0.5x^3 (classic soft clip)
  if (driven > 1.5f) driven = 1.0f;
  else if (driven < -1.5f) driven = -1.0f;
  else {
      driven = driven * (1.5f - 0.5f * driven * driven / 2.25f); // Normalized to reach 1.0 at 1.5 input
      // Actually simpler: x - x*x*x/3 is good for x < 1. 
      // Let's stick to a very cheap hard clip with soft knee or just the division if unavoidable.
      // But we removed sinf, so maybe division is OK.
      // Let's just use the original code but only if needed.
      float x2 = driven * driven;
      driven = driven * (27.0f + x2) / (27.0f + 9.0f * x2);
  }
  driven *= 0.8f;
  
  // === CLICK TRANSIENT (NEW) ===
  float click = 0;
  if (kickClickAmp > 0.01f) {
      noiseState = noiseState * 1664525 + 1013904223;
      click = ((noiseState >> 16) & 0x7FFF) / 32768.0f - 0.5f;
      kickClickAmp *= 0.92f;
  }
  
  float out = (driven + transient + click * 0.15f) * kickEnvAmp * kickAccentGain;
  float res = applyAccentDistortion(out, kickAccentDistortion);
  return lofiEnabled ? lofi.process(res, KICK) : res;
}


float TR808DrumSynthVoice::processSnare() {
  if (!snareActive)
    return 0.0f;

  // --- ENVELOPES ---
  // 808: Long noise decay, short tone decay
  snareEnvAmp *= 0.9985f;   // slow decay, long tail
  snareToneEnv *= 0.99999f;    // short tone "tick"

  if (snareEnvAmp < 0.0002f) {
    snareActive = false;
    return 0.0f;
  }

  // --- NOISE PROCESSING ---
  float n = frand(); // assume 0.0–1.0 random

  // 808: Noise is brighter with a bit of highpass emphasis
  // simple bandpass around ~1–2 kHz
  float f = 0.28f;
  snareBp += f * (n - snareLp - 0.20f * snareBp);
  snareLp += f * snareBp;

  // high fizz (808 has a lot of it)
  float noiseHP = n - snareLp;    // crude highpass
  float noiseOut = snareBp * 0.35f + noiseHP * 0.65f;

  // --- TONE (two sines, tuned to classic 808) ---
  // ~330 Hz + ~180 Hz slight mix, short decay
  snareTonePhase += 330.0f * invSampleRate;
  if (snareTonePhase >= 1.0f) snareTonePhase -= 1.0f;
  snareTonePhase2 += 180.0f * invSampleRate;
  if (snareTonePhase2 >= 1.0f) snareTonePhase2 -= 1.0f;

  float toneA = Wavetable::lookupSine((uint32_t)(snareTonePhase * kPhaseToUint32));
  float toneB = Wavetable::lookupSine((uint32_t)(snareTonePhase2 * kPhaseToUint32));
  float tone = (toneA * 0.55f + toneB * 0.45f) * snareToneEnv * snareToneGain;

  // 808: tone only supports transient, noise dominates sustain
  float out = noiseOut * 0.75f + tone * 0.65f;
  out *= snareEnvAmp * snareAccentGain;
  float res = applyAccentDistortion(out, snareAccentDistortion);
  return lofiEnabled ? lofi.process(res, SNARE) : res;
}

float TR808DrumSynthVoice::processHat() {
  if (!hatActive)
    return 0.0f;

  // hatEnvAmp *= 0.994f;   // slower decay for a longer hat tail
  hatEnvAmp *= 0.998f;   // slower decay for a longer hat tail
  hatToneEnv *= 0.92f;
  if (hatEnvAmp < 0.0005f) {
    hatActive = false;
    return 0.0f;
  }

  float n = frand();
  // crude highpass
  float alpha = 0.92f;
  hatHp = alpha * (hatHp + n - hatPrev);
  hatPrev = n;

  // Simple metallic partials on top of noise
  hatPhaseA += 6200.0f * invSampleRate;
  if (hatPhaseA >= 1.0f)
    hatPhaseA -= 1.0f;
  hatPhaseB += 7400.0f * invSampleRate;
  if (hatPhaseB >= 1.0f)
    hatPhaseB -= 1.0f;
  float tone = (Wavetable::lookupSine((uint32_t)(hatPhaseA * kPhaseToUint32)) + 
                Wavetable::lookupSine((uint32_t)(hatPhaseB * kPhaseToUint32))) *
               0.5f * hatToneEnv * hatBrightness;

  float out = hatHp * 0.65f + tone * 0.7f;
  out *= hatEnvAmp * 0.6f * hatAccentGain;
  float res = applyAccentDistortion(out, hatAccentDistortion);
  return lofiEnabled ? lofi.process(res, CLOSED_HAT) : res;
}

float TR808DrumSynthVoice::processOpenHat() {
  if (!openHatActive)
    return 0.0f;

  openHatEnvAmp *= 0.9989f;
  openHatToneEnv *= 0.91f;
  if (openHatEnvAmp < 0.0004f) {
    openHatActive = false;
    return 0.0f;
  }

  float n = frand();
  float alpha = 0.885f;
  openHatHp = alpha * (openHatHp + n - openHatPrev);
  openHatPrev = n;

  openHatPhaseA += 4100.0f * invSampleRate;
  if (openHatPhaseA >= 1.0f)
    openHatPhaseA -= 1.0f;
  openHatPhaseB += 5600.0f * invSampleRate;
  if (openHatPhaseB >= 1.0f)
    openHatPhaseB -= 1.0f;
  float tone =
    (Wavetable::lookupSine((uint32_t)(openHatPhaseA * kPhaseToUint32)) + 
     Wavetable::lookupSine((uint32_t)(openHatPhaseB * kPhaseToUint32))) *
    0.5f * openHatToneEnv * openHatBrightness;

  float out = openHatHp * 0.48f + tone * 0.62f;
  out *= openHatEnvAmp * 0.55f * openHatAccentGain;
  float res = applyAccentDistortion(out, openHatAccentDistortion);
  return lofiEnabled ? lofi.process(res, OPEN_HAT) : res;
}

float TR808DrumSynthVoice::processMidTom() {
  if (!midTomActive)
    return 0.0f;

  midTomEnv *= 0.99925f;
  if (midTomEnv < 0.0003f) {
    midTomActive = false;
    return 0.0f;
  }

  float freq = 180.0f;
  midTomPhase += freq * invSampleRate;
  if (midTomPhase >= 1.0f)
    midTomPhase -= 1.0f;

  float tone = Wavetable::lookupSine((uint32_t)(midTomPhase * kPhaseToUint32));
  float slightNoise = frand() * 0.05f;
  float out = (tone * 0.9f + slightNoise) * midTomEnv * 0.8f * midTomAccentGain;
  float res = applyAccentDistortion(out, midTomAccentDistortion);
  return lofiEnabled ? lofi.process(res, MID_TOM) : res;
}

float TR808DrumSynthVoice::processHighTom() {
  if (!highTomActive)
    return 0.0f;

  highTomEnv *= 0.99915f;
  if (highTomEnv < 0.0003f) {
    highTomActive = false;
    return 0.0f;
  }

  float freq = 240.0f;

  highTomPhase += freq * invSampleRate;
  if (highTomPhase >= 1.0f)
    highTomPhase -= 1.0f;

  float tone = Wavetable::lookupSine((uint32_t)(highTomPhase * kPhaseToUint32));
  float slightNoise = frand() * 0.04f;
  float out = (tone * 0.88f + slightNoise) * highTomEnv * 0.75f * highTomAccentGain;
  float res = applyAccentDistortion(out, highTomAccentDistortion);
  return lofiEnabled ? lofi.process(res, HIGH_TOM) : res;
}

float TR808DrumSynthVoice::processRim() {
  if (!rimActive)
    return 0.0f;

  rimEnv *= 0.9985f;
  if (rimEnv < 0.0004f) {
    rimActive = false;
    return 0.0f;
  }

  rimPhase += 900.0f * invSampleRate;
  if (rimPhase >= 1.0f)
    rimPhase -= 1.0f;
  float tone = Wavetable::lookupSine((uint32_t)(rimPhase * kPhaseToUint32));
  // Fixed: centered noise to avoid DC offset "thump"
  float click = (frand() * 0.6f) * rimEnv; 
  float out = (tone * 0.5f + click) * rimEnv * 0.8f * rimAccentGain;
  float res = applyAccentDistortion(out, rimAccentDistortion);
  return lofiEnabled ? lofi.process(res, RIM) : res;
}

float TR808DrumSynthVoice::processClap() {
  if (!clapActive)
    return 0.0f;

  clapEnv *= 0.9992f;
  clapTime += invSampleRate;
  if (clapEnv < 0.0002f) {
    clapActive = false;
    return 0.0f;
  }

  // Optimized Clap Process: No expf() per sample
  // Handle delayed trigger bursts
  if (clapWait2 > 0) {
      clapWait2--;
      if (clapWait2 == 0) clapEnv2 = 0.7f * clapEnv * clapAccentGain; // Trigger burst 2 (musical)
  }
  if (clapWait3 > 0) {
      clapWait3--;
      if (clapWait3 == 0) clapEnv3 = 0.5f * clapEnv * clapAccentGain; // Trigger burst 3 (musical)
  }
  
  // Decay envelopes
  clapEnv1 *= clapDecayCoef;
  clapEnv2 *= clapDecayCoef;
  clapEnv3 *= clapDecayCoef;
  
  float body = frand() * (clapEnv1 + clapEnv2 + clapEnv3);

  // Tail (reverb-ish noise)
  float tail = 0.0f;
  // Previously: expf tail after 20ms using clapTime
  // We'll trust body envelopes to cover most of it, or simple tail
  if (clapTime > 0.02f) {
      // Very crude tail approximation using main env
      tail = frand() * clapEnv * 0.3f;
  }

  float out = (body + tail) * clapAccentGain;
  auto& filters = clapFilters[clapAccentDistortion];
  out = filters.bandpass.process(out);
  out = filters.lowpass.process(out);
  out *= (clapEnv * clapAccentGain) * 0.8f;
  float res = applyAccentDistortion(out, clapAccentDistortion);
  return lofiEnabled ? lofi.process(res, CLAP) : res;
}

float TR808DrumSynthVoice::processCymbal() {
  if (!cymbalActive)
    return 0.0f;

  cymbalEnv *= 0.99945f;
  cymbalToneEnv *= 0.975f;
  if (cymbalEnv < 0.0003f) {
    cymbalActive = false;
    return 0.0f;
  }

  float n = frand();
  float alpha = 0.94f;
  cymbalHp = alpha * (cymbalHp + n - cymbalPrev);
  cymbalPrev = n;

  cymbalPhaseA += 5200.0f * invSampleRate;
  if (cymbalPhaseA >= 1.0f)
    cymbalPhaseA -= 1.0f;
  cymbalPhaseB += 7900.0f * invSampleRate;
  if (cymbalPhaseB >= 1.0f)
    cymbalPhaseB -= 1.0f;
  float tone =
    (Wavetable::lookupSine((uint32_t)(cymbalPhaseA * kPhaseToUint32)) + 
     Wavetable::lookupSine((uint32_t)(cymbalPhaseB * kPhaseToUint32))) *
    0.5f * cymbalToneEnv * cymbalBrightness;

  float out = cymbalHp * 0.6f + tone * 0.9f;
  out *= cymbalEnv * cymbalAccentGain;
  float res = applyAccentDistortion(out, cymbalAccentDistortion);
  return lofiEnabled ? lofi.process(res, CYMBAL) : res;
}

const Parameter& TR808DrumSynthVoice::parameter(DrumParamId id) const {
  return params[static_cast<int>(id)];
}

void TR808DrumSynthVoice::setParameter(DrumParamId id, float value) {
  params[static_cast<int>(id)].setValue(value);
}

TR909DrumSynthVoice::TR909DrumSynthVoice(float sampleRate)
  : sampleRate(sampleRate),
    invSampleRate(0.0f) {
  setSampleRate(sampleRate);
  reset();
}

void TR909DrumSynthVoice::reset() {
  kickPhase = 0.0f;
  kickEnvAmp = 0.0f;
  kickEnvPitch = 0.0f;
  kickActive = false;
  kickAccentGain = 1.0f;
  kickAccentDistortion = false;
  kickAmpDecay = 0.99925f;
  kickBaseFreq = 48.0f;
  kickClickEnv = 0.0f;

  snareEnvAmp = 0.0f;
  snareToneEnv = 0.0f;
  snareActive = false;
  snareBp = 0.0f;
  snareLp = 0.0f;
  snareTonePhase = 0.0f;
  snareTonePhase2 = 0.0f;
  snareAccentGain = 1.0f;
  snareToneGain = 1.0f;
  snareAccentDistortion = false;
  snareNoiseColor = 0.0f;

  hatEnvAmp = 0.0f;
  hatToneEnv = 0.0f;
  hatActive = false;
  hatHp = 0.0f;
  hatPrev = 0.0f;
  hatPhaseA = 0.0f;
  hatPhaseB = 0.0f;
  hatAccentGain = 1.0f;
  hatBrightness = 1.0f;
  hatAccentDistortion = false;

  openHatEnvAmp = 0.0f;
  openHatToneEnv = 0.0f;
  openHatActive = false;
  openHatHp = 0.0f;
  openHatPrev = 0.0f;
  openHatPhaseA = 0.0f;
  openHatPhaseB = 0.0f;
  openHatAccentGain = 1.0f;
  openHatBrightness = 1.0f;
  openHatAccentDistortion = false;

  midTomPhase = 0.0f;
  midTomEnv = 0.0f;
  midTomActive = false;
  midTomAccentGain = 1.0f;
  midTomAccentDistortion = false;

  highTomPhase = 0.0f;
  highTomEnv = 0.0f;
  highTomActive = false;
  highTomAccentGain = 1.0f;
  highTomAccentDistortion = false;

  rimPhase = 0.0f;
  rimEnv = 0.0f;
  rimActive = false;
  rimAccentGain = 1.0f;
  rimAccentDistortion = false;

  clapEnv = 0.0f;
  clapBurst = 0;
  clapActive = false;
  clapTime = 0.0f;
  clapAccentGain = 1.0f;
  clapAccentDistortion = false;
  clapBandpass.reset();

  cymbalActive = false;
  cymbalHp = 0.0f;
  cymbalPrev = 0.0f;

  accentDistortion.setEnabled(true);
  accentDistortion.setDrive(2.2f);

  params[static_cast<int>(DrumParamId::MainVolume)] =
    Parameter("vol", "", 0.0f, 1.0f, 0.8f, 1.0f / 128);

  updateClapFilter();
}

void TR909DrumSynthVoice::setSampleRate(float sampleRateHz) {
  if (sampleRateHz <= 0.0f) sampleRateHz = 44100.0f;
  sampleRate = sampleRateHz;
  invSampleRate = 1.0f / sampleRate;
  lofi.setSampleRate(sampleRate);
  nextClapTailDecay = expf(-18.0f * invSampleRate);
  updateClapFilter();
}

void TR909DrumSynthVoice::triggerKick(bool accent, uint8_t velocity) {
  kickActive = true;
  kickPhase = 0.0f;
  float vel = velocity / 100.0f;
  kickEnvAmp = (accent ? 1.35f : 1.15f) * vel;
  kickEnvPitch = 0.85f;
  kickAccentGain = accent ? 1.2f : 1.0f;
  kickAccentDistortion = accent;
  kickAmpDecay = accent ? 0.99935f : 0.99925f;
  kickBaseFreq = accent ? 46.0f : 48.0f;
  kickClickEnv = (accent ? 1.0f : 0.85f) * vel;
}

void TR909DrumSynthVoice::triggerSnare(bool accent, uint8_t velocity) {
  snareActive = true;
  float vel = velocity / 100.0f;
  snareEnvAmp = (accent ? 1.25f : 1.0f) * vel;
  snareToneEnv = accent ? 1.25f : 1.0f;
  snareTonePhase = 0.0f;
  snareTonePhase2 = 0.0f;
  snareAccentGain = accent ? 1.15f : 1.0f;
  snareToneGain = accent ? 1.35f : 1.0f;
  snareAccentDistortion = accent;
  snareNoiseColor = 0.0f;
}

void TR909DrumSynthVoice::triggerHat(bool accent, uint8_t velocity) {
  hatActive = true;
  float vel = velocity / 100.0f;
  hatEnvAmp = (accent ? 0.6f : 0.42f) * vel;
  hatToneEnv = 1.0f;
  hatPhaseA = 0.0f;
  hatPhaseB = 0.33f;
  hatAccentGain = accent ? 1.35f : 1.0f;
  hatBrightness = accent ? 1.6f : 1.25f;
  hatAccentDistortion = accent;
  openHatEnvAmp *= 0.25f;
}

void TR909DrumSynthVoice::triggerOpenHat(bool accent, uint8_t velocity) {
  openHatActive = true;
  float vel = velocity / 100.0f;
  openHatEnvAmp = (accent ? 0.9985f : 0.88f) * vel;
  openHatToneEnv = 1.0f;
  openHatPhaseA = 0.0f;
  openHatPhaseB = 0.29f;
  openHatAccentGain = accent ? 1.15f : 1.0f;
  openHatBrightness = accent ? 1.15f : 0.95f;
  openHatAccentDistortion = accent;
}

void TR909DrumSynthVoice::triggerMidTom(bool accent, uint8_t velocity) {
  midTomActive = true;
  float vel = velocity / 100.0f;
  midTomEnv = 1.0f * vel;
  midTomPhase = 0.0f;
  midTomAccentGain = accent ? 1.3f : 1.0f;
  midTomAccentDistortion = accent;
}

void TR909DrumSynthVoice::triggerHighTom(bool accent, uint8_t velocity) {
  highTomActive = true;
  float vel = velocity / 100.0f;
  highTomEnv = 1.0f * vel;
  highTomPhase = 0.0f;
  highTomAccentGain = accent ? 1.3f : 1.0f;
  highTomAccentDistortion = accent;
}

void TR909DrumSynthVoice::triggerRim(bool accent, uint8_t velocity) {
  rimActive = true;
  float vel = velocity / 100.0f;
  rimEnv = 1.0f * vel;
  rimPhase = 0.0f;
  rimAccentGain = accent ? 1.35f : 1.0f;
  rimAccentDistortion = accent;
}

void TR909DrumSynthVoice::triggerClap(bool accent, uint8_t velocity) {
  clapActive = true;
  float vel = velocity / 100.0f;
  clapEnv = 1.0f * vel;
  (void)frand();  // Keep the shared noise generator in phase on every attack.
  clapTime = 0.0f;
  clapAccentGain = accent ? 1.35f : 1.0f;
  clapAccentDistortion = accent;
  clapTailEnv = 0.0f;
  clapBurst = 0;
  clapTailDecay = nextClapTailDecay;
  clapBandpass.reset();
}

void TR909DrumSynthVoice::triggerCymbal(bool accent, uint8_t velocity) {
  cymbalActive = true;
  float vel = velocity / 100.0f;
  cymbalEnv = (accent ? 0.95f : 0.75f) * vel;
  cymbalToneEnv = 1.0f;
  cymbalPhaseA = 0.0f;
  cymbalPhaseB = 0.27f;
  cymbalAccentGain = accent ? 1.3f : 1.0f;
  cymbalBrightness = accent ? 1.55f : 1.25f;
  cymbalAccentDistortion = accent;
}

inline __attribute__((always_inline)) float TR909DrumSynthVoice::frand() {
  noiseState_ = noiseState_ * 1664525u + 1013904223u;
  return ((noiseState_ >> 16) & 0x7FFF) / 16384.0f - 1.0f;
}

inline __attribute__((always_inline)) float TR909DrumSynthVoice::applyAccentDistortion(float input, bool accent) {
  if (!accent) {
    return input;
  }
  return accentDistortion.process(input);
}

void TR909DrumSynthVoice::updateClapFilter() {
  float freq = 1800.0f;
  float q = 1.0f;
  float w0 = 2.0f * 3.14159265f * freq * invSampleRate;
  float alpha = sinf(w0) / (2.0f * q);
  float cosw = cosf(w0);

  float b0 = alpha;
  float b1 = 0.0f;
  float b2 = -alpha;
  float a0 = 1.0f + alpha;
  float a1 = -2.0f * cosw;
  float a2 = 1.0f - alpha;

  clapBandpass.a0 = b0 / a0;
  clapBandpass.a1 = b1 / a0;
  clapBandpass.a2 = b2 / a0;
  clapBandpass.b1 = a1 / a0;
  clapBandpass.b2 = a2 / a0;
}

float TR909DrumSynthVoice::processKick() {
  if (!kickActive)
    return 0.0f;

  kickEnvAmp *= kickAmpDecay;
  kickEnvPitch *= 0.996f;
  kickClickEnv *= 0.94f;
  if (kickEnvAmp < 0.0008f) {
    kickActive = false;
    return 0.0f;
  }

  float pitchFactor = kickEnvPitch * kickEnvPitch;
  const float kickFreq = kickBaseFreq + 140.0f * pitchFactor;
  kickPhase += kickFreq * invSampleRate;
  if (kickPhase >= 1.0f)
    kickPhase -= 1.0f;

  const uint32_t fixedKickPhase = kickPhaseToUint32(kickPhase);
  float body = Wavetable::lookupSine(fixedKickPhase);
  float transient = Wavetable::lookupSine(fixedKickPhase * 4u) * pitchFactor * 0.2f;
  float click = (frand() * 0.4f + 0.6f) * kickClickEnv * 0.2f;
  float driven = fast_tanh(body * (2.4f + 0.7f * kickEnvAmp));

  float out = (driven * 0.9f + transient + click) * kickEnvAmp * kickAccentGain;
  float res = applyAccentDistortion(out, kickAccentDistortion);
  return lofiEnabled ? lofi.process(res, KICK) : res;
}

float TR909DrumSynthVoice::processSnare() {
  if (!snareActive)
    return 0.0f;

  snareEnvAmp *= 0.9976f;
  snareToneEnv *= 0.99965f;

  if (snareEnvAmp < 0.00025f) {
    snareActive = false;
    return 0.0f;
  }

  float n = frand();
  float f = 0.32f;
  snareBp += f * (n - snareLp - 0.18f * snareBp);
  snareLp += f * snareBp;

  float noiseHP = n - snareLp;
  snareNoiseColor = 0.92f * snareNoiseColor + 0.08f * noiseHP;
  float noiseOut = snareBp * 0.25f + snareNoiseColor * 0.75f;

  snareTonePhase += 330.0f * invSampleRate;
  if (snareTonePhase >= 1.0f) snareTonePhase -= 1.0f;
  snareTonePhase2 += 200.0f * invSampleRate;
  if (snareTonePhase2 >= 1.0f) snareTonePhase2 -= 1.0f;

  float toneA = Wavetable::lookupSine((uint32_t)(snareTonePhase * kPhaseToUint32));
  float toneB = Wavetable::lookupSine((uint32_t)(snareTonePhase2 * kPhaseToUint32));
  float tone = (toneA * 0.6f + toneB * 0.4f) * snareToneEnv * snareToneGain;

  float out = (noiseOut * 0.6f + tone * 0.85f) * 1.25f;
  out *= snareEnvAmp * snareAccentGain;
  return applyAccentDistortion(out, snareAccentDistortion);
}

float TR909DrumSynthVoice::processHat() {
  if (!hatActive)
    return 0.0f;

  hatEnvAmp *= 0.996f;
  hatToneEnv *= 0.9f;
  if (hatEnvAmp < 0.00045f) {
    hatActive = false;
    return 0.0f;
  }

  float n = frand();
  float alpha = 0.95f;
  hatHp = alpha * (hatHp + n - hatPrev);
  hatPrev = n;

  hatPhaseA += 8000.0f * invSampleRate;
  if (hatPhaseA >= 1.0f)
    hatPhaseA -= 1.0f;
  hatPhaseB += 10400.0f * invSampleRate;
  if (hatPhaseB >= 1.0f)
    hatPhaseB -= 1.0f;
  float tone =
    (Wavetable::lookupSine((uint32_t)(hatPhaseA * kPhaseToUint32)) + Wavetable::lookupSine((uint32_t)(hatPhaseB * kPhaseToUint32))) *
    0.5f * hatToneEnv * hatBrightness;

  float out = hatHp * 0.6f + tone * 0.85f;
  out *= hatEnvAmp * 0.55f * hatAccentGain;
  return applyAccentDistortion(out, hatAccentDistortion);
}

float TR909DrumSynthVoice::processOpenHat() {
  if (!openHatActive)
    return 0.0f;

  openHatEnvAmp *= 0.9991f;
  openHatToneEnv *= 0.90f;
  if (openHatEnvAmp < 0.00035f) {
    openHatActive = false;
    return 0.0f;
  }

  float n = frand();
  float alpha = 0.90f;
  openHatHp = alpha * (openHatHp + n - openHatPrev);
  openHatPrev = n;

  openHatPhaseA += 5000.0f * invSampleRate;
  if (openHatPhaseA >= 1.0f)
    openHatPhaseA -= 1.0f;
  openHatPhaseB += 6500.0f * invSampleRate;
  if (openHatPhaseB >= 1.0f)
    openHatPhaseB -= 1.0f;
  float tone =
    (Wavetable::lookupSine((uint32_t)(openHatPhaseA * kPhaseToUint32)) + Wavetable::lookupSine((uint32_t)(openHatPhaseB * kPhaseToUint32))) *
    0.5f * openHatToneEnv * openHatBrightness;

  float out = openHatHp * 0.45f + tone * 0.72f;
  out *= openHatEnvAmp * 0.52f * openHatAccentGain;
  return applyAccentDistortion(out, openHatAccentDistortion);
}

float TR909DrumSynthVoice::processMidTom() {
  if (!midTomActive)
    return 0.0f;

  midTomEnv *= 0.9989f;
  if (midTomEnv < 0.0003f) {
    midTomActive = false;
    return 0.0f;
  }

  float freq = 200.0f;
  midTomPhase += freq * invSampleRate;
  if (midTomPhase >= 1.0f)
    midTomPhase -= 1.0f;

  float tone = Wavetable::lookupSine((uint32_t)(midTomPhase * kPhaseToUint32));
  float slightNoise = frand() * 0.03f;
  float out = (tone * 0.92f + slightNoise) * midTomEnv * 0.8f * midTomAccentGain;
  return applyAccentDistortion(out, midTomAccentDistortion);
}

float TR909DrumSynthVoice::processHighTom() {
  if (!highTomActive)
    return 0.0f;

  highTomEnv *= 0.9988f;
  if (highTomEnv < 0.0003f) {
    highTomActive = false;
    return 0.0f;
  }

  float freq = 280.0f;
  highTomPhase += freq * invSampleRate;
  if (highTomPhase >= 1.0f)
    highTomPhase -= 1.0f;

  float tone = Wavetable::lookupSine((uint32_t)(highTomPhase * kPhaseToUint32));
  float slightNoise = frand() * 0.025f;
  float out = (tone * 0.9f + slightNoise) * highTomEnv * 0.78f * highTomAccentGain;
  return applyAccentDistortion(out, highTomAccentDistortion);
}

float TR909DrumSynthVoice::processRim() {
  if (!rimActive)
    return 0.0f;

  rimEnv *= 0.9975f;
  if (rimEnv < 0.00035f) {
    rimActive = false;
    return 0.0f;
  }

  rimPhase += 1200.0f * invSampleRate;
  if (rimPhase >= 1.0f)
    rimPhase -= 1.0f;
  float tone = Wavetable::lookupSine((uint32_t)(rimPhase * kPhaseToUint32));
  float click = (frand() * 0.5f + 0.5f) * rimEnv;
  float out = (tone * 0.6f + click) * rimEnv * 0.85f * rimAccentGain;
  return applyAccentDistortion(out, rimAccentDistortion);
}

float TR909DrumSynthVoice::processClap() {
  if (!clapActive)
    return 0.0f;

  clapEnv *= 0.9988f;
  clapTime += invSampleRate;
  if (clapEnv < 0.0002f) {
    clapActive = false;
    return 0.0f;
  }

  float bursts = 0.0f;
  // Time advances monotonically until the next trigger. Skip expired
  // bursts once, keeping the original floating-point window boundaries.
  constexpr float spacing = 0.006f;
  constexpr float length = 0.0008f;
  static constexpr float starts[] = {
      0.0f, spacing, 2 * spacing, 3 * spacing, 4 * spacing, 5 * spacing};
  while (clapBurst < sizeof(starts) / sizeof(starts[0])) {
    const float start = starts[clapBurst];
    if (clapTime < start) break;
    if (clapTime < start + length) {
      const float localT = (clapTime - start) / length;
      bursts += frand() * (1.0f - localT);
      break;
    }
    ++clapBurst;
  }

  float tail = 0.0f;
  if (clapTime >= 0.02f) {
    if (clapTailEnv <= 0.0f) clapTailEnv = 1.0f; // first entry
    clapTailEnv *= clapTailDecay;
    tail = frand() * clapTailEnv;
  }

  float out = clapBandpass.process(bursts + tail);
  out *= clapEnv * clapAccentGain;
  return applyAccentDistortion(out, clapAccentDistortion);
}

float TR909DrumSynthVoice::processCymbal() {
  if (!cymbalActive)
    return 0.0f;

  cymbalEnv *= 0.99935f;
  cymbalToneEnv *= 0.97f;
  if (cymbalEnv < 0.00025f) {
    cymbalActive = false;
    return 0.0f;
  }

  float n = frand();
  float alpha = 0.955f;
  cymbalHp = alpha * (cymbalHp + n - cymbalPrev);
  cymbalPrev = n;

  cymbalPhaseA += 6400.0f * invSampleRate;
  if (cymbalPhaseA >= 1.0f)
    cymbalPhaseA -= 1.0f;
  cymbalPhaseB += 9800.0f * invSampleRate;
  if (cymbalPhaseB >= 1.0f)
    cymbalPhaseB -= 1.0f;
  float tone =
    (Wavetable::lookupSine((uint32_t)(cymbalPhaseA * kPhaseToUint32)) + Wavetable::lookupSine((uint32_t)(cymbalPhaseB * kPhaseToUint32))) *
    0.5f * cymbalToneEnv * cymbalBrightness;

  float out = cymbalHp * 0.55f + tone * 1.05f;
  out *= cymbalEnv * cymbalAccentGain;
  return applyAccentDistortion(out, cymbalAccentDistortion);
}

const Parameter& TR909DrumSynthVoice::parameter(DrumParamId id) const {
  return params[static_cast<int>(id)];
}

void TR909DrumSynthVoice::setParameter(DrumParamId id, float value) {
  params[static_cast<int>(id)].setValue(value);
}

TR606DrumSynthVoice::TR606DrumSynthVoice(float sampleRate)
  : sampleRate(sampleRate),
    invSampleRate(0.0f) {
  setSampleRate(sampleRate);
  reset();
}

void TR606DrumSynthVoice::reset() {
  kickPhase = 0.0f;
  kickAmpEnv = 0.0f;
  kickFmEnv = 0.0f;
  kickActive = false;
  kickAmpDecay = decayCoeff(0.180f);
  kickFmDecay = decayCoeff(0.012f);

  snareTonePhaseA = 0.0f;
  snareTonePhaseB = 0.0f;
  snareToneEnv = 0.0f;
  snareNoiseEnv = 0.0f;
  snareActive = false;
  snareToneDecay = decayCoeff(0.075f);
  snareNoiseDecay = decayCoeff(0.115f);
  snareNoiseLp.reset();
  snareNoiseLpCoeff = onePoleCoeff(2200.0f);

  midTomPhase = 0.0f;
  midTomAmpEnv = 0.0f;
  midTomFmEnv = 0.0f;
  midTomActive = false;
  midTomAmpDecay = decayCoeff(0.120f);
  midTomFmDecay = decayCoeff(0.010f);

  highTomPhase = 0.0f;
  highTomAmpEnv = 0.0f;
  highTomFmEnv = 0.0f;
  highTomActive = false;
  highTomAmpDecay = decayCoeff(0.095f);
  highTomFmDecay = decayCoeff(0.009f);

  hatEnv = 0.0f;
  openHatEnv = 0.0f;
  hatActive = false;
  openHatActive = false;
  hatDecay = decayCoeff(0.040f);
  openHatDecay = decayCoeff(0.280f);
  hatNoiseLp.reset();
  hatMetalLp.reset();
  hatNoiseLpCoeff = onePoleCoeff(8000.0f);
  hatMetalLpCoeff = onePoleCoeff(6000.0f);

  rimActive = cymbalActive = false;
  rimCymbal = percCymbal = {};

  accentEnv = 0.35f;
  accentDecay = decayCoeff(0.110f);

  for (int i = 0; i < 6; ++i) {
    metalPhases[i] = 0.0f;
  }
  metalSignal = 0.0f;

  params[static_cast<int>(DrumParamId::MainVolume)] =
    Parameter("vol", "", 0.0f, 1.0f, 0.8f, 1.0f / 128);

  updateHatFilters(accentEnv);
  updateCymbalFilter(accentEnv, rimCymbal.filter);
  updateCymbalFilter(accentEnv, percCymbal.filter);
}

void TR606DrumSynthVoice::setSampleRate(float sampleRateHz) {
  if (sampleRateHz <= 0.0f) sampleRateHz = 44100.0f;
  sampleRate = sampleRateHz;
  invSampleRate = 1.0f / sampleRate;
  lofi.setSampleRate(sampleRate);
  kickAmpDecay = decayCoeff(0.180f);
  kickFmDecay = decayCoeff(0.012f);
  snareToneDecay = decayCoeff(0.075f);
  snareNoiseDecay = decayCoeff(0.115f);
  snareNoiseLpCoeff = onePoleCoeff(2200.0f);
  midTomAmpDecay = decayCoeff(0.120f);
  midTomFmDecay = decayCoeff(0.010f);
  highTomAmpDecay = decayCoeff(0.095f);
  highTomFmDecay = decayCoeff(0.009f);
  hatDecay = decayCoeff(0.040f);
  openHatDecay = decayCoeff(0.280f);
  hatNoiseLpCoeff = onePoleCoeff(8000.0f);
  hatMetalLpCoeff = onePoleCoeff(6000.0f);
  rimCymbal.decay = percCymbal.decay = decayCoeff(0.600f);
  accentDecay = decayCoeff(0.110f);
  updateHatFilters(accentEnv);
  updateCymbalFilter(accentEnv, rimCymbal.filter);
  updateCymbalFilter(accentEnv, percCymbal.filter);
}

void TR606DrumSynthVoice::beginSample() {
  accentEnv *= accentDecay;
  // The six-oscillator metal bank only feeds the hats and the cymbal: running
  // it on every sample while they are silent made the 606 the costliest kit.
  if (hatActive || openHatActive || rimActive || cymbalActive) updateMetalBank();
}

void TR606DrumSynthVoice::triggerKick(bool accent, uint8_t velocity) {
  setAccent(accent);
  float vel = velocity / 100.0f;
  kickActive = true;
  kickPhase = 0.0f;
  kickAmpEnv = (1.0f + accentEnv * 0.7f) * vel;
  kickFmEnv = 1.0f + accentEnv * 0.4f;
}

void TR606DrumSynthVoice::triggerSnare(bool accent, uint8_t velocity) {
  setAccent(accent);
  float vel = velocity / 100.0f;
  snareActive = true;
  snareToneEnv = (1.0f + accentEnv * 0.4f) * vel;
  snareNoiseEnv = (1.0f + accentEnv * 0.8f) * vel;
  snareTonePhaseA = 0.0f;
  snareTonePhaseB = 0.0f;
}

void TR606DrumSynthVoice::triggerHat(bool accent, uint8_t velocity) {
  setAccent(accent);
  float vel = velocity / 100.0f;
  hatActive = true;
  hatEnv = (1.0f + accentEnv * 0.6f) * vel;
  updateHatFilters(accentEnv);
  openHatEnv *= 0.25f;
}

void TR606DrumSynthVoice::triggerOpenHat(bool accent, uint8_t velocity) {
  setAccent(accent);
  float vel = velocity / 100.0f;
  openHatActive = true;
  openHatEnv = (1.0f + accentEnv * 0.6f) * vel;
  updateHatFilters(accentEnv);
}

void TR606DrumSynthVoice::triggerMidTom(bool accent, uint8_t velocity) {
  setAccent(accent);
  float vel = velocity / 100.0f;
  midTomActive = true;
  midTomPhase = 0.0f;
  midTomAmpEnv = (1.0f + accentEnv * 0.5f) * vel;
  midTomFmEnv = 1.0f;
}

void TR606DrumSynthVoice::triggerHighTom(bool accent, uint8_t velocity) {
  setAccent(accent);
  float vel = velocity / 100.0f;
  highTomActive = true;
  highTomPhase = 0.0f;
  highTomAmpEnv = (1.0f + accentEnv * 0.5f) * vel;
  highTomFmEnv = 1.0f;
}

void TR606DrumSynthVoice::triggerRim(bool accent, uint8_t velocity) {
  rimActive = true;
  startCymbal(rimCymbal, accent, velocity);
}

void TR606DrumSynthVoice::triggerCymbal(bool accent, uint8_t velocity) {
  cymbalActive = true;
  startCymbal(percCymbal, accent, velocity);
}

void TR606DrumSynthVoice::startCymbal(CymbalState& state, bool accent, uint8_t velocity) {
  setAccent(accent);
  float vel = velocity / 100.0f;
  state.env = (1.0f + accentEnv * 0.5f) * vel;
  state.decay = decayCoeff(0.600f * (1.0f + accentEnv * 0.5f));
  updateCymbalFilter(accentEnv, state.filter);
}

void TR606DrumSynthVoice::triggerClap(bool accent, uint8_t velocity) {
  setAccent(accent);
}

float TR606DrumSynthVoice::processKick() {
  if (!kickActive)
    return 0.0f;

  kickAmpEnv *= kickAmpDecay;
  kickFmEnv *= kickFmDecay;
  if (kickAmpEnv < 0.0003f) {
    kickActive = false;
    return 0.0f;
  }

  float baseFreq = 58.0f;
  float fmHz = 120.0f * kickFmEnv;
  kickPhase += (baseFreq + fmHz) * invSampleRate;
  if (kickPhase >= 1.0f) kickPhase -= 1.0f;

  float out = Wavetable::lookupSine((uint32_t)(kickPhase * kPhaseToUint32)) * kickAmpEnv;
  return out;
}

float TR606DrumSynthVoice::processSnare() {
  if (!snareActive)
    return 0.0f;

  snareToneEnv *= snareToneDecay;
  snareNoiseEnv *= snareNoiseDecay;
  if (snareNoiseEnv < 0.0002f) {
    snareActive = false;
    return 0.0f;
  }

  snareTonePhaseA += 180.0f * invSampleRate;
  if (snareTonePhaseA >= 1.0f) snareTonePhaseA -= 1.0f;
  snareTonePhaseB += 330.0f * invSampleRate;
  if (snareTonePhaseB >= 1.0f) snareTonePhaseB -= 1.0f;

  float tone =
    (Wavetable::lookupSine((uint32_t)(snareTonePhaseA * kPhaseToUint32)) +
     Wavetable::lookupSine((uint32_t)(snareTonePhaseB * kPhaseToUint32))) * 0.5f * snareToneEnv;

  float noise = frand();
  snareNoiseLp.a = snareNoiseLpCoeff;
  float noiseHp = noise - snareNoiseLp.process(noise);
  float noiseOut = noiseHp * snareNoiseEnv;

  return tone * 0.45f + noiseOut * 0.55f;
}

float TR606DrumSynthVoice::processHat() {
  if (!hatActive)
    return 0.0f;

  hatEnv *= hatDecay;
  if (hatEnv < 0.0002f) {
    hatActive = false;
    return 0.0f;
  }

  float noise = frand();
  hatNoiseLp.a = hatNoiseLpCoeff;
  float noiseHp = noise - hatNoiseLp.process(noise);
  hatMetalLp.a = hatMetalLpCoeff;
  float metalHp = metalSignal - hatMetalLp.process(metalSignal);

  float out = (noiseHp * 0.6f + metalHp * 0.4f) * hatEnv;
  return out;
}

float TR606DrumSynthVoice::processOpenHat() {
  if (!openHatActive)
    return 0.0f;

  openHatEnv *= openHatDecay;
  if (openHatEnv < 0.0002f) {
    openHatActive = false;
    return 0.0f;
  }

  float noise = frand();
  hatNoiseLp.a = hatNoiseLpCoeff;
  float noiseHp = noise - hatNoiseLp.process(noise);
  hatMetalLp.a = hatMetalLpCoeff;
  float metalHp = metalSignal - hatMetalLp.process(metalSignal);

  float out = (noiseHp * 0.6f + metalHp * 0.4f) * openHatEnv;
  return out;
}

float TR606DrumSynthVoice::processMidTom() {
  if (!midTomActive)
    return 0.0f;

  midTomAmpEnv *= midTomAmpDecay;
  midTomFmEnv *= midTomFmDecay;
  if (midTomAmpEnv < 0.0002f) {
    midTomActive = false;
    return 0.0f;
  }

  float baseFreq = 110.0f * (1.0f + accentEnv * 0.07f);
  float fmHz = 60.0f * midTomFmEnv;
  midTomPhase += (baseFreq + fmHz) * invSampleRate;
  if (midTomPhase >= 1.0f) midTomPhase -= 1.0f;

  return Wavetable::lookupSine((uint32_t)(midTomPhase * kPhaseToUint32)) * midTomAmpEnv;
}

float TR606DrumSynthVoice::processHighTom() {
  if (!highTomActive)
    return 0.0f;

  highTomAmpEnv *= highTomAmpDecay;
  highTomFmEnv *= highTomFmDecay;
  if (highTomAmpEnv < 0.0002f) {
    highTomActive = false;
    return 0.0f;
  }

  float baseFreq = 170.0f * (1.0f + accentEnv * 0.07f);
  float fmHz = 70.0f * highTomFmEnv;
  highTomPhase += (baseFreq + fmHz) * invSampleRate;
  if (highTomPhase >= 1.0f) highTomPhase -= 1.0f;

  return Wavetable::lookupSine((uint32_t)(highTomPhase * kPhaseToUint32)) * highTomAmpEnv;
}

float TR606DrumSynthVoice::processRim() {
  return renderCymbal(rimCymbal, rimActive);
}

float TR606DrumSynthVoice::processCymbal() {
  return renderCymbal(percCymbal, cymbalActive);
}

inline __attribute__((always_inline)) float TR606DrumSynthVoice::renderCymbal(
    CymbalState& state, bool& active) {
  if (!active) return 0.0f;
  state.env *= state.decay;
  if (state.env < 0.0002f) {
    active = false;
    return 0.0f;
  }
  float clipped = fast_tanh(metalSignal * 1.6f);
  return state.filter.process(clipped) * state.env * 0.55f;
}

float TR606DrumSynthVoice::processClap() {
  return 0.0f;
}

const Parameter& TR606DrumSynthVoice::parameter(DrumParamId id) const {
  return params[static_cast<int>(id)];
}

void TR606DrumSynthVoice::setParameter(DrumParamId id, float value) {
  params[static_cast<int>(id)].setValue(value);
}

inline __attribute__((always_inline)) float TR606DrumSynthVoice::frand() {
  noiseState_ = noiseState_ * 1664525u + 1013904223u;
  return ((noiseState_ >> 16) & 0x7FFF) / 16384.0f - 1.0f;
}

float TR606DrumSynthVoice::decayCoeff(float timeSeconds) const {
  return expf(-1.0f / (timeSeconds * sampleRate));
}

float TR606DrumSynthVoice::onePoleCoeff(float cutoffHz) const {
  float omega = 2.0f * 3.14159265f * cutoffHz * invSampleRate;
  return 1.0f - expf(-omega);
}

void TR606DrumSynthVoice::setAccent(bool accent) {
  accentEnv = accent ? 1.0f : 0.35f;
}

void TR606DrumSynthVoice::updateMetalBank() {
  // Six square waves have only seven exact mean levels. Counting the
  // positive phases avoids a software float divide on every active frame.
  static constexpr float levels[] = {
      -1.0f, -4.0f / 6, -2.0f / 6, 0.0f, 2.0f / 6, 4.0f / 6, 1.0f};
  unsigned positive = 0;
  for (int i = 0; i < 6; ++i) {
    metalPhases[i] += metalFreqs[i] * invSampleRate;
    if (metalPhases[i] >= 1.0f)
      metalPhases[i] -= 1.0f;
    positive += metalPhases[i] < 0.5f;
  }
  metalSignal = levels[positive];
}

void TR606DrumSynthVoice::updateHatFilters(float accent) {
  float noiseCutoff = 8000.0f * (1.0f + 0.4f * accent);
  float metalCutoff = 6000.0f * (1.0f + 0.4f * accent);
  hatNoiseLpCoeff = onePoleCoeff(noiseCutoff);
  hatMetalLpCoeff = onePoleCoeff(metalCutoff);
}

void TR606DrumSynthVoice::updateCymbalFilter(float accent, Biquad& filter) {
  float freq = 6200.0f * (1.0f + 0.10f * accent);
  const float maxFreq = sampleRate * 0.40f;
  if (freq > maxFreq) freq = maxFreq;
  float q = 0.70f;
  float w0 = 2.0f * 3.14159265f * freq * invSampleRate;
  float alpha = sinf(w0) / (2.0f * q);
  float cosw = cosf(w0);

  float b0 = alpha;
  float b1 = 0.0f;
  float b2 = -alpha;
  float a0 = 1.0f + alpha;
  float a1 = -2.0f * cosw;
  float a2 = 1.0f - alpha;

  filter.a0 = b0 / a0;
  filter.a1 = b1 / a0;
  filter.a2 = b2 / a0;
  filter.b1 = a1 / a0;
  filter.b2 = a2 / a0;
}

// -----------------------------------------------------------------------------
// CR-78 Implementation
// -----------------------------------------------------------------------------

CR78DrumSynthVoice::CR78DrumSynthVoice(float sampleRate) : sampleRate(sampleRate) {
  setSampleRate(sampleRate);
  reset();
}

void CR78DrumSynthVoice::reset() {
  kickEnv = 0.0f; kickPhase = 0.0f;
  snareEnv = 0.0f; snareNoiseEnv = 0.0f;
  hatEnv = 0.0f;
  for(int i=0; i<4; i++) hatMetalPhase[i] = 0.0f;
  for(int i=0; i<2; i++) { tomEnv[i] = 0.0f; tomPhase[i] = 0.0f; }
  rimEnv = 0.0f; rimPhase = 0.0f;
  clapEnv = 0.0f; 
  cymbalEnv = 0.0f; cymbalPhase = 0.0f;
  cymbalActive = false;
  
  params[static_cast<int>(DrumParamId::MainVolume)] = Parameter("vol", "", 0.0f, 1.0f, 0.8f, 1.0f/128);
}

void CR78DrumSynthVoice::setSampleRate(float sr) {
  if (sr <= 0) sr = 44100.0f;
  sampleRate = sr;
  lofi.setSampleRate(sr);

  decay30ms = decayCoef(30.0f);
  decay50ms = decayCoef(50.0f);
  decay60ms = decayCoef(60.0f);
  decay100ms = decayCoef(100.0f);
  decay120ms = decayCoef(120.0f);
  decay150ms = decayCoef(150.0f);
  decay200ms = decayCoef(200.0f);
  decay700ms = decayCoef(700.0f);
  midTomStep = 150.0f / sampleRate;
  highTomStep = 220.0f / sampleRate;
  rimStep = 1800.0f / sampleRate;
  constexpr float freqs[] = {300.0f, 450.0f, 800.0f, 1100.0f};
  for (int i = 0; i < 4; ++i) hatStep[i] = freqs[i] / sampleRate;
}

float CR78DrumSynthVoice::decayCoef(float ms) {
  return expf(-1.0f / (ms * 0.001f * sampleRate));
}

float CR78DrumSynthVoice::lcgFrand() {
  noiseState = noiseState * 1664525u + 1013904223u;
  return ((noiseState >> 16) & 0x7FFF) / 16384.0f - 1.0f;
}

const Parameter& CR78DrumSynthVoice::parameter(DrumParamId id) const { return params[static_cast<int>(id)]; }
void CR78DrumSynthVoice::setParameter(DrumParamId id, float value) { params[static_cast<int>(id)].setValue(value); }

void CR78DrumSynthVoice::triggerKick(bool accent, uint8_t velocity) {
  kickEnv = (velocity / 127.0f) * (accent ? 1.0f : 0.8f);
  kickPhase = 0.0f; 
}

float CR78DrumSynthVoice::processKick() {
  if (kickEnv < 0.001f) return 0.0f;
  kickEnv *= decay200ms;
  
  float freq = 55.0f * (1.0f + kickEnv * 0.5f);
  kickPhase += freq / sampleRate;
  if(kickPhase >= 1.0f) kickPhase -= 1.0f;
  
  float out = Wavetable::lookupSine((uint32_t)(kickPhase * kPhaseToUint32)) * kickEnv;
  return lofiEnabled ? lofi.process(out, KICK) : out;
}

void CR78DrumSynthVoice::triggerSnare(bool accent, uint8_t velocity) {
  float v = velocity/127.0f;
  snareEnv = v;
  snareNoiseEnv = v * 0.8f;
}

float CR78DrumSynthVoice::processSnare() {
  if (snareEnv < 0.001f && snareNoiseEnv < 0.001f) return 0.0f;
  snareEnv *= decay100ms;
  snareNoiseEnv *= decay200ms;
  
  float noise = lcgFrand() * snareNoiseEnv;
  static float lastNoise = 0;
  float hp_noise = noise - lastNoise;
  lastNoise = noise;
  
  return lofiEnabled ? lofi.process(hp_noise, SNARE) : hp_noise;
}

void CR78DrumSynthVoice::triggerHat(bool accent, uint8_t velocity) {
  hatEnv = (velocity/127.0f) * 0.7f;
}
void CR78DrumSynthVoice::triggerOpenHat(bool accent, uint8_t velocity) {
  hatEnv = (velocity/127.0f) * 0.9f; 
}

float CR78DrumSynthVoice::processHat() {
  if (hatEnv < 0.001f) return 0.0f;
  hatEnv *= decay50ms;
  
  float sig = 0.0f;
  for(int i=0; i<4; i++) {
    hatMetalPhase[i] += hatStep[i];
    if(hatMetalPhase[i] >= 1.0f) hatMetalPhase[i] -= 1.0f;
    sig += (hatMetalPhase[i] > 0.5f ? 1.0f : -1.0f);
  }
  
  static float hpVal = 0;
  float out = sig - hpVal;
  hpVal = sig;
  
  return lofiEnabled ? lofi.process(out * hatEnv * 0.2f, CLOSED_HAT) : out * hatEnv * 0.2f;
}
float CR78DrumSynthVoice::processOpenHat() { return processHat(); }

void CR78DrumSynthVoice::triggerMidTom(bool accent, uint8_t velocity) { tomEnv[0] = velocity/127.0f; tomPhase[0] = 0.0f; }
void CR78DrumSynthVoice::triggerHighTom(bool accent, uint8_t velocity) { tomEnv[1] = velocity/127.0f; tomPhase[1] = 0.0f; }

float CR78DrumSynthVoice::processMidTom() {
  if (tomEnv[0] < 0.001f) return 0.0f;
  tomEnv[0] *= decay150ms;
  tomPhase[0] += midTomStep;
  if(tomPhase[0] >= 1.0f) tomPhase[0] -= 1.0f;
  float out = Wavetable::lookupSine((uint32_t)(tomPhase[0] * kPhaseToUint32)) * tomEnv[0];
  return lofiEnabled ? lofi.process(out, MID_TOM) : out;
}
float CR78DrumSynthVoice::processHighTom() {
  if (tomEnv[1] < 0.001f) return 0.0f;
  tomEnv[1] *= decay120ms;
  tomPhase[1] += highTomStep;
  if(tomPhase[1] >= 1.0f) tomPhase[1] -= 1.0f;
  float out = Wavetable::lookupSine((uint32_t)(tomPhase[1] * kPhaseToUint32)) * tomEnv[1];
  return lofiEnabled ? lofi.process(out, HIGH_TOM) : out;
}

void CR78DrumSynthVoice::triggerRim(bool accent, uint8_t velocity) { rimEnv = velocity/127.0f; }
float CR78DrumSynthVoice::processRim() {
  if (rimEnv < 0.001f) return 0.0f;
  rimEnv *= decay30ms;
  float val = Wavetable::lookupSine((uint32_t)(rimPhase * kPhaseToUint32)) * rimEnv;
  rimPhase += rimStep;
  if (rimPhase >= 1.0f) rimPhase -= 1.0f;
  return lofiEnabled ? lofi.process(val, RIM) : val;
}

void CR78DrumSynthVoice::triggerClap(bool accent, uint8_t velocity) { clapEnv = velocity/127.0f; }
float CR78DrumSynthVoice::processClap() {
  if (clapEnv < 0.001f) return 0.0f;
  clapEnv *= decay60ms;
  float noise = lcgFrand();
  float scrap =  Wavetable::lookupSine((uint32_t)(rimPhase * 0.1f * kPhaseToUint32)); 
  return noise * clapEnv * (scrap * 0.5f + 0.5f);
}

void CR78DrumSynthVoice::triggerCymbal(bool accent, uint8_t velocity) {
  cymbalActive = true;
  cymbalEnv = velocity/127.0f;
}
float CR78DrumSynthVoice::processCymbal() {
  if (cymbalEnv < 0.001f) {
    cymbalActive = false;
    return 0.0f;
  }
  cymbalEnv *= decay700ms;
  float out = (lcgFrand() + (hatMetalPhase[0] > 0.5f ? 0.5f : -0.5f)) * 0.5f; 
  return out * cymbalEnv * 0.3f;
}


// -----------------------------------------------------------------------------
// KPR-77 Implementation
// -----------------------------------------------------------------------------

KPR77DrumSynthVoice::KPR77DrumSynthVoice(float sampleRate) : sampleRate(sampleRate) {
  setSampleRate(sampleRate);
  reset();
}

void KPR77DrumSynthVoice::reset() {
  kickEnv=0; kickPhase=0;
  snareEnva=0; snareEnvb=0;
  hatEnv=0;
  tomEnv[0]=0; tomEnv[1]=0;
  clapEnv=0; clapState=0; clapPulseTimer=0;
  cymbalActive = false;
  cymbalEnv = cymbalLp = 0.0f;
  
  params[static_cast<int>(DrumParamId::MainVolume)] = Parameter("vol", "", 0.0f, 1.0f, 0.8f, 1.0f/128);
}
void KPR77DrumSynthVoice::setSampleRate(float sr) { 
  if(sr<=0) sr=44100; 
  sampleRate=sr; 
  lofi.setSampleRate(sr);

  decay50ms = decayCoef(50.0f);
  decay120ms = decayCoef(120.0f);
  decay150ms = decayCoef(150.0f);
  decay180ms = decayCoef(180.0f);
  decay200ms = decayCoef(200.0f);
  decay250ms = decayCoef(250.0f);
  cymbalDecay = decayCoef(700.0f);
  snareStep = 180.0f / sampleRate;
  highTomStep = 150.0f / sampleRate;
}
float KPR77DrumSynthVoice::decayCoef(float ms) { return expf(-1.0f / (ms * 0.001f * sampleRate)); }
float KPR77DrumSynthVoice::lcgFrand() {
  noiseState = noiseState * 1664525u + 1013904223u;
  return ((noiseState >> 16) & 0x7FFF) / 16384.0f - 1.0f;
}

const Parameter& KPR77DrumSynthVoice::parameter(DrumParamId id) const { return params[static_cast<int>(id)]; }
void KPR77DrumSynthVoice::setParameter(DrumParamId id, float value) { params[static_cast<int>(id)].setValue(value); }

void KPR77DrumSynthVoice::triggerKick(bool accent, uint8_t velocity) {
  kickEnv = (velocity/127.0f);
  kickPhase = 0.0f;
}
float KPR77DrumSynthVoice::processKick() {
  if(kickEnv < 0.001f) return 0.0f;
  kickEnv *= decay250ms;
  kickPhase += (50.0f + kickEnv * 20.0f) / sampleRate;
  if(kickPhase>=1.0f) kickPhase-=1.0f;
  float out = Wavetable::lookupSine((uint32_t)(kickPhase*kPhaseToUint32)) * kickEnv;
  if(out > 0.8f) out = 0.8f; if(out < -0.8f) out = -0.8f;
  return lofiEnabled ? lofi.process(out, KICK) : out;
}

void KPR77DrumSynthVoice::triggerSnare(bool accent, uint8_t velocity) {
  snareEnva = (velocity/127.0f); 
  snareEnvb = snareEnva;         
}
float KPR77DrumSynthVoice::processSnare() {
  if(snareEnva < 0.001f && snareEnvb < 0.001f) return 0.0f;
  snareEnva *= decay120ms;
  snareEnvb *= decay200ms;
  
  static float ph = 0;
  ph += snareStep;
  if(ph>=1.0f) ph-=1.0f;
  float tone = Wavetable::lookupSine((uint32_t)(ph * kPhaseToUint32)) * snareEnva;
  float noise = lcgFrand() * snareEnvb;
  return (tone*0.4f + noise*0.6f);
}

void KPR77DrumSynthVoice::triggerHat(bool accent, uint8_t velocity) { hatEnv = velocity/127.0f; }
void KPR77DrumSynthVoice::triggerOpenHat(bool accent, uint8_t velocity) { hatEnv = velocity/127.0f * 1.5f; }
float KPR77DrumSynthVoice::processHat() {
  if (hatEnv < 0.001f) return 0.0f;
  hatEnv *= decay50ms;
  return lcgFrand() * hatEnv * 0.3f; 
}
float KPR77DrumSynthVoice::processOpenHat() {
   if (hatEnv < 0.001f) return 0.0f;
   hatEnv *= decay200ms;
   return lcgFrand() * hatEnv * 0.3f;
}

void KPR77DrumSynthVoice::triggerMidTom(bool accent, uint8_t velocity) { tomEnv[0] = velocity/127.0f; }
void KPR77DrumSynthVoice::triggerHighTom(bool accent, uint8_t velocity) { tomEnv[1] = velocity/127.0f; }
float KPR77DrumSynthVoice::processMidTom() {
  if (tomEnv[0] < 0.001f) return 0.0f;
  tomEnv[0] *= decay180ms;
  tomPhase[0] += (100.0f - tomEnv[0] * 10.0f) / sampleRate;
  if(tomPhase[0]>=1.0f) tomPhase[0]-=1.0f;
  return Wavetable::lookupSine((uint32_t)(tomPhase[0]*kPhaseToUint32)) * tomEnv[0];
}
float KPR77DrumSynthVoice::processHighTom() {
  if (tomEnv[1] < 0.001f) return 0.0f;
  tomEnv[1] *= decay150ms;
  tomPhase[1] += highTomStep;
  if(tomPhase[1]>=1.0f) tomPhase[1]-=1.0f;
  return Wavetable::lookupSine((uint32_t)(tomPhase[1]*kPhaseToUint32)) * tomEnv[1];
}

void KPR77DrumSynthVoice::triggerClap(bool accent, uint8_t velocity) {
  clapEnv = velocity/127.0f;
  clapState = 0; 
  clapPulseTimer = 0.0f;
}
float KPR77DrumSynthVoice::processClap() {
  if(clapEnv < 0.001f) return 0.0f;
  
  clapEnv *= decay180ms;
  float noise = lcgFrand();
  static float bp = 0;
  bp += 0.4f * (noise - bp);
  return bp * clapEnv * 1.5f; 
}
float KPR77DrumSynthVoice::processRim() { return 0.0f; } 
void KPR77DrumSynthVoice::triggerRim(bool a, uint8_t v) {}
// The two hats share an envelope on this kit. Keep the longer cymbal
// independent so a closed hat cannot silence it.
void KPR77DrumSynthVoice::triggerCymbal(bool accent, uint8_t velocity) {
  cymbalActive = true;
  cymbalEnv = velocity / 127.0f * (accent ? 1.3f : 1.0f);
}

float KPR77DrumSynthVoice::processCymbal() {
  if (cymbalEnv < 0.001f) {
    cymbalActive = false;
    return 0.0f;
  }
  cymbalEnv *= cymbalDecay;
  const float noise = lcgFrand();
  cymbalLp += 0.45f * (noise - cymbalLp);
  const float out = (noise - cymbalLp) * cymbalEnv * 0.65f;
  return lofiEnabled ? lofi.process(out, CYMBAL) : out;
}


// -----------------------------------------------------------------------------
// SP-12 Implementation (12-bit PCM)
// -----------------------------------------------------------------------------

// The SP-12 samples are flash data (src/dsp/sp12_drum_rom_tables.h), generated
// from drum_wave_rom_generator.h; nothing is built at boot.

SP12DrumSynthVoice::SP12DrumSynthVoice(float sampleRate) : sampleRate(sampleRate) {
  setSampleRate(sampleRate);
  reset();
}

void SP12DrumSynthVoice::reset() {
  cymbalActive = false;
  for(int i=0; i<9; i++) {
    voices[i].curPos = -1;
  }
  params[static_cast<int>(DrumParamId::MainVolume)] = Parameter("vol", "", 0.0f, 1.0f, 0.8f, 1.0f/128);
}

void SP12DrumSynthVoice::setSampleRate(float sr) {
  sampleRate = sr;
  lofi.setSampleRate(sr);
  float pcmRate = 27500.0f; // Standard SP-12 PCM rate (approx)
  float inc = pcmRate / sr;
  for (int i = 0; i < 9; i++) voices[i].increment = inc;
}

const Parameter& SP12DrumSynthVoice::parameter(DrumParamId id) const { return params[static_cast<int>(id)]; }
void SP12DrumSynthVoice::setParameter(DrumParamId id, float value) { params[static_cast<int>(id)].setValue(value); }

static inline float vel01(uint8_t v) {
  float x = v * (1.0f / 100.0f);
  if (x < 0.0f) x = 0.0f;
  if (x > 1.0f) x = 1.0f;
  return x;
}

static inline float dac12_fast(float x) {
  if (x >  1.0f) x =  1.0f;
  if (x < -1.0f) x = -1.0f;
  int q = (int)(x * 2047.0f + (x >= 0.0f ? 0.5f : -0.5f));
  if (q >  2047) q =  2047;
  if (q < -2048) q = -2048;
  return (float)q * (1.0f / 2047.0f);
}

float SP12DrumSynthVoice::processPCM(int idx) {
  VG& v = voices[idx];
  if (v.curPos < 0 || !v.curData) return 0.0f;
  
  int p = (int)v.phase;
  if (p >= v.curLen) {
    v.curPos = -1;
    return 0.0f;
  }
  
  float samp = v.curData[p] / 128.0f;
  v.phase += v.increment;
  
  // Apply per-voice reconstruction filter (approx 8kHz at 44.1k)
  // SP-12 has 12-bit DAC then fixed analog filtering.
  float q = dac12_fast(samp);
  v.reconLP += 0.6f * (q - v.reconLP);
  
  return v.reconLP * v.volume;
}

void SP12DrumSynthVoice::triggerKick(bool accent, uint8_t velocity) {
  voices[KICK].curData = SP12Rom::kKick; voices[KICK].curLen = 2000; voices[KICK].phase=0; voices[KICK].curPos=0; voices[KICK].volume = vel01(velocity);
  voices[KICK].reconLP = 0.0f;
}
void SP12DrumSynthVoice::triggerSnare(bool accent, uint8_t velocity) {
  voices[SNARE].curData = SP12Rom::kSnare; voices[SNARE].curLen = 2000; voices[SNARE].phase=0; voices[SNARE].curPos=0; voices[SNARE].volume = vel01(velocity);
  voices[SNARE].reconLP = 0.0f;
}
void SP12DrumSynthVoice::triggerHat(bool accent, uint8_t velocity) {
  voices[CLOSED_HAT].curData = SP12Rom::kHat; voices[CLOSED_HAT].curLen = 1000; voices[CLOSED_HAT].phase=0; voices[CLOSED_HAT].curPos=0; voices[CLOSED_HAT].volume = vel01(velocity);
  voices[CLOSED_HAT].reconLP = 0.0f;
}
void SP12DrumSynthVoice::triggerOpenHat(bool accent, uint8_t velocity) {
   voices[OPEN_HAT].curData = SP12Rom::kHat; voices[OPEN_HAT].curLen = 1000; voices[OPEN_HAT].phase=0; voices[OPEN_HAT].curPos=0; voices[OPEN_HAT].volume = vel01(velocity);
   voices[OPEN_HAT].reconLP = 0.0f;
}
void SP12DrumSynthVoice::triggerClap(bool accent, uint8_t velocity) {
  voices[CLAP].curData = SP12Rom::kClap; voices[CLAP].curLen = 3000; voices[CLAP].phase=0; voices[CLAP].curPos=0; voices[CLAP].volume = vel01(velocity);
  voices[CLAP].reconLP = 0.0f;
}
void SP12DrumSynthVoice::triggerMidTom(bool a, uint8_t v) {
  voices[MID_TOM].curData = SP12Rom::kKick; voices[MID_TOM].curLen = 2000; voices[MID_TOM].phase=0; voices[MID_TOM].curPos=0; voices[MID_TOM].volume = vel01(v) * 0.8f;
  voices[MID_TOM].reconLP = 0.0f;
}
void SP12DrumSynthVoice::triggerHighTom(bool a, uint8_t v) {
  voices[HIGH_TOM].curData = SP12Rom::kKick; voices[HIGH_TOM].curLen = 2000; voices[HIGH_TOM].phase=0; voices[HIGH_TOM].curPos=0; voices[HIGH_TOM].volume = vel01(v) * 0.7f;
  voices[HIGH_TOM].reconLP = 0.0f;
}
void SP12DrumSynthVoice::triggerRim(bool a, uint8_t v) {
  voices[RIM].curData = SP12Rom::kSnare; voices[RIM].curLen = 1000; voices[RIM].phase=0; voices[RIM].curPos=0; voices[RIM].volume = vel01(v) * 0.6f;
  voices[RIM].reconLP = 0.0f;
}
void SP12DrumSynthVoice::triggerCymbal(bool a, uint8_t v) {
  cymbalActive = true;
  voices[CYMBAL].curData = SP12Rom::kHat; voices[CYMBAL].curLen = 1000; voices[CYMBAL].phase=0; voices[CYMBAL].curPos=0; voices[CYMBAL].volume = vel01(v) * 1.2f;
  voices[CYMBAL].reconLP = 0.0f;
}

float SP12DrumSynthVoice::processKick() { return processPCM(KICK); }
float SP12DrumSynthVoice::processSnare() { return processPCM(SNARE); }
float SP12DrumSynthVoice::processHat() { return processPCM(CLOSED_HAT); }
float SP12DrumSynthVoice::processOpenHat() { return processPCM(OPEN_HAT); } 
float SP12DrumSynthVoice::processMidTom() { return processPCM(MID_TOM); }
float SP12DrumSynthVoice::processHighTom() { return processPCM(HIGH_TOM); }
float SP12DrumSynthVoice::processRim() { return processPCM(RIM); }
float SP12DrumSynthVoice::processClap() { return processPCM(CLAP); }
float SP12DrumSynthVoice::processCymbal() {
  const float sample = processPCM(CYMBAL);
  cymbalActive = voices[CYMBAL].curPos >= 0;
  return sample;
}
