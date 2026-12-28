// Climate and glacial scouring: a westerly wind picks up moisture over the
// sea and drops it inland, leaving rain shadows; cold, gentle ground is then
// hollowed out the way ice sheets leave it.

#include "worldgen/eroded_field_internal.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine::eroded_detail {

Climate compute_climate(const ErodedMap& m, uint32_t seed) {
    const int32_t n = m.n;
    Climate c{std::vector<float>(n * n), std::vector<float>(n * n)};
    constexpr int32_t WIND_LOOKBACK = 512, WIND_STEP = 16;
    const float seaRecharge = 1.0f - std::pow(0.98f, float(WIND_STEP));
    const float landRecovery = 1.0f - std::pow(0.998f, float(WIND_STEP));
    for (int32_t y = 0; y < n; ++y)
        for (int32_t x = 0; x < n; ++x) {
            int32_t i = y * n + x;
            float gx = float(m.wx(x)), gz = float(m.wz(y));
            float u = gx / 128.0f, v = gz / 128.0f;
            float alt = std::max(m.h[i] - kSeaLevel, 0.0f);
            // Repeat a smooth cold-to-hot-to-cold climate belt every 4096 world
            // cells. This preserves the source map's latitude-driven biomes,
            // while keeping climate continuous across region boundaries.
            float phase = float(std::fmod(gz, 4096.0));
            if (phase < 0) phase += 4096.0f;
            float lat = phase <= 2048.0f ? phase / 2048.0f : (4096.0f - phase) / 2048.0f;
            lat = std::clamp(lat + 0.08f * fbm(gx / 1800.0f, gz / 1800.0f, seed + 44, 3), 0.0f, 1.0f);
            c.temp[i] = 0.17f + 0.77f * lat
                      + 0.2f * fbm(u * 0.15f, v * 0.15f, seed + 40, 4)
                      + 0.03f * fbm(u * 3, v * 3, seed + 41, 4) - 0.6f * alt;
            // Deserts belong to the subtropics; the far south turns wet again.
            float dryBelt = std::max(0.0f, 1 - std::fabs(lat - 0.7f) / 0.26f);
            float tropics = smooth(0.8f, 1.0f, lat);
            // Westerly wind starts from a fixed world-space lookback rather
            // than the region's west edge. Since lookback is less than halo,
            // neighboring regions read the same upwind terrain for their core.
            float air = 0.8f, prev = kSeaLevel;
            auto pass = [&](float h, int32_t distance) {
                h = std::max(h, kSeaLevel);
                if (h <= kSeaLevel) {
                    float recharge = distance == WIND_STEP ? seaRecharge : 0.02f;
                    air += (1.0f - air) * recharge;
                } else {
                    float loss = std::min(0.0008f * distance + 2.0f * std::max(h - prev, 0.0f), 0.5f);
                    air *= 1.0f - loss;
                    float recovery = distance == WIND_STEP ? landRecovery : 0.002f;
                    air += (0.55f - air) * recovery;
                }
                prev = h;
            };
            for (int32_t up = x - WIND_LOOKBACK; up < x; up += WIND_STEP)
                pass(m.get(up, y), WIND_STEP);
            pass(m.h[i], 1);
            float airWet = air + 0.10f * fbm(u * 0.16f, v * 0.16f, seed + 45, 4);
            c.wet[i] = std::clamp(airWet * 0.85f + 0.08f - 0.30f * dryBelt + 0.2f * tropics
                      + 0.3f * fbm(u * 0.16f, v * 0.16f, seed + 42, 4)
                      + 0.04f * fbm(u * 5, v * 5, seed + 43, 4), 0.0f, 1.0f);
            // Slow evaporation keeps the boreal belt damp far inland.
            float boreal = std::max(0.0f, 1 - std::fabs(c.temp[i] - 0.33f) / 0.18f);
            c.wet[i] = std::min(c.wet[i] + 0.2f * boreal, 1.0f);
        }
    return c;
}

// Ice sheets leave cold, gentle country pocked with small hollows. That is
// why most of Earth's lakes are at high latitudes.
void glaciate(ErodedMap& m, const Climate& cl, uint32_t seed) {
    const int32_t n = m.n;
    const std::vector<float> old = m.h;
    for (int32_t y = 1; y < n - 1; ++y)
        for (int32_t x = 1; x < n - 1; ++x) {
            int32_t i = y * n + x;
            if (old[i] < kSeaLevel + 0.004f) continue;
            float cold = 1 - smooth(0.28f, 0.40f, cl.temp[i]);
            if (cold <= 0) continue;
            float slope = std::hypot(old[i + 1] - old[i - 1], old[i + n] - old[i - n]);
            float gentle = 1 - smooth(0.004f, 0.012f, slope);
            float hollow = smooth(0.12f, 0.45f,
                fbm(float(m.wx(x)) / 17.0f, float(m.wz(y)) / 17.0f, seed + 70, 4));
            m.h[i] = std::max(old[i] - 0.022f * hollow * cold * gentle, kSeaLevel + 0.001f);
        }
}

} // namespace VoxelEngine::eroded_detail
