#ifndef FARLANDS_RENDER_SKIN_PAINT_HPP
#define FARLANDS_RENDER_SKIN_PAINT_HPP

// -----------------------------------------------------------------------------
// The skin painter's rule, as arithmetic: the texels a tool touches, and the strokes an undo
// step holds.
//
// The game's half is `godot_bindings/skin_preview*.cpp`, which walks the body's triangles for a
// uv and paints the model's 64x64 atlas through `PlayerModel::paint_texel`. Three parts of that
// are rule rather than engine, and they are here:
//  - DRAW paints the texel under the cursor, and a drag bridges its samples at half a texel so a
//    fast stroke leaves no gap -- but a jump past `kBreakDistance` is a seam (the atlas packs a
//    part an island), so it paints one texel and starts again;
//  - FILL paints the whole face that was hit, which is one of the atlas rectangles;
//  - BOX paints the rectangle between the press and the release, inclusive of both texels.
//
// The undo stack is the game's: one stroke is a list of the texels it changed and the colour each
// had BEFORE the stroke. An undo walks the stroke backwards, so a texel painted twice ends at its
// pre-stroke colour rather than at the stale "before" of the first entry. The game's stack grows
// without a limit; V1 keeps `kHistoryDepth` strokes, which is the one difference.
// -----------------------------------------------------------------------------

#include "core/skin_pixels.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace VoxelEngine::skin_paint {

// The game's `SkinPreview::kTool*`, in the order the page's button cycles them.
enum class Tool : std::uint8_t {
    kDraw = 0,
    kFill = 1,
    kBox = 2,
};

inline constexpr int32_t kToolCount = 3;
// How many strokes an undo can walk back. One stroke is one press-to-release, so this is a long
// session's worth of edits; the game's stack has no limit and the memory it holds is the reason
// this one does.
inline constexpr int32_t kHistoryDepth = 64;
// A brush wider than this would swallow a part of the body, and no swatch needs it.
inline constexpr int32_t kMaxRadius = 3;
// The game's `SkinPreview::kUVBreakDistance` (2/64 of the atlas) as texels: a drag that moves
// further than this between two samples crossed an island and must not be bridged.
inline constexpr double kBreakDistance = 2.0;

[[nodiscard]] inline const char* tool_name(Tool tool) {
    switch (tool) {
        case Tool::kDraw: return "draw";
        case Tool::kFill: return "fill";
        case Tool::kBox: return "box";
    }
    return "draw";
}

// The page's own button: one press either way, in the enum's order.
[[nodiscard]] inline Tool next_tool(Tool tool) {
    return static_cast<Tool>((static_cast<int32_t>(tool) + 1) % kToolCount);
}

// One texel a stroke changed: its flat index, and the colour it had before.
struct Edit {
    int32_t index = 0;
    std::array<std::uint8_t, 4> before{};
};

using Stroke = std::vector<Edit>;

// The stroke stack, oldest first. A push past the depth drops the oldest, which is what a
// bounded undo means: the steps nearest the screen survive.
struct History {
    std::vector<Stroke> strokes;

    [[nodiscard]] int32_t depth() const { return static_cast<int32_t>(strokes.size()); }
    [[nodiscard]] bool can_undo() const { return !strokes.empty(); }

    // False for a stroke that changed nothing: a click on the texel that already has the
    // colour is not an undo step.
    bool push(Stroke stroke) {
        if (stroke.empty()) return false;
        strokes.push_back(std::move(stroke));
        if (static_cast<int32_t>(strokes.size()) > kHistoryDepth) {
            strokes.erase(strokes.begin());
        }
        return true;
    }
};

// A texel's flat index in the image, row by row: `y * width + x`.
[[nodiscard]] inline int32_t texel_index(int32_t x, int32_t y, int32_t width) {
    return y * width + x;
}

[[nodiscard]] inline int32_t texel_x(int32_t index, int32_t width) {
    return width > 0 ? index % width : 0;
}

[[nodiscard]] inline int32_t texel_y(int32_t index, int32_t width) {
    return width > 0 ? index / width : 0;
}

// True when two samples are too far apart to be one stroke: the game's island break.
[[nodiscard]] inline bool crosses_seam(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    const double dx = static_cast<double>(x1 - x0);
    const double dy = static_cast<double>(y1 - y0);
    const double span = dx * dx + dy * dy;
    return span > kBreakDistance * kBreakDistance;
}

namespace detail {

// A texel is kept when it is inside the image; every tool clips to that, so a brush at the
// atlas's edge cannot write over its neighbour's island.
inline void keep(int32_t x, int32_t y, int32_t width, int32_t height,
                 std::vector<int32_t>& out) {
    if (x < 0 || y < 0 || x >= width || y >= height) return;
    out.push_back(texel_index(x, y, width));
}

}  // namespace detail

// A disc of `radius` texels round (x, y). A radius of zero is the single texel the game's DRAW
// tool paints; the disc is round rather than square, so a wide brush reads as a brush.
inline void brush_cells(int32_t x, int32_t y, int32_t radius, int32_t width, int32_t height,
                        std::vector<int32_t>& out) {
    const int32_t r = radius < 0 ? 0 : radius;
    const double limit = static_cast<double>(r) + 0.5;
    for (int32_t dy = -r; dy <= r; ++dy) {
        for (int32_t dx = -r; dx <= r; ++dx) {
            const double span = static_cast<double>(dx * dx + dy * dy);
            if (span > limit * limit) continue;
            detail::keep(x + dx, y + dy, width, height, out);
        }
    }
}

// The texels between two samples, sampled every half texel. A seam paints the new sample only,
// the way the game's drag does.
inline void line_cells(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t radius,
                       int32_t width, int32_t height, std::vector<int32_t>& out) {
    if (crosses_seam(x0, y0, x1, y1)) {
        brush_cells(x1, y1, radius, width, height, out);
        return;
    }
    const double dx = static_cast<double>(x1 - x0);
    const double dy = static_cast<double>(y1 - y0);
    double span = std::sqrt(dx * dx + dy * dy);
    if (span < 0.5) span = 0.5;
    const int32_t steps = static_cast<int32_t>(std::ceil(span / 0.5));
    for (int32_t i = 0; i <= steps; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(steps);
        const auto px = static_cast<int32_t>(std::lround(static_cast<double>(x0) + dx * t));
        const auto py = static_cast<int32_t>(std::lround(static_cast<double>(y0) + dy * t));
        brush_cells(px, py, radius, width, height, out);
    }
}

// The rectangle between two texels, both ends included: the game's box rule, where the texel the
// drag started on is always part of the box.
inline void box_cells(int32_t ax, int32_t ay, int32_t bx, int32_t by, int32_t width,
                      int32_t height, std::vector<int32_t>& out) {
    const int32_t x0 = ax < bx ? ax : bx;
    const int32_t x1 = ax < bx ? bx : ax;
    const int32_t y0 = ay < by ? ay : by;
    const int32_t y1 = ay < by ? by : ay;
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            detail::keep(x, y, width, height, out);
        }
    }
}

// One face of the body, as the image's own texels: `farlands::skin::scaled` puts a 64-wide
// rectangle on an image of any size, which is what makes an HD skin fill the same way.
inline void face_cells(const farlands::skin::Rect& face, int32_t width, int32_t height,
                       std::vector<int32_t>& out) {
    for (int32_t y = face.y; y < face.y + face.h; ++y) {
        for (int32_t x = face.x; x < face.x + face.w; ++x) {
            detail::keep(x, y, width, height, out);
        }
    }
}

// Paints `cells` in `colour`, and records what each changed texel held before. Returns the
// number of texels that changed; a texel already in that colour is not an edit, so it is not in
// the stroke either.
inline int32_t apply(farlands::skin::Image& image, const std::vector<int32_t>& cells,
                     const std::array<std::uint8_t, 4>& colour, Stroke& stroke) {
    if (image.empty()) return 0;
    const int32_t texels = image.width * image.height;
    int32_t changed = 0;
    for (const int32_t cell : cells) {
        if (cell < 0 || cell >= texels) continue;
        const int32_t x = texel_x(cell, image.width);
        const int32_t y = texel_y(cell, image.width);
        const std::array<std::uint8_t, 4> before = image.at(x, y);
        if (before == colour) continue;
        const auto offset = static_cast<std::size_t>(cell) * 4u;
        image.pixels[offset] = colour[0];
        image.pixels[offset + 1] = colour[1];
        image.pixels[offset + 2] = colour[2];
        image.pixels[offset + 3] = colour[3];
        stroke.push_back(Edit{cell, before});
        ++changed;
    }
    return changed;
}

// Walks a stroke backwards and restores every texel it names. Returns the texels restored.
inline int32_t revert(farlands::skin::Image& image, const Stroke& stroke) {
    if (image.empty()) return 0;
    int32_t restored = 0;
    for (std::size_t i = stroke.size(); i > 0; --i) {
        const Edit& edit = stroke[i - 1];
        if (edit.index < 0 || edit.index >= image.width * image.height) continue;
        const auto offset = static_cast<std::size_t>(edit.index) * 4u;
        for (std::size_t channel = 0; channel < 4; ++channel) {
            image.pixels[offset + channel] = edit.before[channel];
        }
        ++restored;
    }
    return restored;
}

// Pops the newest stroke and reverts it. False when there is nothing to undo.
inline bool undo(farlands::skin::Image& image, History& history) {
    if (!history.can_undo()) return false;
    const Stroke stroke = std::move(history.strokes.back());
    history.strokes.pop_back();
    revert(image, stroke);
    return true;
}

}  // namespace VoxelEngine::skin_paint

#endif  // FARLANDS_RENDER_SKIN_PAINT_HPP
