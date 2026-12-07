// The hurt overlay's beat and flash, and the god-ray pass's taps and fades, pinned
// where an engine cannot be: the numbers a probe can only read back from a shader.
//
// Both were GDScript (scripts/hurt_overlay.gd, scripts/godrays_overlay.gd) until the
// nodes became native. probes/probe_hud_tier2.gd pins the wiring (which signal, which
// uniform, which node); these are the rules underneath, which a probe cannot explain
// when they move.
#include "doctest.h"
#include "ui/godrays_math.hpp"
#include "ui/hurt_beat.hpp"

using VoxelEngine::hurt_beat;
using VoxelEngine::hurt_beat_amplitude;
using VoxelEngine::hurt_flash_for;
using VoxelEngine::hurt_thump;
using VoxelEngine::ray_edge_fade;
using VoxelEngine::ray_samples;
using VoxelEngine::ray_smoothstep;
using VoxelEngine::ray_visibility;

TEST_CASE("a thump leads with a sharp edge and is gone before the next") {
    // The leading edge is the hit: full at `at`, nothing after `at + width`.
    CHECK(hurt_thump(0.0, 0.0, 0.10) == doctest::Approx(1.0));
    CHECK(hurt_thump(0.10, 0.0, 0.10) == doctest::Approx(0.0));
    CHECK(hurt_thump(0.5, 0.0, 0.10) == doctest::Approx(0.0));
    // Quadratic, not linear: the tail leaves fast, so a beat reads as a hit and not a
    // sine swelling under the screen.
    const double mid = hurt_thump(0.05, 0.0, 0.10);
    CHECK(mid == doctest::Approx(0.25));
    // A thump late in the period is felt before the clock rolls over: the phase wraps
    // rather than going negative and reading as nothing.
    CHECK(hurt_thump(0.95, 0.0, 0.10) == doctest::Approx(0.0));
    CHECK(hurt_thump(0.02, 0.95, 0.10) == doctest::Approx(0.09));
}

TEST_CASE("a beat is two thumps, and the second one is softer") {
    // A heart, not a metronome: the second thump is 55% of the first.
    CHECK(hurt_beat(0.0) == doctest::Approx(1.0));
    CHECK(hurt_beat(0.22) == doctest::Approx(0.55));
    // Between them the screen is still: nothing is felt at the quarter point.
    CHECK(hurt_beat(0.5) == doctest::Approx(0.0));
    // And the second never wins, at any phase in the period.
    for (int i = 0; i < 100; ++i) {
        const double phase = static_cast<double>(i) / 100.0;
        CHECK(hurt_beat(phase) <= doctest::Approx(1.0));
    }
}

TEST_CASE("the beat carries only under the low-health line, harder nearer death") {
    CHECK(hurt_beat_amplitude(0) == doctest::Approx(0.0));   // the death screen's frame
    CHECK(hurt_beat_amplitude(5) == doctest::Approx(0.0));   // one half-heart above the line
    CHECK(hurt_beat_amplitude(4) == doctest::Approx(0.38));  // the line itself
    CHECK(hurt_beat_amplitude(2) == doctest::Approx(0.53));
    // Never louder than one beat, and never zero while there is health left to lose.
    for (int health = 1; health <= 4; ++health) {
        const double amplitude = hurt_beat_amplitude(health);
        CHECK(amplitude > 0.0);
        CHECK(amplitude < 1.0);
    }
    CHECK(hurt_beat_amplitude(3) < hurt_beat_amplitude(2));
}

TEST_CASE("a hit's flash has a floor and reaches full") {
    CHECK(hurt_flash_for(0) == doctest::Approx(0.35));  // a scratch still shows
    CHECK(hurt_flash_for(1) == doctest::Approx(0.35));
    CHECK(hurt_flash_for(3) == doctest::Approx(0.5));
    CHECK(hurt_flash_for(6) == doctest::Approx(1.0));
    CHECK(hurt_flash_for(20) == doctest::Approx(1.0));  // clipped, not over-bright
}

TEST_CASE("smoothstep matches the engine's own") {
    CHECK(ray_smoothstep(0.0, 1.0, -1.0) == doctest::Approx(0.0));
    CHECK(ray_smoothstep(0.0, 1.0, 0.0) == doctest::Approx(0.0));
    CHECK(ray_smoothstep(0.0, 1.0, 0.5) == doctest::Approx(0.5));
    CHECK(ray_smoothstep(0.0, 1.0, 1.0) == doctest::Approx(1.0));
    CHECK(ray_smoothstep(0.0, 1.0, 2.0) == doctest::Approx(1.0));
    CHECK(ray_smoothstep(0.0, 1.0, 0.25) == doctest::Approx(0.15625));
    // A zero-width ramp is a step, not a division by zero.
    CHECK(ray_smoothstep(0.5, 0.5, 0.4) == doctest::Approx(0.0));
    CHECK(ray_smoothstep(0.5, 0.5, 0.6) == doctest::Approx(1.0));
}

TEST_CASE("the march's taps scale with the viewport, the quality, and the override") {
    // 1080p is the reference: 16 taps at 100%.
    CHECK(ray_samples(1080.0, 100, 0) == 16);
    // Half the height doubles the base, then quality scales it.
    CHECK(ray_samples(540.0, 100, 0) == 32);
    CHECK(ray_samples(540.0, 50, 0) == 16);
    // Never under 4, however far down the quality goes.
    CHECK(ray_samples(1080.0, 1, 0) == 4);
    // The floor of 16 on the base holds a 4K frame at its 1080p count, not below it.
    CHECK(ray_samples(2160.0, 100, 0) == 16);
    // The override wins outright, which is how the probes pin a count.
    CHECK(ray_samples(1080.0, 100, 7) == 7);
    CHECK(ray_samples(1080.0, 200, 0) == 32);
}

TEST_CASE("a body's visibility fades at the camera plane, the horizon and the low sky") {
    // Facing the camera is the only place a source exists; behind it is nothing.
    CHECK(ray_visibility(-1.0, 0.5, true) == doctest::Approx(0.0));
    CHECK(ray_visibility(0.0, 0.5, true) == doctest::Approx(0.0));
    // Well in front and well up: full, both bodies.
    CHECK(ray_visibility(1.0, 1.0, true) == doctest::Approx(1.0));
    CHECK(ray_visibility(1.0, 1.0, false) == doctest::Approx(1.0));
    // On the horizon the sun is faded out entirely (the sunset sky is its own source);
    // the moon only takes the horizon ramp.
    CHECK(ray_visibility(1.0, 0.0, true) == doctest::Approx(0.0));
    CHECK(ray_visibility(1.0, 0.0, false) == doctest::Approx(0.5));
    // Halfway up the long ramp the sun is half there, which is why it reads as the sky
    // brightening rather than as a switch at 15 degrees.
    const double half = ray_visibility(1.0, 0.425, true);
    CHECK(half > 0.2);
    CHECK(half < 0.8);
    // Monotone in height: no dip to race through on the way up.
    double previous = -1.0;
    for (int i = 0; i <= 100; ++i) {
        const double height = static_cast<double>(i) / 100.0;
        const double visibility = ray_visibility(1.0, height, true);
        CHECK(visibility >= previous - 1e-12);
        previous = visibility;
    }
}

TEST_CASE("off-screen bodies stop contributing, with a margin") {
    CHECK(ray_edge_fade(0.5) == doctest::Approx(1.0));
    CHECK(ray_edge_fade(0.0) == doctest::Approx(1.0));
    CHECK(ray_edge_fade(1.0) == doctest::Approx(1.0));
    CHECK(ray_edge_fade(-0.15) == doctest::Approx(0.0));
    CHECK(ray_edge_fade(1.15) == doctest::Approx(0.0));
    CHECK(ray_edge_fade(-0.075) == doctest::Approx(0.5));
    // Both axes matter: the product is what the node multiplies in.
    CHECK(ray_edge_fade(-0.075) * ray_edge_fade(1.075) == doctest::Approx(0.25));
}
