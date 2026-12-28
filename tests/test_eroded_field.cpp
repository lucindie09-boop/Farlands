#include "doctest.h"

#include "worldgen/eroded_field.hpp"

#include <algorithm>
#include <cmath>

// The bake is the worldgen seam the whole bounded-terrain plan hangs on: it
// must be deterministic (same seed, same field — chunk generation depends on
// it) and it must produce a plausible macro surface.

using VoxelEngine::ErodedField;

TEST_CASE("eroded field: the same seed bakes the same field") {
    const ErodedField a = VoxelEngine::bake_eroded_field(1337, 64);
    const ErodedField b = VoxelEngine::bake_eroded_field(1337, 64);
    REQUIRE(a.size == 64);
    REQUIRE(a.height.size() == size_t(64 * 64));
    CHECK(a.height == b.height);
    CHECK(a.water == b.water);
    CHECK(a.temperature == b.temperature);
    CHECK(a.wetness == b.wetness);
    CHECK(a.down == b.down);
}

TEST_CASE("eroded field: a different seed gives a different field") {
    const ErodedField a = VoxelEngine::bake_eroded_field(1, 64);
    const ErodedField b = VoxelEngine::bake_eroded_field(2, 64);
    CHECK(a.height != b.height);
}

TEST_CASE("eroded field: channels stay in range and water only sits on ground") {
    // 512 cells is the smallest size verified to hold both ocean and lake
    // basins; below the ~850-cell continent spacing a small map can be all land.
    const ErodedField f = VoxelEngine::bake_eroded_field(7, 512);
    size_t sea = 0, lakes = 0;
    for (size_t i = 0; i < f.height.size(); ++i) {
        CHECK(f.height[i] >= 0.0f);
        CHECK(f.height[i] <= 1.0f);
        // The latitude belt bottoms out near 0 and the altitude/noise terms
        // are unclamped, so cold high ground reads slightly below zero.
        CHECK(f.temperature[i] >= -0.5f);
        CHECK(f.temperature[i] <= 1.5f);  // altitude term can push slightly past 1
        CHECK(f.wetness[i] >= 0.0f);
        CHECK(f.wetness[i] <= 1.0f);
        CHECK(f.water[i] >= 0.0f);
        if (f.height[i] < 0.38f) ++sea;
        if (f.water[i] > 0.0f) {
            ++lakes;
            CHECK(f.water[i] > f.height[i]);
        }
    }
    // The map must hold both ocean and land; it must not be all one.
    CHECK(sea > 0);
    CHECK(sea < f.height.size());
    CHECK(lakes > 0);  // closed basins are common enough at this size
}

TEST_CASE("eroded field: overlapping origins agree on the shared interior") {
    // Two region windows offset by half their size describe the same world:
    // noise, drainage jitter and droplet launches are all world-anchored, so
    // the overlap must match once each grid's unreliable rim is excluded.
    const int32_t n = 320, off = 160, margin = 64;
    const ErodedField a = VoxelEngine::bake_eroded_field(99, n, 0, 0);
    const ErodedField b = VoxelEngine::bake_eroded_field(99, n, off, 0);
    float worst = 0.0f;
    for (int32_t y = margin; y < n - margin; ++y)
        for (int32_t x = off + margin; x < n - margin; ++x) {
            const float ha = a.height[size_t(y) * n + size_t(x)];
            const float hb = b.height[size_t(y) * n + size_t(x - off)];
            worst = std::max(worst, std::fabs(ha - hb));
        }
    CHECK(worst < 0.02f);
}

TEST_CASE("eroded field: bilinear sampling hits the cell values on the grid") {
    const ErodedField f = VoxelEngine::bake_eroded_field(42, 32);
    for (int32_t y = 0; y < 32; y += 7)
        for (int32_t x = 0; x < 32; x += 5) {
            const float s = VoxelEngine::sample_channel(f.height, 32, float(x), float(y));
            CHECK(s == doctest::Approx(f.height[size_t(y) * 32 + size_t(x)]).epsilon(1e-6));
        }
    // Off-grid samples interpolate between neighbours and clamp at the edges.
    CHECK(VoxelEngine::sample_channel(f.height, 32, -50.0f, 3.0f)
          == doctest::Approx(f.height[size_t(3) * 32]).epsilon(1e-6));
    CHECK(VoxelEngine::sample_channel(f.height, 32, 3.5f, 3.0f)
          == doctest::Approx(0.5f * (f.height[size_t(3) * 32 + 3]
                                    + f.height[size_t(3) * 32 + 4])).epsilon(1e-6));
}
