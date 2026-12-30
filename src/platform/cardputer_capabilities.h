#pragma once

// Optional runtime owners; persisted Scene fields remain compatible.
// Overrides support reproducible A/B builds without changing the SDK.
#if defined(ARDUINO_M5STACK_CARDPUTER)
#define GROOVEPUTER_OPTIONAL_RUNTIME_DEFAULT 0
#else
#define GROOVEPUTER_OPTIONAL_RUNTIME_DEFAULT 1
#endif
#ifndef GROOVEPUTER_ENABLE_SAMPLER
#define GROOVEPUTER_ENABLE_SAMPLER GROOVEPUTER_OPTIONAL_RUNTIME_DEFAULT
#endif
#ifndef GROOVEPUTER_ENABLE_TAPE
#define GROOVEPUTER_ENABLE_TAPE GROOVEPUTER_OPTIONAL_RUNTIME_DEFAULT
#endif
#ifndef GROOVEPUTER_ENABLE_WAVEFORM
// The compact trace runs on Cardputer too. Pruned builds may opt out.
#define GROOVEPUTER_ENABLE_WAVEFORM 1
#endif
#ifndef GROOVEPUTER_EXPERIMENT_NO_TEMPO_DELAY
#define GROOVEPUTER_EXPERIMENT_NO_TEMPO_DELAY 0
#endif
