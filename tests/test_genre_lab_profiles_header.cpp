// Genre-lab stage 4B: the generated House profile header is well-formed and carries the
// approved provenance (kick measured, snare/hats prior, bass unreliable). Data only.
#include <cstdio>
#include <cstdlib>

#include "src/generated/genre_lab_profiles.generated.h"

namespace gl = gp::genre_lab;

static_assert(gl::kVariantCount == 1, "pilot ships house.base only");
static_assert(gl::kHouseBase.roles[0].source == gl::RoleSource::Measured, "kick is measured");
static_assert(gl::kHouseBase.roles[1].source == gl::RoleSource::Prior, "snare is a prior");
static_assert(gl::kHouseBase.roles[2].source == gl::RoleSource::Prior, "hat is a prior");
static_assert(gl::kHouseBase.roles[3].source == gl::RoleSource::Prior, "ohat is a prior");
static_assert(gl::kHouseBase.roles[4].source == gl::RoleSource::Unreliable, "bass is unreliable");
static_assert(gl::kHouseBase.swingSource == gl::RoleSource::Measured, "swing is measured");
static_assert(gl::kHouseBase.roles[0].protectedMask == 0x1111, "kick on 0/4/8/12");
static_assert(gl::kHouseBase.roles[1].protectedMask == 0x1010, "clap on 4/12");
static_assert(gl::kHouseBase.priors == &gl::kHouseBasePriors, "house.base has drum priors");

static int failures = 0;
static void check(bool ok, const char* what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++failures;
  }
}

static unsigned cellSum(const gl::RoleProfile& r) {
  unsigned s = 0;
  for (unsigned i = 0; i < r.cellCount; ++i) s += r.cells[i].weight;
  return s;
}

int main() {
  const gl::VariantProfile& p = gl::kHouseBase;
  const gl::DrumPriors& pr = *p.priors;
  check(cellSum(p.roles[0]) <= 255, "kick cell weights fit uint8");
  check(cellSum(p.roles[1]) == 255, "snare prior cells sum to 255");
  check(p.roles[0].cellCount <= gl::kMaxCells && p.roles[1].cellCount <= gl::kMaxCells, "cell count");
  unsigned kits = 0;
  for (unsigned i = 0; i < pr.hatKitCount; ++i) {
    kits += pr.hatKits[i].weight;
    check((pr.hatKits[i].closedMask & pr.hatKits[i].openMask) == 0, "closed and open hat never share a step");
  }
  check(pr.hatKitCount == 6 && kits == 255, "six hat kits, weights sum to 255");
  check(pr.voiceClapQ + pr.voiceClapSnareQ + pr.voiceSnareQ == 255, "voice weights sum to 255");
  const unsigned vel[] = {pr.velKickProtected, pr.velKickOther, pr.velClap,
                          pr.velChOffbeat, pr.velChOther, pr.velOh};
  for (unsigned v : vel) check(v >= 1 && v <= 127, "velocities are note-on values");
  check(pr.snareFillPhraseBar >= 1, "fill bar is 1-based");
  check(p.swingPctX2 >= 100 && p.swingPctX2 <= 150, "swing in 50..75%");
  check(p.roles[0].densitySdX16 > 0, "kick density sd present");
  if (failures) return EXIT_FAILURE;
  std::printf("test_genre_lab_profiles_header: OK (sizeof(VariantProfile)=%zu)\n", sizeof(gl::VariantProfile));
  return EXIT_SUCCESS;
}
