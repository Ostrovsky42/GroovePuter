#pragma once
#ifndef GROOVEPUTER_MELODY_ROLL_GEOMETRY_H
#define GROOVEPUTER_MELODY_ROLL_GEOMETRY_H

#include <algorithm>
#include <cstdint>

// Project source-independent musical positions onto the roll. The caller owns
// time conversion, window boundaries, and the choice to clip carried notes.
namespace MelodyRollGeometry {
constexpr int kScreenWidth=240, kScreenHeight=135;
constexpr int kGridX=16, kGridY=20, kGridWidth=224, kGridHeight=102;
constexpr int kRowHeight=6, kRows=kGridHeight/kRowHeight;
constexpr int kStepsPerBar=16, kTickUnitsPerStep=1920;
constexpr int32_t kBarUnits=30720;

struct Window {
  int32_t from{}, span{}, cycle{}, quantum{}, cursor{}, playhead{-1};
  int x(int32_t position, bool clip = false) const;
};

// Input mask is assembled by the caller from the scale, anchor and every
// visible event. It is a view, not a retained copy of the note events.
struct PitchMap {
  uint8_t pitch[kRows]{};  // screen order, highest first
  int first{}, total{};
  int rowFor(int midi) const {
    for (int row=0; row<kRows; ++row) if (pitch[row]==midi) return row;
    return -1;
  }
  static PitchMap make(int anchor, int low, int high, int scroll,
                       const bool* included = nullptr) {
    PitchMap result;
    uint8_t available[128];
    int count=0;
    for (int p=0; p<128; ++p)
      if (!included || included[p] || p==std::clamp(anchor,0,127)) available[count++]=uint8_t(p);
    // Keep the chromatic fallback when a scale mask contains too few rows.
    if (count<kRows) { count=128; for (int p=0;p<128;++p) available[p]=uint8_t(p); }
    auto index=[&](int p) { int i=0; while(i+1<count && available[i]<p) ++i; return i; };
    const int a=index(std::clamp(anchor,0,127));
    const int lo=index(std::clamp(low,0,127)), hi=index(std::clamp(high,0,127));
    result.first=std::clamp((hi-lo<kRows ? (hi+lo)/2-8 : a-8)+scroll,0,count-kRows);
    result.total=count;
    for (int r=0;r<kRows;++r) result.pitch[r]=available[result.first+kRows-1-r];
    return result;
  }
};

inline int project(int32_t position, int32_t from, int32_t span,
                   int left, int width, bool clip) {
  if (span <= 0 || width <= 0) return left;
  int64_t delta = int64_t(position) - from;
  if (clip) delta = std::clamp<int64_t>(delta, 0, span);
  return left + int(delta * width / span);
}
inline int Window::x(int32_t position, bool clip) const {
  return project(position, from, span, kGridX, kGridWidth, clip);
}
}
#endif  // GROOVEPUTER_MELODY_ROLL_GEOMETRY_H
