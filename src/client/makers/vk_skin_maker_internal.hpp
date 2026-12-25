#ifndef FARLANDS_VK_SKIN_MAKER_INTERNAL_HPP
#define FARLANDS_VK_SKIN_MAKER_INTERNAL_HPP

// The Skin Maker's shared helpers: the noise sidecar's read, the grained preview copy and
// the whole-atlas paint bound, used by both vk_skin_maker.cpp and
// vk_skin_maker_gallery.cpp. Split when the screen passed the 500-line cap.

#include "src/client/makers/vk_skin_maker.hpp"

#include "core/json_file.hpp"
#include "core/skin_pixel_math.hpp"
#include "core/skin_pixels.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

// The sidecar's noise, 0 when absent or unreadable -- the game's load_skin_sidecar.
inline double skin_sidecar_noise(const std::string& name) {
    const std::string path = "userdata/skins/" + name + ".json";
    VoxelEngine::schematic::JsonValue document;
    std::string error;
    if (!VoxelEngine::json_detail::read_json_document(path, document, &error)) return 0.0;
    const auto* noise = document.member("noise");
    if (noise == nullptr || !noise->is_number()) return 0.0;
    return std::clamp(noise->as_number(), 0.0, 100.0);
}

// The 64x64 grain map the game's SkinPixels::make_noise_map(64, 20240829) makes: one
// GodotRng randf per texel, red channel only. Tiled over whatever size the skin image is.
inline const std::vector<std::uint8_t>& skin_noise_map() {
    static const std::vector<std::uint8_t> map = [] {
        VoxelEngine::GodotRng rng;
        rng.seed(20240829u);
        std::vector<std::uint8_t> out(static_cast<std::size_t>(64) * 64u);
        for (auto& byte : out) {
            const double q = rng.randf();
            const double rv = static_cast<double>(static_cast<float>(q)) * 255.0;
            byte = rv <= 0.0 ? 0u : (rv >= 255.0 ? 255u : static_cast<uint8_t>(rv));
        }
        return out;
    }();
    return map;
}

// The painted atlas with the slider's grain baked on, for the draw only: the game's
// SkinPreview::set_noise does the same to its render, never to the skin itself.
inline farlands::skin::Image noised_skin_image(const farlands::skin::Image& image,
                                               float noise) {
    if (image.empty()) return image;
    farlands::skin::Image out = image;
    if (noise > 0.0f) {
        const int32_t texels = image.width * image.height;
        std::vector<std::uint8_t> tiled(static_cast<std::size_t>(texels));
        const auto& map = skin_noise_map();
        for (int32_t y = 0; y < image.height; ++y) {
            for (int32_t x = 0; x < image.width; ++x) {
                tiled[static_cast<std::size_t>(y) * image.width + x] =
                    map[static_cast<std::size_t>(y % 64) * 64 + (x % 64)];
            }
        }
        const double amount = static_cast<double>(noise) / 100.0 * 0.35;
        VoxelEngine::apply_gray_noise_8(out.pixels.data(), texels, tiled.data(), amount);
    }
    return out;
}

// The full-atlas bound the body mode paints in: every texel of the image is reachable,
// the face rectangles the ray names are the fill and box tools' own bounds.
inline farlands::skin::Rect whole_skin_atlas(const farlands::skin::Image& image) {
    return farlands::skin::Rect{0, 0, image.width, image.height};
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SKIN_MAKER_INTERNAL_HPP
