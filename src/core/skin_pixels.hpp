#ifndef FARLANDS_CORE_SKIN_PIXELS_HPP
#define FARLANDS_CORE_SKIN_PIXELS_HPP

// -----------------------------------------------------------------------------
// A player skin, as rectangles of one atlas.
//
// The classic skin is a 64x64 image with a fixed layout: every limb's six faces sit at
// known texels, packed two faces wide. The game reads that layout in its skin manager and
// preview; V1 needs the same numbers, so they live here, engine-free, next to the rule
// that turns a rectangle into one colour.
//
// `mean_colour` ignores texels with alpha 0. A modern skin paints only the faces it uses
// and leaves the rest transparent, so a plain average would drag every colour toward
// black by however much of the atlas is empty. Ignoring the empty texels is what makes a
// half-painted skin read as its painted colour.
// -----------------------------------------------------------------------------

#include <array>
#include <cstdint>
#include <vector>

namespace farlands {
namespace skin {

// RGBA8, row major, the way the PNG decoder hands it over.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;

    [[nodiscard]] bool empty() const noexcept { return width <= 0 || height <= 0 || pixels.empty(); }
    [[nodiscard]] bool in_bounds(int x, int y) const noexcept {
        return x >= 0 && y >= 0 && x < width && y < height;
    }
    // One RGBA texel; zero outside the image.
    [[nodiscard]] std::array<std::uint8_t, 4> at(int x, int y) const noexcept {
        if (!in_bounds(x, y)) return {0, 0, 0, 0};
        const std::size_t index = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                                   static_cast<std::size_t>(x)) *
                                  4u;
        return {pixels[index], pixels[index + 1], pixels[index + 2], pixels[index + 3]};
    }
};

// A texel rectangle: x, y of its top-left and its size, all in texels.
struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    [[nodiscard]] bool valid() const noexcept { return w > 0 && h > 0; }
};

// The 64x64 layout's front faces. The other faces are packed around them; V1 draws the
// body's boxes, so the front of each part is the one it can use.
//
// The arm is the SLIM one, 3 texels wide, because the body's arms are 3 wide where a leg is 4
// (`player.glb`, and `src/client/player/vk_player_body_skin.cpp` for the rest of the islands).
inline constexpr Rect kHeadFront{8, 8, 8, 8};
inline constexpr Rect kHeadTop{8, 0, 8, 8};
inline constexpr Rect kBodyFront{20, 20, 8, 12};
inline constexpr Rect kArmFront{44, 20, 3, 12};
inline constexpr Rect kLegFront{4, 20, 4, 12};

// The size the rectangles above assume.
inline constexpr int kLayoutSize = 64;

// True when every rectangle fits: a 64x64 skin, or anything larger (an HD skin scales the
// same layout, and the rects are scaled by `kLayoutSize` over the image's own width).
[[nodiscard]] inline bool layout_supported(const Image& image) noexcept {
    return image.width >= kLayoutSize && image.height >= kLayoutSize;
}

// Scales a rect from the 64-wide layout to an image of `size` texels a side.
[[nodiscard]] inline Rect scaled(Rect rect, int size) noexcept {
    if (size <= 0 || size == kLayoutSize) return rect;
    const int scale = (size + kLayoutSize - 1) / kLayoutSize;
    return Rect{rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale};
}

// The alpha-weighted mean colour of `rect`, or zero when it holds no painted texel.
[[nodiscard]] inline std::array<std::uint8_t, 4> mean_colour(const Image& image, Rect rect) {
    if (image.empty() || !rect.valid()) return {0, 0, 0, 0};
    double r = 0.0, g = 0.0, b = 0.0, a = 0.0;
    int painted = 0;
    for (int y = rect.y; y < rect.y + rect.h; ++y) {
        for (int x = rect.x; x < rect.x + rect.w; ++x) {
            const std::array<std::uint8_t, 4> texel = image.at(x, y);
            if (texel[3] == 0) continue;
            r += texel[0];
            g += texel[1];
            b += texel[2];
            a += texel[3];
            ++painted;
        }
    }
    if (painted == 0) return {0, 0, 0, 0};
    return {static_cast<std::uint8_t>(r / painted), static_cast<std::uint8_t>(g / painted),
            static_cast<std::uint8_t>(b / painted), static_cast<std::uint8_t>(a / painted)};
}

// One face's texels, as an 8x8 grid of RGBA. A preview draws this grid; a skin that has
// no painted texel there answers an empty grid.
inline constexpr int kFaceSize = 8;
inline constexpr std::size_t kFaceArea =
    static_cast<std::size_t>(kFaceSize) * static_cast<std::size_t>(kFaceSize);
[[nodiscard]] inline std::array<std::array<std::uint8_t, 4>, kFaceArea> face_texels(
    const Image& image, Rect rect = kHeadFront) {
    std::array<std::array<std::uint8_t, 4>, kFaceArea> out{};
    if (!rect.valid()) return out;
    const int sx = (rect.w * 8) / 8;  // an 8x8 face, whatever the skin's resolution
    (void)sx;
    for (int y = 0; y < kFaceSize; ++y) {
        for (int x = 0; x < kFaceSize; ++x) {
            const int tx = rect.x + x * rect.w / kFaceSize;
            const int ty = rect.y + y * rect.h / kFaceSize;
            out[static_cast<std::size_t>(y) * kFaceSize + static_cast<std::size_t>(x)] =
                image.at(tx, ty);
        }
    }
    return out;
}

} // namespace skin
} // namespace farlands

#endif // FARLANDS_CORE_SKIN_PIXELS_HPP
