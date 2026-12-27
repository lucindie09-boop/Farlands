// The nine-slice rule: corners kept, edges stretched, centre filled, and the caps never
// crossing at any size. See src/ui/ui_art.hpp.

#include "ui/ui_art.hpp"

#include "doctest.h"

using farlands::ui::art::Caps;
using farlands::ui::art::Cells;
using farlands::ui::art::clamp_caps;
using farlands::ui::art::nine_slice;
using farlands::ui::art::Rect;

namespace {

float area(const Rect& r) { return r.w * r.h; }

float total_area(const Cells& cells) {
    float sum = area(cells.centre);
    for (const Rect& corner : cells.corners) sum += area(corner);
    for (const Rect& edge : cells.edges) sum += area(edge);
    return sum;
}

} // namespace

TEST_CASE("the caps are the game's own numbers") {
    // The caps the shipped art was drawn against, kept in src/ui/ui_art.hpp; a change
    // there is a change here, and this test is where that shows.
    CHECK(farlands::ui::art::kButtonCap == 4.0f);
    CHECK(farlands::ui::art::kPanelCap == 4.0f);
    CHECK(farlands::ui::art::kSliderCap == 4.0f);
    CHECK(farlands::ui::art::kTooltipCap == 2.0f);
}

TEST_CASE("a button at 1x keeps four pixels a side and stretches the middle") {
    const Rect rect{10.0f, 20.0f, 200.0f, 20.0f};
    const Cells cells = nine_slice(rect, farlands::ui::art::kButtonCap);
    // Corners are the cap in both directions.
    CHECK(cells.corners[0].w == 4.0f);
    CHECK(cells.corners[0].h == 4.0f);
    CHECK(cells.corners[0].x == 10.0f);
    CHECK(cells.corners[3].x == 10.0f + 200.0f - 4.0f);
    CHECK(cells.corners[3].y == 20.0f + 20.0f - 4.0f);
    // The top edge stretches to 200 - 4 - 4, the side edges to 20 - 4 - 4.
    CHECK(cells.edges[0].w == 192.0f);
    CHECK(cells.edges[0].h == 4.0f);
    CHECK(cells.edges[3].h == 12.0f);
    CHECK(cells.centre.w == 192.0f);
    CHECK(cells.centre.h == 12.0f);
    CHECK(cells.centre.x == 14.0f);
    CHECK(cells.centre.y == 24.0f);
    // The nine cells tile the rectangle exactly: no gap, no overlap.
    CHECK(total_area(cells) == doctest::Approx(rect.w * rect.h));
}

TEST_CASE("a panel at 2x uses twice the cap") {
    const Rect rect{0.0f, 0.0f, 64.0f, 64.0f};
    const Cells cells = nine_slice(rect, farlands::ui::art::kPanelCap * 2.0f);
    CHECK(cells.corners[0].w == 8.0f);
    CHECK(cells.centre.w == 48.0f);
    CHECK(cells.centre.h == 48.0f);
    CHECK(total_area(cells) == doctest::Approx(64.0f * 64.0f));
}

TEST_CASE("a rectangle smaller than its caps keeps half a side each") {
    const Rect tiny{0.0f, 0.0f, 3.0f, 5.0f};
    const Caps caps = clamp_caps(tiny, 4.0f);
    CHECK(caps.left == 1.5f);
    CHECK(caps.right == 1.5f);
    CHECK(caps.top == 2.5f);
    CHECK(caps.bottom == 2.5f);
    const Cells cells = nine_slice(tiny, 4.0f);
    CHECK(cells.centre.w == 0.0f);
    CHECK(cells.centre.h == 0.0f);
    CHECK(total_area(cells) == doctest::Approx(3.0f * 5.0f));
}

TEST_CASE("an empty rectangle is nine empty cells, never a negative one") {
    const Rect none{5.0f, 5.0f, 0.0f, -2.0f};
    const Cells cells = nine_slice(none, 4.0f);
    CHECK(cells.centre.w == 0.0f);
    CHECK(cells.centre.h == 0.0f);
    for (const Rect& corner : cells.corners) {
        CHECK(corner.w >= 0.0f);
        CHECK(corner.h >= 0.0f);
    }
    for (const Rect& edge : cells.edges) {
        CHECK(edge.w >= 0.0f);
        CHECK(edge.h >= 0.0f);
    }
}
