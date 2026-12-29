// The material pass of chunk generation: turns the finished density field into
// blocks. Each column gets one "skin" — which block caps its surface and how
// deep the subsurface band runs — chosen from the real density surface and its
// neighbours, never from the macro heightmap or the biome's old surface table.
// The voxel pass then paints top block, subsurface band and stone by depth
// below that surface. Split out of generate_chunk() (see
// chunk_generator_materials.cpp's caller) to keep that file under the caps.

#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace VoxelEngine {
namespace {

// One column's finished-ground material decision: which block caps the
// surface and how many blocks of `sub` lie under it before plain stone.
// surface_y is the column's real density surface (the topmost air->solid
// transition over the padded density band), -1 when the band saw none.
struct ColumnSkin {
    int32_t surface_y = -1;
    BlockID top = BlockIDs::STONE;
    BlockID sub = BlockIDs::STONE;
    int32_t sub_depth = 0;
};

// The placement rules, first match wins:
//   underwater <= 6 deep       -> sand, sand for the dirt depth, then stone
//   underwater deeper          -> gravel over stone
//   a neighbour >= 3 lower     -> stone over stone (steep ground)
//   <= 1-3 above sea, by water -> sand like the shallows
//   above the snow line        -> snow over dirt
//   otherwise                  -> grass over 2-5 dirt, then stone
// A drop of exactly 2 within the same radius mixes grass and stone in
// patches instead of one or the other.
constexpr int32_t kUnderwaterSandDepth = 6;
constexpr int32_t kMinSubDepth = 2;
constexpr int32_t kSubDepthNoiseSpan = 4;  // 2 + noise*4 -> depths 2..5
constexpr int32_t kMaxSubDepth = kMinSubDepth + kSubDepthNoiseSpan - 1;
constexpr int32_t kSteepDrop = 3;
constexpr int32_t kPatchDrop = 2;
constexpr int32_t kDropRadius = 2;

// Sentinels for neighbour surfaces the padded band cannot resolve: above the
// top pad row the drop is hugely negative; below the bottom pad row the
// column is air the whole way down and any real surface is far below us.
constexpr int64_t kSurfaceAbove = (int64_t{1} << 40);
constexpr int64_t kSurfaceBelow = -(int64_t{1} << 40);
constexpr float kUnknownHeight = -std::numeric_limits<float>::infinity();

// [0,1] world-position noise for the material dials (dirt depth, beach edge,
// snow line, grass/stone patches). Each call uses its own offset and
// frequency so the four fields vary independently.
float material_noise01(const FastNoise& noise, float wx, float wz,
                       float freq, float ox, float oz) {
    return density_math::clamp01(
        noise.noise_2d((wx + ox) * freq, (wz + oz) * freq) * 0.5f + 0.5f);
}

// The 2-5 block dirt (or sand) band under a soft surface, varied by a small
// noise read from world position so the depth wanders in patches.
int32_t dirt_depth_for(const FastNoise& noise, float wx, float wz) {
    const float n = material_noise01(noise, wx, wz, 0.045f, 311.0f, -733.0f);
    return kMinSubDepth + std::min(kSubDepthNoiseSpan - 1,
                                   static_cast<int32_t>(n * kSubDepthNoiseSpan));
}

} // namespace

void ChunkGenerator::materialize_chunk_blocks(
    BlockID* dense_buffer,
    const ChunkColumn (&columns)[CHUNK_WIDTH][CHUNK_DEPTH],
    const float* density_buffer,
    int32_t density_stride_y,
    int32_t density_y_bias,
    int32_t world_x_start, int32_t world_y_start, int32_t world_z_start,
    int32_t top_wy, float sea_level) const {

    const int32_t world_y_end = world_y_start + CHUNK_HEIGHT;
    const float margin = density_margin();
    const int32_t sea_level_i = static_cast<int32_t>(sea_level);

    auto dens = [&](int32_t x, int32_t row, int32_t z) -> float {
        return density_buffer[(static_cast<size_t>(x) * density_stride_y + row) *
                              CHUNK_DEPTH + z];
    };
    // Chunk-local ly -> padded density row.
    auto drow = [&](int32_t ly) { return ly + density_y_bias; };
    auto dense = [&](int32_t x, int32_t y, int32_t z) -> BlockID& {
        return dense_buffer[static_cast<size_t>(x) + static_cast<size_t>(y) * CHUNK_WIDTH +
                            static_cast<size_t>(z) * CHUNK_WIDTH * CHUNK_HEIGHT];
    };

    // Memoized edge-neighbour data for the steepness test, indexed by the
    // neighbour's chunk-local coordinate offset by kDropRadius: macro height
    // (for the decisive bound) and, only when the bound is inconclusive, the
    // real surface from find_surface_y.
    constexpr int32_t kApronX = CHUNK_WIDTH + 2 * kDropRadius;
    constexpr int32_t kApronZ = CHUNK_DEPTH + 2 * kDropRadius;
    float apron_h[kApronX * kApronZ];
    int32_t apron_sn[kApronX * kApronZ];
    std::fill(apron_h, apron_h + kApronX * kApronZ, kUnknownHeight);
    std::fill(apron_sn, apron_sn + kApronX * kApronZ,
              std::numeric_limits<int32_t>::min());

    // Folds one neighbour column into the steep/patch verdict for a surface at
    // sy: interior neighbours reuse this chunk's surface pass (the padded
    // density band already resolved their surface_y, with sentinels for the
    // cases it cannot see); edge neighbours go through the macro bound first
    // — most are nowhere near a 3-block drop — and only pay find_surface_y
    // when the bound is inconclusive.
    auto note_neighbor = [&](int32_t lx, int32_t lz, int32_t nwx, int32_t nwz,
                             int32_t sy, bool& steep, bool& patch) {
        int64_t sn = 0;
        if (lx >= 0 && lx < CHUNK_WIDTH && lz >= 0 && lz < CHUNK_DEPTH) {
            const int32_t s = columns[lx][lz].surface_y;
            if (s >= 0) {
                sn = s;
            } else {
                sn = dens(lx, density_stride_y - 1, lz) > 0.0f ? kSurfaceAbove : kSurfaceBelow;
            }
        } else {
            const size_t ai = static_cast<size_t>(lx + kDropRadius) * kApronZ +
                              static_cast<size_t>(lz + kDropRadius);
            if (apron_h[ai] == kUnknownHeight) {
                float h = 0.0f, hilliness = 0.0f;
                sample_land_shape(static_cast<float>(nwx), static_cast<float>(nwz),
                                  h, hilliness);
                apron_h[ai] = h;
            }
            const float h = apron_h[ai];
            // The real surface sits within `margin` of the macro height: when
            // even the nearest possible surface cannot make the drop, the
            // expensive query cannot change the verdict.
            if (static_cast<float>(sy) - h - margin >= static_cast<float>(kSteepDrop)) {
                steep = true;
                return;
            }
            if (static_cast<float>(sy) - h + margin <= static_cast<float>(kPatchDrop - 1)) {
                return;
            }
            if (apron_sn[ai] == std::numeric_limits<int32_t>::min()) {
                apron_sn[ai] = find_surface_y(nwx, nwz);
            }
            sn = apron_sn[ai];
        }
        const int64_t drop = static_cast<int64_t>(sy) - sn;
        if (drop >= kSteepDrop) {
            steep = true;
        } else if (drop == kPatchDrop) {
            patch = true;
        }
    };

    // ---- Per-column skins ----
    ColumnSkin skins[CHUNK_WIDTH][CHUNK_DEPTH];
    for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
            const ChunkColumn& col = columns[x][z];
            const int32_t wx = world_x_start + x;
            const int32_t wz = world_z_start + z;
            const int32_t sy = col.surface_y;
            ColumnSkin& skin = skins[x][z];
            skin.surface_y = sy;

            const int32_t water_top = col.water_level >= 0
                ? col.water_level
                : (sy >= 0 && static_cast<float>(sy) < sea_level ? sea_level_i : -1);

            // Only a surface inside [chunk bottom, chunk top + deepest dirt]
            // can paint anything but stone here; everything else keeps the
            // default stone skin and skips the noise and neighbour work.
            if (sy < world_y_start || sy > world_y_end - 1 + kMaxSubDepth) {
                continue;
            }

            // Underwater first: shallow floors get sand over sand-then-stone,
            // deep ones gravel over stone.
            if (water_top >= 0 && sy < water_top) {
                if (water_top - sy <= kUnderwaterSandDepth) {
                    skin.top = BlockIDs::SAND;
                    skin.sub = BlockIDs::SAND;
                    skin.sub_depth = dirt_depth_for(terrain_noise,
                                                  static_cast<float>(wx),
                                                  static_cast<float>(wz));
                } else {
                    skin.top = BlockIDs::GRAVEL;
                }
                continue;
            }

            // Steepness: any neighbour surface 3+ blocks below makes the whole
            // column stone; exactly-2 drops are remembered for the grass patch
            // mix below. A steep verdict ends the scan early — stone wins over
            // every later rule.
            bool steep = false;
            bool patch = false;
            for (int32_t dx = -kDropRadius; dx <= kDropRadius && !steep; dx++) {
                for (int32_t dz = -kDropRadius; dz <= kDropRadius; dz++) {
                    if (dx == 0 && dz == 0) continue;
                    note_neighbor(x + dx, z + dz, wx + dx, wz + dz, sy, steep, patch);
                    if (steep) break;
                }
            }
            if (steep) continue;

            // Beach: within the noise-wobbled 1..beach_top_max band over sea
            // level and next to water, sand like the shallows.
            const float above_sea = static_cast<float>(sy) - sea_level;
            if (col.near_water && above_sea >= 0.0f) {
                const float n = material_noise01(terrain_noise,
                                                 static_cast<float>(wx),
                                                 static_cast<float>(wz),
                                                 0.03f, -911.0f, 577.0f);
                const float beach_top = 1.0f + n *
                    (std::max(1.0f, params.beach_top_max) - 1.0f);
                if (above_sea <= beach_top) {
                    skin.top = BlockIDs::SAND;
                    skin.sub = BlockIDs::SAND;
                    skin.sub_depth = dirt_depth_for(terrain_noise,
                                                  static_cast<float>(wx),
                                                  static_cast<float>(wz));
                    continue;
                }
            }

            // Snow line: a broad noise offset keeps the line from reading as a
            // contour.
            const float n_snow = material_noise01(terrain_noise,
                                                  static_cast<float>(wx),
                                                  static_cast<float>(wz),
                                                  0.02f, 113.0f, 991.0f);
            const float snow_line = sea_level + params.snow_line_above_sea +
                (n_snow - 0.5f) * 2.0f * params.snow_line_var;
            if (static_cast<float>(sy) > snow_line) {
                skin.top = BlockIDs::SNOW;
                skin.sub = BlockIDs::DIRT;
                skin.sub_depth = dirt_depth_for(terrain_noise,
                                                static_cast<float>(wx),
                                                static_cast<float>(wz));
                continue;
            }

            // Grass, with exactly-2-drop columns patch-mixed to stone.
            if (patch) {
                const float n_patch = material_noise01(terrain_noise,
                                                       static_cast<float>(wx),
                                                       static_cast<float>(wz),
                                                       0.06f, 53.0f, 29.0f);
                if (n_patch < 0.5f) continue;
            }
            skin.top = BlockIDs::GRASS;
            skin.sub = BlockIDs::DIRT;
            skin.sub_depth = dirt_depth_for(terrain_noise,
                                            static_cast<float>(wx),
                                            static_cast<float>(wz));
        }
    }

    // ---- Voxel pass ----
    std::fill(dense_buffer,
              dense_buffer + static_cast<size_t>(CHUNK_WIDTH) * CHUNK_HEIGHT * CHUNK_DEPTH,
              BlockIDs::AIR);

    const int32_t bed = params.bedrock_height;
    for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
            const ChunkColumn& col = columns[x][z];
            const ColumnSkin& skin = skins[x][z];
            const int32_t sy = skin.surface_y;
            const int32_t water_top = col.water_level >= 0
                ? col.water_level
                : (sy >= 0 && static_cast<float>(sy) < sea_level ? sea_level_i : -1);

            // Bedrock occupies world y in [0, bed)
            const int32_t bedrock_overlap_start = std::max(0, world_y_start);
            const int32_t bedrock_overlap_end = std::min(bed, world_y_end);
            if (bedrock_overlap_start < bedrock_overlap_end) {
                for (int32_t local_y = bedrock_overlap_start - world_y_start;
                     local_y < bedrock_overlap_end - world_y_start; local_y++) {
                    dense(x, local_y, z) = BlockIDs::BEDROCK;
                }
            }

            for (int32_t ly = 0; ly < CHUNK_HEIGHT; ly++) {
                const int32_t wy = world_y_start + ly;
                if (wy > top_wy && wy > water_top) break;  // above both: air already

                if (wy < bed) {
                    dense(x, ly, z) = BlockIDs::AIR;
                    continue;
                }

                if (dens(x, drow(ly), z) <= 0.0f) {
                    // Water: fill air voxels between the terrain floor and the
                    // water surface, using whichever floor estimate is lower —
                    // the macro heightmap or the actual density surface — so 3D
                    // shaping never leaves dry gaps.
                    const int32_t ref_surface = sy >= 0
                        ? std::min(sy, col.height)
                        : col.height;
                    if (wy > ref_surface && wy <= water_top) {
                        dense(x, ly, z) = BlockIDs::SURFACE_WATER;
                    } else {
                        dense(x, ly, z) = BlockIDs::AIR;
                    }
                    continue;
                }

                // Solid: the surface voxel gets the skin's top block, the dirt
                // band under it the subsurface block, everything else —
                // overhangs, cave ceilings, deep ground — plain stone.
                BlockID block;
                if (wy == sy) {
                    block = skin.top;
                } else if (wy < sy && sy - wy <= skin.sub_depth) {
                    block = skin.sub;
                } else {
                    block = BlockIDs::STONE;
                }
                dense(x, ly, z) = block;
            }
        }
    }
}

} // namespace VoxelEngine
