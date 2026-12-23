#pragma once

// The fog curve, without the engine: how far the fog reaches and how much of the
// sun's scatter tints it. FogController owns the settings and the Environment and
// pushes what these answer; the numbers themselves are pure functions of a
// handful of floats, so they can be pinned without an engine.

#include <algorithm>
#include <cmath>

#include "core/chunk_coords.hpp"

namespace VoxelEngine {
namespace render {

// The shortest render distance a caller may set, in blocks: nearer than one chunk
// the fog range's own arithmetic is meaningless.
inline constexpr float kMinRenderDistanceBlocks = 16.0f;

// The engine's smoothstep on floats, local to this header so it needs no engine.
// Same t*t*(3-2t) as the rest of the tree, including the flat ends outside the
// edges (the value is clamped, not extrapolated).
[[nodiscard]] inline float ease(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Where the fog is fully dense, in blocks. One chunk, in blocks: the range is
// measured in chunks, so a build at another chunk size keeps "one chunk before
// the edge" meaning that.
//   density 0.1 -> full fog at rd_blocks - chunk_size  (one chunk before edge)
//   density 1.0 -> full fog at chunk_size              (one chunk from camera)
// Zero density means the fog is off and answers 0, which is what the material's
// own gate expects.
[[nodiscard]] inline float fog_end(float fog_density, float render_distance_blocks) {
    if (fog_density <= 0.0f) return 0.0f;
    constexpr float chunk_size = static_cast<float>(CHUNK_WIDTH);
    const float t = std::max((fog_density - 0.1f) / 0.9f, 0.0f);
    const float end = (render_distance_blocks - chunk_size) -
                      t * (render_distance_blocks - chunk_size - chunk_size);
    return std::max(end, chunk_size);
}

// The density the shader's curve actually multiplies by: the setting scales
// `fog_end`, but the exponential term's own factor is this constant
// (FogController::get_shader_fog_density). At the setting's 0.3 the raw product
// would peak near 0.45 and the fog would never close; 0.7 lets it reach 1.0 at
// `fog_end`, which is what makes the far edge dissolve before the ring does.
inline constexpr float kShaderFogDensity = 0.7f;

[[nodiscard]] inline float shader_fog_density(float fog_density) {
    return fog_density > 0.0f ? kShaderFogDensity : 0.0f;
}

// How much the sun's scatter tints the fog: it peaks with the sun on the horizon
// (the band the glow lives in) and fades out as the sun climbs, scaled by the
// day/night blend, the scatter intensity and the density. Disabled fog or zero
// density scatters nothing.
[[nodiscard]] inline float fog_scatter(float blend, float sun_elevation, bool enabled,
                                       float fog_density, float scatter_intensity) {
    if (!enabled || fog_density <= 0.0f) return 0.0f;
    const float horizon_factor = 1.0f - ease(0.0f, 0.35f, std::fabs(sun_elevation));
    return horizon_factor * blend * scatter_intensity * fog_density;
}

} // namespace render
} // namespace VoxelEngine
