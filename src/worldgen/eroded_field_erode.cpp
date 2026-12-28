// Droplet erosion: water particles pick up sediment on slopes and drop it in
// pits, which cuts channels and smooths the surface at cell resolution.

#include "worldgen/eroded_field_internal.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine::eroded_detail {

void erode_droplets(ErodedMap& m, uint32_t seed) {
    const float inertia = 0.05f, capacityK = 4.0f, minCapacity = 0.01f;
    const float erodeRate = 0.3f, depositRate = 0.3f, evaporate = 0.01f, gravity = 4.0f;
    const int32_t lifetime = 30, radius = 3, n = m.n;

    // Precomputed brush, so erosion doesn't dig one-pixel pits.
    struct Cell {
        int32_t dx, dy;
        float w;
    };
    std::vector<Cell> brush;
    float total = 0;
    for (int32_t dy = -radius; dy <= radius; ++dy)
        for (int32_t dx = -radius; dx <= radius; ++dx) {
            float w = radius - std::sqrt(float(dx * dx + dy * dy));
            if (w > 0) {
                brush.push_back({dx, dy, w});
                total += w;
            }
        }
    for (auto& c : brush) c.w /= total;

    const std::vector<float> rain = rainfall(m, seed);
    // Droplet launch points are anchored to global 8-cell squares. Neighboring
    // overlapping windows therefore run the same droplets through their shared
    // interior instead of restarting the RNG at each region's top-left corner.
    auto floorDiv8 = [](int64_t a) { return a >= 0 ? a / 8 : -((-a + 7) / 8); };
    const int64_t gx0 = floorDiv8(m.ox), gz0 = floorDiv8(m.oz);
    const int64_t gx1 = floorDiv8(m.ox + m.n - 1), gz1 = floorDiv8(m.oz + m.n - 1);

    // Bilinear height and gradient at a fractional position.
    auto sample = [&](float px, float py, float& gx, float& gy) {
        int32_t x = int32_t(px), y = int32_t(py);
        float fx = px - x, fy = py - y;
        float a = m.at(x, y), b = m.at(x + 1, y), c = m.at(x, y + 1), d = m.at(x + 1, y + 1);
        gx = lerpf(b - a, d - c, fy);
        gy = lerpf(c - a, d - b, fx);
        return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy);
    };

    for (int64_t gcz = gz0; gcz <= gz1; ++gcz)
    for (int64_t gcx = gx0; gcx <= gx1; ++gcx)
    for (int32_t k = 0; k < 11; ++k) {
        float px = float(double(gcx * 8) - m.ox + rand01(int32_t(gcx), int32_t(gcz), seed + 101 + k * 17) * 8.0);
        float py = float(double(gcz * 8) - m.oz + rand01(int32_t(gcx), int32_t(gcz), seed + 102 + k * 17) * 8.0);
        if (px < 0 || py < 0 || px >= n - 1 || py >= n - 1) continue;
        float dirX = 0, dirY = 0;
        float speed = 1, sediment = 0;
        float water = std::min(rain[size_t(py) * n + size_t(px)], 2.0f);

        for (int32_t step = 0; step < lifetime; ++step) {
            int32_t x = int32_t(px), y = int32_t(py);
            float fx = px - x, fy = py - y, gx, gy;
            float oldH = sample(px, py, gx, gy);

            dirX = dirX * inertia - gx * (1 - inertia);
            dirY = dirY * inertia - gy * (1 - inertia);
            float len = std::hypot(dirX, dirY);
            if (len < 1e-8f) break;
            dirX /= len;
            dirY /= len;
            px += dirX;
            py += dirY;
            if (px < 0 || py < 0 || px >= n - 1 || py >= n - 1) break;

            float tx, ty;
            float dh = sample(px, py, tx, ty) - oldH;
            float capacity = std::max(-dh * speed * water * capacityK, minCapacity);

            if (sediment > capacity || dh > 0) {
                // Uphill: fill the pit. Otherwise drop part of the excess.
                float amount = dh > 0 ? std::min(dh, sediment)
                                      : (sediment - capacity) * depositRate;
                sediment -= amount;
                m.at(x, y) += amount * (1 - fx) * (1 - fy);
                m.at(x + 1, y) += amount * fx * (1 - fy);
                m.at(x, y + 1) += amount * (1 - fx) * fy;
                m.at(x + 1, y + 1) += amount * fx * fy;
            } else {
                float amount = std::min((capacity - sediment) * erodeRate, -dh);
                for (const auto& c : brush) {
                    int32_t bx = x + c.dx, by = y + c.dy;
                    if (bx < 0 || by < 0 || bx >= n || by >= n) continue;
                    m.at(bx, by) -= amount * c.w;
                    sediment += amount * c.w;
                }
            }
            speed = std::sqrt(std::max(speed * speed - dh * gravity, 0.0f));
            water *= 1 - evaporate;
        }
    }
}

} // namespace VoxelEngine::eroded_detail
