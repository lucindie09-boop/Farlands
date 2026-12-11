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

TEST_CASE("the panel puts three previews and eight thumbnails beside the rows") {
    const panel::Layout layout = panel::layout_of(0.0f, 0.0f, 640.0f, 360.0f, 1.0f);
    // The label column and the row pitch are the game's own units.
    CHECK(layout.label_w == doctest::Approx(140.0f));
    CHECK(layout.row_pitch == doctest::Approx(24.0f));
    // The two previews of the first row are side by side and do not overlap.
    CHECK(layout.previews[0].w == doctest::Approx(140.0f));
    CHECK(layout.previews[0].h == doctest::Approx(110.0f));
    CHECK(layout.previews[1].x > layout.previews[0].x + layout.previews[0].w);
    CHECK(layout.previews[1].y == doctest::Approx(layout.previews[0].y));
    // The sheet sits under them.
    CHECK(layout.previews[2].y > layout.previews[0].y + layout.previews[0].h);
    // Eight thumbnails, four across, two down, each 32 units.
    CHECK(lab::kThumbnails == 8);
    CHECK(layout.thumbs[0].w == doctest::Approx(32.0f));
    CHECK(layout.thumbs[4].x == doctest::Approx(layout.thumbs[0].x));
    CHECK(layout.thumbs[4].y > layout.thumbs[0].y);
    CHECK(layout.thumbs[3].x > layout.thumbs[0].x);
    // The rows' column ends before the previews begin.
    CHECK(layout.rows.x + layout.rows.w < layout.previews[0].x);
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
    // The label's decimals follow the step: a 0.001 row needs three.
    CHECK(panel::label_decimals(*coupling) == 2);
    CHECK(panel::label_decimals(*lab::slider_by_key("flow_gain")) == 3);
    CHECK(panel::label_decimals(*lab::slider_by_key("frames")) == 0);
}
