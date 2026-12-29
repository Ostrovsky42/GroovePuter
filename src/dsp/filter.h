#pragma once
#ifndef GROOVEPUTER_DSP_FILTER_H
#define GROOVEPUTER_DSP_FILTER_H

class AudioFilter {
public:
  virtual ~AudioFilter() = default;

  virtual void reset() = 0;
  virtual void setSampleRate(float sr) = 0;
  virtual float process(float input, float cutoffHz, float resonance) = 0;
};

class ChamberlinFilter : public AudioFilter {
public:
  explicit ChamberlinFilter(float sampleRate);
  void reset() override;
  void setSampleRate(float sr) override;
  float process(float input, float cutoffHz, float resonance) override;

private:
  float _lp;
  float _bp;
  float _sampleRate;
  float _lastResonance = -1.0f;
  float _damping = 1.0f;
};


class DiodeFilter : public AudioFilter {
public:
  explicit DiodeFilter(float sampleRate);
  void reset() override;
  void setSampleRate(float sr) override;
  float process(float input, float cutoffHz, float resonance) override;

private:
  float _s[4];
  // The first three outputs feed both the next stage and the next frame.
  float _saturated[3];
  float _sampleRate;
};

class LadderFilter : public AudioFilter {
public:
  explicit LadderFilter(float sampleRate);
  void reset() override;
  void setSampleRate(float sr) override;
  float process(float input, float cutoffHz, float resonance) override;

private:
  float _s[4];
  float _sampleRate;
};

#endif  // GROOVEPUTER_DSP_FILTER_H
