#include "doctest.h"

// The engine-free UI rules that had no test: the inventory screen's scrim/vignette/shadow
// maths (`ui/inventory_effects.hpp`), the settings page's unit constants
// (`ui/settings_geometry.hpp`), the first-person arm's skin-island uv
// (`ui/arm_sleeve_uv.hpp`), the screen-change curtain's falling pile
// (`ui/curtain_bodies.hpp`), and the settings page tables themselves
// (`ui/settings_table*.hpp`).

#include "ui/arm_sleeve_uv.hpp"
#include "ui/curtain_bodies.hpp"
#include "ui/inventory_effects.hpp"
#include "ui/settings_geometry.hpp"
#include "ui/settings_schema.hpp"
#include "ui/settings_table.hpp"

#include <cmath>
#include <cstdint>
#include <set>
#include <string>

namespace {

using farlands::ui::Row;
using farlands::ui::RowKind;

} // namespace

TEST_CASE("inventory effects: the vignette is the shader's smoothstep") {
    namespace fx = farlands::ui::inventory_effects;
    using doctest::Approx;
    // The frame's centre is radius 0: nothing.
    CHECK(fx::vignette_at(0.5f, 0.5f) == Approx(0.0f));
    // The middle of an edge is radius 1, inside the 0.62..1.05 band.
    CHECK(fx::vignette_at(0.0f, 0.5f) == Approx(0.2888f).epsilon(0.01));
    // A corner is past the band's end: the full 0.30.
    CHECK(fx::vignette_at(0.0f, 0.0f) == Approx(fx::kVignetteAlpha));
    CHECK(fx::vignette_at_radius(0.0f) == Approx(0.0f));
}

TEST_CASE("inventory effects: the shadow falls off over its blur") {
    namespace fx = farlands::ui::inventory_effects;
    using doctest::Approx;
    // A 100x50 panel at (0,0), dropped 10 px, blurred 20 px.
    const float inside = fx::shadow_at(50.0f, 25.0f + 10.0f, 0.0f, 0.0f, 100.0f, 50.0f, 10.0f,
                                       20.0f);
    CHECK(inside == Approx(fx::kShadowAlpha));
    const float far = fx::shadow_at(500.0f, 500.0f, 0.0f, 0.0f, 100.0f, 50.0f, 10.0f, 20.0f);
    CHECK(far == Approx(0.0f));
    // Just outside the box's edge, inside the blur: between the two.
    const float edge = fx::shadow_at(105.0f, 35.0f, 0.0f, 0.0f, 100.0f, 50.0f, 10.0f, 20.0f);
    CHECK(edge > 0.0f);
    CHECK(edge < fx::kShadowAlpha);
    // The drop moves the shadow's centre down: at the same distance outside the panel's
    // top and bottom edges, the bottom side is nearer the dropped box and reads darker.
    const float above = fx::shadow_at(50.0f, -5.0f, 0.0f, 0.0f, 100.0f, 50.0f, 10.0f, 20.0f);
    const float below = fx::shadow_at(50.0f, 65.0f, 0.0f, 0.0f, 100.0f, 50.0f, 10.0f, 20.0f);
    CHECK(above > 0.0f);
    CHECK(below > above);
    // A zero blur is a hard edge: full alpha on the box, none off it.
    CHECK(fx::shadow_at(50.0f, 35.0f, 0.0f, 0.0f, 100.0f, 50.0f, 10.0f, 0.0f) ==
          Approx(fx::kShadowAlpha));
    CHECK(fx::shadow_at(500.0f, 500.0f, 0.0f, 0.0f, 100.0f, 50.0f, 10.0f, 0.0f) ==
          Approx(0.0f));
}

TEST_CASE("inventory effects: the alpha byte rounds, and clamps") {
    namespace fx = farlands::ui::inventory_effects;
    CHECK(fx::alpha_byte(0.0f) == 0);
    CHECK(fx::alpha_byte(0.5f) == 128);   // 0.5 * 255 + 0.5 rounds up, not truncates
    CHECK(fx::alpha_byte(1.0f) == 255);
    CHECK(fx::alpha_byte(2.0f) == 255);
    CHECK(fx::alpha_byte(-1.0f) == 0);
}

TEST_CASE("settings geometry: the game's two-column grid, as numbers") {
    namespace g = farlands::ui::geometry;
    CHECK(g::kRowH == doctest::Approx(20.0f));
    CHECK(g::kRowAdvance == doctest::Approx(24.0f));
    CHECK(g::kOptionW == doctest::Approx(150.0f));
    CHECK(g::kResetW == doctest::Approx(20.0f));
    CHECK(g::kOptionGap == doctest::Approx(2.0f));
    // A cell is the option, the reset and their gap: 172 units.
    CHECK(g::kCellW == doctest::Approx(172.0f));
    // Two cells and the column gap: 352, centred in the 400-unit box by 24 a side.
    CHECK(g::kColGap == doctest::Approx(8.0f));
    CHECK(g::kGridW == doctest::Approx(352.0f));
    CHECK(g::kGridInset == doctest::Approx(24.0f));
    CHECK(g::kPanelW == doctest::Approx(400.0f));
    CHECK(g::kSearchW == doctest::Approx(172.5f));
    CHECK(g::kButtonW == doctest::Approx(200.0f));
    CHECK(g::kScrollbarW == doctest::Approx(6.0f));
}

TEST_CASE("arm sleeve uv: each face names its island, V mirrored on the sides") {
    namespace sleeve = farlands::ui::arm_sleeve;
    using doctest::Approx;
    // Face 0 is +X, the arm's right side: island {40,20,4,12}, V flipped.
    const sleeve::FaceUv right = sleeve::face_uv(0, 64);
    CHECK(right.u0 == Approx(40.0f / 64.0f));
    CHECK(right.u1 == Approx(44.0f / 64.0f));
    CHECK(right.v0 == Approx(32.0f / 64.0f));  // flipped: the island's bottom first
    CHECK(right.v1 == Approx(20.0f / 64.0f));
    // Face 4 is +Z, the shoulder end: the bottom island, NOT flipped (the ends swapped).
    const sleeve::FaceUv shoulder = sleeve::face_uv(4, 64);
    CHECK(shoulder.u0 == Approx(47.0f / 64.0f));
    CHECK(shoulder.v0 == Approx(16.0f / 64.0f));
    CHECK(shoulder.v1 == Approx(20.0f / 64.0f));
    // Face 5 is -Z, the hand end: the top island.
    const sleeve::FaceUv hand = sleeve::face_uv(5, 64);
    CHECK(hand.u0 == Approx(44.0f / 64.0f));
    CHECK(hand.v0 == Approx(16.0f / 64.0f));
    // An HD skin stretches the islands, not the uv: the same fractions at 128.
    const sleeve::FaceUv hd = sleeve::face_uv(0, 128);
    CHECK(hd.u0 == Approx(right.u0));
    CHECK(hd.u1 - hd.u0 == Approx(right.u1 - right.u0));
    CHECK(hd.v0 == Approx(right.v0));
    // atlas_size 0 falls back to the 64 layout.
    const sleeve::FaceUv fallback = sleeve::face_uv(0, 0);
    CHECK(fallback.u0 == Approx(right.u0));
    // Every face answers a real island inside the 64 layout.
    for (int i = 0; i < 6; ++i) {
        const sleeve::FaceUv uv = sleeve::face_uv(i, 64);
        CHECK(uv.u0 >= 0.0f);
        CHECK(uv.u1 <= 1.0f);
        CHECK(uv.v0 >= 0.0f);
        CHECK(uv.v1 <= 1.0f);
        CHECK(uv.u1 > uv.u0);
        CHECK(uv.v1 != uv.v0);
    }
}

TEST_CASE("curtain bodies: the pile lands, settles and reports covered") {
    namespace fall = farlands::ui::curtain;
    fall::BodySim sim;
    fall::build_bodies(sim, 1200.0, 800.0, 7u);
    // 1200/12 = 100 a side; 800 needs 8 rows, plus the game's one extra = 9 rows of 12.
    CHECK(sim.side == doctest::Approx(100.0));
    CHECK(sim.count == 9 * fall::kColumns);
    // The same seed builds the same sheet: a run's picture can be compared.
    fall::BodySim again;
    fall::build_bodies(again, 1200.0, 800.0, 7u);
    CHECK(again.blocks[0].x == doctest::Approx(sim.blocks[0].x));
    CHECK(again.blocks[0].y == doctest::Approx(sim.blocks[0].y));
    CHECK(again.blocks[0].vy == doctest::Approx(sim.blocks[0].vy));
    // Every square's centre starts above the screen's top edge (the sheet can reach a few
    // pixels in; its centre cannot).
    for (int32_t i = 0; i < sim.count; ++i) {
        CHECK(sim.blocks[i].y < 0.0);
        CHECK_FALSE(sim.blocks[i].frozen);
    }
    // Twenty seconds of steps: the fuse (4 s) guarantees covered, and the pile has long
    // since landed -- nothing sinks through the floor or NaNs out of the solve.
    for (int step = 0; step < 1200; ++step) fall::step_bodies(sim, 1.0 / 60.0);
    CHECK(sim.covered);
    for (int32_t i = 0; i < sim.count; ++i) {
        CHECK(std::isfinite(sim.blocks[i].x));
        CHECK(std::isfinite(sim.blocks[i].y));
        CHECK(sim.blocks[i].y <= sim.height);
    }
    // The game's identical metric can leave the pile's top resting row a fraction of a
    // cell above the screen's edge, so `filled` may sit under kCoverFill; coverage then
    // completes on the 4 s fuse, exactly as ui_block_curtain_measure.cpp does.
    CHECK(sim.filled > 0.8);
    // The seal: the drawn squares swell until the coverage read calls the wall exact, or
    // the hold fuse does it. Either way the lattice takes over within a few seconds.
    fall::freeze_bodies(sim);
    bool sealed = false;
    for (int step = 0; step < 600 && !sealed; ++step) {
        sealed = fall::step_seal(sim, 1.0 / 60.0);
    }
    CHECK(sealed);
    CHECK(sim.draw_scale > fall::kBodyDrawScale);
}

TEST_CASE("settings tables: every row is well-formed and every key is unique") {
    namespace table = farlands::ui::table;
    CHECK(table::kPageCount == 6);
    std::set<std::string> keys;
    size_t rows_seen = 0;
    for (size_t p = 0; p < table::kPageCount; ++p) {
        const table::Page& page = table::kPages[p];
        CHECK_FALSE(page.title.empty());
        CHECK(page.sections != nullptr);
        CHECK(page.section_count > 0);
        CHECK(table::page_row_count(page) > 0);
        for (size_t s = 0; s < page.section_count; ++s) {
            const farlands::ui::Section& section = page.sections[s];
            CHECK(section.rows != nullptr);
            CHECK(section.row_count > 0);
            for (size_t r = 0; r < section.row_count; ++r) {
                const Row& row = section.rows[r];
                ++rows_seen;
                CHECK_FALSE(row.key.empty());
                CHECK_FALSE(row.label.empty());
                const std::string path = farlands::ui::cfg_path(section.cfg_section, row.key);
                CHECK(keys.insert(path).second);  // a duplicate is a settings.cfg collision
                switch (row.kind) {
                    case RowKind::kSlider:
                        CHECK(row.min_value < row.max_value);
                        CHECK(row.default_number >= row.min_value);
                        CHECK(row.default_number <= row.max_value);
                        break;
                    case RowKind::kChoice:
                        CHECK(row.options > 0);
                        CHECK(row.default_choice >= 0);
                        CHECK(row.default_choice < row.options);
                        break;
                    case RowKind::kToggle:
                    case RowKind::kColour:
                    case RowKind::kAction:
                        break;
                }
            }
        }
        // page_row walks the flattened order and stops at the end.
        CHECK(table::page_row(page, 0) != nullptr);
        CHECK(table::page_row(page, table::page_row_count(page)) == nullptr);
    }
    CHECK(rows_seen > 50);  // the game's pages are dozens of rows, not a handful
}
