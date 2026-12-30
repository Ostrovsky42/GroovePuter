// Host test for src/input/tilt_axis.h (not registered in run_host_tests.sh).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "src/input/tilt_axis.h"

using namespace GroovePuterTilt;

static int g_fail = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);      \
            ++g_fail;                                                        \
        }                                                                    \
    } while (0)

static void settle(TiltAxis& a, float angle, int ms = 1500) {
    for (int t = 0; t < ms; t += 20) a.update(angle, 20);
}

static void testAngle() {
    CHECK(std::fabs(angleXDeg(0, 0, 1)) < 1e-4f);
    CHECK(std::fabs(angleXDeg(1, 0, 0) - 90.0f) < 1e-3f);
    CHECK(std::fabs(angleXDeg(0.5f, 0, 0.866f) - 30.0f) < 0.1f);
    CHECK(angleXDeg(-0.5f, 0, 0.866f) < -29.0f);          // sign
    CHECK(std::fabs(angleYDeg(0, 0.5f, 0.866f) - 30.0f) < 0.1f);
    CHECK(angleYDeg(0, -0.5f, 0.866f) < -29.0f);
    CHECK(std::fabs(angleYDeg(0.5f, 0, 0.866f)) < 1e-3f);  // axes independent
    CHECK(angleXDeg(0, 0, -1) == 0.0f);                    // face down: no wrap
}

static void testOffsetMap() {
    CHECK(offsetForDelta(0.0f) == 0);
    CHECK(offsetForDelta(5.0f) == 0);
    CHECK(offsetForDelta(-5.0f) == 0);
    CHECK(offsetForDelta(5.5f) > 0);
    CHECK(offsetForDelta(-5.5f) < 0);
    CHECK(offsetForDelta(5.5f) == -offsetForDelta(-5.5f));
    CHECK(offsetForDelta(30.0f) == 63);
    CHECK(offsetForDelta(-30.0f) == -63);
    CHECK(offsetForDelta(80.0f) == 63);                   // clamp
    CHECK(offsetForDelta(-80.0f) == -63);
    CHECK(offsetForDelta(17.5f) >= 31 && offsetForDelta(17.5f) <= 32);   // midpoint
    int prev = 0;                                         // monotonic
    for (float d = 0; d <= 40.0f; d += 0.25f) {
        const int o = offsetForDelta(d);
        CHECK(o >= prev);
        prev = o;
    }
}

static void testCaptureZero() {
    TiltAxis a;
    CHECK(a.update(20.0f, 20) == 0);                      // first sample is zero
    CHECK(a.captured());
    settle(a, 20.0f);
    CHECK(a.offset() == 0);                               // held pose stays zero
    settle(a, 20.0f + 30.0f);
    CHECK(a.offset() == 63);
    settle(a, 20.0f - 30.0f);
    CHECK(a.offset() == -63);
    a.reset();
    CHECK(!a.captured());
    CHECK(a.update(-45.0f, 20) == 0);                     // new zero
    settle(a, -45.0f);
    CHECK(a.offset() == 0);
}

static void testLowPass() {
    TiltAxis a;
    a.update(0.0f, 20);
    // Step to 30 deg: after one 20 ms sample the output must still be far from full scale.
    const int first = a.update(30.0f, 20);
    CHECK(first < 40);   // 4.3 deg after one sample: still in the dead zone
    // After ~120 ms (one tau) filtered angle is ~63% of 30 = ~19 deg.
    TiltAxis b;
    b.update(0.0f, 20);
    int o = 0;
    for (int i = 0; i < 6; ++i) o = b.update(30.0f, 20);
    const int expected = offsetForDelta(30.0f * (1.0f - std::exp(-120.0f / 140.0f)));
    CHECK(std::abs(o - expected) <= 6);
    // Eventually reaches full scale.
    settle(b, 30.0f);
    CHECK(b.offset() == 63);
}

static void testDeadzoneNoise() {
    TiltAxis a;
    a.update(10.0f, 20);
    for (int i = 0; i < 200; ++i) a.update(10.0f + ((i & 1) ? 3.0f : -3.0f), 20);
    CHECK(a.offset() == 0);                               // jitter inside +-5 deg never moves it
}

static void testHysteresis() {
    TiltAxis a;
    a.update(0.0f, 20);
    // Settle at a delta giving a mid-range step, then wobble by less than a step.
    settle(a, 15.0f);
    const int base = a.offset();
    CHECK(base > 10);
    int changes = 0;
    int last = base;
    for (int i = 0; i < 400; ++i) {
        // +-0.1 deg is well under one step (one step = 25/63 = 0.4 deg)
        const int o = a.update(15.0f + ((i & 1) ? 0.1f : -0.1f), 20);
        if (o != last) { ++changes; last = o; }
    }
    CHECK(changes == 0);
    // A move of several steps does pass through.
    settle(a, 17.0f);
    CHECK(a.offset() - base >= 4);
    // Return to center reaches exactly zero (no stuck +-1).
    settle(a, 0.0f);
    CHECK(a.offset() == 0);
}

static void testPack() {
    const uint32_t w = packOffsets(true, -63, 63);
    CHECK(wordActive(w) && wordX(w) == -63 && wordY(w) == 63);
    CHECK(packOffsets(false, 12, 12) == 0u);
    const uint32_t z = packOffsets(true, 0, -1);
    CHECK(wordActive(z) && wordX(z) == 0 && wordY(z) == -1);
}

static void testController() {
    TiltController c;
    CHECK(!c.enabled() && c.word() == 0u);
    CHECK(!c.due(1000));
    c.enable(1000);
    CHECK(c.enabled() && !c.due(1010) && c.due(1020));
    // Held flat, steady at 1 g: zero offsets, word active.
    uint32_t t = 1000;
    for (int i = 0; i < 20; ++i) { t += 20; CHECK(c.feed(0.0f, 0.0f, 1.0f, t)); }
    CHECK(wordActive(c.word()) && c.offsetX() == 0 && c.offsetY() == 0);
    // Tilt +30 deg on X (about 0.5 g): positive X offset, Y untouched.
    for (int i = 0; i < 100; ++i) { t += 20; CHECK(c.feed(0.5f, 0.0f, 0.866f, t)); }
    CHECK(c.offsetX() == 63 && c.offsetY() == 0);
    // Y negative.
    for (int i = 0; i < 100; ++i) { t += 20; CHECK(c.feed(0.0f, -0.5f, 0.866f, t)); }
    CHECK(c.offsetX() == 0 && c.offsetY() == -63);
    // Zero was captured at enable: re-enable while tilted makes the tilted pose the new zero.
    c.disable();
    CHECK(c.word() == 0u);
    c.enable(t);
    for (int i = 0; i < 20; ++i) { t += 20; c.feed(0.5f, 0.0f, 0.866f, t); }
    CHECK(c.offsetX() == 0);
}

static void testGravityGuard() {
    TiltController c;
    c.enable(0);
    uint32_t t = 0;
    for (int i = 0; i < 10; ++i) { t += 20; c.feed(0, 0, 1.0f, t); }
    // A short shake (200 ms) does not switch it off.
    for (int i = 0; i < 10; ++i) { t += 20; CHECK(c.feed(0, 0, 2.0f, t)); }
    CHECK(c.enabled());
    t += 20; c.feed(0, 0, 1.0f, t);                       // steady again, timer resets
    // A long shake does.
    bool off = false;
    for (int i = 0; i < 40; ++i) { t += 20; if (!c.feed(0, 0, 2.0f, t)) { off = true; break; } }
    CHECK(off && !c.enabled() && c.word() == 0u);
    CHECK(!c.feed(0, 0, 1.0f, t + 20));                   // ignored while off
}

void testTargetCycleAndMask() {
    constexpr TiltTarget targets[] = {TiltTarget::A, TiltTarget::B, TiltTarget::Dx, TiltTarget::All};
    constexpr const char* names[] = {"A", "B", "DX", "ALL"};
    for (int i = 0; i < 4; ++i) {
        const TiltTarget t = targets[i];
        CHECK(nextTarget(t) == targets[(i + 1) % 4]);
        CHECK(nextTarget(t, -1) == targets[(i + 3) % 4]);
        CHECK(std::strcmp(targetName(t), names[i]) == 0);
        CHECK(targetVoice(t) == (t == TiltTarget::All ? -1 : i));
        const uint32_t w = packOffsets(true, -5, 60, t, -20);
        CHECK(wordActive(w));
        CHECK(wordX(w) == -5 && wordY(w) == 60 && wordZ(w) == -20);
        for (uint8_t voice = 0; voice < 3; ++voice) {
            CHECK(wordTargetsVoice(w, voice) == (t == TiltTarget::All || voice == i));
            CHECK(!wordTargetsVoice(w & ~1u, voice));
        }
        CHECK(!wordTargetsVoice(w, 3) && !wordTargetsVoice(w, 7) && !wordTargetsVoice(w, 255));
        CHECK(packOffsets(false, -5, 60, t, -20) == 0u);
    }
}

void testTargetPackKeepsOffsets() {
    TiltController c;
    c.enable(0);
    CHECK(c.target() == TiltTarget::All);
    c.feed(0.0f, 0.0f, 1.0f, 20);
    for (uint32_t t = 40; t <= 400; t += 20) c.feed(0.5f, 0.0f, 0.866f, t);
    const uint32_t all = c.word();
    CHECK(wordX(all) > 0);
    CHECK(wordTargetsVoice(all, 0) && wordTargetsVoice(all, 1) && wordTargetsVoice(all, 2));
    c.setTarget(TiltTarget::Dx);
    CHECK(wordX(c.word()) == wordX(all));
    CHECK(!wordTargetsVoice(c.word(), 0) && !wordTargetsVoice(c.word(), 1) && wordTargetsVoice(c.word(), 2));
    c.recalibrate();
    CHECK(wordX(c.word()) == 0 && wordTargetsVoice(c.word(), 2));
    c.disable();
    CHECK(c.word() == 0u);
    c.enable(420);
    CHECK(c.target() == TiltTarget::Dx && wordTargetsVoice(c.word(), 2));
}

void testControllerIndices() {
    // SD choice numbers remain stable, including the retired RESO slot.
    constexpr int expected[] = {-1, 0, 1, 2, -1, 5, 6, 4, 7};
    for (uint8_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i) {
        CHECK(tiltControllerIndex(i) == expected[i]);
    }
    CHECK(tiltControllerIndex(9) == -1 && tiltControllerIndex(255) == -1);
}

void testZGyroAndSensitivity() {
    using namespace GroovePuterTilt;
    // Word: Z sits in bits 24..31 and does not disturb X, Y or the target bits.
    const uint32_t w = packOffsets(true, -5, 60, TiltTarget::B, -20);
    CHECK(wordX(w) == -5 && wordY(w) == 60 && wordZ(w) == -20);
    CHECK(wordTargetsVoice(w, 1) && !wordTargetsVoice(w, 0));
    CHECK(packOffsets(false, 1, 2, TiltTarget::A, 3) == 0u);

    // Sensitivity: the same delta gives a larger offset at a smaller full scale.
    CHECK(offsetForDelta(20.0f, kSensRangeDeg[0]) < offsetForDelta(20.0f, kSensRangeDeg[4]));
    CHECK(offsetForDelta(12.0f, kSensRangeDeg[4]) == kMaxOffset);
    CHECK(kSensRangeDeg[0] == 60.0f && kSensRangeDeg[kSensDefault] == 30.0f);

    // Gyro: a steady 60 deg/s turn for about 0.5 s moves Z off zero, then the leak
    // (3 s) brings it back toward zero while the device is held still.
    TiltController c;
    uint32_t t = 0;
    c.enable(t);
    for (int i = 0; i < 40; ++i) { t += 20; c.feed(0.0f, 0.0f, 1.0f, t, 60.0f); }
    CHECK(c.offsetZ() > 0);
    const int peak = c.offsetZ();
    for (int i = 0; i < 600; ++i) { t += 20; c.feed(0.0f, 0.0f, 1.0f, t, 0.0f); }   // 12 s
    CHECK(c.offsetZ() < peak / 2);            // leaked back, not stuck
    c.disable();
    CHECK(c.offsetZ() == 0);
}

void testRecalibrateMakesThePoseZero() {
    using namespace GroovePuterTilt;
    TiltController c;
    uint32_t t = 0;
    c.enable(t);
    for (int i = 0; i < 5; ++i) { t += 20; c.feed(0.0f, 0.0f, 1.0f, t); }   // rest is the zero
    // Hold a 30-degree pose on X for a while: offset away from zero.
    for (int i = 0; i < 60; ++i) { t += 20; c.feed(0.5f, 0.0f, 0.866f, t); }
    CHECK(c.offsetX() > 20);
    // TILT ZERO at this pose: the same pose now reads as zero.
    c.recalibrate();
    for (int i = 0; i < 20; ++i) { t += 20; c.feed(0.5f, 0.0f, 0.866f, t); }
    CHECK(c.offsetX() == 0 && c.offsetY() == 0 && c.offsetZ() == 0);
    // A further tilt from the new zero moves the offset again.
    for (int i = 0; i < 60; ++i) { t += 20; c.feed(0.0f, 0.5f, 0.866f, t); }
    CHECK(c.offsetY() > 20);
}

void testSharedSettingsRoundTripAndBadValues() {
    using namespace GroovePuterTilt;
    StoredSettings v{};
    v.sens = 4;
    v.choice[0] = 2; v.choice[1] = 3; v.choice[2] = 8;
    char text[96];
    formatSettings(v, text, sizeof(text));
    const StoredSettings back = parseSettings(text);
    CHECK(back.sens == 4 && back.choice[0] == 2 && back.choice[1] == 3 && back.choice[2] == 8);
    // Bad or missing lines keep the defaults; a bad value does not overwrite a good one.
    const StoredSettings partial = parseSettings("sens=9\nx=77\nz=2\n");
    CHECK(partial.sens == kSensDefault && partial.choice[0] == 1 && partial.choice[2] == 2);
    CHECK(parseSettings("").choice[1] == 0);   // Y defaults to none (RESO is gone)
    // Choices 5..8 are the new controllers; 9 (EXPRESSION) and above are not offered.
    const StoredSettings wide = parseSettings("x=8\ny=9\nz=12\n");
    CHECK(wide.choice[0] == 8 && wide.choice[1] == 0 && wide.choice[2] == 0);   // bad values keep the defaults
    // RESO (4) is no longer offered: an old file with it reads as none.
    CHECK(parseSettings("y=4\n").choice[1] == 0);
}

// A clutch owns only the tilt it started, and the next stable sensor sample
// defines a new zero for each press. Releasing must publish an inactive word.
static void testClutchReturn() {
    TiltController c;
    uint32_t t = 1000;
    CHECK(c.serviceActivation(false, false, true, t) == TiltActivation::None);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::ClutchOn);
    CHECK(c.enabled() && c.clutched());
    t += 20;
    CHECK(c.feed(0.5f, 0.0f, 0.866f, t));
    CHECK(c.offsetX() == 0);
    for (int i = 0; i < 100; ++i) {
        t += 20;
        CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);
        CHECK(c.feed(0.0f, 0.0f, 1.0f, t, 60.0f));
    }
    CHECK(c.offsetX() == -63 && c.offsetZ() > 0);
    CHECK(c.serviceActivation(false, false, true, t) == TiltActivation::ClutchOff);
    CHECK(!c.enabled() && !c.clutched() && c.word() == 0u);
    CHECK(c.offsetX() == 0 && c.offsetY() == 0 && c.offsetZ() == 0);
    CHECK(c.serviceActivation(false, false, true, t) == TiltActivation::None);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::ClutchOn);
    t += 20;
    CHECK(c.feed(0.0f, 0.0f, 1.0f, t));
    CHECK(c.offsetX() == 0 && c.offsetZ() == 0);
}

static void testClutchDoesNotOwnLatchedTilt() {
    TiltController c;
    uint32_t t = 1000;
    CHECK(c.serviceActivation(false, true, true, t) == TiltActivation::LatchedOn);
    t += 20;
    CHECK(c.feed(0.0f, 0.0f, 1.0f, t));
    for (int i = 0; i < 100; ++i) {
        t += 20;
        CHECK(c.feed(0.5f, 0.0f, 0.866f, t));
    }
    const uint32_t before = c.word();
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::AlreadyLatched);
    CHECK(!c.clutched() && c.word() == before);
    CHECK(c.serviceActivation(false, false, true, t) == TiltActivation::None);
    CHECK(c.enabled() && c.word() == before);

    // A deliberate latched toggle is still meaningful while T is held.
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::AlreadyLatched);
    CHECK(c.serviceActivation(true, true, true, t) == TiltActivation::LatchedOff);
    CHECK(!c.enabled());
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);
    CHECK(!c.enabled());
    CHECK(c.serviceActivation(false, false, true, t) == TiltActivation::None);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::ClutchOn);

    // Explicit toggle cancels an owned clutch; no reactivation on key repeat.
    CHECK(c.serviceActivation(true, true, true, t) == TiltActivation::LatchedOff);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);
    CHECK(c.word() == 0u);
}

static void testClutchFailureRequiresRelease() {
    TiltController c;
    uint32_t t = 0xFFFFFF00u;
    CHECK(c.serviceActivation(true, false, false, t) == TiltActivation::NoImu);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);
    CHECK(!c.enabled());
    c.serviceActivation(false, false, true, t);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::ClutchOn);
    CHECK(c.serviceActivation(true, false, false, t) == TiltActivation::SensorLost);
    CHECK(c.word() == 0u);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);

    // Missing data shuts down a clutch, even through millis() wraparound.
    c.serviceActivation(false, false, true, t);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::ClutchOn);
    t += kClutchTimeoutMs - 1u;
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);
    ++t;
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::SensorLost);
    CHECK(c.word() == 0u);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);

    // The existing gravity guard can stop the mode too. Holding T cannot restart it.
    c.serviceActivation(false, false, true, t);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::ClutchOn);
    bool failed = false;
    for (int i = 0; i < 30; ++i) {
        t += 20;
        CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);
        if (!c.feed(0, 0, 2, t)) {
            failed = true;
            break;
        }
    }
    CHECK(failed && !c.clutched() && c.word() == 0u);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::None);
    CHECK(c.serviceActivation(false, false, true, t) == TiltActivation::None);
    CHECK(c.serviceActivation(true, false, true, t) == TiltActivation::ClutchOn);
}

int main() {
    testAngle();
    testOffsetMap();
    testCaptureZero();
    testLowPass();
    testDeadzoneNoise();
    testHysteresis();
    testPack();
    testController();
    testClutchReturn();
    testClutchDoesNotOwnLatchedTilt();
    testClutchFailureRequiresRelease();
    testGravityGuard();
    testTargetCycleAndMask();
    testTargetPackKeepsOffsets();
    testControllerIndices();
    testZGyroAndSensitivity();
    testRecalibrateMakesThePoseZero();
    testSharedSettingsRoundTripAndBadValues();
    if (g_fail) { std::printf("%d failure(s)\n", g_fail); return 1; }
    std::printf("tilt_axis: all tests passed\n");
    return 0;
}
