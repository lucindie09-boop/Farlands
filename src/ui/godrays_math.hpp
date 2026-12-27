#ifndef FARLANDS_UI_GODRAYS_MATH_HPP
#define FARLANDS_UI_GODRAYS_MATH_HPP

#include <algorithm>
#include <cmath>

namespace VoxelEngine {

// The god-ray pass's numbers, apart from the code that feeds them: how many taps the
// march gets at a given viewport height, and the four fades that keep the shader from
// being handed a source it cannot smear from. Plain doubles, so the fades are testable.
//
// The game's own numbers, from its god-rays overlay.

// Below this dot(camera_forward, sun_direction) the effect is fully hidden; above the
// second it is fully visible.
inline constexpr double kRayFrontFadeStart = -0.5;
inline constexpr double kRayFrontFadeEnd = 0.25;
// The sun's height at which the rays start fading out, so a sun on the horizon (where
// the sky is bright on its own) is not a source.
inline constexpr double kRayHorizonFade = 0.10;
// And the long ramp that fades the effect in with the sun's height: a short one reached
// its steepest rise around 15 degrees, which read as the rays switching on there.
inline constexpr double kRayLowSunFadeStart = 0.0;
inline constexpr double kRayLowSunFadeEnd = 0.85;
// How far outside the screen a projected sun may go before it stops counting, so
// edge-clamped samples cannot tint the frame.
inline constexpr double kRayEdgeMargin = 0.15;

[[nodiscard]] inline double ray_smoothstep(double edge0, double edge1, double x) {
    if (edge0 == edge1) {
        return x < edge0 ? 0.0 : 1.0;
    }
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// The march's tap count: 16 at 1080p and more at smaller heights, never below 16, then
// scaled by the quality percent (100 is the default) and never below 4. An override
// above zero wins, which is what the probes pin it with. The march self-normalizes, so
// the count buys smoothness and not brightness.
[[nodiscard]] inline int ray_samples(double viewport_height, int quality, int samples_override) {
    const int base = std::max(16, static_cast<int>(16.0 * 1080.0 / std::max(viewport_height, 1.0)));
    int samples = std::max(4, static_cast<int>(std::lround(static_cast<double>(base) *
                                                           static_cast<double>(quality) / 100.0)));
    if (samples_override > 0) {
        samples = samples_override;
    }
    return samples;
}

// How much of a body showing at `facing` is worth drawing: the near-camera fade, its
// height above the horizon, and (for the sun only) the long low-sky ramp.
[[nodiscard]] inline double ray_visibility(double facing, double height, bool low_sun_ramp) {
    if (facing <= 0.0) {
        return 0.0;
    }
    double visibility = ray_smoothstep(kRayFrontFadeStart, kRayFrontFadeEnd, facing) *
                        ray_smoothstep(-kRayHorizonFade, kRayHorizonFade, height);
    if (low_sun_ramp) {
        visibility *= ray_smoothstep(kRayLowSunFadeStart, kRayLowSunFadeEnd, height);
    }
    return visibility;
}

// Off-screen fade, applied to the projected UV on both axes: a body whose centre leaves
// the frame stops contributing before its edge-clamped samples can be read.
[[nodiscard]] inline double ray_edge_fade(double u) {
    return ray_smoothstep(-kRayEdgeMargin, 0.0, u) *
           ray_smoothstep(1.0 + kRayEdgeMargin, 1.0, u);
}

} // namespace VoxelEngine

#endif // FARLANDS_UI_GODRAYS_MATH_HPP
