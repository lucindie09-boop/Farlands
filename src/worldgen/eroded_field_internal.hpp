#ifndef FARLANDS_ERODED_FIELD_INTERNAL_HPP
#define FARLANDS_ERODED_FIELD_INTERNAL_HPP

// Shared internals of the eroded-field pipeline: the grid the passes mutate,
// the intermediate results they pass between each other, and the noise helpers
// more than one pass needs. Split across eroded_field_*.cpp along pipeline
// stages; nothing here is part of the public surface.

#include <algorithm>
#include <cstdint>
#include <queue>
#include <utility>
#include <vector>

namespace VoxelEngine::eroded_detail {

inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

inline float smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// ---------- Gradient noise (hash based, no tables) ----------
[[nodiscard]] float grad(int32_t x, int32_t y, uint32_t seed, float dx, float dy);
[[nodiscard]] float noise(float x, float y, uint32_t seed);
[[nodiscard]] float fbm(float x, float y, uint32_t seed, int32_t octaves);
[[nodiscard]] float ridged(float x, float y, uint32_t seed, int32_t octaves);
[[nodiscard]] float rand01(int32_t x, int32_t y, uint32_t seed);

// ---------- Grid the passes work on ----------
// `ox`/`oz` are the world coordinates of cell (0,0). Every noise read and
// every deterministic jitter is seeded from world coordinates, so overlapping
// macro-regions describe the same underlying terrain and can be served from
// disjoint cores (see bake_eroded_field's origin arguments).
struct ErodedMap {
    int32_t n = 0;
    int64_t ox = 0, oz = 0;
    std::vector<float> h;
    [[nodiscard]] float& at(int32_t x, int32_t y) { return h[size_t(y) * n + x]; }
    [[nodiscard]] float get(int32_t x, int32_t y) const {
        return h[size_t(std::clamp(y, 0, n - 1)) * n + std::clamp(x, 0, n - 1)];
    }
    [[nodiscard]] double wx(int32_t x) const { return double(ox) + x; }
    [[nodiscard]] double wz(int32_t y) const { return double(oz) + y; }
};

inline constexpr float kSeaLevel = 0.38f;
inline constexpr float kContinentSpacing = 850.0f;  // cells between continents

// ---------- Base shape ----------
[[nodiscard]] float continent(float x, float y, uint32_t seed);
[[nodiscard]] ErodedMap generate_shape(int32_t n, uint32_t seed, int64_t ox, int64_t oz);

// ---------- Drainage and carving ----------
struct Drainage {
    std::vector<float> filled;  // water surface: above the ground inside lakes
    std::vector<int32_t> down;  // receiving cell, -1 for outlets
    std::vector<int32_t> order; // every cell, after its receiver
};

[[nodiscard]] Drainage drain_field(const ErodedMap& m, uint32_t seed);
[[nodiscard]] std::vector<float> accumulate_flow(const Drainage& d,
                                                 const std::vector<float>& rain);
void fix_edges(ErodedMap& m);
[[nodiscard]] std::vector<float> rainfall(const ErodedMap& m, uint32_t seed);
void carve_rivers(ErodedMap& m, uint32_t seed);

// ---------- Droplet erosion ----------
// Launch points are anchored to a global 8-cell grid in world coordinates, so
// neighboring regions run the same droplets through their shared interior.
void erode_droplets(ErodedMap& m, uint32_t seed);

// ---------- Climate ----------
struct Climate {
    std::vector<float> temp;
    std::vector<float> wet;
};

[[nodiscard]] Climate compute_climate(const ErodedMap& m, uint32_t seed);
void glaciate(ErodedMap& m, const Climate& cl, uint32_t seed);

// ---------- Water balance ----------
struct Water {
    std::vector<float> level;  // lake surface height, 0 where there is no lake
    std::vector<float> flow;   // river discharge
    std::vector<float> area;   // catchment size, whether or not water flows
    std::vector<uint8_t> salt; // 1 = salt lake, 2 = dry salt pan
    std::vector<int32_t> down; // receiving cell after closed basins are rerouted
};

[[nodiscard]] float potential_evaporation(float temp);
[[nodiscard]] Water solve_hydrology(ErodedMap& m, const Climate& cl, uint32_t seed);

} // namespace VoxelEngine::eroded_detail

#endif // FARLANDS_ERODED_FIELD_INTERNAL_HPP
