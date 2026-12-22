// The Liquid Texture Lab's rules: the panel's table, the knob's snap, the strip's name and
// files, the seam's next frame, and the live push's answer. Plain numbers, no window.

#include "doctest.h"

#include "render/liquid_lab_state.hpp"
#include "ui/liquid_lab_panel.hpp"

#include <ostream>
#include <string>

namespace lab = VoxelEngine::liquid_lab;
namespace panel = farlands::ui::liquid_lab_panel;

TEST_CASE("the panel has twenty-one sliders in three sections and three checks") {
    // The game's own count: nine shape rows, ten automaton rows, two ramp rows.
    CHECK(lab::kSliderCount == 21);
    CHECK(lab::kSectionCount == 3);
    // The sections cover every row, in order, with no gap and no overlap.
    int32_t covered = 0;
    for (int32_t i = 0; i < lab::kSectionCount; ++i) {
        CHECK(lab::kSections[i].first == covered);
        covered += lab::kSections[i].count;
    }
    CHECK(covered == lab::kSliderCount);
    CHECK(std::string(lab::kSections[0].title) == "Shape");
    CHECK(std::string(lab::kSections[2].title) == "Look");
    // The two switches and the loop row.
    CHECK(lab::kCheckCount == 2);
    CHECK(lab::kLoopCheckCount == 1);
    CHECK(std::string(lab::kLoopChecks[0].key) == "loop");
    // The three option buttons.
    CHECK(lab::kKernelCount == 4);
    CHECK(lab::kStyleCount == 3);
    CHECK(lab::kTargetCount == 3);
    CHECK(std::string(lab::kKernels[2]) == "warp");
}

TEST_CASE("a key names its row, and a key the panel does not hold is null") {
    const lab::SliderRow* resolution = lab::slider_by_key("resolution");
    CHECK(resolution != nullptr);
    CHECK(std::string(resolution->label) == "Resolution");
    CHECK(resolution->integral);
    CHECK(lab::slider_by_key("grain") != nullptr);
    CHECK(lab::slider_by_key("nothing") == nullptr);
    CHECK(lab::slider_by_key(nullptr) == nullptr);
    // The flat index is the panel's order: the first row is the resolution, the last is
    // the posterize.
    CHECK(std::string(lab::slider_at(0)->key) == "resolution");
    CHECK(std::string(lab::slider_at(lab::kSliderCount - 1)->key) == "posterize");
    CHECK(lab::slider_at(lab::kSliderCount) == nullptr);
    CHECK(lab::slider_at(-1) == nullptr);
}

TEST_CASE("a knob lands on its row's own marks, clamped to its range") {
    const lab::SliderRow* divisor = lab::slider_by_key("surface_divisor");
    // A 0.05 step from 1.0: 3.33 is 46.6 steps up, so it lands on the nearest mark, 3.35.
    CHECK(lab::snapped(*divisor, 3.33) == doctest::Approx(3.35));
    CHECK(lab::snapped(*divisor, 3.36) == doctest::Approx(3.35));
    // Past either end is the end.
    CHECK(lab::snapped(*divisor, 0.0) == doctest::Approx(1.0));
    CHECK(lab::snapped(*divisor, 99.0) == doctest::Approx(16.0));
    // An integral row lands on whole numbers.
    const lab::SliderRow* frames = lab::slider_by_key("frames");
    CHECK(lab::snapped(*frames, 32.4) == doctest::Approx(32.0));
    CHECK(lab::snapped(*frames, 32.6) == doctest::Approx(33.0));
    // A row that starts below zero snaps from its own low end.
    const lab::SliderRow* scroll = lab::slider_by_key("shift_rows");
    CHECK(lab::snapped(*scroll, -3.2) == doctest::Approx(-3.0));
}

TEST_CASE("a strip's name is trimmed, and an empty name is the game's fallback") {
    CHECK(lab::trimmed("  lava  ") == "lava");
    CHECK(lab::trimmed("") == "");
    CHECK(lab::save_base("") == "water_anim");
    CHECK(lab::save_base("   ") == "water_anim");
    CHECK(lab::save_base("  lava ") == "lava");
    // The two files a save writes: the pixels and the settings beside them.
    CHECK(lab::strip_path("lava", "rgba") == "user://liquids/lava.rgba");
    CHECK(lab::strip_path("lava", "json") == "user://liquids/lava.json");
    CHECK(lab::strip_path("lava", nullptr) == "user://liquids/lava");
}

TEST_CASE("a looping strip steps from its last frame to index 1, not 0") {
    // The seam rule: the last frame IS the first frame's image.
    CHECK(lab::next_frame(0, 32, true) == 1);
    CHECK(lab::next_frame(30, 32, true) == 31);
    CHECK(lab::next_frame(31, 32, true) == 1);
    // Not looping, the strip starts over at 0.
    CHECK(lab::next_frame(31, 32, false) == 0);
    // One frame is always frame 0, looped or not.
    CHECK(lab::next_frame(0, 1, true) == 0);
    CHECK(lab::next_frame(0, 0, true) == 0);
}

TEST_CASE("the live push needs the world's layer and the strip to be the same size") {
    CHECK(lab::live_fits(16, 16));
    CHECK_FALSE(lab::live_fits(32, 16));
    CHECK_FALSE(lab::live_fits(0, 16));
    CHECK(lab::live_answer(16, 16) ==
          "Live: the strip's 16 px goes into the world's 16 px layer");
    CHECK(lab::live_answer(32, 16) == "Live refused: the world's layer is 32 px, the strip is 16");
}

TEST_CASE("the panel fills the window less its margin, previews beside the rows") {
    const panel::Layout layout = panel::layout_of(1280.0f, 720.0f);
    // The shell is the window less the MarginContainer's 16 px, and the content
    // inside it the stylebox's 10 px.
    CHECK(layout.panel.x == doctest::Approx(16.0f));
    CHECK(layout.panel.y == doctest::Approx(16.0f));
    CHECK(layout.panel.w == doctest::Approx(1248.0f));
    CHECK(layout.panel.h == doctest::Approx(688.0f));
    CHECK(layout.content.x == doctest::Approx(26.0f));
    CHECK(layout.content.w == doctest::Approx(1228.0f));
    // The body splits 1.0 : 1.5 between the settings scroll and the preview column.
    CHECK(layout.settings.w == doctest::Approx((layout.body.w - 12.0f) * 0.4f));
    CHECK(layout.preview.w == doctest::Approx((layout.body.w - 12.0f) * 0.6f));
    CHECK(layout.preview.x > layout.settings.x + layout.settings.w);
    // Two settings columns inside the scroll, 14 px apart.
    CHECK(layout.column_w == doctest::Approx((layout.settings.w - 14.0f) * 0.5f));
    CHECK(layout.column_x[1] > layout.column_x[0]);
    // The previews sit inside the live panel: LIVE and TILED share a row, SHEET under.
    CHECK(layout.live_box.y == doctest::Approx(layout.tiled_box.y));
    CHECK(layout.sheet_box.y > layout.live_box.y + layout.live_box.h);
    CHECK(layout.live_box.x < layout.tiled_box.x);
    // Eight thumbnails, four across, two down, each 32 px.
    CHECK(lab::kThumbnails == 8);
    CHECK(layout.thumbs[0].w == doctest::Approx(32.0f));
    CHECK(layout.thumbs[4].x == doctest::Approx(layout.thumbs[0].x));
    CHECK(layout.thumbs[4].y > layout.thumbs[0].y);
    CHECK(layout.thumbs[3].x > layout.thumbs[0].x);
    // The status lines stack under the live panel, inside the preview column.
    CHECK(layout.status.y > layout.live_panel.y + layout.live_panel.h);
    CHECK(layout.world_label.y > layout.live_label.y);
    CHECK(layout.footer.y + layout.footer.h <= layout.content.y + layout.content.h + 0.01f);
}

TEST_CASE("the settings columns carry the game's own rows") {
    // Left: STYLE header, preset, seed row, SHAPE header, eight sliders, LOOP header,
    // the loop check and its window slider.
    CHECK(panel::kLeftRowCount == 15);
    CHECK(panel::kLeftRows[0].kind == panel::RowKind::kSection);
    CHECK(panel::kLeftRows[1].kind == panel::RowKind::kPreset);
    CHECK(panel::kLeftRows[2].kind == panel::RowKind::kSeed);
    CHECK(panel::kLeftRows[4].slider == 0);
    CHECK(panel::kLeftRows[11].slider == 7);
    CHECK(panel::kLeftRows[13].check == 2);
    CHECK(panel::kLeftRows[14].slider == 8);
    // Right: AUTOMATON header, kernel row, ten sliders, two checks, RAMP header,
    // the stops row and the two ramp sliders.
    CHECK(panel::kRightRowCount == 18);
    CHECK(panel::kRightRows[1].kind == panel::RowKind::kKernel);
    CHECK(panel::kRightRows[2].slider == 9);
    CHECK(panel::kRightRows[11].slider == 18);
    CHECK(panel::kRightRows[12].check == 0);
    CHECK(panel::kRightRows[13].check == 1);
    CHECK(panel::kRightRows[15].kind == panel::RowKind::kStops);
    CHECK(panel::kRightRows[16].slider == 19);
    CHECK(panel::kRightRows[17].slider == 20);
    // Every slider the table holds is placed exactly once across the two columns.
    int32_t placed = 0;
    for (int32_t i = 0; i < panel::kLeftRowCount; ++i) {
        if (panel::kLeftRows[i].kind == panel::RowKind::kSlider) ++placed;
    }
    for (int32_t i = 0; i < panel::kRightRowCount; ++i) {
        if (panel::kRightRows[i].kind == panel::RowKind::kSlider) ++placed;
    }
    CHECK(placed == lab::kSliderCount);
    // A column's rows stack with the 4 px separation and never overlap.
    const panel::ColumnRow* rows = panel::kLeftRows;
    float y = 0.0f;
    for (int32_t i = 0; i < panel::kLeftRowCount; ++i) {
        const panel::Placement r = panel::column_row_rect(0.0f, 100.0f, rows,
                                                          panel::kLeftRowCount, i);
        CHECK(r.y == doctest::Approx(y));
        y += panel::row_height(rows[i]) + panel::kColumnSep;
    }
}

TEST_CASE("a slider's knob and its value are the same rule read both ways") {
    const lab::SliderRow* coupling = lab::slider_by_key("flow_coupling");
    CHECK(panel::knob_fraction(*coupling, 0.0) == doctest::Approx(0.0f));
    CHECK(panel::knob_fraction(*coupling, 1.0) == doctest::Approx(1.0f));
    CHECK(panel::knob_fraction(*coupling, 0.5) == doctest::Approx(0.5f));
    // Past an end is the end, not a knob off the track.
    CHECK(panel::knob_fraction(*coupling, 2.0) == doctest::Approx(1.0f));
    // Halfway along the track is the row's own snap of the halfway value.
    CHECK(panel::value_at(*coupling, 0.5f) == doctest::Approx(0.5));
    CHECK(panel::value_at(*coupling, 0.333f) == doctest::Approx(0.33));
    // The label is the game's `String::num(value, 3)`: a fractional row always prints
    // three decimals, an integral one none.
    CHECK(panel::label_decimals(*coupling) == 3);
    CHECK(panel::label_decimals(*lab::slider_by_key("flow_gain")) == 3);
    CHECK(panel::label_decimals(*lab::slider_by_key("frames")) == 0);
}
