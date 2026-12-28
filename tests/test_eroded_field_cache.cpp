#include "doctest.h"

#include "worldgen/eroded_field.hpp"
#include "worldgen/eroded_field_cache.hpp"

#include <cstdint>

// The cache is what makes the infinite field servable: one bake per
// core+halo region, world-anchored so neighbours agree, queued ahead of the
// generation workers that block on it. These tests use a tiny config
// (32-cell core, 16-cell halo, 4 blocks/cell -> 128-block regions, 64^2 bakes)
// so the whole contract runs in well under a second.

using VoxelEngine::ErodedFieldCache;

namespace {

ErodedFieldCache::Config tiny_config(uint32_t seed, size_t max_fields = 4) {
    ErodedFieldCache::Config cfg;
    cfg.seed = seed;
    cfg.core_cells = 32;
    cfg.halo_cells = 16;
    cfg.max_fields = max_fields;
    return cfg;
}

} // namespace

TEST_CASE("eroded field cache: field_at serves the region covering a block") {
    ErodedFieldCache cache(tiny_config(5));
    // Region (0,0): origin = 0*32 - 16 = -16 cells, grid = 32 + 2*16 = 64.
    const auto f = cache.field_at(10, 10);
    REQUIRE(f.get() != nullptr);
    CHECK(f->size == 64);
    CHECK(f->origin_x == -16);
    CHECK(f->origin_z == -16);
    // Once baked, the non-blocking lookup agrees.
    CHECK(cache.field_at_try(10, 10).get() != nullptr);
    CHECK(cache.field_at_try(10, 10)->origin_x == -16);
}

TEST_CASE("eroded field cache: neighbouring and negative regions get their own windows") {
    ErodedFieldCache cache(tiny_config(5));
    const auto home = cache.field_at(10, 10);
    REQUIRE(home.get() != nullptr);
    // Block 200 is past the 128-block core edge: region (1,0), origin cell 16.
    const auto east = cache.field_at(200, 10);
    REQUIRE(east.get() != nullptr);
    CHECK(east->origin_x == 16);
    CHECK(east.get() != home.get());
    // Negative coordinates floor toward -inf: block -1 is region (-1,-1).
    const auto west = cache.field_at(-1, -1);
    REQUIRE(west.get() != nullptr);
    CHECK(west->origin_x == -48);
    CHECK(west->origin_z == -48);
}

TEST_CASE("eroded field cache: served fields match a direct bake of the same window") {
    ErodedFieldCache cache(tiny_config(5));
    const auto f = cache.field_at(10, 10);
    REQUIRE(f.get() != nullptr);
    const VoxelEngine::ErodedField direct =
        VoxelEngine::bake_eroded_field(5, 64, -16, -16);
    CHECK(f->height == direct.height);
    CHECK(f->temperature == direct.temperature);
}

TEST_CASE("eroded field cache: set_seed drops baked regions and rebakes") {
    ErodedFieldCache cache(tiny_config(5));
    const auto before = cache.field_at(10, 10);
    REQUIRE(before.get() != nullptr);
    cache.set_seed(6);
    const auto after = cache.field_at(10, 10);
    REQUIRE(after.get() != nullptr);
    const VoxelEngine::ErodedField direct =
        VoxelEngine::bake_eroded_field(6, 64, -16, -16);
    CHECK(after->height == direct.height);
    CHECK(after->height != before->height);
}

TEST_CASE("eroded field cache: the LRU cap evicts the oldest region") {
    ErodedFieldCache cache(tiny_config(5, 1));
    const auto first = cache.field_at(10, 10);
    REQUIRE(first.get() != nullptr);
    const auto second = cache.field_at(200, 10);
    REQUIRE(second.get() != nullptr);
    // max_fields = 1: baking the neighbour evicted the first region.
    CHECK(cache.field_at_try(10, 10).get() == nullptr);
    CHECK(cache.field_at_try(200, 10).get() != nullptr);
    // ...and asking for it again rebakes rather than failing.
    const auto again = cache.field_at(10, 10);
    REQUIRE(again.get() != nullptr);
    CHECK(again->origin_x == -16);
}
