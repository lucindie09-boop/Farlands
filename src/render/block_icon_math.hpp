#ifndef FARLANDS_RENDER_BLOCK_ICON_MATH_HPP
#define FARLANDS_RENDER_BLOCK_ICON_MATH_HPP

// -----------------------------------------------------------------------------
// The block icon: its size, its turn, its cell on a sheet, and the colour it falls back to when
// there is no texture array to sample.
//
// The game (`src/godot_bindings/block_icon_renderer.hpp`) draws every icon once, batched, into a
// SubViewport, and reads the atlas back: 192 pixels a side, because an icon is drawn into a
// 16-unit slot at GUI scale 1..4 -- 16, 32, 48 and 64 pixels -- and 192 divides all four
// exactly, so no scale loses a row to a remainder. The camera sits 300 units away so every cell
// of the batch sees one specular direction. `/testicons` writes a handful to `user://`.
//
// V1 draws an icon from the block's own atlas layer (`Overlay`'s `add_block_icon`), which is
// flat: one layer, no shale of light. `src/client/makers/vk_block_tools.cpp` adds the turning cube in
// software for the sheet `/testicons` writes, using the three face shades below, and the layer
// the block registry resolved. What it does not do: render through the device, so the sheet is a
// cube of flat faces and not a lit render.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace VoxelEngine::block_icon {

// One icon's side in pixels. 192 divides every slot size the game draws into.
inline constexpr int32_t kIconSize = 192;

// The four slot sizes at GUI scale 1..4, kept here so the rule that 192 divides them can be
// tested rather than only commented.
inline constexpr int32_t kSlotSizes[4] = {16, 32, 48, 64};

// The icon's own turn at a time, in degrees. One turn a `seconds_per_turn`, so two runs of the
// same length show the same picture, and a still sheet takes the turn at zero.
[[nodiscard]] inline double turn_degrees(double seconds, double seconds_per_turn) {
    if (!(seconds_per_turn > 0.0)) return 0.0;
    double degrees = std::fmod(seconds / seconds_per_turn, 1.0) * 360.0;
    if (degrees < 0.0) degrees += 360.0;
    return degrees;
}

// The sheet `/testicons` writes: `count` icons on a grid of `max_columns` columns, a row at a
// time. The last row is as wide as the icons on it, and the sheet is never empty.
struct Sheet {
    int32_t count = 0;
    int32_t columns = 0;
    int32_t rows = 0;
    int32_t width = 0;
    int32_t height = 0;
};

[[nodiscard]] inline Sheet sheet_for(int32_t count, int32_t max_columns) {
    Sheet sheet;
    sheet.count = count < 0 ? 0 : count;
    if (sheet.count == 0) return sheet;
    sheet.columns = max_columns < 1 ? 1 : max_columns;
    if (sheet.columns > sheet.count) sheet.columns = sheet.count;
    sheet.rows = (sheet.count + sheet.columns - 1) / sheet.columns;
    sheet.width = sheet.columns * kIconSize;
    sheet.height = sheet.rows * kIconSize;
    return sheet;
}

// One icon's cell on the sheet, in icons rather than pixels: column and row from the top left.
[[nodiscard]] inline int32_t sheet_column(int32_t index, const Sheet& sheet) {
    if (index < 0 || sheet.columns <= 0) return 0;
    return index % sheet.columns;
}

[[nodiscard]] inline int32_t sheet_row(int32_t index, const Sheet& sheet) {
    if (index < 0 || sheet.columns <= 0) return 0;
    return index / sheet.columns;
}

// The three faces a turning cube shows, and how bright each one is. The numbers are the world's
// own face shades (`face_shade` in V1's chunk shader): top 1.0, the two sides 0.8 and 0.6, so an
// icon reads as a cube and not as a hexagon.
enum class Face : std::uint8_t {
    kTop = 0,
    kLeft = 1,
    kRight = 2,
};

[[nodiscard]] inline float face_shade(Face face) {
    switch (face) {
        case Face::kTop:
            return 1.0f;
        case Face::kLeft:
            return 0.8f;
        case Face::kRight:
            return 0.6f;
    }
    return 1.0f;
}

struct Rgb {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

// A colour from a block's name, for the runs where no texture array exists: the same stable
// colour from the name's hash that the reticle's contrast rule falls back to, so the icon and
// the reticle agree about a block. The hue is the hash's remainder over 360 degrees.
[[nodiscard]] inline Rgb fallback_colour(uint32_t name_hash) {
    const double hue = static_cast<double>(name_hash % 360u) / 360.0;
    const double saturation = 0.55;
    const double value = 0.85;
    const double scaled = hue * 6.0;
    const int32_t sector = static_cast<int32_t>(std::floor(scaled)) % 6;
    const double fraction = scaled - std::floor(scaled);
    const double p = value * (1.0 - saturation);
    const double q = value * (1.0 - saturation * fraction);
    const double t = value * (1.0 - saturation * (1.0 - fraction));
    Rgb out;
    switch (sector) {
        case 0: out.r = static_cast<float>(value); out.g = static_cast<float>(t); break;
        case 1: out.r = static_cast<float>(q); out.g = static_cast<float>(value); break;
        case 2: out.r = static_cast<float>(p); out.g = static_cast<float>(value); break;
        case 3: out.r = static_cast<float>(p); out.g = static_cast<float>(q); break;
        case 4: out.r = static_cast<float>(t); out.g = static_cast<float>(p); break;
        default: out.r = static_cast<float>(value); out.g = static_cast<float>(p); break;
    }
    out.b = static_cast<float>(sector < 2 ? p : (sector < 4 ? t : value));
    return out;
}

// A block's layer in the atlas: the game takes the top face's own layer, which is what V1's
// hotbar draws (`texture_indices[2]` in `core/block_types.hpp`).
[[nodiscard]] inline int32_t atlas_layer_of(const int texture_indices[6]) {
    if (texture_indices == nullptr) return 0;
    return texture_indices[2];
}

}  // namespace VoxelEngine::block_icon

#endif  // FARLANDS_RENDER_BLOCK_ICON_MATH_HPP
