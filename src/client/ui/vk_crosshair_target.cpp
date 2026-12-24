// The aimed block's average colour, for the reticle's contrast rule.
// See vk_crosshair_target.hpp.

#include "src/client/ui/vk_crosshair_target.hpp"

#include "core/block_types.hpp"
#include "src/client/ui/vk_overlay_marks.hpp"
#include "src/client/render/vk_texture_sources.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {

namespace {

// The array `vk_texture.cpp` builds: 16 px a layer, 256 layers. The numbers are the
// texture code's own constants; a second load is cheap enough for a colour that is
// worked out only when the aim moves to another block.
constexpr uint32_t kLayerSize = 16;
constexpr uint32_t kLayerCount = 256;

// The layers are loaded the first time a colour is asked for, and kept: the aim
// change is rare and the array is 256 KB.
struct Sampled {
    bool tried = false;
    bool ok = false;
    BlockTextures textures;
};

Sampled& sampled() {
    static Sampled sample;
    if (!sample.tried) {
        sample.tried = true;
        sample.ok = load_block_textures(kLayerSize, kLayerCount, sample.textures) &&
                    sample.textures.layers.size() == kLayerCount;
    }
    return sample;
}

// One layer's mean, opaque pixels only: a face with a transparent pixel should not
// darken the colour the reticle is measured against.
bool layer_mean(const BlockTextures& textures, int layer, float rgb[3]) {
    if (layer < 0 || static_cast<uint32_t>(layer) >= textures.layers.size()) return false;
    const std::vector<uint8_t>& pixels = textures.layers[static_cast<size_t>(layer)];
    const size_t count = static_cast<size_t>(textures.layer_size) * textures.layer_size;
    if (pixels.size() < count * 4) return false;
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    size_t used = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t alpha = pixels[i * 4 + 3];
        if (alpha == 0) continue;
        r += pixels[i * 4 + 0];
        g += pixels[i * 4 + 1];
        b += pixels[i * 4 + 2];
        ++used;
    }
    if (used == 0) return false;
    rgb[0] = static_cast<float>(r / used / 255.0);
    rgb[1] = static_cast<float>(g / used / 255.0);
    rgb[2] = static_cast<float>(b / used / 255.0);
    return true;
}

// No texture array, no pixels: a stable colour from the block's name, so the reticle
// still moves with the block. Said here rather than passed off as the block's look.
void name_colour(const char* name, float rgb[3]) {
    uint32_t hash = 2166136261u;  // FNV-1a, the one the mesher's hashes use
    for (const char* c = name; c != nullptr && *c != '\0'; ++c) {
        hash ^= static_cast<uint8_t>(*c);
        hash *= 16777619u;
    }
    rgb[0] = static_cast<float>((hash >> 0u) & 0xFFu) / 255.0f;
    rgb[1] = static_cast<float>((hash >> 8u) & 0xFFu) / 255.0f;
    rgb[2] = static_cast<float>((hash >> 16u) & 0xFFu) / 255.0f;
}

} // namespace

bool aim_colour(int32_t block_id, float rgb[3]) {
    if (block_id <= 0 ||
        static_cast<size_t>(block_id) >= VoxelEngine::BlockRegistry::MAX_BLOCK_TYPES) {
        return false;
    }
    const auto id = static_cast<VoxelEngine::BlockID>(block_id);
    const VoxelEngine::BlockType& type =
        VoxelEngine::BlockRegistry::get_instance().get_block(id);
    Sampled& sample = sampled();
    if (sample.ok) {
        // The faces of one block normally share a layer (the top differs on grass), so
        // the colour is the mean of each distinct layer the block's six faces name.
        double r = 0.0;
        double g = 0.0;
        double b = 0.0;
        int faces = 0;
        // One flag a layer, not a face: the index written below is a layer number, and a
        // six-entry array is a stack write past its end for any block whose face is layer 6
        // or above (it was, and it crashed the aim the first time a grassy block was hit).
        bool seen[kLayerCount] = {};
        for (int face = 0; face < 6; ++face) {
            const int layer = type.texture_indices[static_cast<size_t>(face)];
            if (layer < 0 || layer >= static_cast<int>(kLayerCount)) continue;
            if (seen[layer]) continue;
            seen[layer] = true;
            float one[3] = {0.0f, 0.0f, 0.0f};
            if (!layer_mean(sample.textures, layer, one)) continue;
            r += one[0];
            g += one[1];
            b += one[2];
            ++faces;
        }
        if (faces > 0) {
            rgb[0] = static_cast<float>(r / faces);
            rgb[1] = static_cast<float>(g / faces);
            rgb[2] = static_cast<float>(b / faces);
            return true;
        }
    }
    if (type.name == nullptr || type.name[0] == '\0') return false;
    name_colour(type.name, rgb);
    return true;
}

void update_crosshair_target(int32_t block_id) {
    static int32_t last_id = -1;
    if (block_id == last_id) return;
    last_id = block_id;
    float rgb[3] = {1.0f, 1.0f, 1.0f};
    if (!aim_colour(block_id, rgb)) {
        return;
    }
    set_crosshair_background(rgb[0], rgb[1], rgb[2]);
    const VoxelEngine::BlockType& type =
        VoxelEngine::BlockRegistry::get_instance().get_block(
            static_cast<VoxelEngine::BlockID>(block_id));
    std::printf("[v1] crosshair: %s rgb %.2f %.2f %.2f, %.2f luminance\n",
                type.name != nullptr ? type.name : "?", static_cast<double>(rgb[0]),
                static_cast<double>(rgb[1]), static_cast<double>(rgb[2]),
                static_cast<double>(crosshair_background_luminance()));
    std::fflush(stdout);
}

} // namespace vk1
