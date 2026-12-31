#include "worldgen/vegetation_generator.hpp"
#include "worldgen/density_math.hpp"
#include "core/block_types.hpp"
#include <algorithm>

namespace VoxelEngine {
namespace {

// Forest clumps: a ~200-block noise decides where woods live and where
// clearings do. kColumnTreeChance is the per-column probability at
// tree_density 1.0 in full forest — 0.005 lands ~5 trees per chunk in the
// hills and ~1-2 in the plains, so a wood reads as several trees per chunk
// instead of the old one-tree-per-chunk cap.
constexpr float kForestFrequency = 0.005f;
constexpr float kForestLow = 0.30f;
constexpr float kForestHigh = 0.70f;
constexpr float kClearingFloor = 0.05f;   // density kept inside clearings
constexpr float kColumnTreeChance = 0.005f;
// Plains–Hills border fade: tree density lerps between the two biomes'
// values across this hilliness band, centred on the 0.5 biome threshold, so
// woods thin out toward the plains instead of stopping at the border.
constexpr float kBorderLo = 0.40f;
constexpr float kBorderHi = 0.60f;

} // namespace

void VegetationGenerator::generate_vegetation(
    ChunkData& chunk,
    const ChunkGenerator::ChunkColumn (&columns)[CHUNK_WIDTH][CHUNK_DEPTH],
    int32_t chunk_x, int32_t chunk_z,
    int32_t world_y_start, int32_t world_y_end,
    float sea_level,
    const BiomeConfig& biomes,
    const VegetationConfig& veg_config,
    const FastNoise& forest_noise,
    const CrossChunkWriter& cross_writer)
{
    const BiomeVegetation& plains_veg =
        biomes.vegetation[static_cast<size_t>(BiomeType::Plains)];
    const BiomeVegetation& hills_veg =
        biomes.vegetation[static_cast<size_t>(BiomeType::Hills)];

    for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
            const ChunkGenerator::ChunkColumn& col = columns[x][z];
            // Density-based surface (topmost air→solid transition), NOT the macro
            // heightmap — the real surface can sit above or below it now.
            const int32_t surface_y = col.surface_y;
            if (surface_y < 0)
                continue;
            // Reject submerged surfaces (e.g. dips carved below the water level).
            if (surface_y <= col.water_level)
                continue;

            // Surface must be inside this chunk for us to place vegetation on it
            if (surface_y < world_y_start || surface_y >= world_y_end)
                continue;

            const BiomeVegetation& veg =
                biomes.vegetation[static_cast<size_t>(col.biome)];
            if (veg.tree_density <= 0.0f)
                continue;

            // Border fade: lerp the Plains and Hills densities by hilliness
            // across the biome threshold, so tree cover ramps instead of
            // stepping at the border. The climate biomes (taiga, snowy
            // plains, the snow/arid peaks) carry their own density instead —
            // their borders are climate-driven, not hilliness-driven, so the
            // fade does not apply to them.
            const float border_t = density_math::clamp01(
                (col.sample.hilliness - kBorderLo) / (kBorderHi - kBorderLo));
            const bool climate_biome = col.biome == BiomeType::SnowyPlains ||
                                       col.biome == BiomeType::Taiga ||
                                       col.biome == BiomeType::SnowyPeaks ||
                                       col.biome == BiomeType::AridPeaks;
            const float density = climate_biome
                ? veg.tree_density
                : density_math::lerp(plains_veg.tree_density,
                                     hills_veg.tree_density, border_t);
            if (density <= 0.0f)
                continue;

            // Forest mask: woods where the ~200-block noise is high, clearings
            // where it is low (a trickle of trees survives).
            const int32_t wx = chunk_x * CHUNK_WIDTH + x;
            const int32_t wz = chunk_z * CHUNK_DEPTH + z;
            const float fn = density_math::clamp01(
                forest_noise.noise_2d(static_cast<float>(wx) * kForestFrequency + 811.0f,
                                      static_cast<float>(wz) * kForestFrequency - 397.0f)
                * 0.5f + 0.5f);
            const float forest = kClearingFloor + (1.0f - kClearingFloor) *
                density_math::smoothstep(kForestLow, kForestHigh, fn);

            const float p = density * forest * kColumnTreeChance;
            const uint32_t h = hash_pos(wx, wz);
            if (static_cast<float>(h >> 8) * (1.0f / 16777216.0f) >= p)
                continue;

            // Trees grow only on grass above sea level — plus snow in the
            // climate biomes, whose whole surface is snow-capped. The
            // material pass caps sand, gravel and stone patches with their
            // own blocks, and this reads the finished block rather than
            // re-deriving the rule (snow-capped mountains stay treeless:
            // their biome is Mountains, not a climate biome).
            const BlockID surface_block =
                chunk.get_block(x, surface_y - world_y_start, z);
            const bool growable = surface_block == BlockIDs::GRASS ||
                (climate_biome && surface_block == BlockIDs::SNOW);
            if (static_cast<float>(surface_y) <= sea_level || !growable)
                continue;

            place_tree(chunk, x, z, surface_y, world_y_start, world_y_end,
                       h, chunk_x, chunk_z, veg, veg_config, cross_writer);
        }
    }
}

uint32_t VegetationGenerator::hash_pos(int32_t wx, int32_t wz) {
    uint32_t h = static_cast<uint32_t>(wx) * 374761393u + static_cast<uint32_t>(wz) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

int VegetationGenerator::pick_variant(const std::array<float, 2>& weights, uint32_t seed) {
    const float total = weights[0] + weights[1];
    if (total <= 0.0f) return 0;
    const float r = (static_cast<float>((seed >> 3) & 0xFFFFu) / 65535.0f) * total;
    if (r < weights[0]) return 0;
    return 1;
}

void VegetationGenerator::place_tree(
    ChunkData& chunk,
    int32_t local_x, int32_t local_z,
    int32_t surface_y, int32_t world_y_start, int32_t world_y_end,
    uint32_t seed, int32_t chunk_x, int32_t chunk_z,
    const BiomeVegetation& veg, const VegetationConfig& veg_config,
    const CrossChunkWriter& cross_writer)
{
    if (pick_variant(veg.tree_variants, seed) == 1) {
        place_spruce(chunk, local_x, local_z, surface_y, world_y_start, world_y_end,
                     seed, chunk_x, chunk_z, cross_writer);
    } else {
        place_oak(chunk, local_x, local_z, surface_y, world_y_start, world_y_end,
                  seed, chunk_x, chunk_z, veg_config.tree_trunk_height, cross_writer);
    }
}

void VegetationGenerator::place_oak(
    ChunkData& chunk,
    int32_t local_x, int32_t local_z,
    int32_t surface_y, int32_t world_y_start, int32_t world_y_end,
    uint32_t seed, int32_t chunk_x, int32_t chunk_z,
    int32_t trunk_height, const CrossChunkWriter& cross_writer)
{
    (void)seed;
    for (int32_t dy = 1; dy <= trunk_height; dy++) {
        int32_t y = surface_y + dy;
        if (y >= world_y_start && y < world_y_end) {
            chunk.set_block(local_x, y - world_y_start, local_z, BlockIDs::WOOD);
        } else if (cross_writer) {
            int32_t wx = chunk_x * CHUNK_WIDTH + local_x;
            int32_t wz = chunk_z * CHUNK_DEPTH + local_z;
            cross_writer(wx, y, wz, BlockIDs::WOOD);
        }
    }

    auto leaf = [&](int32_t dx, int32_t dz, int32_t dy) {
        int32_t lx = local_x + dx;
        int32_t lz = local_z + dz;
        int32_t ly = surface_y + dy;
        if (ly < world_y_start || ly >= world_y_end) {
            if (cross_writer) {
                int32_t wx = chunk_x * CHUNK_WIDTH + lx;
                int32_t wz = chunk_z * CHUNK_DEPTH + lz;
                cross_writer(wx, ly, wz, BlockIDs::LEAVES);
            }
            return;
        }
        if (lx >= 0 && lx < CHUNK_WIDTH && lz >= 0 && lz < CHUNK_DEPTH) {
            if (chunk.get_block(lx, ly - world_y_start, lz) == BlockIDs::AIR)
                chunk.set_block(lx, ly - world_y_start, lz, BlockIDs::LEAVES);
        } else if (cross_writer) {
            int32_t wx = chunk_x * CHUNK_WIDTH + lx;
            int32_t wz = chunk_z * CHUNK_DEPTH + lz;
            cross_writer(wx, ly, wz, BlockIDs::LEAVES);
        }
    };

    for (int32_t dy = 3; dy <= 4; dy++) {
        for (int32_t dx = -2; dx <= 2; dx++) {
            for (int32_t dz = -2; dz <= 2; dz++) {
                if (std::abs(dx) == 2 && std::abs(dz) == 2) continue;
                if (dy <= trunk_height && dx == 0 && dz == 0) continue;
                leaf(dx, dz, dy);
            }
        }
    }
    for (int32_t dy = 5; dy <= 6; dy++) {
        for (int32_t dx = -1; dx <= 1; dx++) {
            for (int32_t dz = -1; dz <= 1; dz++) {
                if (dy <= trunk_height && dx == 0 && dz == 0) continue;
                leaf(dx, dz, dy);
            }
        }
    }
}

void VegetationGenerator::place_spruce(
    ChunkData& chunk,
    int32_t local_x, int32_t local_z,
    int32_t surface_y, int32_t world_y_start, int32_t world_y_end,
    uint32_t seed, int32_t chunk_x, int32_t chunk_z,
    const CrossChunkWriter& cross_writer)
{
    const int32_t trunk_height = 8 + static_cast<int32_t>(seed & 1u);

    for (int32_t dy = 1; dy <= trunk_height; dy++) {
        int32_t y = surface_y + dy;
        if (y >= world_y_start && y < world_y_end) {
            chunk.set_block(local_x, y - world_y_start, local_z, BlockIDs::WOOD);
        } else if (cross_writer) {
            int32_t wx = chunk_x * CHUNK_WIDTH + local_x;
            int32_t wz = chunk_z * CHUNK_DEPTH + local_z;
            cross_writer(wx, y, wz, BlockIDs::WOOD);
        }
    }

    auto leaf = [&](int32_t dx, int32_t dz, int32_t dy) {
        int32_t lx = local_x + dx;
        int32_t lz = local_z + dz;
        int32_t ly = surface_y + dy;
        if (ly < world_y_start || ly >= world_y_end) {
            if (cross_writer) {
                int32_t wx = chunk_x * CHUNK_WIDTH + lx;
                int32_t wz = chunk_z * CHUNK_DEPTH + lz;
                cross_writer(wx, ly, wz, BlockIDs::LEAVES);
            }
            return;
        }
        if (lx >= 0 && lx < CHUNK_WIDTH && lz >= 0 && lz < CHUNK_DEPTH) {
            if (chunk.get_block(lx, ly - world_y_start, lz) == BlockIDs::AIR)
                chunk.set_block(lx, ly - world_y_start, lz, BlockIDs::LEAVES);
        } else if (cross_writer) {
            int32_t wx = chunk_x * CHUNK_WIDTH + lx;
            int32_t wz = chunk_z * CHUNK_DEPTH + lz;
            cross_writer(wx, ly, wz, BlockIDs::LEAVES);
        }
    };

    // Conical rings tapering toward the trunk top, then a leaf spike.
    for (int32_t dy = trunk_height - 2; dy <= trunk_height; dy++) {
        const int32_t spread = (dy == trunk_height - 2) ? 2 : 1;
        for (int32_t dx = -spread; dx <= spread; dx++) {
            for (int32_t dz = -spread; dz <= spread; dz++) {
                if (spread == 2 && std::abs(dx) == 2 && std::abs(dz) == 2) continue;
                if (dy <= trunk_height && dx == 0 && dz == 0) continue;
                leaf(dx, dz, dy);
            }
        }
    }
    leaf(0, 0, trunk_height + 1);
}

} // namespace VoxelEngine
