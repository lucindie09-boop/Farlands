#pragma once

// The sky's own arithmetic, without the engine: the two colour ramps the sky
// shader, the fog and the water all read from, and the palette a fresh world
// starts with. SkyController keeps the Environment, the ShaderMaterial and the
// uniforms; this is the part that can be pinned without a window, a frame or the
// engine's own colour type.

#include "core/base_types.hpp"

namespace VoxelEngine {
namespace render {

// A fresh world's palette, before the Day/Night rows are touched. The day horizon
// is #2652a6; at night the horizon is black and the zenith is a hair of blue, so a
// starry sky is not the same flat black as the land under it.
inline constexpr farlands::Vec3 kDefaultDayHorizon{0.1490196f, 0.3215686f, 0.6509804f};
inline constexpr farlands::Vec3 kDefaultNightHorizon{0.0f, 0.0f, 0.0f};
inline constexpr farlands::Vec3 kDefaultDayZenith{0.06f, 0.20f, 0.85f};
inline constexpr farlands::Vec3 kDefaultNightZenith{0.001f, 0.004f, 0.015f};

// The engine's Vector3::lerp, per channel and in its own order
// (from + (to - from) * weight), so a colour this returns is bit-for-bit the one
// the engine's lerp returned when the ramp lived in SkyController.
[[nodiscard]] inline farlands::Vec3 lerp_rgb(farlands::Vec3 from, farlands::Vec3 to,
                                             float weight) {
    return farlands::Vec3{from.x + (to.x - from.x) * weight,
                          from.y + (to.y - from.y) * weight,
                          from.z + (to.z - from.z) * weight};
}

} // namespace render
} // namespace VoxelEngine
