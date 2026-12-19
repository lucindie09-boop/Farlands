// BlendLattice::build — the region-sized sibling of
// ChunkGeneratorLattice::build_amplification (chunk_generator_lattice.cpp):
// the same biome grid, the same separable 2D prefix sums over the four
// amplification channels, the same O(1) window mean per node — over an
// arbitrary node rectangle instead of one chunk's 9x9. The single-point
// blend_amplification_at evaluates each node's (2R+1)^2 window from scratch,
// ~0.33 ms per column; here the whole region pays it once.

#include "worldgen/blend_lattice.hpp"

#include "worldgen/chunk_generator.hpp"
#include "worldgen/density_math.hpp"

#include <algorithm>

namespace VoxelEngine {

void BlendLattice::build(const ChunkGenerator& gen, int32_t origin_node_x,
                         int32_t origin_node_z, int32_t nodes_x, int32_t nodes_z) {
    origin_node_x_ = origin_node_x;
    origin_node_z_ = origin_node_z;
    nodes_x_ = nodes_x;
    nodes_z_ = nodes_z;
    amp_.assign(static_cast<size_t>(nodes_x) * static_cast<size_t>(nodes_z),
                BiomeAmplification{});
    if (nodes_x <= 0 || nodes_z <= 0) {
        return;
    }

    // The blend windows reach R nodes past the region on every side, so the
    // biome grid is the node rectangle plus that apron — the same EXT the
    // chunk builder computes, here sized by the caller's region.
    const int32_t R = std::min(std::max(gen.params.climate_blend_radius_nodes, 0),
                               ChunkGenerator::CLIMATE_BLEND_MAX_RADIUS);
    const int32_t ext_x = nodes_x + 2 * R;
    const int32_t ext_z = nodes_z + 2 * R;
    std::vector<BiomeType> bio(static_cast<size_t>(ext_x) * static_cast<size_t>(ext_z));
    for (int32_t j = 0; j < ext_z; ++j) {
        for (int32_t i = 0; i < ext_x; ++i) {
            bio[static_cast<size_t>(j) * ext_x + i] = gen.biome_at_node_raw(
                origin_node_x + (i - R) * SPACING,
                origin_node_z + (j - R) * SPACING);
        }
    }

    // Prefix sums over the four knob channels, laid out x-major like the chunk
    // builder's, with the row stride being this grid's own width + 1.
    const int32_t wx = ext_x + 1;
    const int32_t wz = ext_z + 1;
    const size_t cells = static_cast<size_t>(wx) * wz;
    std::vector<double> ph(cells, 0.0), pw(cells, 0.0), pm(cells, 0.0), ps(cells, 0.0);
    for (int32_t j = 0; j < ext_z; ++j) {
        for (int32_t i = 0; i < ext_x; ++i) {
            const BiomeAmplification& a =
                gen.biome_config.amplification[static_cast<size_t>(bio[static_cast<size_t>(j) * ext_x + i])];
            const size_t idx = static_cast<size_t>(j + 1) * wx + (i + 1);
            const size_t below = static_cast<size_t>(j) * wx + (i + 1);
            const size_t left = static_cast<size_t>(j + 1) * wx + i;
            const size_t corner = static_cast<size_t>(j) * wx + i;
            ph[idx] = ph[below] + ph[left] - ph[corner] + static_cast<double>(a.height);
            pw[idx] = pw[below] + pw[left] - pw[corner] + static_cast<double>(a.weirdness);
            pm[idx] = pm[below] + pm[left] - pm[corner] + static_cast<double>(a.min_weirdness);
            ps[idx] = ps[below] + ps[left] - ps[corner] + static_cast<double>(a.weirdness_size);
        }
    }

    // Output node (i, j)'s window is bio[i .. i+2R] x bio[j .. j+2R]: the same
    // corner read the chunk builder does, one window per output node.
    const int32_t window = 2 * R + 1;
    const double inv_window = 1.0 / (static_cast<double>(window) * static_cast<double>(window));
    for (int32_t j = 0; j < nodes_z; ++j) {
        for (int32_t i = 0; i < nodes_x; ++i) {
            const size_t x1 = static_cast<size_t>(i);
            const size_t y1 = static_cast<size_t>(j);
            const size_t x2 = x1 + static_cast<size_t>(window);
            const size_t y2 = y1 + static_cast<size_t>(window);
            const auto at = [&](size_t x, size_t y) { return y * static_cast<size_t>(wx) + x; };
            const double sh = ph[at(x2, y2)] - ph[at(x1, y2)] - ph[at(x2, y1)] + ph[at(x1, y1)];
            const double sw = pw[at(x2, y2)] - pw[at(x1, y2)] - pw[at(x2, y1)] + pw[at(x1, y1)];
            const double sm = pm[at(x2, y2)] - pm[at(x1, y2)] - pm[at(x2, y1)] + pm[at(x1, y1)];
            const double ss = ps[at(x2, y2)] - ps[at(x1, y2)] - ps[at(x2, y1)] + ps[at(x1, y1)];
            BiomeAmplification& out = amp_[static_cast<size_t>(j) * nodes_x + i];
            out.height         = static_cast<float>(sh * inv_window);
            out.weirdness      = static_cast<float>(sw * inv_window);
            out.min_weirdness  = static_cast<float>(sm * inv_window);
            out.weirdness_size = static_cast<float>(ss * inv_window);
        }
    }
}

BiomeAmplification BlendLattice::amplification(int32_t world_x, int32_t world_z) const {
    const int32_t nx = density_math::lattice_base(world_x, SPACING);
    const int32_t nz = density_math::lattice_base(world_z, SPACING);
    const int32_t ix = (nx - origin_node_x_) / SPACING;
    const int32_t iz = (nz - origin_node_z_) / SPACING;
    const float fx = static_cast<float>(world_x - nx) / static_cast<float>(SPACING);
    const float fz = static_cast<float>(world_z - nz) / static_cast<float>(SPACING);
    const BiomeAmplification& v00 = amp_[static_cast<size_t>(iz) * nodes_x_ + ix];
    const BiomeAmplification& v10 = amp_[static_cast<size_t>(iz) * nodes_x_ + ix + 1];
    const BiomeAmplification& v01 = amp_[static_cast<size_t>(iz + 1) * nodes_x_ + ix];
    const BiomeAmplification& v11 = amp_[static_cast<size_t>(iz + 1) * nodes_x_ + ix + 1];
    BiomeAmplification out;
    out.height = density_math::lerp(density_math::lerp(v00.height, v10.height, fx),
                                    density_math::lerp(v01.height, v11.height, fx), fz);
    out.weirdness = density_math::lerp(density_math::lerp(v00.weirdness, v10.weirdness, fx),
                                       density_math::lerp(v01.weirdness, v11.weirdness, fx), fz);
    out.min_weirdness =
        density_math::lerp(density_math::lerp(v00.min_weirdness, v10.min_weirdness, fx),
                           density_math::lerp(v01.min_weirdness, v11.min_weirdness, fx), fz);
    out.weirdness_size =
        density_math::lerp(density_math::lerp(v00.weirdness_size, v10.weirdness_size, fx),
                           density_math::lerp(v01.weirdness_size, v11.weirdness_size, fx), fz);
    return out;
}

} // namespace VoxelEngine
