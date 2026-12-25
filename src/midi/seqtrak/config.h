#pragma once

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
