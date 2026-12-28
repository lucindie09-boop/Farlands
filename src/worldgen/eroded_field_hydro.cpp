// Water balance: every basin fills only as far as its inflow can keep up with
// evaporation. Wet basins overflow and drain onward; dry ones end in a
// smaller salt lake or an empty salt pan, and no river leaves them.

#include "worldgen/eroded_field_internal.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine::eroded_detail {

float potential_evaporation(float temp) { return 0.12f + 0.9f * temp * temp; }

Water solve_hydrology(ErodedMap& m, const Climate& cl, uint32_t seed) {
    const int32_t n = m.n, total = n * n;
    Drainage d = drain_field(m, seed + 99);
    Water w{std::vector<float>(total, 0), {}, std::vector<float>(total, 1),
            std::vector<uint8_t>(total, 0), d.down};

    // Runoff is what rain leaves behind after evaporation: nearly nothing in a
    // hot desert. 'seep' is what a river loses per cell crossing dry ground.
    std::vector<float> runoff(total), seep(total);
    for (int32_t i = 0; i < total; ++i) {
        float p = cl.wet[i], e = potential_evaporation(cl.temp[i]);
        runoff[i] = m.h[i] < kSeaLevel ? 0 : p * p * p / (p * p + e * e + 1e-6f);
        // Mountains hold snow and feed streams even where the lowlands are dry.
        if (m.h[i] >= kSeaLevel) runoff[i] += 0.7f * smooth(0.17f, 0.30f, m.h[i] - kSeaLevel);
        seep[i] = 0.35f * std::clamp(1 - p / e, 0.0f, 1.0f);
    }

    // Group the cells below their spill level into basins.
    std::vector<int32_t> id(total, -1);
    std::vector<std::vector<int32_t>> basins;
    auto sunk = [&](int32_t i) {
        return m.h[i] >= kSeaLevel && d.filled[i] - m.h[i] > 0.0025f;
    };
    for (int32_t s = 0; s < total; ++s) {
        if (id[s] >= 0 || !sunk(s)) continue;
        int32_t b = int32_t(basins.size());
        basins.push_back({s});
        id[s] = b;
        for (size_t k = 0; k < basins[b].size(); ++k) {
            int32_t i = basins[b][k], x = i % n, y = i / n;
            for (int32_t dy = -1; dy <= 1; ++dy)
                for (int32_t dx = -1; dx <= 1; ++dx) {
                    int32_t u = x + dx, v = y + dy;
                    if (u < 0 || v < 0 || u >= n || v >= n) continue;
                    int32_t j = v * n + u;
                    if (id[j] < 0 && sunk(j)) {
                        id[j] = b;
                        basins[b].push_back(j);
                    }
                }
        }
    }

    // Walk upstream to downstream. Once a basin has received all its water,
    // decide how full it gets and pass on only what is left over.
    std::vector<float> in = runoff;
    std::vector<size_t> pending(basins.size());
    std::vector<float> inflow(basins.size(), 0);
    std::vector<int32_t> exitCell(basins.size(), -1);
    std::vector<char> closed(basins.size(), 0);
    for (size_t b = 0; b < basins.size(); ++b) pending[b] = basins[b].size();
    for (int32_t i : d.order)  // first cell of a basin in flood order is its outlet
        if (id[i] >= 0 && exitCell[id[i]] < 0) exitCell[id[i]] = i;

    for (auto it = d.order.rbegin(); it != d.order.rend(); ++it) {
        int32_t i = *it, r = d.down[i], b = id[i];
        if (b < 0) {
            if (r >= 0) in[r] += std::max(in[i] - seep[i], 0.0f);
            continue;
        }
        // Water entering from outside, plus this cell's own runoff.
        inflow[b] += in[i];
        if (r >= 0 && id[r] != b) in[i] = 0;
        if (--pending[b]) continue;

        std::vector<int32_t>& cells = basins[b];
        std::sort(cells.begin(), cells.end(), [&](int32_t p, int32_t q) {
            return m.h[p] < m.h[q];
        });
        float used = 0, level = 0, cold = 0, depth = 0;
        size_t wetCells = 0;
        for (int32_t c : cells) {
            float loss = std::max(5 * potential_evaporation(cl.temp[c]) - 4 * cl.wet[c], 0.0f);
            if (used + loss > inflow[b]) break;
            used += loss;
            level = m.h[c];
            ++wetCells;
        }
        for (int32_t c : cells) {
            cold += 1 - smooth(0.28f, 0.40f, cl.temp[c]);
            depth = std::max(depth, d.filled[c] - m.h[c]);
        }
        cold /= cells.size();
        const bool full = wetCells == cells.size();
        // Small ponds survive only in glaciated country.
        const size_t minSize = size_t(lerpf(70, 12, cold));

        if (full) {
            if (cells.size() < minSize || depth < lerpf(0.006f, 0.003f, cold)) {
                for (int32_t c : cells) m.h[c] = d.filled[c];  // silted up long ago
            } else {
                for (int32_t c : cells) w.level[c] = d.filled[c];
            }
            int32_t e = exitCell[b];
            if (d.down[e] >= 0) in[d.down[e]] += std::max(inflow[b] - used, 0.0f);
        } else {
            closed[b] = 1;
            const bool lake = wetCells >= minSize;
            const float bed = m.h[cells.front()];
            const float shore = lake ? level : bed;
            for (int32_t c : cells) {
                if (lake && m.h[c] <= level) {
                    w.level[c] = level + 1e-6f;
                    w.salt[c] = cl.wet[c] < 0.8f * potential_evaporation(cl.temp[c]) ? 1 : 0;
                } else if (m.h[c] < shore + 0.006f) {
                    w.salt[c] = 2;
                }
            }
        }
    }

    // Rivers inside a closed basin run down to its floor, not to the old outlet.
    using Item = std::pair<float, int32_t>;
    std::vector<char> seen(total, 0);
    for (size_t b = 0; b < basins.size(); ++b) {
        if (!closed[b]) continue;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
        auto seedCell = [&](int32_t c) {
            seen[c] = 1;
            w.down[c] = -1;
            open.push({m.h[c], c});
        };
        for (int32_t c : basins[b])
            if (w.level[c] > 0) seedCell(c);
        if (open.empty()) seedCell(basins[b].front());
        while (!open.empty()) {
            auto [h, i] = open.top();
            open.pop();
            for (int32_t dy = -1; dy <= 1; ++dy)
                for (int32_t dx = -1; dx <= 1; ++dx) {
                    int32_t u = i % n + dx, v = i / n + dy;
                    if (u < 0 || v < 0 || u >= n || v >= n) continue;
                    int32_t j = v * n + u;
                    if (seen[j] || id[j] != int32_t(b)) continue;
                    seen[j] = 1;
                    w.down[j] = i;
                    open.push({std::max(h, m.h[j]), j});
                }
        }
    }

    // Final discharge, in an order that respects the rerouted basins.
    std::vector<int32_t> donors(total, 0), ready;
    for (int32_t i = 0; i < total; ++i)
        if (w.down[i] >= 0) ++donors[w.down[i]];
    for (int32_t i = 0; i < total; ++i)
        if (!donors[i]) ready.push_back(i);
    std::vector<float> extra(total, 0);  // evaporation taken at lake outlets
    for (size_t b = 0; b < basins.size(); ++b)
        if (!closed[b])
            for (int32_t c : basins[b])
                if (w.level[c] > 0)
                    extra[exitCell[b]] +=
                        std::max(5 * potential_evaporation(cl.temp[c]) - 4 * cl.wet[c], 0.0f);
    w.flow = runoff;
    for (size_t k = 0; k < ready.size(); ++k) {
        int32_t i = ready[k], r = w.down[i];
        if (r < 0) continue;
        w.flow[r] += std::max(w.flow[i] - extra[i] - (w.level[i] > 0 ? 0 : seep[i]), 0.0f);
        w.area[r] += w.area[i];
        if (!--donors[r]) ready.push_back(r);
    }
    return w;
}

} // namespace VoxelEngine::eroded_detail
