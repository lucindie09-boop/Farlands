#ifndef FARLANDS_VK_BLOCK_MAKER_INTERNAL_HPP
#define FARLANDS_VK_BLOCK_MAKER_INTERNAL_HPP

// The Block Maker's shared helpers: the noise sidecar's read under `userdata/blocks/`, the
// grained preview copy, and the whole-texture paint bound, used by both
// vk_block_maker.cpp and vk_block_maker_gallery.cpp. Split when the screen passed the
// 500-line cap; the grain map itself is the skin maker's (same seed, tiled at 16).

#include "src/client/makers/vk_block_maker.hpp"
#include "src/client/makers/vk_skin_maker_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace vk1 {
namespace detail {

// The sidecar's noise, 0 when absent or unreadable -- the game's load_block_sidecar,
// which reads the same {"noise": v} document the skin sidecar does, one folder over.
inline double block_sidecar_noise(const std::string& name) {
    const std::string path = "userdata/blocks/" + name + ".json";
    VoxelEngine::schematic::JsonValue document;
    std::string error;
    if (!VoxelEngine::json_detail::read_json_document(path, document, &error)) return 0.0;
    const auto* noise = document.member("noise");
    if (noise == nullptr || !noise->is_number()) return 0.0;
    return std::clamp(noise->as_number(), 0.0, 100.0);
}

// The block's 16x16 grain map is SkinPixels::make_noise_map(16, 20240829): the same GodotRng
// seed as the skin's 64x64 map, so its texels are the skin map's first 256 randf values --
// `skin_noise_map()[y * 16 + x]`, tiled when the image is not 16x16.
inline const std::vector<std::uint8_t>& block_noise_map() {
    return skin_noise_map();
}

// The painted texture with the slider's grain baked on, for the draw only: the game's
// BlockManager::set_noise redraws its render from the clean base the same way, and a save
// still writes what was painted.
inline farlands::skin::Image noised_block_image(const farlands::skin::Image& image,
                                                float noise) {
    if (image.empty()) return image;
    farlands::skin::Image out = image;
    if (noise > 0.0f) {
        const int32_t texels = image.width * image.height;
        std::vector<std::uint8_t> tiled(static_cast<std::size_t>(texels));
        const auto& map = block_noise_map();
        for (int32_t y = 0; y < image.height; ++y) {
            for (int32_t x = 0; x < image.width; ++x) {
                tiled[static_cast<std::size_t>(y) * image.width + x] =
                    map[static_cast<std::size_t>(y % 16) * 16 + (x % 16)];
            }
        }
        const double amount = static_cast<double>(noise) / 100.0 * 0.35;
        VoxelEngine::apply_gray_noise_8(out.pixels.data(), texels, tiled.data(), amount);
    }
    return out;
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_BLOCK_MAKER_INTERNAL_HPP
