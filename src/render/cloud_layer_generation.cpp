// The cloud mask, without a node: a periodic lattice sampled three times into a 256x256 tile,
// the tile duplicated to the 512x512 mask, and the threshold picked so an upper layer keeps the
// share of cover it is meant to. This is the file the generation thread runs, and the file V1
// links; it creates no Godot object, calls no engine function and includes no engine header.
//
// Moved here from `src/godot_bindings/` when the extension is retired. The arithmetic is the
// same text it was, byte for byte, because the mask's bytes are a game constant: the one change
// is that `HashMapHasherDefault::hash(Vector3i)` is now below, copied from godot-cpp's
// `templates/hashfuncs.hpp` (MurmurHash3, public domain) instead of included from it.

#include "render/cloud_layer_generation.hpp"

#include <algorithm>
#include <cmath>

using namespace CloudLayerDetail;

namespace {

// --- The engine's hash, copied -------------------------------------------------------------
// `HASH_MURMUR3_SEED`, `hash_murmur3_one_32` and `hash_fmix32` are godot-cpp's own lines, and
// `vector3i_hash` is `HashMapHasherDefault::hash(const Vector3i&)`: three 32-bit rounds and one
// final mix. They stay here so the mask this file makes is the mask the game made, and so the
// file needs no engine header to make it.
constexpr uint32_t kMurmur3Seed = 0x7F07C65;

uint32_t hash_murmur3_one_32(uint32_t in, uint32_t seed = kMurmur3Seed) {
    in *= 0xcc9e2d51;
    in = (in << 15) | (in >> 17);
    in *= 0x1b873593;
    seed ^= in;
    seed = (seed << 13) | (seed >> 19);
    seed = seed * 5 + 0xe6546b64;
    return seed;
}

uint32_t hash_fmix32(uint32_t h) {
    h ^= h >> 16;
    h *= 0x85ebca6b;
    h ^= h >> 13;
    h *= 0xc2b2ae35;
    h ^= h >> 16;
    return h;
}

uint32_t vector3i_hash(int x, int y, int z) {
    uint32_t h = hash_murmur3_one_32(static_cast<uint32_t>(x));
    h = hash_murmur3_one_32(static_cast<uint32_t>(y), h);
    h = hash_murmur3_one_32(static_cast<uint32_t>(z), h);
    return hash_fmix32(h);
}

double cell_value(int x, int y, int period, int64_t seed_value) {
    const int wx = ((x % period) + period) % period;
    const int wy = ((y % period) + period) % period;
    // The script built a Vector3i, whose components are 32-bit: a seed beyond that
    // range truncated there too.
    const uint32_t h = vector3i_hash(wx, wy, static_cast<int>(seed_value));
    return static_cast<double>(h & 0xffff) / 65535.0;
}

double periodic_noise(double x, double y, int period, int64_t seed_value) {
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    double tx = x - static_cast<double>(x0);
    double ty = y - static_cast<double>(y0);
    tx = tx * tx * (3.0 - 2.0 * tx);
    ty = ty * ty * (3.0 - 2.0 * ty);
    const int x1 = x0 + 1;
    const int y1 = y0 + 1;
    const double a = cell_value(x0, y0, period, seed_value);
    const double b = cell_value(x1, y0, period, seed_value);
    const double c = cell_value(x0, y1, period, seed_value);
    const double d = cell_value(x1, y1, period, seed_value);
    const double top = a + (b - a) * tx;
    const double bottom = c + (d - c) * tx;
    return top + (bottom - top) * ty;
}

double cloud_value(int px, int py, int64_t seed_value) {
    // Sample a periodic lattice so the texture tiles without a visible seam.
    const double u = static_cast<double>(px) / static_cast<double>(kTextureSize) *
                     static_cast<double>(kBaseLattice);
    const double v = static_cast<double>(py) / static_cast<double>(kTextureSize) *
                     static_cast<double>(kBaseLattice);
    double total = 0.0;
    double total_weight = 0.0;
    double weight = 0.55;
    int period = kBaseLattice;
    double frequency = 1.0;
    for (int octave = 0; octave < kOctaves; ++octave) {
        total += periodic_noise(u * frequency, v * frequency, period, seed_value) * weight;
        total_weight += weight;
        weight *= 0.5;
        period *= 2;
        frequency *= 2.0;
    }
    return total / total_weight;
}

}  // namespace

std::vector<float> CloudLayerDetail::cloud_values(int64_t seed_value) {
    std::vector<float> tile(static_cast<size_t>(kTextureSize) * kTextureSize);
    for (int y = 0; y < kTextureSize; ++y) {
        for (int x = 0; x < kTextureSize; ++x) {
            tile[static_cast<size_t>(y) * kTextureSize + x] =
                static_cast<float>(cloud_value(x, y, seed_value));
        }
    }
    // The mask tiles 2x2, so only the 256x256 texels are unique; the expanded array is
    // byte-identical to sampling the full area and is what the script returned.
    std::vector<float> values(static_cast<size_t>(kMaskSize) * kMaskSize);
    for (int y = 0; y < kMaskSize; ++y) {
        const size_t src_row = static_cast<size_t>(y % kTextureSize) * kTextureSize;
        const size_t dst_row = static_cast<size_t>(y) * kMaskSize;
        for (int x = 0; x < kMaskSize; ++x) {
            values[dst_row + x] = tile[src_row + (x % kTextureSize)];
        }
    }
    return values;
}

int CloudLayerDetail::count_above(const std::vector<float>& values, double threshold) {
    int count = 0;
    for (const float value : values) {
        if (value > threshold) {
            ++count;
        }
    }
    return count;
}

double CloudLayerDetail::threshold_for_count(const std::vector<float>& values,
                                             int64_t target_count) {
    if (target_count <= 0) {
        return 2.0;
    }
    std::vector<float> sorted = values;
    std::sort(sorted.begin(), sorted.end());
    const int last = static_cast<int>(sorted.size()) - 1;
    const int index = std::clamp(
        static_cast<int>(static_cast<int64_t>(sorted.size()) - target_count), 0, last);
    return static_cast<double>(sorted[static_cast<size_t>(index)]);
}

std::vector<uint8_t> CloudLayerDetail::generate_mask(const std::vector<float>& values,
                                                     double threshold) {
    std::vector<uint8_t> mask(values.size());
    for (size_t i = 0; i < values.size(); ++i) {
        mask[i] = values[i] > threshold ? 1 : 0;
    }
    return mask;
}
