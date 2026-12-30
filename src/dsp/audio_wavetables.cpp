#include "audio_wavetables.h"
#include <cmath>

// The sine table is flash data (wavetable_sine_table.h); there is nothing to
// fill. init() keeps its flag so isInitialized() still reports the same state.
bool Wavetable::initialized_ = false;

void Wavetable::init() {
  initialized_ = true;
}
