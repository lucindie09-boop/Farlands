// Drainage, rainfall and river carving: the passes that turn the broad base
// shape into branching valley networks.

#include "worldgen/eroded_field_internal.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine::eroded_detail {

// Priority flood from the sea and map edges. Gives every cell a downhill
// neighbour, even out of closed basins, plus a low-to-high processing order.
Drainage drain_field(const ErodedMap& m, uint32_t seed) {
    const int32_t n = m.n, total = n * n;
    Drainage d{m.h, std::vector<int32_t>(total, -1), {}};
    d.order.reserve(total);
    using Item = std::pair<float, int32_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
    std::vector<char> seen(total, 0);
    for (int32_t i = 0; i < total; ++i) {
        int32_t x = i % n, y = i / n;
        if (m.h[i] < kSeaLevel || x == 0 || y == 0 || x == n - 1 || y == n - 1) {
            seen[i] = 1;
            open.push({m.h[i], i});
        }
    }
    while (!open.empty()) {
        int32_t i = open.top().second;
        open.pop();
        d.order.push_back(i);
        int32_t x = i % n, y = i / n;
        for (int32_t dy = -1; dy <= 1; ++dy)
            for (int32_t dx = -1; dx <= 1; ++dx) {
                int32_t a = x + dx, b = y + dy;
                if (a < 0 || b < 0 || a >= n || b >= n) continue;
                int32_t j = b * n + a;
                if (seen[j]) continue;
                seen[j] = 1;
                // Tiny and irregular: large steps add up to fake lakes across wide
                // flats, and equal steps make rivers cross them in straight lines.
                // Jitter is seeded from world coordinates so overlapping regions
                // pick the same receivers along their shared interior.
                float step = 2e-7f + 1.8e-6f * rand01(int32_t(m.wx(a)), int32_t(m.wz(b)), seed + 5);
                d.filled[j] = std::max(m.h[j], d.filled[i] + step);
                open.push({d.filled[j], j});
            }
    }
    // Steepest descent, randomly jittered so rivers don't run in straight lines.
    for (int32_t i : d.order) {
        int32_t x = i % n, y = i / n;
        if (m.h[i] < kSeaLevel || x == 0 || y == 0 || x == n - 1 || y == n - 1) continue;
        float best = 0;
        for (int32_t dy = -1; dy <= 1; ++dy)
            for (int32_t dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                int32_t j = i + dy * n + dx;
                float s = (d.filled[i] - d.filled[j]) / (dx && dy ? 1.41421f : 1.0f);
                s *= 0.4f + 1.2f * rand01(int32_t(m.wx(x)) * 3 + dx,
                                          int32_t(m.wz(y)) * 3 + dy, seed);
                if (s > best) {
                    best = s;
                    d.down[i] = j;
                }
            }
    }
    return d;
}

std::vector<float> accumulate_flow(const Drainage& d, const std::vector<float>& rain) {
    std::vector<float> flow = rain;
    for (auto it = d.order.rbegin(); it != d.order.rend(); ++it)
        if (d.down[*it] >= 0) flow[d.down[*it]] += flow[*it];
    return flow;
}

// Edge cells are drainage outlets and never get eroded, which would leave a
// wall around the map. Give them their inland neighbour's height instead.
void fix_edges(ErodedMap& m) {
    const int32_t n = m.n;
    for (int32_t k = 0; k < n; ++k) {
        int32_t c = std::clamp(k, 1, n - 2);
        m.at(k, 0) = m.at(c, 1);
        m.at(k, n - 1) = m.at(c, n - 2);
        m.at(0, k) = m.at(1, c);
        m.at(n - 1, k) = m.at(n - 2, c);
    }
}

// How much water each cell contributes to erosion, about 1 in temperate
// country. Deserts get a fraction of that, so they are cut far less.
std::vector<float> rainfall(const ErodedMap& m, uint32_t seed) {
    Climate cl = compute_climate(m, seed);
    std::vector<float> rain = cl.wet;
    // High ground catches extra rain and snow, so peaks stay sharp anywhere.
    for (size_t i = 0; i < rain.size(); ++i)
        rain[i] = 0.08f + 2.5f * rain[i] * rain[i] + 0.9f * smooth(0.12f, 0.28f, m.h[i] - kSeaLevel);
    return rain;
}

// Land is repeatedly pushed up and cut down in proportion to the water
// crossing it, which produces branching valley networks and sharp divides.
void carve_rivers(ErodedMap& m, uint32_t seed) {
    const int32_t n = m.n, iterations = 14;
    const std::vector<float> start = m.h;
    std::vector<float> rain;
    for (int32_t it = 0; it < iterations; ++it) {
        // Rain shadows appear as the mountains take shape, so look again.
        if (it % 5 == 0) rain = rainfall(m, seed);
        Drainage d = drain_field(m, seed + it);
        std::vector<float> area = accumulate_flow(d, rain);
        for (int32_t i : d.order) {
            int32_t r = d.down[i];
            if (r < 0 || start[i] < kSeaLevel) continue;
            int32_t dx = i % n - r % n, dy = i / n - r / n;
            float f = 0.09f * std::sqrt(area[i]) / (dx && dy ? 1.41421f : 1.0f);
            float uplift = (start[i] - kSeaLevel) * 0.055f;
            float nh = (m.h[i] + uplift + f * m.h[r]) / (1 + f);
            m.h[i] = std::max(nh, kSeaLevel + 0.001f);
        }
        // Hillslope creep: rounds off one-cell spikes and trenches.
        std::vector<float> old = m.h;
        for (int32_t y = 1; y < n - 1; ++y)
            for (int32_t x = 1; x < n - 1; ++x) {
                int32_t i = y * n + x;
                if (old[i] < kSeaLevel) continue;
                float avg = 0.25f * (old[i - 1] + old[i + 1] + old[i - n] + old[i + n]);
                m.h[i] = std::max(lerpf(old[i], avg, 0.25f), kSeaLevel + 0.001f);
            }
        fix_edges(m);
    }
    // Silt up most closed basins, leaving only the deeper ones as lakes.
    Drainage d = drain_field(m, seed + 50);
    for (size_t i = 0; i < m.h.size(); ++i)
        if (d.filled[i] - m.h[i] < 0.025f) m.h[i] = d.filled[i];
        else m.h[i] = lerpf(m.h[i], d.filled[i], 0.6f);
}

} // namespace VoxelEngine::eroded_detail
