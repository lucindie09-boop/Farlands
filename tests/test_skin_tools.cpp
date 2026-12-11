// The skin painter's grid and the skin maker's page: the rules' numbers, printed with no window.
// Plain numbers, no window and no file.

#include "doctest.h"

#include "render/skin_uv_overlay.hpp"
#include "ui/skin_maker_page.hpp"

#include <ostream>
#include <string>

namespace uv = VoxelEngine::skin_uv;
namespace page = farlands::ui::skin_maker;

TEST_CASE("the skin grid has a line at every texel edge") {
    // 64 cells, so 65 lines: 0.0 and 1.0 are both lines.
    CHECK(uv::kCells == 64);
    CHECK(uv::line_count(64) == 65);
    CHECK(uv::line_position(0, 64) == 0.0);
    CHECK(uv::line_position(32, 64) == 0.5);
    CHECK(uv::line_position(64, 64) == 1.0);
    // A count past the last line answers the far edge, not a u beyond the atlas.
    CHECK(uv::line_position(65, 64) == 1.0);
    CHECK(uv::line_position(-3, 64) == 0.0);
    CHECK(uv::line_count(0) == 1);
}

TEST_CASE("a point on a line is zero from it and the middle of a texel is a half") {
    // 0.125 is exactly the eighth line of sixty-four.
    CHECK(uv::distance_to_line(0.125, 64) == 0.0);
    // Half a texel past it: the shader's own `abs(fract(uv - 0.5) - 0.5)`.
    CHECK(uv::distance_to_line(0.125 + 0.5 / 64.0, 64) == doctest::Approx(0.5));
    CHECK(uv::distance_to_line(0.0, 64) == 0.0);
    CHECK(uv::distance_to_line(1.0, 64) == 0.0);
    // No cells is no grid, and a distance of zero rather than a division.
    CHECK(uv::distance_to_line(0.3, 0) == 0.0);
}

TEST_CASE("a line is full strength on its centre and gone past its width") {
    CHECK(uv::line_alpha(0.0, 0.75) == 1.0);
    CHECK(uv::line_alpha(0.75, 0.75) == 0.0);
    CHECK(uv::line_alpha(2.0, 0.75) == 0.0);
    // Two thirds across the width: the smoothstep's own value, 1 - 0.7407 = 0.259259...
    CHECK(uv::line_alpha(0.5, 0.75) == doctest::Approx(0.259259259).epsilon(0.0001));
    // A width nothing has measured yet still draws the line.
    CHECK(uv::line_alpha(0.4, 0.0) == 1.0);
}

TEST_CASE("the line's width comes from the pixel the face covers") {
    // A face 8 texels wide drawn 128 pixels across: one pixel is 1/128 of the atlas, which is
    // half a texel, and the shader's 1.5 px thickness makes the line 0.75 texels wide.
    CHECK(uv::width_from_derivative(1.0 / 128.0, 64) == doctest::Approx(0.75));
    // A zero derivative would divide by zero; the floor keeps the line visible.
    CHECK(uv::width_from_derivative(0.0, 64) == doctest::Approx(0.0001));
    CHECK(uv::width_from_derivative(1.0 / 128.0, 64, 3.0) == doctest::Approx(1.5));
}

TEST_CASE("a uv names its cell, and a uv on the edge is the last cell") {
    const uv::Cell head = uv::cell_of(0.125, 0.125);
    CHECK(head.x == 8);
    CHECK(head.y == 8);
    const uv::Cell last = uv::cell_of(0.99, 0.99);
    CHECK(last.x == 63);
    CHECK(last.y == 63);
    // Exactly 1.0 is the atlas's own edge: the last cell, not a sixty-fifth.
    const uv::Cell edge = uv::cell_of(1.0, 1.0);
    CHECK(edge.x == 63);
    CHECK(edge.y == 63);
    const uv::Cell under = uv::cell_of(-0.5, -0.5);
    CHECK(under.x == 0);
    CHECK(under.y == 0);
    // The cell's own index, row by row.
    CHECK(uv::texel_index(head) == 8 * 64 + 8);
}

TEST_CASE("a face's local uv is the atlas uv the grid is measured in") {
    // The head's front face is the rect at 8,8 of 8x8 texels.
    CHECK(uv::atlas_u(farlands::skin::kHeadFront, 0.0) == doctest::Approx(0.125));
    CHECK(uv::atlas_v(farlands::skin::kHeadFront, 0.0) == doctest::Approx(0.125));
    CHECK(uv::atlas_u(farlands::skin::kHeadFront, 1.0) == doctest::Approx(0.25));
    CHECK(uv::atlas_v(farlands::skin::kHeadFront, 1.0) == doctest::Approx(0.25));
    // The body's front is 8 wide and 12 tall, so its own middle is not the head's.
    CHECK(uv::atlas_u(farlands::skin::kBodyFront, 0.5) == doctest::Approx(24.0 / 64.0));
    CHECK(uv::atlas_v(farlands::skin::kBodyFront, 0.5) == doctest::Approx(26.0 / 64.0));
}

TEST_CASE("a cell names the part of the body it paints") {
    CHECK(std::string(uv::region_of(8, 8)) == "head");
    CHECK(std::string(uv::region_of(8, 0)) == "head top");
    CHECK(std::string(uv::region_of(20, 20)) == "body");
    CHECK(std::string(uv::region_of(44, 20)) == "arm");
    CHECK(std::string(uv::region_of(4, 20)) == "leg");
    // The atlas has room for faces V1's box body does not draw.
    CHECK(std::string(uv::region_of(32, 32)) == "unpainted");
    CHECK(std::string(uv::region_of(0, 0)) == "unpainted");
}

TEST_CASE("the skin page has its seven rows and each answers its own kind") {
    CHECK(page::kRowCount == 7);
    const page::Row* table = page::rows();
    CHECK(std::string(table[0].key) == "skin_colour");
    CHECK(std::string(table[6].key) == "skin_exit");
    // The grid opens on, and dark mode off, which is the game's own default.
    CHECK(page::row_for("skin_grid")->value == 1.0);
    CHECK(page::row_for("skin_dark")->value == 0.0);
    CHECK(page::row_for("skin_nothing") == nullptr);
    CHECK(page::row_for(nullptr) == nullptr);

    CHECK(page::answer_for("skin_colour") == page::Answer::kSetColour);
    CHECK(page::answer_for("skin_grid") == page::Answer::kToggleGrid);
    CHECK(page::answer_for("skin_dark") == page::Answer::kToggleDark);
    CHECK(page::answer_for("skin_undo") == page::Answer::kUndo);
    CHECK(page::answer_for("skin_save") == page::Answer::kSave);
    CHECK(page::answer_for("skin_load") == page::Answer::kLoad);
    CHECK(page::answer_for("skin_exit") == page::Answer::kExit);
    CHECK(page::answer_for("skin_nothing") == page::Answer::kNone);
}

TEST_CASE("the picker offers eight swatches and the gallery a column a tile") {
    CHECK(page::kSwatchCount == 8);
    const page::Swatch* table = page::swatches();
    CHECK(std::string(table[0].name) == "white");
    CHECK(table[0].r == 255);
    // The skin palette's own tone is one of them, so a painter starts from the body's colour.
    const page::Swatch* skin = page::swatch_for("skin");
    CHECK(skin != nullptr);
    CHECK(skin->r == 188);
    CHECK(skin->g == 152);
    CHECK(skin->b == 120);
    CHECK(page::swatch_for("nope") == nullptr);

    // 320 units of body: eleven 24-unit tiles with a 4-unit gap, and never zero.
    CHECK(page::gallery_columns(320) == 11);
    CHECK(page::gallery_columns(0) == 1);
    CHECK(page::gallery_columns(20) == 1);
}

TEST_CASE("a gallery tile loads a saved skin and refuses a name it does not hold") {
    const char* saved[] = {"skin", "myskin"};
    CHECK(page::pick_of("myskin", saved, 2) == page::Pick::kLoad);
    CHECK(page::pick_of("nope", saved, 2) == page::Pick::kMissing);
    CHECK(page::pick_of(nullptr, saved, 2) == page::Pick::kMissing);
    CHECK(page::pick_of("skin", saved, 0) == page::Pick::kMissing);
}
