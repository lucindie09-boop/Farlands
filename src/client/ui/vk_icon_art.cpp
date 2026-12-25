// A slot icon's pixels, rebuilt on the CPU for the spent-stack shatter. See vk_icon_art.hpp.

#include "src/client/ui/vk_icon_art.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "src/client/makers/vk_block_icon.hpp"
#include "src/client/ui/vk_item_art.hpp"
#include "src/client/render/vk_texture_sources.hpp"
#include "ui/block_icon_art.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <unordered_map>
#include <vector>

namespace vk1 {
namespace detail {
namespace icon_art {

namespace {

// The array's shape, the same numbers vk_texture.cpp uploads: 16 px layers, 256 of them,
// the block art first and the item sprites appended at the end by `load_block_textures`.
constexpr uint32_t kLayerSize = 16;
constexpr uint32_t kLayerCount = 256;

BlockTextures& textures() {
    static BlockTextures copy;
    return copy;
}

bool& loaded() {
    static bool done = false;
    return done;
}

// sRGB <-> linear, the pair `ui.frag`'s to_srgb and the sampler's decode run.
float srgb_decode(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float srgb_encode(float c) {
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

uint8_t channel_byte(float linear) {
    const float v = srgb_encode(std::clamp(linear, 0.0f, 1.0f));
    return static_cast<uint8_t>(v <= 0.0f ? 0.0f : (v >= 1.0f ? 255.0f : v * 255.0f + 0.5f));
}

const uint8_t* layer_texel(int32_t layer, int32_t x, int32_t y) {
    if (layer < 0 || static_cast<uint32_t>(layer) >= textures().layers.size()) {
        return nullptr;
    }
    const std::vector<uint8_t>& image = textures().layers[static_cast<std::size_t>(layer)];
    if (image.size() < static_cast<std::size_t>(kLayerSize) * kLayerSize * 4u) return nullptr;
    const int32_t tx = x < 0 ? 0 : (x >= static_cast<int32_t>(kLayerSize)
                                        ? static_cast<int32_t>(kLayerSize) - 1
                                        : x);
    const int32_t ty = y < 0 ? 0 : (y >= static_cast<int32_t>(kLayerSize)
                                        ? static_cast<int32_t>(kLayerSize) - 1
                                        : y);
    return image.data() + (static_cast<std::size_t>(ty) * kLayerSize +
                           static_cast<std::size_t>(tx)) * 4u;
}

// An item's sprite is the whole layer, drawn raw (`UiMode::kBlock` re-encodes the
// sampler's decode, which lands back on the stored bytes).
void item_pixels(int32_t id, IconArt& out) {
    const int32_t layer = item_art::layer_for_item_id(id);
    if (layer < 0) return;
    for (int32_t i = 0; i < IconArt::kTexels; ++i) {
        const int32_t x = i % IconArt::kSide;
        const int32_t y = i / IconArt::kSide;
        const uint8_t* texel = layer_texel(layer, x, y);
        if (texel == nullptr) return;
        out.colours[i * 4 + 0] = texel[0];
        out.colours[i * 4 + 1] = texel[1];
        out.colours[i * 4 + 2] = texel[2];
        out.colours[i * 4 + 3] = texel[3];
        out.mask[i] = texel[3] > 127 ? 1 : 0;
    }
    out.ok = true;
}

// A block's icon is the three-face rig rasterized: each art texel centre is solved
// against every face's quad, far boxes first so the near face's texel wins, exactly the
// order the batch draws them. `ui.frag`'s kLit mode is the colour: the stored byte decoded
// to linear, times the face's gain plus its sheen, clamped and re-encoded. The game's icon
// material is opaque, so a texel's own alpha does not thin the mask the way an item
// sprite's does -- a cell inside a quad is a cell of the icon.
void block_pixels(int32_t id, IconArt& out) {
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    if (id <= 0 || id >= static_cast<int32_t>(registry.get_count())) return;
    const VoxelEngine::BlockType& type = registry.get_block(static_cast<VoxelEngine::BlockID>(id));
    const std::vector<block_icon::IconFace> faces =
        block_icon::icon_faces(type, static_cast<float>(IconArt::kSide));
    if (faces.empty()) return;
    for (int32_t ty = 0; ty < IconArt::kSide; ++ty) {
        for (int32_t tx = 0; tx < IconArt::kSide; ++tx) {
            const float px = static_cast<float>(tx) + 0.5f;
            const float py = static_cast<float>(ty) + 0.5f;
            for (const block_icon::IconFace& face : faces) {
                // Parallelogram solve: p = c0 + u*(c1-c0) + v*(c3-c0), u across the top
                // edge, v down the left -- the UVs' own order.
                const float e1x = face.corners[1][0] - face.corners[0][0];
                const float e1y = face.corners[1][1] - face.corners[0][1];
                const float e3x = face.corners[3][0] - face.corners[0][0];
                const float e3y = face.corners[3][1] - face.corners[0][1];
                const float det = e1x * e3y - e1y * e3x;
                if (std::fabs(det) < 1e-6f) continue;
                const float dx = px - face.corners[0][0];
                const float dy = py - face.corners[0][1];
                const float u = (dx * e3y - dy * e3x) / det;
                const float v = (e1x * dy - e1y * dx) / det;
                if (u < -0.001f || u > 1.001f || v < -0.001f || v > 1.001f) continue;
                const int32_t sx = static_cast<int32_t>(
                    std::floor(std::clamp(u, 0.0f, 0.9999f) * IconArt::kSide));
                const int32_t sy = static_cast<int32_t>(
                    std::floor(std::clamp(v, 0.0f, 0.9999f) * IconArt::kSide));
                const uint8_t* texel = layer_texel(face.layer, sx, sy);
                if (texel == nullptr) continue;
                const std::size_t cell =
                    static_cast<std::size_t>(ty) * IconArt::kSide + tx;
                for (int c = 0; c < 3; ++c) {
                    const float linear = srgb_decode(texel[c] / 255.0f) * face.gain +
                                         face.sheen;
                    out.colours[cell * 4 + c] = channel_byte(linear);
                }
                out.colours[cell * 4 + 3] = 255;
                out.mask[cell] = 1;
            }
        }
    }
    out.ok = true;
}

} // namespace

void ensure_loaded() {
    if (loaded()) return;
    loaded() = true;
    if (!load_block_textures(kLayerSize, kLayerCount, textures())) {
        std::fprintf(stderr, "[v1] icon art: the block layers did not load\n");
    }
}

const IconArt* pixels(int32_t id) {
    ensure_loaded();
    static std::unordered_map<int32_t, IconArt> cache;
    const auto found = cache.find(id);
    if (found != cache.end()) {
        return found->second.ok ? &found->second : nullptr;
    }
    IconArt& art = cache[id];
    if (VoxelEngine::ItemRegistry::get_instance().is_item(
            static_cast<VoxelEngine::BlockID>(id))) {
        item_pixels(id, art);
    } else {
        block_pixels(id, art);
    }
    return art.ok ? &art : nullptr;
}

} // namespace icon_art
} // namespace detail
} // namespace vk1
