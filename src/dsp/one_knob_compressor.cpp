#include "one_knob_compressor.h"

#include <math.h>

OneKnobCompressor::OneKnobCompressor()
  : mix_(1.0f),
    enabled_(false),
    envelope_(0.0f) {
  setAmount(0.0f);
}
    
void OneKnobCompressor::reset() {
  envelope_ = 0.0f;
}

void OneKnobCompressor::setAmount(float amount) {
  if (amount < 0.0f)
    amount = 0.0f;
  if (amount > 1.0f)
    amount = 1.0f;
  // The control changes far less often than the envelope. Keep ratio as
  // a divisor to preserve the rounding of the original gain curve.
  drive_ = 1.0f + amount * 2.0f;
  threshold_ = 0.45f - 0.40f * amount;
  ratio_ = 1.0f + amount * 19.0f;
  makeup_ = 1.0f + amount;
}

void OneKnobCompressor::setMix(float mix) {
  if (mix < 0.0f)
    mix = 0.0f;
  if (mix > 1.0f)
    mix = 1.0f;
  mix_ = mix;
}

void OneKnobCompressor::setEnabled(bool on) {
  enabled_ = on;
  if (!enabled_) {
    envelope_ = 0.0f;
  }
}

bool OneKnobCompressor::isEnabled() const { return enabled_; }

float OneKnobCompressor::process(float input) {
  if (!enabled_) {
    return input;
  }

  // Drive the input harder at higher amounts so compression actually engages.
  float driven = input * drive_;
  float level = fabsf(driven);
  if (level > envelope_) {
    envelope_ += (level - envelope_) * 0.25f;
  } else {
    envelope_ += (level - envelope_) * 0.02f;
  }

  float gain = 1.0f;
  if (envelope_ > threshold_) {
    float compressed = threshold_ + (envelope_ - threshold_) / ratio_;
    gain = compressed / (envelope_ + 0.000001f);
  }

  float wet = driven * gain * makeup_;
  return input * (1.0f - mix_) + wet * mix_;
}
