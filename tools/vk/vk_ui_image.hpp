#ifndef FARLANDS_VK_UI_IMAGE_HPP
#define FARLANDS_VK_UI_IMAGE_HPP

// One decoded UI image: RGBA8, four bytes a texel.
//
// Its own header because two files need it and one includes the other -- the batch builder
// (`vk_ui.hpp`) and the gui atlas (`vk_ui_atlas.hpp`) -- and a cycle of two headers each waiting
// for the other's type is not a thing C++ can do.

#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {

struct UiImage {
    int32_t width = 0;
    int32_t height = 0;
    std::vector<uint8_t> pixels;
};

// One sprite's place in an image, in atlas units (0..1): what a gui quad's UVs are.
struct GuiSprite {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
};

// A sprite and the part of it a nine-slice stretch leaves alone, as a fraction of the image's
// own width and height. `ui/ui_art.hpp` owns the texel caps; this is the same number in the
// units a quad's UVs are in, so a caller needs no copy of the image's size.
struct GuiSlice {
    GuiSprite sprite;
    float cap_u = 0.0f;
    float cap_v = 0.0f;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_UI_IMAGE_HPP
