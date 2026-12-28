#ifndef GROOVEPUTER_SEQTRAK_CONFIG_H
#define GROOVEPUTER_SEQTRAK_CONFIG_H

// Cardputer uses SEQTRAK when its device profile is selected. Desktop tests
// opt into either the simulated or real-transport interface explicitly.
#if defined(ARDUINO)
#ifndef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
#define GROOVEPUTER_SEQTRAK_DIAGNOSTIC 1
#endif
#ifndef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
#define GROOVEPUTER_SEQTRAK_DEVICE_EDIT 1
#endif
#endif

// Simulated peers can exercise recovery from a partially applied replacement.
// Never enable unverified writes on a Cardputer, even with desktop test flags.
namespace seqtrak {
#if defined(GROOVEPUTER_SEQTRAK_BENCH_WRITES) && !defined(ARDUINO)
inline constexpr bool kBenchWrites = true;
#else
inline constexpr bool kBenchWrites = false;
#endif
inline constexpr bool previewOnly(unsigned removed, unsigned shortened = 0) {
  return !kBenchWrites && (removed || shortened);
}
}  // namespace seqtrak
#endif  // GROOVEPUTER_SEQTRAK_CONFIG_H
