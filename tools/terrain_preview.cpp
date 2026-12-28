// Bake an eroded macro field and write it out for inspection:
//   height.pgm   16-bit ground height, 0..1
//   water.pgm    16-bit lake surface height, 0 = no lake
//   preview.ppm  shaded biome map with rivers, lakes and snow
// Usage: terrain_preview [seed] [size] [outdir]

#include "worldgen/eroded_field.hpp"
#include "worldgen/eroded_field_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

using VoxelEngine::ErodedField;
namespace ed = VoxelEngine::eroded_detail;

struct RGB {
    float r, g, b;
};

RGB mix(RGB a, RGB b, float t) {
    return {ed::lerpf(a.r, b.r, t), ed::lerpf(a.g, b.g, t), ed::lerpf(a.b, b.b, t)};
}

// Ground colour, tree cover and tree colour, blended by temperature and moisture.
struct Biome {
    RGB ground;
    float trees;
    RGB leaf;
};

Biome biome(float t, float w) {
    float cool = ed::smooth(0.34f, 0.44f, t);   // boreal -> temperate
    float hot = ed::smooth(0.64f, 0.76f, t);    // temperate -> tropical
    float steppe = ed::smooth(0.18f, 0.34f, w); // desert -> dry grassland
    float grass = ed::smooth(0.36f, 0.52f, w);  // dry -> green grassland
    // Cold air evaporates little, so forest needs less moisture up north.
    float wood = ed::smooth(0.36f + 0.14f * cool, 0.54f + 0.16f * cool, w);

    // Desert always passes through steppe before it reaches green land.
    RGB mild = mix(mix({196, 176, 128}, {160, 158, 100}, steppe), {108, 146, 70}, grass);
    RGB warm = mix(mix({220, 190, 130}, {186, 162, 96}, steppe), {134, 154, 66}, grass);
    RGB ground = mix(mild, warm, hot);
    RGB north = mix({140, 138, 112}, {112, 128, 90}, grass);  // cold steppe
    ground = mix(north, ground, cool);
    RGB leaf = mix({40, 78, 58}, {48, 100, 46}, cool);        // conifer -> broadleaf
    leaf = mix(leaf, {24, 92, 38}, hot);                      // rainforest
    float trees = wood * (0.75f + 0.2f * hot);
    trees = std::max(trees, 0.12f * hot * grass);             // savanna

    // North of the treeline: tundra, then snow. Forests keep growing in the
    // snow for a while, which gives snowy taiga.
    float tundra = 1 - ed::smooth(0.2f, 0.3f, t);
    ground = mix(ground, {150, 142, 122}, tundra);
    float snowy = 1 - ed::smooth(0.17f, 0.3f, t);
    ground = mix(ground, {232, 237, 241}, snowy);
    leaf = mix(leaf, {104, 134, 126}, snowy);                 // frosted
    trees *= ed::smooth(0.11f, 0.19f, t);
    return {ground, trees, leaf};
}

// Antialiased line with round ends, keeping the strongest value per pixel.
void stroke(std::vector<float>& img, int32_t n, float x0, float y0, float x1, float y1,
            float radius, float strength) {
    float len = std::hypot(x1 - x0, y1 - y0);
    int32_t steps = 1 + int32_t(len * 2), reach = int32_t(radius) + 2;
    for (int32_t s = 0; s <= steps; ++s) {
        float cx = ed::lerpf(x0, x1, float(s) / steps), cy = ed::lerpf(y0, y1, float(s) / steps);
        for (int32_t y = int32_t(cy) - reach; y <= int32_t(cy) + reach; ++y)
            for (int32_t x = int32_t(cx) - reach; x <= int32_t(cx) + reach; ++x) {
                if (x < 0 || y < 0 || x >= n || y >= n) continue;
                float a = std::clamp(radius + 0.5f - std::hypot(x - cx, y - cy), 0.0f, 1.0f);
                img[size_t(y) * n + size_t(x)] = std::max(img[size_t(y) * n + size_t(x)],
                                                         a * strength);
            }
    }
}

bool write16(const std::filesystem::path& path, const std::vector<float>& img, int32_t n,
             int32_t x0, int32_t y0, int32_t core) {
    std::ofstream pgm(path, std::ios::binary);
    if (!pgm) return false;
    pgm << "P5\n" << core << ' ' << core << "\n65535\n";
    for (int32_t y = y0; y < y0 + core; ++y)
        for (int32_t x = x0; x < x0 + core; ++x) {
            float h = img[size_t(y) * n + size_t(x)];
            int32_t v = int32_t(std::clamp(h, 0.0f, 1.0f) * 65535);
            pgm.put(char(v >> 8));
            pgm.put(char(v & 255));
        }
    return bool(pgm);
}

bool write_preview(const std::filesystem::path& path, const ErodedField& f, uint32_t seed,
                   int32_t crop, int32_t core) {
    const int32_t n = f.size;
    const float sea = ed::kSeaLevel;

    // Rivers, dry washes, and the green strip that rivers carry through deserts.
    // Points are displaced by smooth noise so channels wind instead of zigzagging.
    const float START = 90;  // discharge at which a stream becomes visible
    std::vector<float> river(size_t(n) * n, 0), wash(size_t(n) * n, 0),
        green(size_t(n) * n, 0);
    auto warp = [&](int32_t i, float& x, float& y) {
        x = float(i % n);
        y = float(i / n);
        // The warp noise reads world coordinates so channels wind the same
        // way in every overlapping region; x/y stay grid-local for stroke().
        float wx = x + float(f.origin_x), wy = y + float(f.origin_z);
        float dx = ed::noise(wx / 7, wy / 7, seed + 80), dy = ed::noise(wx / 7, wy / 7, seed + 81);
        x += 1.8f * dx;
        y += 1.8f * dy;
    };
    for (int32_t i = 0; i < n * n; ++i) {
        int32_t r = f.down[size_t(i)];
        if (r < 0 || f.height[size_t(i)] < sea || f.water[size_t(i)] > 0) continue;
        float q = f.flow[size_t(i)], x0, y0, x1, y1;
        warp(i, x0, y0);
        warp(r, x1, y1);
        if (q >= START) {
            float radius = std::min(0.3f + 0.24f * std::log2(q / START), 2.6f);
            stroke(river, n, x0, y0, x1, y1, radius, 0.45f + 0.55f * ed::smooth(START, 3 * START, q));
            stroke(green, n, x0, y0, x1, y1, radius + 3, 0.6f);
            stroke(green, n, x0, y0, x1, y1, radius + 1, 1.0f);
        } else if (f.area[size_t(i)] > 250) {
            stroke(wash, n, x0, y0, x1, y1, 0.65f,
                   0.65f + 0.35f * ed::smooth(300, 2000, f.area[size_t(i)]));
        }
    }

    std::ofstream ppm(path, std::ios::binary);
    if (!ppm) return false;
    ppm << "P6\n" << core << ' ' << core << "\n255\n";
    for (int32_t y = crop; y < crop + core; ++y)
        for (int32_t x = crop; x < crop + core; ++x) {
            size_t i = size_t(y) * n + size_t(x);
            float h = f.height[i];
            float sx = (VoxelEngine::sample_channel(f.height, n, float(x + 1), float(y))
                      - VoxelEngine::sample_channel(f.height, n, float(x - 1), float(y))) * 45;
            float sy = (VoxelEngine::sample_channel(f.height, n, float(x), float(y + 1))
                      - VoxelEngine::sample_channel(f.height, n, float(x), float(y - 1))) * 45;
            float len = std::sqrt(1 + sx * sx + sy * sy);
            RGB c;
            if (h < sea) {
                float depth = sea - h;
                c = mix({88, 164, 188}, {38, 100, 154}, ed::smooth(0.0f, 0.05f, depth));
                c = mix(c, {18, 52, 100}, ed::smooth(0.05f, 0.27f, depth));
                float light = 1 + 0.12f * std::clamp((sx + sy) / len, -1.0f, 1.0f);
                c = {c.r * light, c.g * light, c.b * light};
                c = mix(c, {222, 232, 238}, 1 - ed::smooth(0.1f, 0.18f, f.temperature[i]));
            } else {
                float t = f.temperature[i], slope = std::hypot(sx, sy);
                float arid = 1 - ed::smooth(0.25f, 0.45f, f.wetness[i]);
                Biome bio = biome(t, std::max(f.wetness[i], 0.6f * green[i] * arid));
                c = bio.ground;
                // Stipple individual tree clumps, so forests read as forests.
                float r = ed::rand01(x / 2, y / 2, seed + 60);
                if (r < bio.trees)
                    c = mix(c, bio.leaf, 0.7f + 0.3f * ed::rand01(x, y, seed + 61));
                // Bare rock on steep ground, snow where high, cold and not too steep.
                c = mix(c, {122, 112, 102}, ed::smooth(0.45f, 1.0f, slope));
                // Dry stream beds, then salt crust on the floors of closed basins.
                c = mix(c, {138, 108, 76}, wash[i] * arid);
                if (f.salt[i] == 2) c = mix(c, {230, 222, 202}, 0.75f * arid);
                // Snow line: low in the cold, very high where it is hot, and higher
                // still where there is too little moisture to build snow up.
                float seaT = t + 0.6f * (h - sea);  // temperature without altitude
                float line = 0.46f + 0.22f * ed::smooth(0.3f, 0.75f, seaT)
                           + 0.05f * (1 - ed::smooth(0.2f, 0.55f, f.wetness[i]));
                float snow = ed::smooth(line, line + 0.1f, h)
                           * (1 - 0.7f * ed::smooth(0.9f, 1.8f, slope));
                c = mix(c, {242, 245, 248}, snow);
                // Narrow beaches, only on gentle shores.
                c = mix(c, {204, 190, 144}, (1 - ed::smooth(0.003f, 0.007f, h - sea))
                                            * (1 - ed::smooth(0.1f, 0.4f, slope))
                                            * ed::smooth(0.3f, 0.45f, t));
                RGB water = mix({62, 122, 168}, {205, 222, 232},
                                1 - ed::smooth(0.14f, 0.24f, t));
                c = mix(c, water, river[i]);
                float lake = f.water[i] > 0 ? 1.0f : 0.0f;
                if (lake > 0) {
                    float deep = ed::smooth(0.0f, 0.03f, f.water[i] - h);
                    c = mix({82, 146, 184}, {46, 98, 148}, deep);
                    if (f.salt[i] == 1) c = mix({128, 184, 178}, {70, 138, 150}, deep);
                    c = mix(c, {205, 222, 232}, 1 - ed::smooth(0.14f, 0.24f, t));
                }
                // Light from the north-west.
                float light = std::clamp(0.42f + 0.95f * std::max(0.0f, (sx + sy + 1.2f)
                                             / (len * 1.855f)), 0.45f, 1.3f);
                light = ed::lerpf(light, 1.0f, lake);
                c = {c.r * light, c.g * light, c.b * light};
            }
            for (float v : {c.r, c.g, c.b}) ppm.put(char(int(std::clamp(v, 0.0f, 255.0f))));
        }
    return bool(ppm);
}

} // namespace

int main(int argc, char** argv) {
    uint32_t seed = argc > 1 ? uint32_t(std::strtoul(argv[1], nullptr, 10)) : 1337u;
    int32_t size = argc > 2 ? std::atoi(argv[2]) : 2048;
    std::filesystem::path outdir = argc > 3 ? argv[3] : ".";
    // `size` is the written core; the bake adds a 768-cell halo on each side,
    // so the grid in memory is (size + 1536)^2 cells — keep the core modest.
    if (size < 16 || size > 2048) {
        std::cerr << "size must be 16..2048 (the bake adds a 768-cell halo)\n";
        return 1;
    }
    std::error_code ec;
    std::filesystem::create_directories(outdir, ec);

    // Bake a core+halo window and write only the core: the climate lookback
    // (512 cells upwind) and the drainage edges make the rim unreliable, so
    // it is computed but never shown — the same contract the reference's
    // region driver documents.
    constexpr int32_t MARGIN = 768;
    const int32_t total = size + 2 * MARGIN;
    ErodedField field = VoxelEngine::bake_eroded_field(seed, total, -MARGIN, -MARGIN);

    bool ok = write16(outdir / "height.pgm", field.height, total, MARGIN, MARGIN, size)
           && write16(outdir / "water.pgm", field.water, total, MARGIN, MARGIN, size)
           && write_preview(outdir / "preview.ppm", field, seed, MARGIN, size);
    if (!ok) {
        std::cerr << "failed to write output files\n";
        return 1;
    }
    std::cout << "Wrote " << (outdir / "height.pgm").string() << ", "
              << (outdir / "water.pgm").string() << " and "
              << (outdir / "preview.ppm").string() << " (seed " << seed << ", " << size
              << " cells, halo " << MARGIN << ")\n";
    return 0;
}
