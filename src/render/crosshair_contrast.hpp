#ifndef FARLANDS_RENDER_CROSSHAIR_CONTRAST_HPP
#define FARLANDS_RENDER_CROSSHAIR_CONTRAST_HPP

// -----------------------------------------------------------------------------
// The reticle's colour rule, from `assets/shaders/crosshair_contrast.gdshader`.
//
// The shader does not pick black or white. With `cross_contrast` on it draws
// `abs(bg - cross_color.rgb)`: the mark becomes the complement of whatever it sits
// on, measured against the colour the row chose, so a red reticle on a red block
// turns cyan and a white one on a white block turns black. The halo (what V1 calls
// the edge under the mark) is the opposite end of the scale: white on a dark
// background, black on a light one, at the shader's own 0.45 luminance midpoint.
//
// Engine-free and header-only: the overlay draws through it and the test binary
// pins it (`tests/test_crosshair_contrast.cpp`).
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>

namespace farlands {
namespace render {
namespace crosshair {

struct Rgb {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
};

// The shader's `dot(colour, vec3(...))` weights: Rec. 709, the same numbers the
// post effects use. The sum runs in double and rounds once: the weights total
// 1.0, so a grey input must come back as its own value -- float intermediates
// let FMA contraction put the 0.45 midpoint a hair under the halo threshold on
// GCC, which flipped the answer the test pins.
[[nodiscard]] inline float luminance(const Rgb& c) {
    return static_cast<float>(0.2126 * static_cast<double>(c.r) +
                              0.7152 * static_cast<double>(c.g) +
                              0.0722 * static_cast<double>(c.b));
}

// `abs(bg - chosen)`: the mark the shader draws when contrast is on.
[[nodiscard]] inline Rgb against(const Rgb& background, const Rgb& chosen) {
    return Rgb{std::fabs(background.r - chosen.r), std::fabs(background.g - chosen.g),
               std::fabs(background.b - chosen.b)};
}

// The halo: the end of the scale the background is not at. 0.45 is the shader's own
// midpoint, so a block at 0.45 still takes a black halo.
[[nodiscard]] inline Rgb halo(const Rgb& background) {
    return luminance(background) >= 0.45f ? Rgb{0.05f, 0.05f, 0.05f}
                                         : Rgb{0.98f, 0.98f, 0.98f};
}

} // namespace crosshair
} // namespace render
} // namespace farlands

#endif // FARLANDS_RENDER_CROSSHAIR_CONTRAST_HPP
