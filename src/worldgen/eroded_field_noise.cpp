// Gradient noise and the base shape: continents, archipelagos, mountain belts
// and the broad land/ocean template every later pass reshapes.

#include "worldgen/eroded_field_internal.hpp"

#include <cmath>

namespace VoxelEngine::eroded_detail {

float grad(int32_t x, int32_t y, uint32_t seed, float dx, float dy) {
    uint32_t hsh = seed;
    hsh ^= uint32_t(x) * 0x27d4eb2dU;
    hsh ^= uint32_t(y) * 0x165667b1U;
    hsh = (hsh ^ (hsh >> 15)) * 0x85ebca6bU;
    hsh = (hsh ^ (hsh >> 13)) * 0xc2b2ae35U;
    hsh ^= hsh >> 16;
    float a = (hsh & 0xFFFF) * (6.2831853f / 65536.0f);
    return std::cos(a) * dx + std::sin(a) * dy;
}

float noise(float x, float y, uint32_t seed) {
    int32_t ix = int32_t(std::floor(x)), iy = int32_t(std::floor(y));
    float fx = x - ix, fy = y - iy;
    auto fade = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    float u = fade(fx), v = fade(fy);
    float a = lerpf(grad(ix, iy, seed, fx, fy), grad(ix + 1, iy, seed, fx - 1, fy), u);
    float b = lerpf(grad(ix, iy + 1, seed, fx, fy - 1),
                    grad(ix + 1, iy + 1, seed, fx - 1, fy - 1), u);
    return lerpf(a, b, v) * 1.41421f;  // roughly [-1, 1]
}

float fbm(float x, float y, uint32_t seed, int32_t octaves) {
    float sum = 0, amp = 0.5f;
    for (int32_t i = 0; i < octaves; ++i) {
        sum += amp * noise(x, y, seed + i * 1013);
        x *= 2.03f;
        y *= 2.03f;
        amp *= 0.5f;
    }
    return sum;
}

// Sharp crests; each octave is weighted by the previous so valleys stay smooth.
float ridged(float x, float y, uint32_t seed, int32_t octaves) {
    float sum = 0, amp = 0.5f, weight = 1;
    for (int32_t i = 0; i < octaves; ++i) {
        float n = 1.0f - std::fabs(noise(x, y, seed + i * 7919));
        n *= n * weight;
        weight = std::clamp(n * 2.0f, 0.0f, 1.0f);
        sum += n * amp;
        x *= 2.03f;
        y *= 2.03f;
        amp *= 0.5f;
    }
    return sum;
}

float rand01(int32_t x, int32_t y, uint32_t seed) {
    uint32_t hsh = seed ^ (uint32_t(x) * 0x8da6b343U) ^ (uint32_t(y) * 0xd8163841U);
    hsh = (hsh ^ (hsh >> 16)) * 0x7feb352dU;
    hsh = (hsh ^ (hsh >> 15)) * 0x846ca68bU;
    return ((hsh ^ (hsh >> 16)) & 0xFFFFFF) / 16777216.0f;
}

// > 0 inside a continent, < 0 at sea. One randomly placed and sized
// continent per grid square, so there is real ocean between them.
float continent(float x, float y, uint32_t seed) {
    float u = x / kContinentSpacing, v = y / kContinentSpacing;
    int32_t cu = int32_t(std::floor(u)), cv = int32_t(std::floor(v));
    // Big warp gives irregular outlines, small warp gives bays and headlands.
    float wu = u + 0.55f * fbm(u * 1.7f, v * 1.7f, seed + 11, 6)
                 + 0.08f * fbm(u * 9, v * 9, seed + 13, 5);
    float wv = v + 0.55f * fbm(u * 1.7f, v * 1.7f, seed + 12, 6)
                 + 0.08f * fbm(u * 9, v * 9, seed + 14, 5);
    float best = -1;
    for (int32_t j = cv - 2; j <= cv + 2; ++j)
        for (int32_t i = cu - 2; i <= cu + 2; ++i) {
            // 0 to 3 landmasses per square: some regions are empty ocean,
            // others crowd together and merge into supercontinents.
            int32_t count = int32_t(rand01(i, j, seed + 1) * 3.6f);
            for (int32_t k = 0; k < count; ++k) {
                uint32_t s = seed + 100 + k * 17;
                float px = i + rand01(i, j, s), py = j + rand01(i, j, s + 1);
                float r = rand01(i, j, s + 2);
                float radius = 0.08f + 0.55f * r * r * r;   // mostly small, few huge
                float angle = 3.14159f * rand01(i, j, s + 3);
                float stretch = 1.0f + 1.2f * rand01(i, j, s + 4);
                float dx = wu - px, dy = wv - py;
                float along = dx * std::cos(angle) + dy * std::sin(angle);
                float across = dy * std::cos(angle) - dx * std::sin(angle);
                float d = std::hypot(along / std::sqrt(stretch), across * std::sqrt(stretch));
                best = std::max(best, 1 - d / radius);
            }
        }
    return best;
}

// The shape before rivers cut into it. Mountains are deliberately broad and
// solid here: the erosion pass is what turns them into ridges and valleys.
ErodedMap generate_shape(int32_t n, uint32_t seed, int64_t ox, int64_t oz) {
    ErodedMap m{n, ox, oz, std::vector<float>(size_t(n) * n)};
    for (int32_t y = 0; y < n; ++y)
        for (int32_t x = 0; x < n; ++x) {
            // Noise reads world coordinates so overlapping regions agree.
            float gx = float(m.wx(x)), gz = float(m.wz(y));
            float u = gx / 128.0f, v = gz / 128.0f;
            float c = continent(gx, gz, seed);
            c += 0.25f * fbm(u * 0.9f, v * 0.9f, seed + 20, 6);  // ragged coasts

            // Scattered archipelagos out at sea.
            float isle = fbm(u * 1.8f, v * 1.8f, seed + 21, 5) - 0.36f;
            isle -= 0.25f * (1 - smooth(0.0f, 0.25f, fbm(u * 0.3f, v * 0.3f, seed + 24, 4)));
            if (c < 0 && isle > 0) c = isle;

            float wx = u + 0.6f * fbm(u, v, seed + 22, 4);
            float wy = v + 0.6f * fbm(u, v, seed + 23, 4);
            float hills = fbm(wx * 2, wy * 2, seed + 4, 6);

            float h;
            if (c < 0) {
                // Shelf, then a drop to the deep floor with submarine ridges.
                float shelf = smooth(0.0f, 0.12f, -c), deep = smooth(0.1f, 0.6f, -c);
                h = kSeaLevel - 0.006f - 0.07f * shelf - 0.22f * deep
                  + 0.05f * ridged(wx * 0.6f, wy * 0.6f, seed + 25, 5) * deep
                  + 0.015f * hills;
            } else {
                // Mountain belts follow the zero line of a large warped noise,
                // giving long connected chains instead of isolated lumps.
                float bx = u * 0.22f + 0.25f * fbm(u * 0.5f, v * 0.5f, seed + 30, 5);
                float by = v * 0.22f + 0.25f * fbm(u * 0.5f, v * 0.5f, seed + 31, 5);
                float belt = 1 - smooth(0.0f, 0.17f, std::fabs(noise(bx, by, seed + 32)));
                belt *= smooth(-0.1f, 0.25f, fbm(u * 0.3f, v * 0.3f, seed + 6, 3));
                float peaks = ridged(wx * 0.9f, wy * 0.9f, seed + 5, 7);
                float inland = smooth(0.0f, 0.3f, c);
                // Broad uplands, so the interiors are not one flat plain.
                float upland = smooth(-0.15f, 0.35f, fbm(wx * 0.6f, wy * 0.6f, seed + 7, 5));
                h = kSeaLevel + 0.003f + 0.04f * inland + 0.07f * upland * inland
                  + 0.06f * hills * smooth(0.0f, 0.15f, c)
                  + belt * inland * (0.04f + 0.42f * peaks * peaks);
                h = std::max(h, kSeaLevel + 0.002f);
            }
            m.at(x, y) = std::clamp(h, 0.0f, 1.0f);
        }
    return m;
}

} // namespace VoxelEngine::eroded_detail
