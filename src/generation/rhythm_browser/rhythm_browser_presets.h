#ifndef GROOVEPUTER_GENERATION_RHYTHM_BROWSER_PRESETS_H
#define GROOVEPUTER_GENERATION_RHYTHM_BROWSER_PRESETS_H

// Hand-authored drum presets for the RHYTHMS browser (first iteration).
// Data reuses the Atlas Event/Pattern/Recipe layout but is NOT part of the
// generated Atlas table: these ids never reach AtlasRuntime, genre recipes or
// song generation. All tables are constexpr, so they live in flash.
//
// Drum targets: 0 KICK, 1 SNARE, 2 CLOSED HAT, 3 OPEN HAT, 4 MID TOM (perc 1),
// 5 HIGH TOM (perc 2 / conga), 6 RIM, 7 CLAP. Steps are 16ths, 0..15.
// Velocity ~110-122 = normal hit, ~44-60 = ghost.

#include "rhythm_browser_catalog.h"
#include "../../generated/atlas_runtime_types.generated.h"

namespace RhythmBrowser {
namespace Presets {

using AtlasGenerated::Event;
using AtlasGenerated::Pattern;
using AtlasGenerated::Recipe;

// {target, step, note, velocity, timing, probability, flags}
#define GP_HIT(target, step, velocity) {target, step, -1, velocity, 0, 100, AtlasGenerated::kActive}
#define GP_LATE(target, step, velocity, timing) {target, step, -1, velocity, timing, 100, AtlasGenerated::kActive}
#define GP_EARLY(target, step, velocity, timing) {target, step, -1, velocity, -(timing), 100, AtlasGenerated::kActive}

// --- Chicago Jack 909 (HOUSE, 124) ------------------------------------------
// KICK X... X... X... X... / CLAP ....X... ....X... / OHAT ..X. ..X. ..X. ..X.
// CHAT X... X... X... X...
inline constexpr Event kChicagoJack909A[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 4, 116), GP_HIT(0, 8, 120), GP_HIT(0, 12, 116),
    GP_HIT(7, 4, 108), GP_HIT(7, 12, 112),
    GP_HIT(3, 2, 88), GP_HIT(3, 6, 84), GP_HIT(3, 10, 88), GP_HIT(3, 14, 92),
    GP_HIT(2, 0, 72), GP_HIT(2, 4, 68), GP_HIT(2, 8, 72), GP_HIT(2, 12, 68),
};
inline constexpr Event kChicagoJack909B[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 4, 116), GP_HIT(0, 8, 120), GP_HIT(0, 12, 116),
    GP_HIT(7, 4, 108), GP_HIT(7, 12, 112), GP_HIT(7, 15, 54),
    GP_HIT(3, 2, 88), GP_HIT(3, 6, 84), GP_HIT(3, 10, 88), GP_HIT(3, 14, 92),
    GP_HIT(2, 0, 72), GP_HIT(2, 3, 46), GP_HIT(2, 4, 68), GP_HIT(2, 7, 46),
    GP_HIT(2, 8, 72), GP_HIT(2, 11, 46), GP_HIT(2, 12, 68), GP_HIT(2, 15, 50),
    GP_HIT(6, 10, 60),
};

// --- Dirty Tech House (HOUSE, 126) ------------------------------------------
// Dense kick with a ghost push, 16th shuffle hats, syncopated rim/tom perc.
inline constexpr Event kDirtyTechHouseA[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 4, 118), GP_HIT(0, 8, 122), GP_HIT(0, 11, 60), GP_HIT(0, 12, 118),
    GP_HIT(7, 4, 104), GP_HIT(7, 12, 108),
    GP_HIT(3, 2, 80), GP_HIT(3, 6, 76), GP_HIT(3, 10, 80), GP_HIT(3, 14, 84),
    GP_HIT(2, 1, 46), GP_HIT(2, 3, 54), GP_HIT(2, 5, 46), GP_HIT(2, 7, 54),
    GP_HIT(2, 9, 46), GP_HIT(2, 11, 54), GP_HIT(2, 13, 46), GP_HIT(2, 15, 58),
    GP_HIT(6, 3, 72), GP_HIT(6, 6, 58), GP_HIT(6, 11, 74),
    GP_HIT(4, 7, 64), GP_HIT(5, 10, 58), GP_HIT(5, 14, 66),
};
inline constexpr Event kDirtyTechHouseB[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 4, 118), GP_HIT(0, 7, 56), GP_HIT(0, 8, 122),
    GP_HIT(0, 11, 62), GP_HIT(0, 12, 118),
    GP_HIT(7, 4, 104), GP_HIT(7, 12, 108), GP_HIT(1, 15, 52),
    GP_HIT(3, 2, 80), GP_HIT(3, 6, 76), GP_HIT(3, 10, 80), GP_HIT(3, 14, 84),
    GP_HIT(2, 1, 46), GP_HIT(2, 3, 54), GP_HIT(2, 5, 46), GP_HIT(2, 7, 54),
    GP_HIT(2, 9, 46), GP_HIT(2, 11, 54), GP_HIT(2, 13, 46), GP_HIT(2, 15, 58),
    GP_HIT(6, 3, 72), GP_HIT(6, 6, 58), GP_HIT(6, 9, 56), GP_HIT(6, 11, 74), GP_HIT(6, 13, 60),
    GP_HIT(4, 7, 64), GP_HIT(5, 10, 58), GP_HIT(4, 14, 66),
};

// --- Detroit 909 Roller (TECHNO, 136) ---------------------------------------
// KICK X... X... X... X... / RIDE ..X. ..X. ..X. ..X. (open hat stands in:
// the drum kit has no ride lane) / CHAT X.X. X.X. X.X. X.X. / PERC ...x .... ...x ....
inline constexpr Event kDetroit909RollerA[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 4, 118), GP_HIT(0, 8, 120), GP_HIT(0, 12, 118),
    GP_HIT(3, 2, 82), GP_HIT(3, 6, 78), GP_HIT(3, 10, 82), GP_HIT(3, 14, 86),
    GP_HIT(2, 0, 74), GP_HIT(2, 2, 58), GP_HIT(2, 4, 74), GP_HIT(2, 6, 58),
    GP_HIT(2, 8, 74), GP_HIT(2, 10, 58), GP_HIT(2, 12, 74), GP_HIT(2, 14, 58),
    GP_HIT(4, 3, 52), GP_HIT(4, 11, 56),
};
inline constexpr Event kDetroit909RollerB[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 4, 118), GP_HIT(0, 8, 120), GP_HIT(0, 12, 118),
    GP_HIT(7, 4, 96), GP_HIT(7, 12, 100),
    GP_HIT(3, 2, 82), GP_HIT(3, 6, 78), GP_HIT(3, 10, 82), GP_HIT(3, 14, 86),
    GP_HIT(2, 0, 74), GP_HIT(2, 2, 58), GP_HIT(2, 4, 74), GP_HIT(2, 6, 58),
    GP_HIT(2, 8, 74), GP_HIT(2, 10, 58), GP_HIT(2, 12, 74), GP_HIT(2, 14, 58),
    GP_HIT(4, 3, 52), GP_HIT(4, 7, 48), GP_HIT(4, 11, 56), GP_HIT(5, 15, 50),
};

// --- Hardgroove Tribal (TECHNO, 138) ----------------------------------------
// KICK X... X... X... X... / OHAT ..X. ..X. ..X. ..X.
// CONGA ...x ..X. .x.. ..X. (high tom) / RIM .... .x.. .... .x..
inline constexpr Event kHardgrooveTribalA[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 4, 120), GP_HIT(0, 8, 122), GP_HIT(0, 12, 120),
    GP_HIT(3, 2, 86), GP_HIT(3, 6, 82), GP_HIT(3, 10, 86), GP_HIT(3, 14, 90),
    GP_HIT(5, 3, 54), GP_HIT(5, 6, 104), GP_HIT(5, 9, 56), GP_HIT(5, 14, 108),
    GP_HIT(6, 5, 56), GP_HIT(6, 13, 58),
};
inline constexpr Event kHardgrooveTribalB[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 4, 120), GP_HIT(0, 8, 122), GP_HIT(0, 12, 120),
    GP_HIT(7, 12, 90),
    GP_HIT(3, 2, 86), GP_HIT(3, 6, 82), GP_HIT(3, 10, 86), GP_HIT(3, 14, 90),
    GP_HIT(5, 3, 54), GP_HIT(5, 6, 104), GP_HIT(5, 9, 56), GP_HIT(5, 14, 108),
    GP_HIT(4, 7, 62), GP_HIT(4, 11, 78), GP_HIT(4, 15, 58),
    GP_HIT(6, 5, 56), GP_HIT(6, 13, 58),
};

// --- Boom Bap Headnod (HIP-HOP, 92) -----------------------------------------
// KICK X... ...x ..X. .... / SNARE ....X... ....X... / CHAT eighths, offbeats
// lighter and a touch late for the nod.
inline constexpr Event kBoomBapHeadnodA[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 7, 72), GP_HIT(0, 10, 112),
    GP_HIT(1, 4, 118), GP_HIT(1, 12, 120), GP_HIT(1, 15, 46),
    GP_HIT(2, 0, 82), GP_LATE(2, 2, 56, 2), GP_HIT(2, 4, 80), GP_LATE(2, 6, 56, 2),
    GP_HIT(2, 8, 82), GP_LATE(2, 10, 56, 2), GP_HIT(2, 12, 80), GP_LATE(2, 14, 58, 2),
};
inline constexpr Event kBoomBapHeadnodB[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 3, 64), GP_HIT(0, 10, 112), GP_HIT(0, 11, 82),
    GP_HIT(1, 4, 118), GP_HIT(1, 9, 44), GP_HIT(1, 12, 120),
    GP_HIT(2, 0, 82), GP_LATE(2, 2, 56, 2), GP_HIT(2, 4, 80), GP_LATE(2, 6, 56, 2),
    GP_HIT(2, 8, 82), GP_LATE(2, 10, 56, 2), GP_HIT(2, 12, 80),
    GP_LATE(3, 14, 70, 2),
};

// --- Dusty Chillhop (LO-FI / HIP-HOP, 78) -----------------------------------
// Warm rim backbeat, laid-back 8th hats with breathing gap on beat 4, sighing OHat.
inline constexpr Event kDustyChillhopA[] = {
    GP_HIT(0, 0, 114), GP_HIT(0, 7, 60), GP_HIT(0, 10, 106),
    GP_LATE(6, 4, 96, 2), GP_LATE(6, 12, 98, 2),
    GP_HIT(2, 0, 72), GP_LATE(2, 2, 48, 3), GP_HIT(2, 4, 70),
    GP_LATE(2, 6, 48, 3), GP_HIT(2, 8, 72), GP_LATE(2, 10, 50, 3),
    GP_LATE(3, 14, 66, 3),
};
inline constexpr Event kDustyChillhopB[] = {
    GP_HIT(0, 0, 114), GP_HIT(0, 3, 56), GP_HIT(0, 9, 62), GP_HIT(0, 10, 108),
    GP_LATE(6, 4, 96, 2), GP_LATE(6, 12, 98, 2), GP_HIT(1, 15, 46),
    GP_HIT(2, 0, 72), GP_LATE(2, 2, 48, 3), GP_HIT(2, 4, 70),
    GP_LATE(2, 6, 48, 3), GP_HIT(2, 8, 72), GP_LATE(2, 10, 50, 3), GP_LATE(2, 14, 52, 3),
    GP_HIT(5, 13, 58),
};

// --- Drunken Dilla (LO-FI / HIP-HOP, 84) ------------------------------------
// Unquantized neo-soul swing: late snare, pushed/pulled kicks, stuttering hats.
inline constexpr Event kDrunkenDillaA[] = {
    GP_HIT(0, 0, 118), GP_LATE(0, 3, 76, 5), GP_HIT(0, 8, 112),
    GP_EARLY(0, 11, 84, 3), GP_LATE(0, 14, 54, 4),
    GP_LATE(1, 4, 110, 3), GP_LATE(1, 12, 114, 4),
    GP_HIT(2, 0, 76), GP_LATE(2, 1, 44, 5), GP_HIT(2, 2, 60), GP_HIT(2, 4, 74),
    GP_HIT(2, 6, 58), GP_LATE(2, 7, 44, 5), GP_HIT(2, 8, 76), GP_LATE(2, 9, 44, 5),
    GP_HIT(2, 10, 60), GP_HIT(2, 12, 74), GP_HIT(2, 14, 58),
    GP_LATE(6, 15, 52, 4),
};
inline constexpr Event kDrunkenDillaB[] = {
    GP_HIT(0, 0, 118), GP_LATE(0, 3, 76, 5), GP_LATE(0, 6, 52, 3),
    GP_HIT(0, 8, 112), GP_EARLY(0, 11, 86, 3),
    GP_LATE(1, 4, 110, 3), GP_LATE(1, 9, 46, 4), GP_LATE(1, 12, 114, 4),
    GP_HIT(2, 0, 76), GP_LATE(2, 1, 44, 5), GP_HIT(2, 2, 60), GP_HIT(2, 4, 74),
    GP_HIT(2, 6, 58), GP_LATE(2, 7, 44, 5), GP_HIT(2, 8, 76), GP_LATE(2, 9, 44, 5),
    GP_HIT(2, 10, 60), GP_HIT(2, 12, 74),
    GP_LATE(3, 14, 68, 3), GP_LATE(4, 15, 58, 3),
};

// --- Jazz Brush Lazy (LO-FI, 74) --------------------------------------------
// Jazz ride/brush Ride-a-Ding pattern (X..x X..x) with soft cross-stick and ghost snare.
inline constexpr Event kJazzBrushLazyA[] = {
    GP_HIT(0, 0, 104), GP_LATE(0, 10, 92, 2),
    GP_LATE(6, 4, 86, 2), GP_LATE(6, 12, 88, 2),
    GP_LATE(1, 9, 44, 3), GP_LATE(1, 14, 48, 2),
    GP_HIT(3, 0, 62), GP_HIT(3, 8, 60),
    GP_LATE(2, 3, 48, 4), GP_HIT(2, 4, 70), GP_LATE(2, 7, 50, 4),
    GP_LATE(2, 11, 48, 4), GP_HIT(2, 12, 70), GP_LATE(2, 15, 52, 4),
    GP_LATE(5, 13, 56, 2),
};
inline constexpr Event kJazzBrushLazyB[] = {
    GP_HIT(0, 0, 104), GP_LATE(0, 6, 56, 2), GP_LATE(0, 10, 94, 2),
    GP_LATE(6, 4, 86, 2), GP_LATE(6, 12, 88, 2),
    GP_LATE(1, 7, 42, 3), GP_LATE(1, 9, 46, 3), GP_LATE(1, 15, 54, 3),
    GP_HIT(3, 0, 62), GP_HIT(3, 8, 60), GP_LATE(3, 14, 64, 2),
    GP_LATE(2, 3, 48, 4), GP_HIT(2, 4, 70), GP_LATE(2, 11, 48, 4), GP_HIT(2, 12, 70),
    GP_LATE(4, 11, 54, 2), GP_LATE(5, 13, 60, 2),
};

// --- Rainy Tape Sleep (LO-FI, 68) -------------------------------------------
// Ultra-sparse nocturnal lo-fi: heartbeat double-kick, rim on 2, soft clap on 4.
inline constexpr Event kRainyTapeSleepA[] = {
    GP_HIT(0, 0, 102), GP_LATE(0, 1, 54, 3), GP_LATE(0, 9, 88, 2),
    GP_LATE(6, 4, 78, 2), GP_LATE(7, 12, 74, 3),
    GP_LATE(2, 2, 52, 2), GP_LATE(2, 6, 46, 2),
    GP_LATE(2, 11, 44, 3), GP_LATE(2, 14, 50, 2),
    GP_LATE(5, 15, 48, 2),
};
inline constexpr Event kRainyTapeSleepB[] = {
    GP_HIT(0, 0, 102), GP_LATE(0, 1, 54, 3), GP_LATE(0, 9, 88, 2), GP_LATE(0, 14, 50, 2),
    GP_LATE(6, 4, 78, 2), GP_LATE(7, 12, 74, 3), GP_LATE(1, 12, 60, 2),
    GP_LATE(2, 2, 52, 2), GP_LATE(2, 6, 46, 2), GP_LATE(2, 10, 50, 2),
    GP_LATE(3, 15, 56, 3), GP_LATE(4, 7, 48, 2),
};

// --- Vinyl Soul Bounce (LO-FI / HIP-HOP, 88) --------------------------------
// Warm 90s soul-chop groove: syncopated kick 0/2/7/10, layered snare+clap, 16th shaker.
inline constexpr Event kVinylSoulBounceA[] = {
    GP_HIT(0, 0, 118), GP_HIT(0, 2, 68), GP_LATE(0, 7, 84, 2), GP_HIT(0, 10, 112),
    GP_HIT(1, 4, 112), GP_LATE(1, 6, 44, 2), GP_HIT(1, 12, 116), GP_LATE(1, 15, 48, 2),
    GP_LATE(7, 4, 84, 2), GP_LATE(7, 12, 88, 2),
    GP_HIT(2, 0, 62), GP_LATE(2, 1, 44, 3), GP_HIT(2, 2, 78), GP_LATE(2, 3, 44, 3),
    GP_HIT(2, 4, 60), GP_LATE(2, 5, 44, 3), GP_HIT(2, 6, 78), GP_LATE(2, 7, 44, 3),
    GP_HIT(2, 8, 62), GP_LATE(2, 9, 44, 3), GP_HIT(2, 10, 78), GP_LATE(2, 11, 44, 3),
    GP_HIT(2, 12, 60), GP_LATE(2, 13, 44, 3), GP_HIT(2, 14, 80), GP_LATE(2, 15, 46, 3),
    GP_HIT(4, 13, 64),
};
inline constexpr Event kVinylSoulBounceB[] = {
    GP_HIT(0, 0, 118), GP_HIT(0, 2, 68), GP_LATE(0, 7, 84, 2),
    GP_HIT(0, 10, 112), GP_LATE(0, 11, 74, 2),
    GP_HIT(1, 4, 112), GP_LATE(1, 6, 44, 2), GP_LATE(1, 9, 46, 2), GP_HIT(1, 12, 116),
    GP_LATE(7, 4, 84, 2), GP_LATE(7, 12, 88, 2),
    GP_HIT(2, 0, 62), GP_LATE(2, 1, 44, 3), GP_HIT(2, 2, 78), GP_LATE(2, 3, 44, 3),
    GP_HIT(2, 4, 60), GP_LATE(2, 5, 44, 3), GP_HIT(2, 6, 78), GP_LATE(2, 7, 44, 3),
    GP_HIT(2, 8, 62), GP_LATE(2, 9, 44, 3), GP_HIT(2, 10, 78), GP_LATE(2, 11, 44, 3),
    GP_HIT(2, 12, 60), GP_LATE(2, 13, 44, 3),
    GP_LATE(3, 14, 76, 2), GP_HIT(5, 15, 68),
};

// --- Lo-Fi Tape House (LO-FI / HOUSE, 118) ----------------------------------
// Dusty 4-on-the-floor kick with swung 16th hats, breathing OHat (skip step 6), warm toms.
inline constexpr Event kLoFiTapeHouseA[] = {
    GP_HIT(0, 0, 116), GP_HIT(0, 4, 112), GP_HIT(0, 8, 116), GP_HIT(0, 12, 112),
    GP_LATE(0, 15, 56, 3),
    GP_LATE(7, 4, 96, 2), GP_LATE(7, 12, 100, 2),
    GP_HIT(6, 4, 78), GP_LATE(6, 7, 52, 3), GP_HIT(6, 12, 80),
    GP_HIT(3, 2, 78), GP_HIT(3, 10, 78), GP_HIT(3, 14, 82),
    GP_HIT(2, 0, 58), GP_LATE(2, 1, 44, 4), GP_LATE(2, 3, 48, 4), GP_LATE(2, 5, 44, 4),
    GP_HIT(2, 6, 66), GP_LATE(2, 7, 46, 4), GP_HIT(2, 8, 58), GP_LATE(2, 9, 44, 4),
    GP_LATE(2, 11, 48, 4), GP_LATE(2, 13, 44, 4),
    GP_HIT(4, 3, 62), GP_HIT(5, 11, 58),
};
inline constexpr Event kLoFiTapeHouseB[] = {
    GP_HIT(0, 0, 116), GP_HIT(0, 4, 112), GP_LATE(0, 7, 54, 3),
    GP_HIT(0, 8, 116), GP_HIT(0, 12, 112), GP_LATE(0, 15, 58, 3),
    GP_LATE(7, 4, 96, 2), GP_LATE(7, 12, 100, 2), GP_LATE(1, 14, 50, 2),
    GP_HIT(6, 6, 56), GP_LATE(6, 9, 52, 3),
    GP_HIT(3, 2, 78), GP_HIT(3, 10, 78), GP_HIT(3, 14, 84),
    GP_HIT(2, 0, 58), GP_LATE(2, 1, 44, 4), GP_LATE(2, 3, 48, 4), GP_LATE(2, 5, 44, 4),
    GP_LATE(2, 7, 46, 4), GP_HIT(2, 8, 58), GP_LATE(2, 9, 44, 4),
    GP_LATE(2, 11, 48, 4), GP_LATE(2, 13, 44, 4), GP_LATE(2, 15, 50, 4),
    GP_HIT(4, 3, 64), GP_HIT(4, 11, 60), GP_HIT(5, 13, 66),
};

// --- Pure 4x4 Kick (HOUSE / TECHNO, 124) ------------------------------------
// Clean four-on-the-floor kick foundation without snare/clap clutter; V2 adds turnaround.
inline constexpr Event kPure4x4KickA[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 4, 120), GP_HIT(0, 8, 122), GP_HIT(0, 12, 120),
    GP_HIT(2, 2, 54), GP_HIT(2, 6, 52), GP_HIT(2, 10, 54), GP_HIT(2, 14, 56),
};
inline constexpr Event kPure4x4KickB[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 4, 120), GP_HIT(0, 8, 122), GP_HIT(0, 12, 120), GP_HIT(0, 14, 86),
    GP_HIT(3, 2, 76), GP_HIT(3, 6, 74), GP_HIT(3, 10, 76), GP_HIT(3, 14, 80),
    GP_HIT(2, 0, 50), GP_HIT(2, 4, 48), GP_HIT(2, 8, 50), GP_HIT(2, 12, 48),
};

// --- French Filter 4x4 (HOUSE, 122) -----------------------------------------
// Nu-disco / French Touch 4x4: full 16th hats choking into offbeat OHats + disco tom fill.
inline constexpr Event kFrenchFilter4x4A[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 4, 118), GP_HIT(0, 8, 120), GP_HIT(0, 12, 118),
    GP_HIT(1, 4, 106), GP_HIT(1, 12, 110),
    GP_HIT(7, 4, 112), GP_HIT(7, 12, 114),
    GP_HIT(3, 2, 88), GP_HIT(3, 6, 86), GP_HIT(3, 10, 88), GP_HIT(3, 14, 92),
    GP_HIT(2, 0, 72), GP_LATE(2, 1, 50, 2), GP_LATE(2, 3, 56, 2),
    GP_HIT(2, 4, 70), GP_LATE(2, 5, 50, 2), GP_LATE(2, 7, 56, 2),
    GP_HIT(2, 8, 72), GP_LATE(2, 9, 50, 2), GP_LATE(2, 11, 56, 2),
    GP_HIT(2, 12, 70), GP_LATE(2, 13, 50, 2), GP_LATE(2, 15, 58, 2),
    GP_HIT(5, 14, 74), GP_HIT(5, 15, 82),
};
inline constexpr Event kFrenchFilter4x4B[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 4, 118), GP_HIT(0, 8, 120), GP_HIT(0, 11, 72), GP_HIT(0, 12, 118),
    GP_HIT(1, 4, 106), GP_HIT(1, 12, 110), GP_HIT(1, 15, 58),
    GP_HIT(7, 4, 112), GP_HIT(7, 12, 114),
    GP_HIT(3, 2, 88), GP_HIT(3, 6, 86), GP_HIT(3, 10, 88), GP_HIT(3, 14, 94),
    GP_HIT(2, 0, 72), GP_LATE(2, 1, 50, 2), GP_LATE(2, 3, 56, 2),
    GP_HIT(2, 4, 70), GP_LATE(2, 5, 50, 2), GP_LATE(2, 7, 56, 2),
    GP_HIT(2, 8, 72), GP_LATE(2, 9, 50, 2), GP_LATE(2, 11, 56, 2),
    GP_HIT(2, 12, 70), GP_LATE(2, 13, 50, 2),
    GP_HIT(6, 7, 60), GP_HIT(4, 13, 84), GP_HIT(5, 14, 88), GP_HIT(5, 15, 94),
};

// --- Afro Poly 4x4 (HOUSE / DUB, 120) ---------------------------------------
// Afro-house / Amapiano polyrhythm over 4x4 kick: no 2&4 snare, rim clave + conga dialogue.
inline constexpr Event kAfroPoly4x4A[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 4, 116), GP_HIT(0, 8, 120), GP_HIT(0, 12, 116),
    GP_HIT(6, 3, 94), GP_HIT(6, 6, 98), GP_HIT(6, 10, 92), GP_HIT(6, 12, 88),
    GP_HIT(4, 2, 76), GP_HIT(4, 11, 86),
    GP_HIT(5, 7, 72), GP_HIT(5, 14, 94), GP_HIT(5, 15, 62),
    GP_HIT(2, 1, 50), GP_HIT(2, 5, 52), GP_HIT(2, 9, 50), GP_HIT(2, 13, 54),
};
inline constexpr Event kAfroPoly4x4B[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 4, 116), GP_HIT(0, 8, 120), GP_HIT(0, 12, 116), GP_HIT(0, 15, 68),
    GP_HIT(6, 3, 94), GP_HIT(6, 6, 98), GP_HIT(6, 10, 92), GP_HIT(6, 12, 88),
    GP_HIT(4, 2, 76), GP_HIT(4, 9, 60), GP_HIT(4, 11, 88),
    GP_HIT(5, 5, 68), GP_HIT(5, 7, 74), GP_HIT(5, 14, 98),
    GP_HIT(2, 1, 50), GP_HIT(2, 5, 52), GP_HIT(2, 9, 50), GP_HIT(2, 13, 54),
    GP_HIT(3, 10, 72),
};

// --- Dembow 4x4 Pulse (DUB / HIP-HOP, 98) -----------------------------------
// Heavy 4-on-the-floor kick with 3-3-2 tresillo snare on steps 3, 6, 11, 14.
inline constexpr Event kDembow4x4PulseA[] = {
    GP_HIT(0, 0, 124), GP_HIT(0, 4, 118), GP_HIT(0, 8, 124), GP_HIT(0, 12, 118),
    GP_HIT(1, 3, 112), GP_HIT(1, 6, 116), GP_HIT(1, 11, 112), GP_HIT(1, 14, 118),
    GP_HIT(6, 0, 82), GP_HIT(6, 8, 82),
    GP_HIT(2, 0, 68), GP_HIT(2, 2, 54), GP_HIT(2, 4, 66), GP_HIT(2, 6, 54),
    GP_HIT(2, 8, 68), GP_HIT(2, 10, 54), GP_HIT(2, 12, 66), GP_HIT(2, 14, 54),
};
inline constexpr Event kDembow4x4PulseB[] = {
    GP_HIT(0, 0, 124), GP_HIT(0, 4, 118), GP_HIT(0, 7, 66), GP_HIT(0, 8, 124), GP_HIT(0, 12, 118),
    GP_HIT(1, 3, 112), GP_HIT(1, 6, 116), GP_HIT(1, 11, 112), GP_HIT(1, 14, 118), GP_HIT(1, 15, 64),
    GP_HIT(7, 6, 88), GP_HIT(7, 14, 92),
    GP_HIT(6, 0, 82), GP_HIT(6, 8, 82),
    GP_HIT(2, 0, 68), GP_HIT(2, 2, 54), GP_HIT(2, 4, 66),
    GP_HIT(2, 8, 68), GP_HIT(2, 10, 54), GP_HIT(2, 12, 66),
    GP_HIT(3, 14, 78), GP_HIT(5, 9, 70),
};

// --- EBM Industrial 4x4 (TECHNO / ELECTRO, 132) -----------------------------
// Relentless 4x4 kick + 16th machine-gun hats + syncopated industrial snare/rim clang.
inline constexpr Event kEbmIndustrial4x4A[] = {
    GP_HIT(0, 0, 126), GP_HIT(0, 4, 124), GP_HIT(0, 8, 126), GP_HIT(0, 12, 124),
    GP_HIT(1, 4, 120), GP_HIT(1, 10, 96), GP_HIT(1, 12, 122),
    GP_HIT(7, 4, 108), GP_HIT(7, 12, 112),
    GP_HIT(2, 0, 84), GP_HIT(2, 1, 58), GP_HIT(2, 2, 74), GP_HIT(2, 3, 58),
    GP_HIT(2, 4, 84), GP_HIT(2, 5, 58), GP_HIT(2, 6, 74), GP_HIT(2, 7, 58),
    GP_HIT(2, 8, 84), GP_HIT(2, 9, 58), GP_HIT(2, 10, 74), GP_HIT(2, 11, 58),
    GP_HIT(2, 12, 84), GP_HIT(2, 13, 58), GP_HIT(2, 14, 74), GP_HIT(2, 15, 62),
    GP_HIT(6, 7, 82), GP_HIT(6, 15, 86), GP_HIT(4, 11, 78),
};
inline constexpr Event kEbmIndustrial4x4B[] = {
    GP_HIT(0, 0, 126), GP_HIT(0, 4, 124), GP_HIT(0, 8, 126), GP_HIT(0, 12, 124), GP_HIT(0, 14, 96),
    GP_HIT(1, 4, 120), GP_HIT(1, 10, 100), GP_HIT(1, 12, 122), GP_HIT(1, 15, 92),
    GP_HIT(7, 4, 108), GP_HIT(7, 12, 112),
    GP_HIT(2, 0, 84), GP_HIT(2, 1, 58), GP_HIT(2, 2, 74), GP_HIT(2, 3, 58),
    GP_HIT(2, 4, 84), GP_HIT(2, 5, 58), GP_HIT(2, 6, 74), GP_HIT(2, 7, 58),
    GP_HIT(2, 8, 84), GP_HIT(2, 9, 58), GP_HIT(2, 10, 74), GP_HIT(2, 11, 58),
    GP_HIT(2, 12, 84), GP_HIT(2, 13, 58),
    GP_HIT(3, 14, 92), GP_HIT(6, 3, 78), GP_HIT(6, 7, 84),
    GP_HIT(4, 11, 82), GP_HIT(5, 13, 86),
};

// --- Bristol Trip-Hop (HIP-HOP / DUB, 82) -----------------------------------
// Heavy slow crunch: double-kick on 0-1 and 8-10, dry snare + ghostly echo.
inline constexpr Event kBristolTripHopA[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 1, 78), GP_HIT(0, 8, 112), GP_HIT(0, 10, 116),
    GP_HIT(1, 4, 116), GP_HIT(1, 7, 44), GP_HIT(1, 12, 118), GP_HIT(1, 15, 48),
    GP_HIT(2, 0, 74), GP_HIT(2, 2, 58), GP_HIT(2, 4, 72), GP_HIT(2, 6, 58),
    GP_HIT(2, 8, 74), GP_HIT(2, 10, 58), GP_HIT(2, 12, 72), GP_HIT(2, 14, 60),
    GP_HIT(3, 11, 72), GP_HIT(6, 6, 64),
};
inline constexpr Event kBristolTripHopB[] = {
    GP_HIT(0, 0, 120), GP_HIT(0, 1, 78), GP_HIT(0, 7, 62), GP_HIT(0, 8, 112), GP_HIT(0, 10, 116),
    GP_HIT(1, 4, 116), GP_HIT(1, 12, 118), GP_HIT(1, 14, 52), GP_HIT(1, 15, 74),
    GP_HIT(7, 12, 86),
    GP_HIT(2, 0, 74), GP_HIT(2, 2, 58), GP_HIT(2, 4, 72), GP_HIT(2, 6, 58),
    GP_HIT(2, 8, 74), GP_HIT(2, 10, 58), GP_HIT(2, 12, 72),
    GP_HIT(3, 11, 74), GP_HIT(3, 14, 70), GP_HIT(4, 9, 58),
};

// --- 808 Halftime Trap (HIP-HOP / ELECTRO, 140) -----------------------------
// True half-time clap/snare on step 8 (beat 3) with syncopated 808 kicks and 16th hat rolls.
inline constexpr Event k808HalftimeTrapA[] = {
    GP_HIT(0, 0, 126), GP_HIT(0, 7, 102), GP_HIT(0, 10, 118),
    GP_HIT(1, 8, 122), GP_HIT(7, 8, 118),
    GP_HIT(3, 2, 80),
    GP_HIT(2, 0, 82), GP_HIT(2, 3, 56), GP_HIT(2, 4, 80), GP_HIT(2, 6, 76),
    GP_HIT(2, 8, 82), GP_HIT(2, 10, 76), GP_HIT(2, 12, 80),
    GP_HIT(2, 13, 62), GP_HIT(2, 14, 74), GP_HIT(2, 15, 58),
    GP_HIT(6, 4, 74), GP_HIT(6, 11, 68),
};
inline constexpr Event k808HalftimeTrapB[] = {
    GP_HIT(0, 0, 126), GP_HIT(0, 3, 94), GP_HIT(0, 7, 102), GP_HIT(0, 10, 118), GP_HIT(0, 14, 98),
    GP_HIT(1, 8, 122), GP_HIT(1, 15, 60), GP_HIT(7, 8, 118),
    GP_HIT(3, 6, 82),
    GP_HIT(2, 0, 82), GP_HIT(2, 1, 58), GP_HIT(2, 2, 76), GP_HIT(2, 3, 56),
    GP_HIT(2, 4, 80), GP_HIT(2, 7, 54), GP_HIT(2, 8, 82), GP_HIT(2, 10, 76),
    GP_HIT(2, 12, 80), GP_HIT(2, 13, 66), GP_HIT(2, 14, 76), GP_HIT(2, 15, 64),
    GP_HIT(6, 4, 74), GP_HIT(5, 11, 76), GP_HIT(5, 12, 70),
};

// --- Amen Jungle Chop (BREAKS, 168) -----------------------------------------
// Classic Amen geometry: double kick 0-2 + 10, ghosted shuffle 7-9, displaced chop in V2.
inline constexpr Event kAmenJungleChopA[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 2, 114), GP_HIT(0, 10, 118),
    GP_HIT(1, 4, 120), GP_HIT(1, 7, 68), GP_HIT(1, 9, 64), GP_HIT(1, 12, 122), GP_HIT(1, 15, 66),
    GP_HIT(2, 0, 84), GP_HIT(2, 2, 74), GP_HIT(2, 4, 82),
    GP_HIT(2, 8, 84), GP_HIT(2, 10, 76), GP_HIT(2, 12, 82), GP_HIT(2, 14, 76),
    GP_HIT(3, 6, 90), GP_HIT(6, 3, 54), GP_HIT(6, 11, 56),
};
inline constexpr Event kAmenJungleChopB[] = {
    GP_HIT(0, 0, 122), GP_HIT(0, 2, 114), GP_HIT(0, 8, 108),
    GP_HIT(1, 4, 120), GP_HIT(1, 7, 72), GP_HIT(1, 9, 68), GP_HIT(1, 11, 96), GP_HIT(1, 14, 124),
    GP_HIT(2, 0, 84), GP_HIT(2, 2, 74), GP_HIT(2, 4, 82), GP_HIT(2, 8, 84), GP_HIT(2, 12, 82),
    GP_HIT(3, 6, 92), GP_HIT(3, 10, 88),
    GP_HIT(4, 13, 88), GP_HIT(5, 15, 94),
};

// --- Clyde Funk Pocket (BREAKS / HIP-HOP, 102) ------------------------------
// Funky Drummer pocket: 16th closed hats choking into OHat sighs on steps 7 & 14 + ghost snares.
inline constexpr Event kClydeFunkPocketA[] = {
    GP_HIT(0, 0, 118), GP_HIT(0, 2, 96), GP_HIT(0, 6, 86), GP_HIT(0, 10, 112), GP_HIT(0, 13, 78),
    GP_HIT(1, 4, 118), GP_HIT(1, 7, 48), GP_HIT(1, 9, 46),
    GP_HIT(1, 11, 50), GP_HIT(1, 12, 120), GP_HIT(1, 15, 48),
    GP_HIT(2, 0, 80), GP_HIT(2, 1, 52), GP_HIT(2, 2, 74), GP_HIT(2, 3, 54),
    GP_HIT(2, 4, 78), GP_HIT(2, 5, 52), GP_HIT(2, 6, 74),
    GP_HIT(2, 8, 80), GP_HIT(2, 9, 52), GP_HIT(2, 10, 74), GP_HIT(2, 11, 54),
    GP_HIT(2, 12, 78), GP_HIT(2, 13, 52), GP_HIT(2, 15, 56),
    GP_HIT(3, 7, 82), GP_HIT(3, 14, 86),
};
inline constexpr Event kClydeFunkPocketB[] = {
    GP_HIT(0, 0, 118), GP_HIT(0, 2, 96), GP_HIT(0, 6, 86), GP_HIT(0, 10, 112), GP_HIT(0, 14, 88),
    GP_HIT(1, 4, 118), GP_HIT(1, 7, 50), GP_HIT(1, 9, 48),
    GP_HIT(1, 11, 54), GP_HIT(1, 12, 120), GP_HIT(1, 13, 52), GP_HIT(1, 15, 74),
    GP_HIT(2, 0, 80), GP_HIT(2, 1, 52), GP_HIT(2, 2, 74), GP_HIT(2, 3, 54),
    GP_HIT(2, 4, 78), GP_HIT(2, 5, 52), GP_HIT(2, 6, 74),
    GP_HIT(2, 8, 80), GP_HIT(2, 9, 52), GP_HIT(2, 10, 74), GP_HIT(2, 11, 54), GP_HIT(2, 12, 78),
    GP_HIT(3, 7, 82), GP_HIT(3, 14, 88), GP_HIT(6, 3, 64), GP_HIT(5, 15, 72),
};

// --- Bossa Lounge Clave (LO-FI / DUB, 112) ----------------------------------
// Surdo kick pulse (0-3, 8-11) with classic bossa cross-stick clave (0, 3, 6, 10, 13).
inline constexpr Event kBossaLoungeClaveA[] = {
    GP_HIT(0, 0, 108), GP_HIT(0, 3, 78), GP_HIT(0, 8, 106), GP_HIT(0, 11, 78),
    GP_HIT(6, 0, 88), GP_HIT(6, 3, 84), GP_HIT(6, 6, 90), GP_HIT(6, 10, 86), GP_HIT(6, 13, 88),
    GP_HIT(2, 0, 64), GP_HIT(2, 2, 52), GP_HIT(2, 4, 62), GP_HIT(2, 6, 52),
    GP_HIT(2, 8, 64), GP_HIT(2, 10, 52), GP_HIT(2, 12, 62), GP_HIT(2, 14, 54),
    GP_HIT(5, 7, 60), GP_HIT(5, 15, 64),
};
inline constexpr Event kBossaLoungeClaveB[] = {
    GP_HIT(0, 0, 108), GP_HIT(0, 3, 78), GP_HIT(0, 7, 62),
    GP_HIT(0, 8, 106), GP_HIT(0, 11, 78), GP_HIT(0, 15, 64),
    GP_HIT(6, 0, 88), GP_HIT(6, 3, 84), GP_HIT(6, 6, 90), GP_HIT(6, 10, 86), GP_HIT(6, 13, 88),
    GP_HIT(2, 0, 64), GP_HIT(2, 1, 42), GP_HIT(2, 2, 54), GP_HIT(2, 4, 62),
    GP_HIT(2, 5, 42), GP_HIT(2, 6, 54), GP_HIT(2, 8, 64), GP_HIT(2, 9, 42),
    GP_HIT(2, 10, 54), GP_HIT(2, 12, 62), GP_HIT(2, 13, 42),
    GP_HIT(3, 14, 68), GP_HIT(4, 11, 62), GP_HIT(5, 7, 64), GP_HIT(5, 15, 70),
};

#undef GP_HIT
#undef GP_LATE
#undef GP_EARLY

#define GP_PATTERN(id, slot, function, events) \
  {id, slot, function, events, static_cast<uint16_t>(sizeof(events) / sizeof(events[0]))}

inline constexpr Pattern kChicagoJack909[] = {
    GP_PATTERN("PRESET_CHICAGO_JACK_909_V1", "V1", "BASE", kChicagoJack909A),
    GP_PATTERN("PRESET_CHICAGO_JACK_909_V2", "V2", "DEVELOPMENT", kChicagoJack909B),
};
inline constexpr Pattern kDirtyTechHouse[] = {
    GP_PATTERN("PRESET_DIRTY_TECH_HOUSE_V1", "V1", "BASE", kDirtyTechHouseA),
    GP_PATTERN("PRESET_DIRTY_TECH_HOUSE_V2", "V2", "DEVELOPMENT", kDirtyTechHouseB),
};
inline constexpr Pattern kDetroit909Roller[] = {
    GP_PATTERN("PRESET_DETROIT_909_ROLLER_V1", "V1", "BASE", kDetroit909RollerA),
    GP_PATTERN("PRESET_DETROIT_909_ROLLER_V2", "V2", "DEVELOPMENT", kDetroit909RollerB),
};
inline constexpr Pattern kHardgrooveTribal[] = {
    GP_PATTERN("PRESET_HARDGROOVE_TRIBAL_V1", "V1", "BASE", kHardgrooveTribalA),
    GP_PATTERN("PRESET_HARDGROOVE_TRIBAL_V2", "V2", "DEVELOPMENT", kHardgrooveTribalB),
};
inline constexpr Pattern kBoomBapHeadnod[] = {
    GP_PATTERN("PRESET_BOOM_BAP_HEADNOD_V1", "V1", "BASE", kBoomBapHeadnodA),
    GP_PATTERN("PRESET_BOOM_BAP_HEADNOD_V2", "V2", "DEVELOPMENT", kBoomBapHeadnodB),
};
inline constexpr Pattern kDustyChillhop[] = {
    GP_PATTERN("PRESET_DUSTY_CHILLHOP_V1", "V1", "BASE", kDustyChillhopA),
    GP_PATTERN("PRESET_DUSTY_CHILLHOP_V2", "V2", "DEVELOPMENT", kDustyChillhopB),
};
inline constexpr Pattern kDrunkenDilla[] = {
    GP_PATTERN("PRESET_DRUNKEN_DILLA_V1", "V1", "BASE", kDrunkenDillaA),
    GP_PATTERN("PRESET_DRUNKEN_DILLA_V2", "V2", "DEVELOPMENT", kDrunkenDillaB),
};
inline constexpr Pattern kJazzBrushLazy[] = {
    GP_PATTERN("PRESET_JAZZ_BRUSH_LAZY_V1", "V1", "BASE", kJazzBrushLazyA),
    GP_PATTERN("PRESET_JAZZ_BRUSH_LAZY_V2", "V2", "DEVELOPMENT", kJazzBrushLazyB),
};
inline constexpr Pattern kRainyTapeSleep[] = {
    GP_PATTERN("PRESET_RAINY_TAPE_SLEEP_V1", "V1", "BASE", kRainyTapeSleepA),
    GP_PATTERN("PRESET_RAINY_TAPE_SLEEP_V2", "V2", "DEVELOPMENT", kRainyTapeSleepB),
};
inline constexpr Pattern kVinylSoulBounce[] = {
    GP_PATTERN("PRESET_VINYL_SOUL_BOUNCE_V1", "V1", "BASE", kVinylSoulBounceA),
    GP_PATTERN("PRESET_VINYL_SOUL_BOUNCE_V2", "V2", "DEVELOPMENT", kVinylSoulBounceB),
};
inline constexpr Pattern kLoFiTapeHouse[] = {
    GP_PATTERN("PRESET_LOFI_TAPE_HOUSE_V1", "V1", "BASE", kLoFiTapeHouseA),
    GP_PATTERN("PRESET_LOFI_TAPE_HOUSE_V2", "V2", "DEVELOPMENT", kLoFiTapeHouseB),
};
inline constexpr Pattern kPure4x4Kick[] = {
    GP_PATTERN("PRESET_PURE_4X4_KICK_V1", "V1", "BASE", kPure4x4KickA),
    GP_PATTERN("PRESET_PURE_4X4_KICK_V2", "V2", "DEVELOPMENT", kPure4x4KickB),
};
inline constexpr Pattern kFrenchFilter4x4[] = {
    GP_PATTERN("PRESET_FRENCH_FILTER_4X4_V1", "V1", "BASE", kFrenchFilter4x4A),
    GP_PATTERN("PRESET_FRENCH_FILTER_4X4_V2", "V2", "DEVELOPMENT", kFrenchFilter4x4B),
};
inline constexpr Pattern kAfroPoly4x4[] = {
    GP_PATTERN("PRESET_AFRO_POLY_4X4_V1", "V1", "BASE", kAfroPoly4x4A),
    GP_PATTERN("PRESET_AFRO_POLY_4X4_V2", "V2", "DEVELOPMENT", kAfroPoly4x4B),
};
inline constexpr Pattern kDembow4x4Pulse[] = {
    GP_PATTERN("PRESET_DEMBOW_4X4_PULSE_V1", "V1", "BASE", kDembow4x4PulseA),
    GP_PATTERN("PRESET_DEMBOW_4X4_PULSE_V2", "V2", "DEVELOPMENT", kDembow4x4PulseB),
};
inline constexpr Pattern kEbmIndustrial4x4[] = {
    GP_PATTERN("PRESET_EBM_INDUSTRIAL_4X4_V1", "V1", "BASE", kEbmIndustrial4x4A),
    GP_PATTERN("PRESET_EBM_INDUSTRIAL_4X4_V2", "V2", "DEVELOPMENT", kEbmIndustrial4x4B),
};
inline constexpr Pattern kBristolTripHop[] = {
    GP_PATTERN("PRESET_BRISTOL_TRIP_HOP_V1", "V1", "BASE", kBristolTripHopA),
    GP_PATTERN("PRESET_BRISTOL_TRIP_HOP_V2", "V2", "DEVELOPMENT", kBristolTripHopB),
};
inline constexpr Pattern k808HalftimeTrap[] = {
    GP_PATTERN("PRESET_808_HALFTIME_TRAP_V1", "V1", "BASE", k808HalftimeTrapA),
    GP_PATTERN("PRESET_808_HALFTIME_TRAP_V2", "V2", "DEVELOPMENT", k808HalftimeTrapB),
};
inline constexpr Pattern kAmenJungleChop[] = {
    GP_PATTERN("PRESET_AMEN_JUNGLE_CHOP_V1", "V1", "BASE", kAmenJungleChopA),
    GP_PATTERN("PRESET_AMEN_JUNGLE_CHOP_V2", "V2", "DEVELOPMENT", kAmenJungleChopB),
};
inline constexpr Pattern kClydeFunkPocket[] = {
    GP_PATTERN("PRESET_CLYDE_FUNK_POCKET_V1", "V1", "BASE", kClydeFunkPocketA),
    GP_PATTERN("PRESET_CLYDE_FUNK_POCKET_V2", "V2", "DEVELOPMENT", kClydeFunkPocketB),
};
inline constexpr Pattern kBossaLoungeClave[] = {
    GP_PATTERN("PRESET_BOSSA_LOUNGE_CLAVE_V1", "V1", "BASE", kBossaLoungeClaveA),
    GP_PATTERN("PRESET_BOSSA_LOUNGE_CLAVE_V2", "V2", "DEVELOPMENT", kBossaLoungeClaveB),
};

#undef GP_PATTERN

#define GP_RECIPE(id, key, name, bpm, swing, patterns) \
  {id, key, name, bpm, swing, patterns, static_cast<uint8_t>(sizeof(patterns) / sizeof(patterns[0]))}

struct Entry {
  Recipe recipe;
  Group group;
  Group secondaryGroup = Group::Count;
};

// Stable ids are private to Source::Preset (1xx), so they cannot collide with
// vocabulary archetype ids or Atlas runtime recipe ids. swingPercent is
// informational only: the browser does not apply swing (same as Atlas drums).
inline constexpr Entry kEntries[] = {
    {GP_RECIPE(101, "PRESET_CHICAGO_JACK_909", "Chicago Jack 909", 124, 50, kChicagoJack909), Group::House},
    {GP_RECIPE(102, "PRESET_DIRTY_TECH_HOUSE", "Dirty Tech House", 126, 54, kDirtyTechHouse), Group::House},
    {GP_RECIPE(103, "PRESET_DETROIT_909_ROLLER", "Detroit 909 Roller", 136, 50, kDetroit909Roller), Group::Techno},
    {GP_RECIPE(104, "PRESET_HARDGROOVE_TRIBAL", "Hardgroove Tribal", 138, 50, kHardgrooveTribal), Group::Techno},
    {GP_RECIPE(105, "PRESET_BOOM_BAP_HEADNOD", "Boom Bap Headnod", 92, 57, kBoomBapHeadnod), Group::HipHop},
    {GP_RECIPE(106, "PRESET_DUSTY_CHILLHOP", "Dusty Chillhop", 78, 58, kDustyChillhop), Group::LoFi, Group::HipHop},
    {GP_RECIPE(107, "PRESET_DRUNKEN_DILLA", "Drunken Dilla", 84, 62, kDrunkenDilla), Group::LoFi, Group::HipHop},
    {GP_RECIPE(108, "PRESET_JAZZ_BRUSH_LAZY", "Jazz Brush Lazy", 74, 60, kJazzBrushLazy), Group::LoFi},
    {GP_RECIPE(109, "PRESET_RAINY_TAPE_SLEEP", "Rainy Tape Sleep", 68, 55, kRainyTapeSleep), Group::LoFi},
    {GP_RECIPE(110, "PRESET_VINYL_SOUL_BOUNCE", "Vinyl Soul Bounce", 88, 56, kVinylSoulBounce), Group::LoFi, Group::HipHop},
    {GP_RECIPE(111, "PRESET_LOFI_TAPE_HOUSE", "Lo-Fi Tape House", 118, 56, kLoFiTapeHouse), Group::LoFi, Group::House},
    {GP_RECIPE(112, "PRESET_PURE_4X4_KICK", "Pure 4x4 Kick", 124, 50, kPure4x4Kick), Group::House, Group::Techno},
    {GP_RECIPE(113, "PRESET_FRENCH_FILTER_4X4", "French Filter 4x4", 122, 53, kFrenchFilter4x4), Group::House},
    {GP_RECIPE(114, "PRESET_AFRO_POLY_4X4", "Afro Poly 4x4", 120, 54, kAfroPoly4x4), Group::House, Group::Dub},
    {GP_RECIPE(115, "PRESET_DEMBOW_4X4_PULSE", "Dembow 4x4 Pulse", 98, 50, kDembow4x4Pulse), Group::Dub, Group::HipHop},
    {GP_RECIPE(116, "PRESET_EBM_INDUSTRIAL_4X4", "EBM Industrial 4x4", 132, 50, kEbmIndustrial4x4), Group::Techno, Group::Electro},
    {GP_RECIPE(117, "PRESET_BRISTOL_TRIP_HOP", "Bristol Trip-Hop", 82, 54, kBristolTripHop), Group::HipHop, Group::Dub},
    {GP_RECIPE(118, "PRESET_808_HALFTIME_TRAP", "808 Halftime Trap", 140, 50, k808HalftimeTrap), Group::HipHop, Group::Electro},
    {GP_RECIPE(119, "PRESET_AMEN_JUNGLE_CHOP", "Amen Jungle Chop", 168, 50, kAmenJungleChop), Group::Breaks},
    {GP_RECIPE(120, "PRESET_CLYDE_FUNK_POCKET", "Clyde Funk Pocket", 102, 54, kClydeFunkPocket), Group::Breaks, Group::HipHop},
    {GP_RECIPE(121, "PRESET_BOSSA_LOUNGE_CLAVE", "Bossa Lounge Clave", 112, 52, kBossaLoungeClave), Group::LoFi, Group::Dub},
};

#undef GP_RECIPE

inline constexpr unsigned kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);

}  // namespace Presets
}  // namespace RhythmBrowser

#endif  // GROOVEPUTER_GENERATION_RHYTHM_BROWSER_PRESETS_H
