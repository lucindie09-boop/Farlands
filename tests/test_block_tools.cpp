// The block tools' rules: the wand's anchor and its clicks, the maker's preview and gallery, the
// icon's size and sheet, the painter's texel grid, and the maker page's rows. Plain numbers, no
// window and no device.

#include "doctest.h"

#include "render/block_icon_math.hpp"
#include "render/block_preview_math.hpp"
#include "render/block_uv_overlay.hpp"
#include "render/wand_ghost.hpp"
#include "ui/block_maker_page.hpp"

#include <cstring>

namespace ghost = VoxelEngine::wand_ghost;
namespace preview = VoxelEngine::block_preview;
namespace icon = VoxelEngine::block_icon;
namespace uv = VoxelEngine::block_uv;
namespace maker = farlands::ui::block_maker;

TEST_CASE("the ghost stands on the cell a block would fill") {
    // A ray that hit the top of the block at 3,65,7: the ghost goes on top of it, at 3,66,7.
    const ghost::Cell hit{3, 65, 7};
    const ghost::Cell up = ghost::anchor_from_hit(hit, 0, 1, 0);
    CHECK(up.x == 3);
    CHECK(up.y == 66);
    CHECK(up.z == 7);
    // A side hit moves the anchor sideways, and a hit from below moves it down.
    const ghost::Cell side = ghost::anchor_from_hit(hit, -1, 0, 0);
    CHECK(side.x == 2);
    CHECK(side.y == 65);
    const ghost::Cell below = ghost::anchor_from_hit(hit, 0, -1, 0);
    CHECK(below.y == 64);
}

TEST_CASE("the outline is one cell past the plan's far corner") {
    const ghost::Cell max{9, 70, 11};
    const ghost::Cell out = ghost::outline_max(max);
    CHECK(out.x == 10);
    CHECK(out.y == 71);
    CHECK(out.z == 12);
}

TEST_CASE("a plan's cell count is its three spans multiplied") {
    CHECK(ghost::cells_of({0, 0, 0}, {6, 6, 4}) == 245);
    CHECK(ghost::cells_of({0, 0, 0}, {0, 0, 0}) == 1);
    // Corners the wrong way round cover nothing.
    CHECK(ghost::cells_of({5, 5, 5}, {0, 0, 0}) == 0);
}

TEST_CASE("the wand's clicks answer the game's four signals") {
    // No ghost: middle opens the menu, right anchors, left and Escape do nothing.
    CHECK(ghost::answer_for(ghost::Button::kMiddle, false, false) == ghost::Answer::kOpenMenu);
    CHECK(ghost::answer_for(ghost::Button::kRight, false, false) == ghost::Answer::kAnchor);
    CHECK(ghost::answer_for(ghost::Button::kLeft, false, false) == ghost::Answer::kNothing);
    CHECK(ghost::answer_for(ghost::Button::kEscape, false, false) == ghost::Answer::kNothing);
    // With a ghost: right moves it, left places it, Escape drops it.
    CHECK(ghost::answer_for(ghost::Button::kRight, true, false) == ghost::Answer::kMove);
    CHECK(ghost::answer_for(ghost::Button::kLeft, true, false) == ghost::Answer::kPlace);
    CHECK(ghost::answer_for(ghost::Button::kEscape, true, false) == ghost::Answer::kCancel);
    // The menu owns every click while it is open, ghost or not.
    CHECK(ghost::answer_for(ghost::Button::kLeft, true, true) == ghost::Answer::kNothing);
    CHECK(ghost::answer_for(ghost::Button::kMiddle, false, true) == ghost::Answer::kNothing);
}

TEST_CASE("a drag turns the cube and cannot turn it over") {
    preview::Orbit start;
    const preview::Orbit turned = preview::drag(start, 100.0, 0.0);
    CHECK(turned.yaw == 40.0);
    CHECK(turned.pitch == 0.0);
    // The yaw wraps into 0..360 rather than growing: 350 plus a 50-pixel drag is 370, which is 10.
    preview::Orbit late;
    late.yaw = 350.0;
    CHECK(preview::drag(late, 50.0, 0.0).yaw == 10.0);
    // And a drag the other way past zero comes back round the top.
    preview::Orbit back;
    back.yaw = 10.0;
    CHECK(preview::drag(back, -30.0, 0.0).yaw == 358.0);
    // The pitch stops at the limit, both ways.
    CHECK(preview::drag(start, 0.0, 1000.0).pitch == preview::kPitchLimit);
    CHECK(preview::drag(start, 0.0, -1000.0).pitch == -preview::kPitchLimit);
}

TEST_CASE("the zoom is held between the game's two ends") {
    CHECK(preview::zoom(12.0, -4.0) == preview::kZoomMin);
    CHECK(preview::zoom(40.0, 4.0) == preview::kZoomMax);
    CHECK(preview::zoom(20.0, 4.0) == 21.0);
    CHECK(preview::zoom(20.0, -4.0) == 19.0);
}

TEST_CASE("a face's uv falls on one of sixteen texels") {
    CHECK(preview::texel_of(0.0) == 0);
    CHECK(preview::texel_of(0.5) == 8);
    CHECK(preview::texel_of(0.99) == 15);
    // The far edge is the last texel, not a seventeenth.
    CHECK(preview::texel_of(1.0) == 15);
    CHECK(preview::texel_of(-0.2) == 0);
}

TEST_CASE("the gallery lays its tiles out by columns") {
    const preview::Cell cell = preview::gallery_cell(5, 4, 24, 4);
    CHECK(cell.x == 28);
    CHECK(cell.y == 28);
    const preview::Cell first = preview::gallery_cell(0, 4, 24, 4);
    CHECK(first.x == 0);
    CHECK(first.y == 0);
    // A page narrower than one tile still shows one column.
    CHECK(preview::gallery_columns(100, 24, 4) == 3);
    CHECK(preview::gallery_columns(10, 24, 4) == 1);
    CHECK(preview::gallery_columns(0, 24, 4) == 1);
}

TEST_CASE("an icon is 192 pixels and divides every slot it is drawn into") {
    CHECK(icon::kIconSize == 192);
    for (const int32_t slot : icon::kSlotSizes) {
        CHECK(icon::kIconSize % slot == 0);
    }
}

TEST_CASE("the icon sheet is a grid of 192-pixel cells") {
    const icon::Sheet sheet = icon::sheet_for(12, 4);
    CHECK(sheet.columns == 4);
    CHECK(sheet.rows == 3);
    CHECK(sheet.width == 768);
    CHECK(sheet.height == 576);
    // Fewer icons than columns: the sheet is as wide as the icons on it.
    const icon::Sheet three = icon::sheet_for(3, 8);
    CHECK(three.columns == 3);
    CHECK(three.rows == 1);
    // No icons, no sheet.
    const icon::Sheet none = icon::sheet_for(0, 4);
    CHECK(none.columns == 0);
    CHECK(none.width == 0);
    // A cell is a column and a row from the top left.
    CHECK(icon::sheet_column(5, sheet) == 1);
    CHECK(icon::sheet_row(5, sheet) == 1);
    CHECK(icon::sheet_column(11, sheet) == 3);
    CHECK(icon::sheet_row(11, sheet) == 2);
}

TEST_CASE("the icon's turn is one turn a period") {
    CHECK(icon::turn_degrees(1.0, 4.0) == 90.0);
    CHECK(icon::turn_degrees(0.5, 4.0) == 45.0);
    CHECK(icon::turn_degrees(4.0, 4.0) == 0.0);
    // A period of zero is a still icon, not a division by zero.
    CHECK(icon::turn_degrees(3.0, 0.0) == 0.0);
}

TEST_CASE("a cube's three faces take the world's own shades") {
    CHECK(icon::face_shade(icon::Face::kTop) == 1.0f);
    CHECK(icon::face_shade(icon::Face::kLeft) == 0.8f);
    CHECK(icon::face_shade(icon::Face::kRight) == 0.6f);
}

TEST_CASE("a block with no texture falls back to a colour from its name") {
    const icon::Rgb red = icon::fallback_colour(0);
    CHECK(red.r > red.g);
    CHECK(red.r > red.b);
    CHECK(red.r > 0.8f);
    // Two names a third of the wheel apart are two colours.
    const icon::Rgb green = icon::fallback_colour(120);
    CHECK(green.g > green.r);
    const icon::Rgb blue = icon::fallback_colour(200);
    CHECK(blue.b > blue.r);
}

TEST_CASE("the atlas layer is the block's top face") {
    const int faces[6] = {4, 4, 7, 1, 4, 4};
    CHECK(icon::atlas_layer_of(faces) == 7);
    CHECK(icon::atlas_layer_of(nullptr) == 0);
}

TEST_CASE("the texel grid has a line at every sixteenth and at both edges") {
    CHECK(uv::line_count(16) == 17);
    CHECK(uv::line_position(0, 16) == 0.0);
    CHECK(uv::line_position(8, 16) == 0.5);
    CHECK(uv::line_position(16, 16) == 1.0);
    // A count past the last line is the far edge, not a u beyond the face.
    CHECK(uv::line_position(40, 16) == 1.0);
}

TEST_CASE("a point's distance to the nearest line is in texels") {
    // 0.5 is exactly a line: eight sixteenths.
    CHECK(uv::distance_to_line(0.5, 16) == 0.0);
    CHECK(uv::distance_to_line(0.0, 16) == 0.0);
    // 0.2 is a fifth of a texel past the third line.
    const double near = uv::distance_to_line(0.2, 16);
    CHECK(near > 0.19);
    CHECK(near < 0.21);
    // The middle of a texel is half a texel from either line.
    const double middle = uv::distance_to_line(0.03125, 16);
    CHECK(middle > 0.49);
    CHECK(middle < 0.51);
}

TEST_CASE("a line fades out over its own width") {
    CHECK(uv::line_alpha(0.0, 0.05) == 1.0);
    CHECK(uv::line_alpha(0.05, 0.05) == 0.0);
    CHECK(uv::line_alpha(0.5, 0.05) == 0.0);
    // Half way across the width the smoothstep is half.
    CHECK(uv::line_alpha(0.025, 0.05) == 0.5);
    // A width nobody measured yet keeps the line visible.
    CHECK(uv::line_alpha(0.2, 0.0) == 1.0);
}

TEST_CASE("the line's width comes from the face's own scale") {
    const double width = uv::width_from_derivative(0.01);
    CHECK(width > 0.0149);
    CHECK(width < 0.0151);
    // A face with no derivative still has a width, so the grid does not vanish.
    CHECK(uv::width_from_derivative(0.0) == 0.0001);
}

TEST_CASE("the maker page has its seven rows and each answers its own kind") {
    CHECK(maker::kRowCount == 7);
    const maker::Row* table = maker::rows();
    CHECK(std::strcmp(table[0].key, "maker_tool") == 0);
    CHECK(std::strcmp(table[6].key, "maker_load") == 0);
    // Every key is distinct, which is what makes a key an address.
    for (int32_t i = 0; i < maker::kRowCount; ++i) {
        for (int32_t j = i + 1; j < maker::kRowCount; ++j) {
            CHECK(std::strcmp(table[i].key, table[j].key) != 0);
        }
    }
    const maker::Row* noise = maker::row_for("maker_noise");
    CHECK(noise != nullptr);
    CHECK(noise->min == 0.0);
    CHECK(noise->max == 100.0);
    CHECK(maker::row_for("maker_nothing") == nullptr);
    CHECK(maker::row_for(nullptr) == nullptr);
}

TEST_CASE("a maker row's click answers what the page does with it") {
    CHECK(maker::answer_for("maker_tool") == maker::Answer::kSetTool);
    CHECK(maker::answer_for("maker_colour") == maker::Answer::kSetColour);
    CHECK(maker::answer_for("maker_noise") == maker::Answer::kSetNoise);
    CHECK(maker::answer_for("maker_uv") == maker::Answer::kToggleGrid);
    CHECK(maker::answer_for("maker_undo") == maker::Answer::kUndo);
    CHECK(maker::answer_for("maker_save") == maker::Answer::kSave);
    CHECK(maker::answer_for("maker_load") == maker::Answer::kLoad);
    CHECK(maker::answer_for("maker_nothing") == maker::Answer::kNone);
}

TEST_CASE("the tool row names the three tools and holds its range") {
    CHECK(std::strcmp(maker::tool_name(0.0), "draw") == 0);
    CHECK(std::strcmp(maker::tool_name(1.0), "fill") == 0);
    CHECK(std::strcmp(maker::tool_name(2.0), "box") == 0);
    // A value past the range is the end of it, which is what a slider does.
    CHECK(std::strcmp(maker::tool_name(7.0), "box") == 0);
    CHECK(std::strcmp(maker::tool_name(-1.0), "draw") == 0);
}

TEST_CASE("the maker's gallery fits as many tiles as the page holds") {
    CHECK(maker::gallery_columns(100) == 3);
    CHECK(maker::gallery_columns(10) == 1);
    CHECK(maker::gallery_columns(0) == 1);
}
