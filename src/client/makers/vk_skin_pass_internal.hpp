#ifndef FARLANDS_VK_SKIN_PASS_INTERNAL_HPP
#define FARLANDS_VK_SKIN_PASS_INTERNAL_HPP

// The piece the skin pass's two translation units share: fitting a skin image into an
// atlas layer. It was `static` in vk_skin_pass.cpp until the instanced pipeline and the
// mesh upload moved to vk_skin_pass_instanced.cpp at the line cap. The shader loader the
// pass also used is `base/vk_shader.hpp`'s now, shared with the render passes.

#include "core/skin_manager.hpp"
#include "src/client/base/vk_shader.hpp"

#include <vulkan/vulkan.h>

#include <cstring>
#include <vector>

namespace vk1 {
namespace detail {

// One skin image as a 64x64 RGBA layer: nearest, as the rest of the body art is.
inline void fit_skin(const farlands::skin::Image& image, std::vector<uint8_t>& out) {
    constexpr size_t kSide = 64;
    out.assign(kSide * kSide * 4u, 0);
    if (image.empty()) return;
    for (size_t y = 0; y < kSide; ++y) {
        const size_t sy = y * static_cast<size_t>(image.height) / kSide;
        for (size_t x = 0; x < kSide; ++x) {
            const size_t sx = x * static_cast<size_t>(image.width) / kSide;
            const size_t from = (sy * static_cast<size_t>(image.width) + sx) * 4u;
            const size_t to = (y * kSide + x) * 4u;
            std::memcpy(out.data() + to, image.pixels.data() + from, 4u);
        }
    }
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SKIN_PASS_INTERNAL_HPP
