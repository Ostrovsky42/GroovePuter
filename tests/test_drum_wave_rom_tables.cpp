// The flash tables must stay byte-identical to the generator that produces them
// (src/dsp/drum_wave_rom_generator.h, the former buildROM / sine loops). A change
// to a formula without regenerating (tools/gen_drum_wave_tables.cpp) fails here.
#include <cassert>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "audio_wavetables.h"
#include "drum_wave_rom_generator.h"
#include "sp12_drum_rom_tables.h"
#include "wavetable_sine_table.h"

namespace {

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__,  \
                   #cond);                                                   \
      std::abort();                                                          \
    }                                                                        \
  } while (0)

}  // namespace

int main() {
  using namespace DrumWaveRom;

  std::vector<int8_t> kick(kSp12KickLen), snare(kSp12SnareLen), hat(kSp12HatLen), clap(kSp12ClapLen);
  sp12Generate(kick.data(), snare.data(), hat.data(), clap.data());
  CHECK(std::memcmp(kick.data(), SP12Rom::kKick, sizeof(SP12Rom::kKick)) == 0);
  CHECK(std::memcmp(snare.data(), SP12Rom::kSnare, sizeof(SP12Rom::kSnare)) == 0);
  CHECK(std::memcmp(hat.data(), SP12Rom::kHat, sizeof(SP12Rom::kHat)) == 0);
  CHECK(std::memcmp(clap.data(), SP12Rom::kClap, sizeof(SP12Rom::kClap)) == 0);
  CHECK(sizeof(SP12Rom::kKick) == kSp12KickLen && sizeof(SP12Rom::kClap) == kSp12ClapLen);
  std::puts("SP-12 flash tables == generator output: PASS");

  std::vector<float> sine(kWavetableLen);
  sineWavetableGenerate(sine.data());
  CHECK(sizeof(WavetableRom::kSine) == sizeof(float) * kWavetableLen);
  CHECK(std::memcmp(sine.data(), WavetableRom::kSine, sizeof(WavetableRom::kSine)) == 0);
  std::puts("sine wavetable flash table == generator output: PASS");

  // The runtime lookup reads that table, index = phase >> 22 (10 bits).
  Wavetable::init();
  CHECK(Wavetable::isInitialized());
  for (uint32_t index = 0; index < kWavetableLen; ++index) {
    CHECK(Wavetable::lookupSine(index << 22) == WavetableRom::kSine[index]);
  }
  std::puts("Wavetable::lookupSine reads the flash table: PASS");
  return 0;
}
