// The material pass of chunk generation: turns the finished density field into
// blocks. Each column gets one "skin" — which block caps its surface and how
// deep the subsurface band runs — chosen from the real density surface and its
// neighbours, never from the macro heightmap or the biome's old surface table.
// The voxel pass then paints top block, subsurface band and stone by depth
// below that surface. Split out of generate_chunk() (see
// chunk_generator_materials.cpp's caller) to keep that file under the caps.

#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <cstdint>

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
//   underwater <= ~6 deep (4-8, noise-wobbled) -> sand, sand for the dirt
//                                               depth, then stone
//   underwater deeper          -> gravel over stone
//   a neighbour >= 4 lower     -> stone over stone (steep ground)
//   desert climate mask        -> sand, 3-5 deep, then stone; the mask's
//                                  edge is noise-broken so sand and grass
//                                  mix in patches
//   <= 1-3 above sea            -> sand like the shallows (no water needed:
//                                  low inland flats go sandy too)
//   above the snow line        -> snow over dirt
//   otherwise                  -> grass over 2-5 dirt, then stone
// A drop of exactly 3 within the same radius mixes grass and stone in
// patches instead of one or the other.
constexpr int32_t kUnderwaterSandDepth = 6;
constexpr int32_t kUnderwaterSandDepthVar = 2;  // depth wanders 4..8
constexpr int32_t kMinSubDepth = 2;
constexpr int32_t kSubDepthNoiseSpan = 4;  // 2 + noise*4 -> depths 2..5
constexpr int32_t kSteepDrop = 4;
constexpr int32_t kPatchDrop = 3;
// Desert: the whole biome core (mask >= kDesertBiomeMin) is sand; below the
// mask's floor nothing is. Between them a ~40-block position noise slides
// the sand/grass line so the two mix in patches instead of drawing the
// climate contour.
constexpr float kDesertSandFloor = 0.25f;

// Sentinels for neighbour surfaces the padded band cannot resolve live in
// chunk_generator.hpp (SURFACE_ABOVE_BAND / SURFACE_BELOW_BAND); the grid
// arrives already resolved, interior cells from this chunk's surface pass
// and the apron ring from compute_apron_surfaces.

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

// How deep below the water surface sand still reaches before gravel takes
// over: the 6-block line wobbled by ±2 so the sand/gravel boundary reads as
// a band, not a contour.
int32_t underwater_sand_depth_for(const FastNoise& noise, float wx, float wz) {
    const float n = material_noise01(noise, wx, wz, 0.05f, -457.0f, 211.0f);
    return kUnderwaterSandDepth - kUnderwaterSandDepthVar +
           std::min(2 * kUnderwaterSandDepthVar,
                    static_cast<int32_t>(n * (2 * kUnderwaterSandDepthVar + 1)));
}

// The desert's sand band: 3-5 blocks under the surface, same position-noise
// wander as the grass band's dirt depth.
int32_t desert_sand_depth_for(const FastNoise& noise, float wx, float wz) {
    const float n = material_noise01(noise, wx, wz, 0.04f, -733.0f, 311.0f);
    return 3 + std::min(2, static_cast<int32_t>(n * 3.0f));
}

} // namespace

void ChunkGenerator::materialize_chunk_blocks(
    BlockID* dense_buffer,
    const ChunkColumn (&columns)[CHUNK_WIDTH][CHUNK_DEPTH],
    const float* density_buffer,
    int32_t density_stride_y,
    int32_t density_y_bias,
    const int32_t (&neighbor_surfaces)[CHUNK_WIDTH + 2 * STEEP_RADIUS]
                                     [CHUNK_DEPTH + 2 * STEEP_RADIUS],
    int32_t world_x_start, int32_t world_y_start, int32_t world_z_start,
    int32_t top_wy, float sea_level) const {

    const int32_t world_y_end = world_y_start + CHUNK_HEIGHT;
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

    // Folds one neighbour column into the steep/patch verdict for a surface at
    // sy: the neighbour_surfaces grid already holds the real density surface
    // (or a band sentinel) for every column within STEEP_RADIUS, interior and
    // apron alike, so the drop test is a single subtract.
    auto note_neighbor = [&](int32_t lx, int32_t lz, int32_t sy,
                             bool& steep, bool& patch) {
        const int64_t sn = neighbor_surfaces[lx + STEEP_RADIUS][lz + STEEP_RADIUS];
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
            if (sy < world_y_start || sy > world_y_end - 1 + MAX_SUB_DEPTH) {
                continue;
            }

            // Underwater first: shallow floors get sand over sand-then-stone,
            // deep ones gravel over stone. The sand depth wobbles 4..8 by
            // position so the sand/gravel edge is a band, not a line; a floor
            // deeper than the deepest possible sand is gravel without the
            // noise read.
            if (water_top >= 0 && sy < water_top) {
                if (water_top - sy <= kUnderwaterSandDepth + kUnderwaterSandDepthVar &&
                    water_top - sy <= underwater_sand_depth_for(
                        terrain_noise, static_cast<float>(wx),
                        static_cast<float>(wz))) {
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
            for (int32_t dx = -STEEP_RADIUS; dx <= STEEP_RADIUS && !steep; dx++) {
                for (int32_t dz = -STEEP_RADIUS; dz <= STEEP_RADIUS; dz++) {
                    if (dx == 0 && dz == 0) continue;
                    note_neighbor(x + dx, z + dz, sy, steep, patch);
                    if (steep) break;
                }
            }
            if (steep) continue;

            // Desert: the climate mask's core is all sand; toward its edge a
            // position noise slides the threshold so sand and grass mix in
            // patches. Columns clearly below the floor skip the noise read.
            const float desert = col.sample.desert;
            if (desert > kDesertSandFloor) {
                const float n_edge =
                    desert >= kDesertBiomeMin
                        ? 1.0f
                        : material_noise01(terrain_noise,
                                           static_cast<float>(wx),
                                           static_cast<float>(wz),
                                           0.025f, 887.0f, -419.0f);
                if (desert > kDesertBiomeMin - (kDesertBiomeMin - kDesertSandFloor) * n_edge) {
                    skin.top = BlockIDs::SAND;
                    skin.sub = BlockIDs::SAND;
                    skin.sub_depth = desert_sand_depth_for(
                        terrain_noise, static_cast<float>(wx),
                        static_cast<float>(wz));
                    continue;
                }
            }

            // Snow biomes (climate plan): taiga and snowy plains keep a snow
            // cap at any height — the latitude temperature field, not the
            // elevation snow line below, decides. Placed before the beach
            // rule so a cold shoreline stays snowy rather than sandy.
            if (col.biome == BiomeType::SnowyPlains ||
                col.biome == BiomeType::Taiga) {
                skin.top = BlockIDs::SNOW;
                skin.sub = BlockIDs::DIRT;
                skin.sub_depth = dirt_depth_for(terrain_noise,
                                                static_cast<float>(wx),
                                                static_cast<float>(wz));
                continue;
            }

            // Beach: within the noise-wobbled 1..beach_top_max band over sea
            // level, sand like the shallows. No near-water requirement —
            // gentle ground just above the sea goes sandy whether or not the
            // water is beside it, so low inland flats beach too. The band can
            // never top out above beach_limit, so higher ground skips the
            // noise read entirely.
            const float above_sea = static_cast<float>(sy) - sea_level;
            const float beach_limit = std::max(1.0f, params.beach_top_max);
            if (above_sea >= 0.0f && above_sea <= beach_limit) {
                const float n = material_noise01(terrain_noise,
                                                 static_cast<float>(wx),
                                                 static_cast<float>(wz),
                                                 0.03f, -911.0f, 577.0f);
                const float beach_top = 1.0f + n * (beach_limit - 1.0f);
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
            // contour. The line can only sit within ±snow_line_var of its
            // centre, so a surface clearly below it is grass-bound and one
            // clearly above is snow without either paying the noise read.
            const float snow_lo = sea_level + params.snow_line_above_sea -
                                  params.snow_line_var;
            const float snow_hi = sea_level + params.snow_line_above_sea +
                                  params.snow_line_var;
            bool snowy = false;
            if (static_cast<float>(sy) > snow_hi) {
                snowy = true;
            } else if (static_cast<float>(sy) > snow_lo) {
                const float n_snow = material_noise01(terrain_noise,
                                                      static_cast<float>(wx),
                                                      static_cast<float>(wz),
                                                      0.02f, 113.0f, 991.0f);
                const float snow_line = sea_level + params.snow_line_above_sea +
                    (n_snow - 0.5f) * 2.0f * params.snow_line_var;
                snowy = static_cast<float>(sy) > snow_line;
            }
            if (snowy) {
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
