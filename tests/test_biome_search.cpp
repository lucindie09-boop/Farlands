#include "doctest.h"

#include "worldgen/biome_config.hpp"
#include "worldgen/biome_search_config.hpp"
#include "worldgen/chunk_generator.hpp"

// The biome lookup V1 exposes to a run rests on three rules of the game's own code: the
// names are the data file's keys, the classifier is deterministic for a seed, and the
// advertised search radius is one the probe budget covers in full. Those are what this
// pins; the ring walk itself is `chunk_generator_columns.cpp`, which the generator's own
// tests already hold.

TEST_CASE("biome: every type has one name and the name comes back as that type") {
    for (int32_t i = 0; i < static_cast<int32_t>(VoxelEngine::BiomeType::Count); ++i) {
        const auto type = static_cast<VoxelEngine::BiomeType>(i);
        const char* name = VoxelEngine::biome_name(type);
        CHECK(name != nullptr);
        CHECK(name[0] != '\0');
        VoxelEngine::BiomeType back = VoxelEngine::BiomeType::Ocean;
        CHECK(VoxelEngine::biome_from_name(name, back));
        CHECK(back == type);
    }
}

TEST_CASE("biome: a name is case-insensitive and an unknown name is refused") {
    VoxelEngine::BiomeType type = VoxelEngine::BiomeType::Ocean;
    CHECK(VoxelEngine::biome_from_name("PLAINS", type));
    CHECK(type == VoxelEngine::BiomeType::Plains);
    CHECK(VoxelEngine::biome_from_name("pLaInS", type));
    CHECK(type == VoxelEngine::BiomeType::Plains);
    CHECK_FALSE(VoxelEngine::biome_from_name("not_a_biome", type));
    CHECK_FALSE(VoxelEngine::biome_from_name("", type));
}

TEST_CASE("biome: a column classifies to the same biome every time for a seed") {
    VoxelEngine::TerrainParams params;
    VoxelEngine::ChunkGenerator first(params);
    VoxelEngine::ChunkGenerator second(params);
    const int32_t points[3][2] = {{0, 0}, {123, -456}, {1000, 1000}};
    for (const auto& point : points) {
        const VoxelEngine::BiomeType a = first.classify_biome(point[0], point[1]);
        const VoxelEngine::BiomeType b = second.classify_biome(point[0], point[1]);
        CHECK(a == b);
        CHECK(a == first.get_biome(point[0], point[1]));
        CHECK(static_cast<int32_t>(a) >= 0);
        CHECK(static_cast<int32_t>(a) < static_cast<int32_t>(VoxelEngine::BiomeType::Count));
    }
}

TEST_CASE("biome: the advertised search radius is inside the probe budget") {
    using namespace VoxelEngine::biome_search;
    constexpr int32_t rings = kRadiusBlocks / kStep;
    // Ring r costs 8r probes; rings 0..R cost 1 + 4R(R+1).
    static_assert(1 + 4 * rings * (rings + 1) <= kMaxProbes,
                  "the advertised biome radius must fit the budget");
    CHECK(rings > 0);
    CHECK(kRadiusBlocks % kStep == 0);
}
