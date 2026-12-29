#include "ay_synth_voice.h"
#include "chip_tuning.h"

#include <algorithm>
#include <cmath>

namespace {
inline float clamp01(float v) {
  if (v < 0.0f) return 0.0f;
  if (v > 1.0f) return 1.0f;
  return v;
}

inline float expDecayCoef(float sampleRate, float ms) {
  if (ms < 1.0f) ms = 1.0f;
  const float samples = sampleRate * (ms * 0.001f);
  return std::exp(-1.0f / samples);
}
} // namespace

AySynthVoice::AySynthVoice(float sampleRate) : sampleRate_(sampleRate) {
  static const char* const kEnvShapes[] = {"Hold", "Decay", "Pluck", "Gate"};

  params_[0] = Parameter("Noise", "", 0.0f, 1.0f, 0.10f, 1.0f / 64.0f);
  params_[1] = Parameter("Decay", "ms", 20.0f, 1500.0f, 220.0f, 10.0f);
  params_[2] = Parameter("Chorus", "", 0.0f, 1.0f, 0.20f, 1.0f / 64.0f);
  params_[3] = Parameter("Env", "", kEnvShapes, 4, 1);

  setSampleRate(sampleRate_);
  reset();
}

void AySynthVoice::reset() {
  phaseA_ = 0.0f;
  phaseB_ = 0.0f;
  phaseC_ = 0.0f;
  noisePhase_ = 0.0f;
  env_ = 0.0f;
  ampSlew_ = 0.0f;
  gate_ = false;
  lfsr_ = 0x1FFFFu;
  noiseSample_ = -1.0f;
}

void AySynthVoice::setSampleRate(float sampleRate) {
  if (sampleRate <= 0.0f) sampleRate = 44100.0f;
  sampleRate_ = sampleRate;
  slewStep_ = 1000.0f / sampleRate_;
  updateNoiseStep();
  updateToneSteps();
  updateEnvelope();
}

void AySynthVoice::startNote(float freqHz, bool /*accent*/, bool slideFlag, uint8_t velocity) {
  if (freqHz <= 0.0f) return;

  // Quantize against the PSG clock. The host sample rate only renders the
  // resulting oscillator and must not be reused as the AY master clock.
  freqHz_ = ChipTuning::quantizeAyToneFrequency(freqHz);
  updateToneSteps();

  gate_ = true;
  env_ = 1.0f;
  if (!slideFlag) ampSlew_ = 0.0f;
  velocityGain_ = std::clamp(static_cast<float>(velocity) / 127.0f, 0.05f, 1.0f);
}

void AySynthVoice::release() {
  gate_ = false;
}

// Preserve the original divisions, including rounding. Recalculate only
// when the corresponding pitch, patch setting or sample rate changes.
void AySynthVoice::updateToneSteps() {
  const float chorus = params_[2].value();
  const float detune = chorus * 0.018f;
  const float aHz = freqHz_;
  const float bHz = freqHz_ * (1.0f + detune);
  const float cHz = freqHz_ * (0.5f - detune * 0.25f);
  stepA_ = aHz / sampleRate_;
  stepB_ = bHz / sampleRate_;
  stepC_ = cHz / sampleRate_;
}

void AySynthVoice::updateNoiseStep() {
  noiseStep_ = (350.0f + params_[0].value() * 4500.0f) / sampleRate_;
}

void AySynthVoice::updateEnvelope() {
  const int shape = params_[3].optionIndex();
  hold_ = shape == 0;
  if (shape == 3) {
    decay_ = expDecayCoef(sampleRate_, 4000.0f);
    releaseDecay_ = expDecayCoef(sampleRate_, 35.0f);
  } else {
    const float decayMs = params_[1].value();
    decay_ = expDecayCoef(sampleRate_, shape == 2 ? decayMs * 0.35f : decayMs);
    releaseDecay_ = decay_;
  }
}

float AySynthVoice::nextPhase(float phase, float step) {
  phase += step;
  if (phase >= 1.0f) phase -= 1.0f;
  return phase;
}

float AySynthVoice::genNoise() {
  noisePhase_ += noiseStep_;
  if (noisePhase_ >= 1.0f) {
    noisePhase_ -= 1.0f;
    // 17-bit LFSR, taps close to AY-style metallic noise feel.
    const uint32_t bit = ((lfsr_ >> 0) ^ (lfsr_ >> 3)) & 1u;
    lfsr_ = (lfsr_ >> 1) | (bit << 16);
    noiseSample_ = (lfsr_ & 1u) ? 1.0f : -1.0f;
  }
  return noiseSample_;
}

float AySynthVoice::process() {
  if (!gate_ && env_ <= 0.0001f) return 0.0f;

  phaseA_ = nextPhase(phaseA_, stepA_);
  phaseB_ = nextPhase(phaseB_, stepB_);
  phaseC_ = nextPhase(phaseC_, stepC_);

  const float osc = (square(phaseA_) + 0.65f * square(phaseB_) + 0.45f * square(phaseC_)) * (1.0f / 2.1f);
  const float noise = genNoise();

  const float noiseMix = params_[0].value();
  float mixed = osc * (1.0f - noiseMix) + noise * (noiseMix * 0.85f);

  if (hold_ && gate_) {
    env_ = 1.0f;
  } else {
    env_ *= gate_ ? decay_ : releaseDecay_;
  }
  if (!gate_ && env_ < 0.0001f) env_ = 0.0f;

  // AY volume is quantized (4-bit style).
  const float v4 = std::floor(env_ * 15.0f + 0.5f) * (1.0f / 15.0f);
  
  // 1-2ms anti-click smoothing on the quantized amplitude step
  const float targetAmp = v4 * velocityGain_ * 0.30f;
  ampSlew_ += (targetAmp - ampSlew_) * slewStep_;

  float out = mixed * ampSlew_;

  // Optional light extra crunch from global lo-fi amount.
  if (loFiAmount_ > 0.001f) {
    const float levels = 128.0f - loFiAmount_ * 96.0f;
    out = std::floor(out * levels + 0.5f) / levels;
  }

  if (mode_ == GrooveboxMode::Dub) {
    out *= 0.9f;
  } else if (mode_ == GrooveboxMode::Electro) {
    out *= 1.05f;
  }

  return out;
}

void AySynthVoice::setParameterNormalized(uint8_t index, float norm) {
  if (index >= parameterCount()) return;
  params_[index].setNormalized(clamp01(norm));
  if (index == 0) updateNoiseStep();
  else if (index == 2) updateToneSteps();
  else updateEnvelope();
}

float AySynthVoice::getParameterNormalized(uint8_t index) const {
  if (index >= parameterCount()) return 0.0f;
  return params_[index].normalized();
}

const Parameter& AySynthVoice::getParameter(uint8_t index) const {
  if (index >= parameterCount()) return params_[0];
  return params_[index];
}

void AySynthVoice::setMode(GrooveboxMode mode) {
  mode_ = mode;
}

void AySynthVoice::setLoFiAmount(float amount) {
  loFiAmount_ = clamp01(amount);
}
