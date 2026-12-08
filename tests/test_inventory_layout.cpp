// The inventory screen's geometry, pinned against the atlas numbers it was
// measured from. These are the values the node used inline, so a change here is a
// change to where the slots are drawn -- which is why every one of them is a CHECK
// on both the arithmetic and the hit test's edges.
#include "ui/inventory_layout.hpp"

#include "doctest.h"

#include <cmath>

using namespace farlands::ui::inventory_layout;

namespace {

bool close(double a, double b, double epsilon = 1e-9) { return std::fabs(a - b) <= epsilon; }

} // namespace

TEST_CASE("the hotbar is the first row of the same nine-wide grid") {
    const SlotCell first = slot_cell(0);
    CHECK(first.hotbar);
    CHECK(first.col == 0);
    CHECK(close(first.row_top, kHotbarTop));

    const SlotCell last_hotbar = slot_cell(kHotbarSize - 1);
    CHECK(last_hotbar.hotbar);
    CHECK(last_hotbar.col == kHotbarSize - 1);

    const SlotCell first_main = slot_cell(kHotbarSize);
    CHECK_FALSE(first_main.hotbar);
    CHECK(first_main.col == 0);
    CHECK(close(first_main.row_top, kMainGridTop));

    // 27 main slots is three rows of nine: slot 17 ends the first row, 18 starts
    // the second, 35 is the bottom-right one.
    const SlotCell end_of_first_row = slot_cell(kHotbarSize + 8);
    CHECK(end_of_first_row.col == 8);
    CHECK(close(end_of_first_row.row_top, kMainGridTop));

    const SlotCell second_row = slot_cell(kHotbarSize + 9);
    CHECK(second_row.col == 0);
    CHECK(close(second_row.row_top, kMainGridTop + kSlotPitch));

    const SlotCell last = slot_cell(kTotalSlots - 1);
    CHECK(last.col == 8);
    CHECK(close(last.row_top, kMainGridTop + 2.0 * kSlotPitch));
}

TEST_CASE("a slot is eighteen units on a twenty-one unit pitch at the given scale") {
    const Rect hotbar_zero = slot_rect(0, 100.0, 50.0, 2.0);
    CHECK(close(hotbar_zero.x, 100.0 + kGridLeft * 2.0));
    CHECK(close(hotbar_zero.y, 50.0 + kHotbarTop * 2.0));
    CHECK(close(hotbar_zero.w, kSlotSizePx * 2.0));
    CHECK(close(hotbar_zero.h, kSlotSizePx * 2.0));

    // Column n is n pitches along, whatever the row.
    const Rect hotbar_eight = slot_rect(8, 100.0, 50.0, 1.0);
    CHECK(close(hotbar_eight.x, 100.0 + kGridLeft + 8.0 * kSlotPitch));

    // Scale 1 at the origin is the atlas's own numbers.
    const Rect main_zero = slot_rect(kHotbarSize, 0.0, 0.0, 1.0);
    CHECK(close(main_zero.x, kGridLeft));
    CHECK(close(main_zero.y, kMainGridTop));
}

TEST_CASE("slot hit testing takes the near edges and gives up the far ones") {
    const double scale = 1.0;
    const Rect slot0 = slot_rect(0, 0.0, 0.0, scale);
    CHECK(slot0.contains(slot0.x, slot0.y));
    CHECK(slot0.contains(slot0.x + slot0.w - 1e-6, slot0.y + slot0.h - 1e-6));
    CHECK_FALSE(slot0.contains(slot0.x + slot0.w, slot0.y));
    CHECK_FALSE(slot0.contains(slot0.x, slot0.y + slot0.h));
    CHECK_FALSE(slot0.contains(slot0.x - 1e-6, slot0.y));

    CHECK(slot_at(slot0.x + 2.0, slot0.y + 2.0, 0.0, 0.0, scale) == 0);
    // Above the hotbar row and left of the grid: nothing.
    CHECK(slot_at(0.0, 0.0, 0.0, 0.0, scale) == -1);
    // Between two slots: the gap belongs to neither.
    const Rect slot1 = slot_rect(1, 0.0, 0.0, scale);
    CHECK_FALSE(slot0.contains(slot1.x - 0.5, slot0.y + 1.0));
    CHECK(slot1.contains(slot1.x + 0.5, slot1.y + 1.0));

    // The last main slot is found at its own place, and the slot past it is not a
    // slot at all.
    const Rect last = slot_rect(kTotalSlots - 1, 0.0, 0.0, scale);
    CHECK(slot_at(last.x + 1.0, last.y + 1.0, 0.0, 0.0, scale) == kTotalSlots - 1);
    CHECK(slot_at(last.x + last.w + 10.0, last.y + 1.0, 0.0, 0.0, scale) == -1);
}

TEST_CASE("the four inputs come from the atlas and the output is its own box") {
    const CraftCell first = craft_cell(0);
    CHECK(first.tx == 121);
    CHECK(first.ty == 37);
    CHECK(first.size == 18);

    const CraftCell second = craft_cell(1);
    CHECK(second.tx == 142);
    CHECK(second.ty == 37);

    const CraftCell third = craft_cell(2);
    CHECK(third.tx == 121);
    CHECK(third.ty == 58);

    const CraftCell fourth = craft_cell(3);
    CHECK(fourth.tx == 142);
    CHECK(fourth.ty == 58);

    // Anything past the inputs is the output preview, at its own 17 units.
    for (int32_t cell = kCraftCells; cell <= kCraftOutput; ++cell) {
        const CraftCell out = craft_cell(cell);
        CHECK(out.tx == kCraftOutX);
        CHECK(out.ty == kCraftOutY);
        CHECK(out.size == kCraftOutSize);
    }
}

TEST_CASE("craft cells are placed from the grid's origin and hit the same way") {
    const Rect input = craft_rect(0, 10.0, 20.0, 2.0);
    CHECK(close(input.x, 10.0 + 242.0));
    CHECK(close(input.y, 20.0 + 74.0));
    CHECK(close(input.w, 36.0));

    CHECK(craft_slot_at(input.x + 1.0, input.y + 1.0, 10.0, 20.0, 2.0) == 0);

    const Rect out = craft_rect(kCraftOutput, 10.0, 20.0, 1.0);
    CHECK(close(out.x, 10.0 + kCraftOutX));
    CHECK(close(out.y, 20.0 + kCraftOutY));
    CHECK(close(out.w, kCraftOutSize));
    CHECK(craft_slot_at(out.x + 1.0, out.y + 1.0, 10.0, 20.0, 1.0) == kCraftOutput);

    // The output preview sits to the right of the inputs, so a point in the gap is
    // in no cell.
    CHECK(craft_slot_at(10.0, 20.0, 10.0, 20.0, 1.0) == -1);
}

TEST_CASE("the crafting grid's debris box is the union of the four inputs") {
    const Rect box = craft_grid_bounds(0.0, 0.0, 1.0);
    CHECK(close(box.x, 121.0));
    CHECK(close(box.y, 37.0));
    // 142 + 18 is the far right, 58 + 18 the bottom.
    CHECK(close(box.w, 142.0 + kSlotSizePx - 121.0));
    CHECK(close(box.h, 58.0 + kSlotSizePx - 37.0));

    // It scales with the origin like the cells do.
    const Rect scaled = craft_grid_bounds(5.0, 7.0, 2.0);
    CHECK(close(scaled.x, 5.0 + 242.0));
    CHECK(close(scaled.y, 7.0 + 74.0));
    CHECK(close(scaled.w, box.w * 2.0));
}

TEST_CASE("a fill pixel is within tolerance on all three channels") {
    const double base_r = 0.494;
    const double base_g = 0.490;
    const double base_b = 0.490;
    CHECK(is_fill_pixel(base_r, base_g, base_b, base_r, base_g, base_b, kFillTolerance));
    CHECK(is_fill_pixel(base_r + 0.01, base_g, base_b, base_r, base_g, base_b, kFillTolerance));
    CHECK_FALSE(is_fill_pixel(base_r, base_g + 0.05, base_b, base_r, base_g, base_b,
                              kFillTolerance));
    // The frame's own grey is the case this exists for: close, but not the fill.
    CHECK_FALSE(is_fill_pixel(0.60, 0.60, 0.60, base_r, base_g, base_b, kFillTolerance));
}

TEST_CASE("a rect merges to the smallest box holding both") {
    const Rect a{10.0, 20.0, 4.0, 6.0};
    const Rect b{12.0, 18.0, 8.0, 2.0};
    const Rect merged = a.merge(b);
    CHECK(close(merged.x, 10.0));
    CHECK(close(merged.y, 18.0));
    CHECK(close(merged.w, 10.0));
    CHECK(close(merged.h, 8.0));
    // An empty rect is the other one: the initial value craft_grid_bounds starts from.
    CHECK(a.merge(Rect{}).w == a.w);
}
