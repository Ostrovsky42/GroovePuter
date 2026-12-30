#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "src/input/external_drum_lane.h"
#include "src/midi/smf_effective_route.h"
#include "src/midi/smf_routing.h"
#include "src/midi/smf_session_generation.h"
#include "src/midi/smf_track_output_route.h"

using namespace GroovePuterMidi;
using namespace GroovePuterInput;

namespace {

constexpr bool sameStr(const char* a, const char* b) {
    if (a == nullptr && b == nullptr) return true;
    if (a == nullptr || b == nullptr) return false;
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) return false;
        ++a;
        ++b;
    }
    return *a == *b;
}

SmfTrackInfoSnapshot onChannels(uint16_t mask) {
    SmfTrackInfoSnapshot info{};
    info.channelMask = mask;
    info.flags = SmfTrackInfoSnapshot::kAudible;
    return info;
}

const char* formatLabel(const SmfEffectiveRoute& route, const SmfProfileMap& map) {
    static char buf[12];
    formatEffectiveSmfRoute(route, map, buf, sizeof(buf));
    return buf;
}

// Compile-time constexpr verification: 0 bytes static DRAM, full constexpr eval.
constexpr SmfProfileMap kSeqtrakMap = seqtrakSmfProfileMap();
constexpr SmfProfileMap kGmMap = generalMidiSmfProfileMap();
constexpr SmfProfileMap kReaperMap = reaperSmfProfileMap();
constexpr SmfProfileMap kFm1Map = genericMelodicSmfProfileMap();

static_assert(kSeqtrakMap.synth1Channel == 7 && kSeqtrakMap.synth2Channel == 8 &&
              kSeqtrakMap.dxChannel == 9 &&
              kSeqtrakMap.drumKind == SmfDrumTargetKind::SeqtrakFixedChannels &&
              kSeqtrakMap.drumChannel == 0 && kSeqtrakMap.destinationCount == 10,
              "seqtrakSmfProfileMap mismatch");
static_assert(kGmMap.synth1Channel == 0 && kGmMap.synth2Channel == 1 &&
              kGmMap.dxChannel == 2 &&
              kGmMap.drumKind == SmfDrumTargetKind::GeneralMidiCh10 &&
              kGmMap.drumChannel == 9 && kGmMap.destinationCount == 16,
              "generalMidiSmfProfileMap mismatch");
static_assert(kReaperMap.synth1Channel == 1 && kReaperMap.synth2Channel == 3 &&
              kReaperMap.dxChannel == 2 &&
              kReaperMap.drumKind == SmfDrumTargetKind::SingleChannelNotes &&
              kReaperMap.drumChannel == 0 && kReaperMap.destinationCount == 16,
              "reaperSmfProfileMap mismatch");
static_assert(kFm1Map.synth1Channel == 0 && kFm1Map.synth2Channel == 1 &&
              kFm1Map.dxChannel == 2 &&
              kFm1Map.drumKind == SmfDrumTargetKind::None &&
              kFm1Map.drumChannel == 0 && kFm1Map.destinationCount == 16,
              "genericMelodicSmfProfileMap mismatch");

static_assert(routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kGmMap, 9, 36).channel == 9 &&
              routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kGmMap, 9, 36).note == 36 &&
              routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kGmMap, 9, 36).mapped,
              "GM drum mapping must pass CH10 note");
static_assert(routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kReaperMap, 9, 42).channel == 0 &&
              routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kReaperMap, 9, 42).note == 42 &&
              routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kReaperMap, 9, 42).mapped,
              "REAPER drum mapping must route CH10 to CH1");
static_assert(!routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kFm1Map, 9, 36).mapped,
              "GenericMelodic must drop CH10 drums");
static_assert(sameStr(smfDestinationLabelForMap(kReaperMap, 2), "CHORDS"),
              "smfDestinationLabelForMap must be constexpr");
static_assert(resolveSmfEffectiveRouteWithMap(false, kReaperMap, 0, false, -1).output == 1,
              "resolveSmfEffectiveRouteWithMap primitive overload must be constexpr");
static_assert(externalDrumRouteForNote(ExternalDrumMapKind::GeneralMidiCh10, 60).channel == 9 &&
              externalDrumRouteForNote(ExternalDrumMapKind::GeneralMidiCh10, 60).note == 36,
              "externalDrumRouteForNote must be constexpr");

}  // namespace

int main() {
    // 1. Seqtrak profile map is 100% compatible with legacy routeSmfNote / routeSmfTrackNote.
    for (uint8_t ch = 0; ch < 16; ++ch) {
        for (uint8_t note = 35; note <= 72; ++note) {
            const SmfRoutedNote legacy = routeSmfNote(SmfRoutingMode::Seqtrak, ch, note);
            const SmfRoutedNote mapped = routeSmfNoteWithMap(
                SmfRoutingMode::Seqtrak, kSeqtrakMap, ch, note);
            assert(legacy.mapped == mapped.mapped);
            assert(legacy.channel == mapped.channel);
            assert(legacy.note == mapped.note);

            const SmfRoutedNote rawLegacy = routeSmfNote(SmfRoutingMode::Raw, ch, note);
            const SmfRoutedNote rawMapped = routeSmfNoteWithMap(
                SmfRoutingMode::Raw, kSeqtrakMap, ch, note);
            assert(rawLegacy.mapped == rawMapped.mapped);
            assert(rawLegacy.channel == rawMapped.channel);
            assert(rawLegacy.note == rawMapped.note);

            for (int8_t ovr = -1; ovr <= 10; ++ovr) {
                const SmfRoutedNote legTrk = routeSmfTrackNote(
                    SmfRoutingMode::Seqtrak, ch, note, ovr);
                const SmfRoutedNote mapTrk = routeSmfTrackNoteWithMap(
                    SmfRoutingMode::Seqtrak, kSeqtrakMap, ch, note, ovr);
                assert(legTrk.mapped == mapTrk.mapped);
                assert(legTrk.channel == mapTrk.channel);
                assert(legTrk.note == mapTrk.note);
            }
        }
    }

    // 2. General MIDI profile map.
    {
        const SmfRoutedNote s1 = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kGmMap, 0, 60);
        const SmfRoutedNote s2 = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kGmMap, 1, 64);
        const SmfRoutedNote dx = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kGmMap, 2, 67);
        const SmfRoutedNote dr = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kGmMap, 9, 38);
        const SmfRoutedNote ex = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kGmMap, 4, 60);
        assert(s1.mapped && s1.channel == 0 && s1.note == 60);
        assert(s2.mapped && s2.channel == 1 && s2.note == 64);
        assert(dx.mapped && dx.channel == 2 && dx.note == 67);
        assert(dr.mapped && dr.channel == 9 && dr.note == 38);
        assert(!ex.mapped);

        const SmfRoutedNote ovrValid = routeSmfTrackNoteWithMap(
            SmfRoutingMode::Seqtrak, kGmMap, 4, 72, 15);
        const SmfRoutedNote ovrBad = routeSmfTrackNoteWithMap(
            SmfRoutingMode::Seqtrak, kGmMap, 0, 60, 16);
        const SmfRoutedNote rawOvr = routeSmfTrackNoteWithMap(
            SmfRoutingMode::Raw, kGmMap, 4, 72, 15);
        assert(ovrValid.mapped && ovrValid.channel == 15 && ovrValid.note == 72);
        assert(!ovrBad.mapped);
        assert(rawOvr.mapped && rawOvr.channel == 4 && rawOvr.note == 72);
    }

    // 3. REAPER profile map.
    {
        const SmfRoutedNote bass = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kReaperMap, 0, 40);
        const SmfRoutedNote melody = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kReaperMap, 1, 72);
        const SmfRoutedNote chords = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kReaperMap, 2, 60);
        const SmfRoutedNote drums = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kReaperMap, 9, 36);
        const SmfRoutedNote extra = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kReaperMap, 3, 60);
        assert(bass.mapped && bass.channel == 1 && bass.note == 40);
        assert(melody.mapped && melody.channel == 3 && melody.note == 72);
        assert(chords.mapped && chords.channel == 2 && chords.note == 60);
        assert(drums.mapped && drums.channel == 0 && drums.note == 36);
        assert(!extra.mapped);

        const SmfRoutedNote ovr = routeSmfTrackNoteWithMap(
            SmfRoutingMode::Seqtrak, kReaperMap, 3, 55, 11);
        assert(ovr.mapped && ovr.channel == 11 && ovr.note == 55);

        // Custom SingleChannelNotes with invalid drumChannel > 15 falls back to CH1 (0).
        constexpr SmfProfileMap kWeirdSingle{1, 2, 3, SmfDrumTargetKind::SingleChannelNotes, 20, 16};
        const SmfRoutedNote fallback = routeSmfNoteWithMap(
            SmfRoutingMode::Seqtrak, kWeirdSingle, 9, 42);
        assert(fallback.mapped && fallback.channel == 0 && fallback.note == 42);
    }

    // 4. GenericMelodic (FM-1) profile map.
    {
        const SmfRoutedNote c1 = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kFm1Map, 0, 60);
        const SmfRoutedNote c2 = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kFm1Map, 1, 64);
        const SmfRoutedNote c3 = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kFm1Map, 2, 67);
        const SmfRoutedNote dr = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kFm1Map, 9, 36);
        const SmfRoutedNote ex = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kFm1Map, 5, 60);
        assert(c1.mapped && c1.channel == 0 && c1.note == 60);
        assert(c2.mapped && c2.channel == 1 && c2.note == 64);
        assert(c3.mapped && c3.channel == 2 && c3.note == 67);
        assert(!dr.mapped);
        assert(!ex.mapped);

        const SmfRoutedNote ovr = routeSmfTrackNoteWithMap(
            SmfRoutingMode::Seqtrak, kFm1Map, 9, 36, 7);
        assert(ovr.mapped && ovr.channel == 7 && ovr.note == 36);
    }

    // 5. Destination labels.
    {
        constexpr const char* kExpectedSeqtrak[10] = {
            "KICK", "SNARE", "CLAP", "HAT-C", "HAT-O",
            "PERC", "CYM", "SYN1", "SYN2", "DX"
        };
        for (uint8_t ch = 0; ch < 10; ++ch) {
            assert(sameStr(smfDestinationLabelForMap(kSeqtrakMap, ch), kExpectedSeqtrak[ch]));
        }
        assert(smfDestinationLabelForMap(kSeqtrakMap, 10) == nullptr);

        assert(sameStr(smfDestinationLabelForMap(kReaperMap, 0), "DRUMS"));
        assert(sameStr(smfDestinationLabelForMap(kReaperMap, 1), "BASS"));
        assert(sameStr(smfDestinationLabelForMap(kReaperMap, 2), "CHORDS"));
        assert(sameStr(smfDestinationLabelForMap(kReaperMap, 3), "MELODY"));
        assert(smfDestinationLabelForMap(kReaperMap, 4) == nullptr);

        for (uint8_t ch = 0; ch < 16; ++ch) {
            if (ch == 9) {
                assert(sameStr(smfDestinationLabelForMap(kGmMap, ch), "DRUMS"));
            } else {
                assert(smfDestinationLabelForMap(kGmMap, ch) == nullptr);
            }
            assert(smfDestinationLabelForMap(kFm1Map, ch) == nullptr);
        }
    }

    // 6. resolveSmfEffectiveRouteWithMap + formatEffectiveSmfRoute + smfOutputIsMelodic.
    {
        const SmfTrackInfoSnapshot ch1 = onChannels(1u << 0);
        const SmfTrackInfoSnapshot ch2 = onChannels(1u << 1);
        const SmfTrackInfoSnapshot ch3 = onChannels(1u << 2);
        const SmfTrackInfoSnapshot ch5 = onChannels(1u << 4);
        const SmfTrackInfoSnapshot ch10 = onChannels(1u << 9);
        const SmfTrackInfoSnapshot multi = onChannels((1u << 0) | (1u << 2));

        // Seqtrak
        auto r = resolveSmfEffectiveRouteWithMap(false, kSeqtrakMap, &ch1, kSmfTrackOutputRouteAuto);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 7 && !r.overridden);
        assert(std::strcmp(formatLabel(r, kSeqtrakMap), "SYN1") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kSeqtrakMap, &ch10, kSmfTrackOutputRouteAuto);
        assert(r.kind == SmfEffectiveRouteKind::DrumSplit);
        assert(std::strcmp(formatLabel(r, kSeqtrakMap), "DRUM") == 0);
        assert(smfOutputIsMelodic(kSeqtrakMap, 7) && smfOutputIsMelodic(kSeqtrakMap, 9));
        assert(!smfOutputIsMelodic(kSeqtrakMap, 0));

        // GM
        r = resolveSmfEffectiveRouteWithMap(false, kGmMap, &ch1, kSmfTrackOutputRouteAuto);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 0);
        assert(std::strcmp(formatLabel(r, kGmMap), "C01") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kGmMap, &ch10, kSmfTrackOutputRouteAuto);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 9);
        assert(std::strcmp(formatLabel(r, kGmMap), "DRUMS") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kGmMap, &ch5, 12);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 12 && r.overridden);
        assert(std::strcmp(formatLabel(r, kGmMap), "C13") == 0);
        assert(!smfOutputIsMelodic(kGmMap, 9));
        assert(smfOutputIsMelodic(kGmMap, 0) && smfOutputIsMelodic(kGmMap, 15));

        // REAPER
        r = resolveSmfEffectiveRouteWithMap(false, kReaperMap, &ch1, -1);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 1);
        assert(std::strcmp(formatLabel(r, kReaperMap), "BASS") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kReaperMap, &ch2, -1);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 3);
        assert(std::strcmp(formatLabel(r, kReaperMap), "MELODY") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kReaperMap, &ch3, -1);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 2);
        assert(std::strcmp(formatLabel(r, kReaperMap), "CHORDS") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kReaperMap, &ch10, -1);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 0);
        assert(std::strcmp(formatLabel(r, kReaperMap), "DRUMS") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kReaperMap, &ch5, -1);
        assert(r.kind == SmfEffectiveRouteKind::Off);
        assert(std::strcmp(formatLabel(r, kReaperMap), "OFF") == 0);
        assert(!smfOutputIsMelodic(kReaperMap, 0));
        assert(smfOutputIsMelodic(kReaperMap, 1));

        // GenericMelodic (FM-1)
        r = resolveSmfEffectiveRouteWithMap(false, kFm1Map, &ch1, -1);
        assert(r.kind == SmfEffectiveRouteKind::Output && r.output == 0);
        assert(std::strcmp(formatLabel(r, kFm1Map), "C01") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kFm1Map, &ch10, -1);
        assert(r.kind == SmfEffectiveRouteKind::Off);
        assert(std::strcmp(formatLabel(r, kFm1Map), "OFF") == 0);
        r = resolveSmfEffectiveRouteWithMap(false, kFm1Map, &multi, -1);
        assert(r.kind == SmfEffectiveRouteKind::Multi);
        assert(std::strcmp(formatLabel(r, kFm1Map), "MULTI") == 0);
        r = resolveSmfEffectiveRouteWithMap(true, kFm1Map, &ch5, 2);
        assert(r.kind == SmfEffectiveRouteKind::Raw && r.rawChannel == 4);
        assert(std::strcmp(formatLabel(r, kFm1Map), "C05") == 0);
        assert(smfOutputIsMelodic(kFm1Map, 0) && smfOutputIsMelodic(kFm1Map, 15));
    }

    // 7. SmfTrackOutputRouteState profile-map overloads.
    {
        const uint32_t gen = smfBeginSessionOpen();
        assert(gen != 0u);
        assert(smfCompleteSessionOpen(gen));
        SmfTrackOutputRouteState& routes = smfTrackOutputRouteState();
        assert(smfTrackOutputChannelCountForMap(kSeqtrakMap) == 10u);
        assert(smfTrackOutputChannelCountForMap(kGmMap) == 15u);
        assert(!routes.setDestination(0, 10, gen, 2, kSeqtrakMap));
        assert(routes.setDestination(0, 14, gen, 2, kGmMap));
        assert(routes.destinationFor(0, 2) == 14);
        assert(!routes.setDestination(0, 15, gen, 2, kGmMap));
    }

    // 8. externalDrumRouteForNote across all 0..127 MIDI notes and all modes.
    {
        constexpr uint8_t kExpectedGmNotes[7] = {36, 38, 39, 42, 46, 43, 47};
        for (uint16_t n = 0; n < 128; ++n) {
            const uint8_t note = static_cast<uint8_t>(n);
            uint8_t expectedLane = 0xFFu;
            assert(externalDrumLaneForNote(note, expectedLane));
            assert(expectedLane < 7u);

            const ExternalDrumRoute seq = externalDrumRouteForNote(
                ExternalDrumMapKind::Seqtrak7Lane, note);
            assert(seq.mapped);
            assert(seq.lane == expectedLane);
            assert(seq.channel == expectedLane);
            assert(seq.note == 60);

            const ExternalDrumRoute gm = externalDrumRouteForNote(
                ExternalDrumMapKind::GeneralMidiCh10, note);
            assert(gm.mapped);
            assert(gm.lane == expectedLane);
            assert(gm.channel == 9);
            assert(gm.note == kExpectedGmNotes[expectedLane]);

            const ExternalDrumRoute single = externalDrumRouteForNote(
                ExternalDrumMapKind::SingleChannelCh1, note);
            assert(single.mapped);
            assert(single.lane == expectedLane);
            assert(single.channel == 0);
            assert(single.note == kExpectedGmNotes[expectedLane]);

            const ExternalDrumRoute off = externalDrumRouteForNote(
                ExternalDrumMapKind::Disabled, note);
            assert(!off.mapped);
            assert(off.lane == 0);
            assert(off.channel == 0);
            assert(off.note == 60);
        }
    }

    // 9. Roland S-1, Roland P-6, and Circuit Tracks SMF profile maps.
    {
        constexpr SmfProfileMap kS1Map = rolandS1SmfProfileMap();
        constexpr SmfProfileMap kP6Map = rolandP6SmfProfileMap();
        constexpr SmfProfileMap kCircuitMap = circuitTracksSmfProfileMap();

        const SmfRoutedNote s1Synth = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kS1Map, 0, 60);
        const SmfRoutedNote s1Drums = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kS1Map, 9, 36);
        assert(s1Synth.mapped && s1Synth.channel == 2 && s1Synth.note == 60);
        assert(!s1Drums.mapped);
        assert(sameStr(smfDestinationLabelForMap(kS1Map, 2), "S-1"));

        const SmfRoutedNote p6Gran = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kP6Map, 0, 60);
        const SmfRoutedNote p6Pad = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kP6Map, 9, 36);
        assert(p6Gran.mapped && p6Gran.channel == 3 && p6Gran.note == 60);
        assert(p6Pad.mapped && p6Pad.channel == 10 && p6Pad.note >= 48 && p6Pad.note <= 55);
        assert(sameStr(smfDestinationLabelForMap(kP6Map, 3), "GRAN"));
        assert(sameStr(smfDestinationLabelForMap(kP6Map, 10), "PADS"));

        const SmfRoutedNote ctSyn1 = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kCircuitMap, 0, 60);
        const SmfRoutedNote ctSyn2 = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kCircuitMap, 1, 64);
        const SmfRoutedNote ctKick = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kCircuitMap, 9, 36);
        const SmfRoutedNote ctSnare = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kCircuitMap, 9, 38);
        const SmfRoutedNote ctCH = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kCircuitMap, 9, 42);
        const SmfRoutedNote ctOH = routeSmfNoteWithMap(SmfRoutingMode::Seqtrak, kCircuitMap, 9, 46);
        assert(ctSyn1.mapped && ctSyn1.channel == 0 && ctSyn1.note == 60);
        assert(ctSyn2.mapped && ctSyn2.channel == 1 && ctSyn2.note == 64);
        assert(ctKick.mapped && ctKick.channel == 9 && ctKick.note == 60);
        assert(ctSnare.mapped && ctSnare.channel == 9 && ctSnare.note == 62);
        assert(ctCH.mapped && ctCH.channel == 9 && ctCH.note == 64);
        assert(ctOH.mapped && ctOH.channel == 9 && ctOH.note == 65);
        assert(sameStr(smfDestinationLabelForMap(kCircuitMap, 0), "SYN1"));
        assert(sameStr(smfDestinationLabelForMap(kCircuitMap, 9), "DRUMS"));
    }

    std::puts("SMF profile routing + external drum map: PASS");
    return 0;
}
