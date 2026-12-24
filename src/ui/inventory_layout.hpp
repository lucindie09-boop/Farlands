#pragma once

// The inventory screen's geometry, without the screen: which slot a point is in,
// where a slot or a crafting cell lands, and what the crafting grid's debris box
// is. Everything here is a function of the art's own numbers and the UI scale.
//
// It lives in src/ui because that directory is held Godot-free by
// `cmake --build --preset debug --target enginefree`, the node keeps the Rect2s and the drawing, and the numbers
// were measured from inventory.png -- the node's header (inventory_internal.hpp)
// now takes its geometry from this file rather than repeating it, so there is one
// copy of what the atlas says.
//
// The arithmetic is a lift of
// src/godot_bindings/inventory_slots.cpp as it stood, including two details worth
// keeping: the hotbar is the first row of the same 9-wide grid rather than a
// separate table (so `slot < 9` decides which top to use, not a second lookup),
// and a craft cell past the four inputs is the output preview, at its own size.
// `contains` matches godot::Rect2::has_point: the near edges are inside and the
// far edges are not, so adjacent slots do not both claim the pixel between them.

#include <cmath>
#include <cstdint>

namespace farlands::ui::inventory_layout {

inline constexpr int32_t kHotbarSize = 9;
inline constexpr int32_t kInventorySize = 27;
inline constexpr int32_t kTotalSlots = kHotbarSize + kInventorySize;

// The data grid in texture units, measured from the #7e7d7d slot background:
// 18-unit boxes on a 21-unit pitch, starting at x=16; the hotbar is one row lower.
inline constexpr double kGridLeft = 16.0;
inline constexpr double kSlotPitch = 21.0;
inline constexpr double kSlotSizePx = 18.0;
inline constexpr double kMainGridTop = 105.0;
inline constexpr double kHotbarTop = 173.0;

// The 2x2 inputs and the output preview, from the atlas's #7e7d7e / #7e7d7f boxes.
inline constexpr int32_t kCraftCells = 4;
inline constexpr int32_t kCraftOutput = 4;
inline constexpr int32_t kCraftOutX = 185;
inline constexpr int32_t kCraftOutY = 48;
inline constexpr int32_t kCraftOutSize = 17;

// The black field in inventory.png (texture units) holds the live view of the player:
// an orthographic, straight-on figure that turns toward the cursor.
inline constexpr double kPreviewTx = 40.0;
inline constexpr double kPreviewTy = 16.0;
inline constexpr double kPreviewTw = 33.0;
inline constexpr double kPreviewTh = 81.0;
// The preview's turn: the screen's own 40-unit mouse reference and 20-degree swing,
// the body and the head's yaw on one, the head's pitch on the other.
inline constexpr double kPreviewMouseRef = 40.0;
inline constexpr double kPreviewBodyTurn = 20.0;
inline constexpr double kPreviewHeadPitch = 20.0;
// The orthographic camera fits the body's box at 1.06 and is drawn at ~86% of that.
inline constexpr double kPreviewFit = 1.06;
inline constexpr double kPreviewScale = 0.857375;

// Pixels within this of a slot's base fill colour are the fill, and get highlighted.
inline constexpr double kFillTolerance = 0.012;

struct Rect {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;

    // godot::Rect2::has_point: near edges in, far edges out.
    [[nodiscard]] bool contains(double px, double py) const {
        return w > 0.0 && h > 0.0 && px >= x && py >= y && px < x + w && py < y + h;
    }

    // godot::Rect2::merge: the smallest box holding both.
    [[nodiscard]] Rect merge(const Rect& other) const {
        if (w <= 0.0 || h <= 0.0) return other;
        if (other.w <= 0.0 || other.h <= 0.0) return *this;
        const double right = std::fmax(x + w, other.x + other.w);
        const double bottom = std::fmax(y + h, other.y + other.h);
        const double left = std::fmin(x, other.x);
        const double top = std::fmin(y, other.y);
        return Rect{left, top, right - left, bottom - top};
    }
};

// Where a slot sits in the grid, before the texture's own origin and the scale.
struct SlotCell {
    bool hotbar = false;
    int32_t col = 0;
    double row_top = 0.0;
};

[[nodiscard]] inline SlotCell slot_cell(int32_t slot) {
    if (slot < 0) slot = 0;
    if (slot < kHotbarSize) {
        return SlotCell{true, slot, kHotbarTop};
    }
    const int32_t i = slot - kHotbarSize;
    return SlotCell{false, i % kHotbarSize,
                    // i >= 0 here (slot was clamped below); the row index is meant to be
                    // NOLINTNEXTLINE(bugprone-integer-division) - integral on purpose.
                    kMainGridTop + static_cast<double>(i / kHotbarSize) * kSlotPitch};
}

[[nodiscard]] inline Rect slot_rect(int32_t slot, double texture_x, double texture_y, double scale) {
    const SlotCell cell = slot_cell(slot);
    const double side = kSlotSizePx * scale;
    return Rect{texture_x + (kGridLeft + static_cast<double>(cell.col) * kSlotPitch) * scale,
                texture_y + cell.row_top * scale, side, side};
}

// uv0 is one of the four input cells; anything else is the output preview.
struct CraftCell {
    int32_t tx = 0;
    int32_t ty = 0;
    int32_t size = 0;
};

[[nodiscard]] inline CraftCell craft_cell(int32_t cell) {
    static constexpr int32_t kInputs[4][2] = {
        {121, 37}, {142, 37}, {121, 58}, {142, 58}};
    if (cell < 0) cell = 0;
    if (cell < kCraftCells) {
        return CraftCell{kInputs[cell][0], kInputs[cell][1],
                         static_cast<int32_t>(kSlotSizePx)};
    }
    return CraftCell{kCraftOutX, kCraftOutY, kCraftOutSize};
}

[[nodiscard]] inline Rect craft_rect(int32_t cell, double origin_x, double origin_y, double scale) {
    const CraftCell at = craft_cell(cell);
    return Rect{origin_x + static_cast<double>(at.tx) * scale,
                origin_y + static_cast<double>(at.ty) * scale,
                static_cast<double>(at.size) * scale, static_cast<double>(at.size) * scale};
}

// The slot under a point, or -1. First match wins, and the hotbar is scanned first
// because its row is above the main grid.
[[nodiscard]] inline int32_t slot_at(double px, double py, double texture_x, double texture_y,
                                     double scale) {
    for (int32_t i = 0; i < kTotalSlots; ++i) {
        if (slot_rect(i, texture_x, texture_y, scale).contains(px, py)) return i;
    }
    return -1;
}

// The crafting cell under a point (0..3 inputs, 4 output), or -1.
[[nodiscard]] inline int32_t craft_slot_at(double px, double py, double origin_x, double origin_y,
                                           double scale) {
    for (int32_t i = 0; i <= kCraftOutput; ++i) {
        if (craft_rect(i, origin_x, origin_y, scale).contains(px, py)) return i;
    }
    return -1;
}

// The box the 2x2 grid's debris stays in: the four input cells together.
[[nodiscard]] inline Rect craft_grid_bounds(double origin_x, double origin_y, double scale) {
    Rect box;
    for (int32_t i = 0; i < kCraftCells; ++i) {
        box = box.merge(craft_rect(i, origin_x, origin_y, scale));
    }
    return box;
}

// A slot art pixel is fill when all three channels are within `tolerance` of the
// base; alpha is not compared, because the atlas's slots are opaque.
[[nodiscard]] inline bool is_fill_pixel(double r, double g, double b, double base_r,
                                        double base_g, double base_b, double tolerance) {
    return std::fabs(r - base_r) <= tolerance && std::fabs(g - base_g) <= tolerance &&
           std::fabs(b - base_b) <= tolerance;
}

} // namespace farlands::ui::inventory_layout
