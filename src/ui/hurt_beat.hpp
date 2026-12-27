#ifndef FARLANDS_UI_HURT_BEAT_HPP
#define FARLANDS_UI_HURT_BEAT_HPP

#include <algorithm>
#include <cmath>

namespace VoxelEngine {

// The screen's reaction to being hurt, as arithmetic: the flash a hit leaves and the
// heartbeat health under the low line produces. Plain doubles and no engine types, so
// the shape of the beat is testable — a metronome and a heart are told apart by the
// second thump's height, which nothing on screen says out loud.
//
// The game's own numbers, from its hurt overlay.

// How much health counts as low, in half-hearts.
inline constexpr int kHurtLowHealth = 4;
// Seconds a hit's flash takes to fade (the caller divides by it), the smallest flash,
// and the hit size that reaches full.
inline constexpr double kHurtFlashSeconds = 0.32;
inline constexpr double kHurtFlashFloor = 0.35;
inline constexpr double kHurtFlashFullAt = 6.0;
// Seconds per heartbeat while the health is low.
inline constexpr double kHurtBeatPeriod = 0.75;

// A thump that starts at `at` of the period and decays over `width`: sharp on the
// leading edge, gone before the next one, which is what a beat is.
[[nodiscard]] inline double hurt_thump(double phase, double at, double width) {
    double t = phase - at;
    if (t < 0.0) {
        t += 1.0;
    }
    const double x = std::clamp(1.0 - t / std::max(width, 0.001), 0.0, 1.0);
    return x * x;
}

// Two thumps per period, the second softer: a heart, not a metronome. `phase` runs
// 0..1 across the period.
[[nodiscard]] inline double hurt_beat(double phase) {
    return std::max(hurt_thump(phase, 0.0, 0.10), hurt_thump(phase, 0.22, 0.09) * 0.55);
}

// How hard the beat carries: closer to death beats harder. Above the low line it is 0,
// so the beat fades out with the last one instead of starting at full strength.
[[nodiscard]] inline double hurt_beat_amplitude(int health) {
    if (health <= 0 || health > kHurtLowHealth) {
        return 0.0;
    }
    const double urgency = 1.0 - static_cast<double>(health) / static_cast<double>(kHurtLowHealth);
    return 0.38 + 0.30 * urgency;
}

// One hit's flash: a scratch flashes less than a creeper, and nothing flashes longer
// than the floor or brighter than full.
[[nodiscard]] inline double hurt_flash_for(int amount) {
    const double strength = std::clamp(static_cast<double>(amount) / kHurtFlashFullAt, 0.0, 1.0);
    return std::max(kHurtFlashFloor, strength);
}

} // namespace VoxelEngine

#endif // FARLANDS_UI_HURT_BEAT_HPP
