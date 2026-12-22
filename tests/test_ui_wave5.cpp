// The five UI rules brief 40 ports -- the compass, the tooltip's box, the curtain lattice, the
// shatter's motion and the title's wind -- plus the reticle card's shape and signature. Plain
// numbers, no window: each case pins the number that would otherwise be a screenshot claim.

#include "doctest.h"

#include "render/crosshair_preview.hpp"
#include "render/crosshair_shape.hpp"
#include "ui/compass_math.hpp"
#include "ui/curtain_math.hpp"
#include "ui/shatter_motion.hpp"
#include "ui/title_wind.hpp"
#include "ui/tooltip_box.hpp"

#include <cmath>
#include <cstring>

namespace {

bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

}  // namespace

TEST_CASE("the compass rounds a bearing to eight letters") {
    using farlands::ui::compass::letter_for_bearing;
    CHECK(std::strcmp(letter_for_bearing(0.0), "N") == 0);
    CHECK(std::strcmp(letter_for_bearing(22.4), "N") == 0);
    CHECK(std::strcmp(letter_for_bearing(22.5), "NE") == 0);
    CHECK(std::strcmp(letter_for_bearing(90.0), "E") == 0);
    CHECK(std::strcmp(letter_for_bearing(180.0), "S") == 0);
    CHECK(std::strcmp(letter_for_bearing(270.0), "W") == 0);
    // A negative bearing wraps forward: -45 is north-west, not an index below zero.
    CHECK(std::strcmp(letter_for_bearing(-45.0), "NW") == 0);
    CHECK(std::strcmp(letter_for_bearing(-90.0), "W") == 0);
    CHECK(std::strcmp(letter_for_bearing(360.0), "N") == 0);
}

TEST_CASE("the compass reads a camera's forward vector") {
    using farlands::ui::compass::letter_for_forward;
    CHECK(std::strcmp(letter_for_forward(0.0, -1.0), "N") == 0);
    CHECK(std::strcmp(letter_for_forward(1.0, 0.0), "E") == 0);
    CHECK(std::strcmp(letter_for_forward(0.0, 1.0), "S") == 0);
    CHECK(std::strcmp(letter_for_forward(-1.0, 0.0), "W") == 0);
    CHECK(std::strcmp(letter_for_forward(1.0, -1.0), "NE") == 0);
}

TEST_CASE("the compass polls ten times a second and no more") {
    double since = 0.0;
    CHECK_FALSE(farlands::ui::compass::poll_due(since, 0.05));
    CHECK(farlands::ui::compass::poll_due(since, 0.05));
    CHECK(near(since, 0.0, 1e-9));
    // A zero or negative step contributes nothing rather than dividing by it.
    CHECK_FALSE(farlands::ui::compass::poll_due(since, 0.0));
    CHECK_FALSE(farlands::ui::compass::poll_due(since, -1.0));
    // A long frame asks once, not five times.
    CHECK(farlands::ui::compass::poll_due(since, 0.5));
    CHECK_FALSE(farlands::ui::compass::poll_due(since, 0.0));
}

TEST_CASE("any of the four menus hides the compass") {
    using farlands::ui::compass::menus_block;
    CHECK_FALSE(menus_block(false, false, false, false));
    CHECK(menus_block(true, false, false, false));
    CHECK(menus_block(false, true, false, false));
    CHECK(menus_block(false, false, true, false));
    CHECK(menus_block(false, false, false, true));
}

TEST_CASE("a tooltip is sized by its lines and sits above the pointer") {
    using namespace farlands::ui::tooltip;
    const Box one = size_of(1, 40.0, 2.0);
    // (40 + 8) units wide, one 8-unit line plus 8 units of padding tall, at 2x.
    CHECK(near(one.w, 96.0, 1e-9));
    CHECK(near(one.h, 32.0, 1e-9));
    CHECK(near(one.alpha, 0.9, 1e-9));
    const Box two = size_of(2, 40.0, 2.0);
    CHECK(near(two.h, 48.0, 1e-9));
    // No lines is still one line's box: an empty tooltip is the caller's decision.
    CHECK(near(size_of(0, 40.0, 2.0).h, 32.0, 1e-9));

    const Box placed = place(one, 100.0, 200.0, 800.0, 600.0, 2.0);
    CHECK(near(placed.x, 128.0, 1e-9));   // 14 units right of the pointer, at 2x
        CHECK(near(placed.y, 168.0, 1e-9));  // its bottom edge level with the pointer
}

TEST_CASE("a tooltip is pulled back inside the screen") {
    using namespace farlands::ui::tooltip;
    const Box box = size_of(1, 40.0, 2.0);
    const Box right = place(box, 780.0, 200.0, 800.0, 600.0, 2.0);
    CHECK(near(right.x + right.w, 800.0, 1e-9));
    const Box top = place(box, 100.0, 10.0, 800.0, 600.0, 2.0);
    CHECK(near(top.y, 0.0, 1e-9));
    const Box huge = place(size_of(1, 500.0, 2.0), 10.0, 10.0, 400.0, 300.0, 2.0);
    CHECK(near(huge.x, 0.0, 1e-9));
    CHECK(near(huge.y, 0.0, 1e-9));
}

TEST_CASE("a tooltip counts its lines") {
    using farlands::ui::tooltip::line_count;
    CHECK(line_count("Stone", 5) == 1);
    CHECK(line_count("Stone x64", 9) == 1);
    CHECK(line_count("Stone\n64 in the pack", 19) == 2);
    CHECK(line_count(nullptr, 0) == 0);
}

TEST_CASE("the curtain's lattice tiles the screen exactly") {
    using namespace farlands::ui::curtain;
    CHECK(kColumns == 12);
    CHECK(near(cell_side(1200.0), 100.0, 1e-9));
    CHECK(row_count(1200.0, 700.0) == 7);
    CHECK(row_count(1200.0, 650.0) == 7);
    CHECK(row_count(0.0, 700.0) == 0);

    double jitter[12 * 8]{};
    Cell cells[12 * 8]{};
    const int32_t count = build_lattice(cells, 12 * 8, 1200.0, 700.0, jitter);
    CHECK(count == 12 * 7);
    // The lattice is written top row first; the last square is the bottom-right one.
    CHECK(near(cells[0].x, 0.0, 1e-9));
    CHECK(near(cells[0].y, 0.0, 1e-9));
    CHECK(near(cells[0].size, 100.0, 1e-9));
    CHECK(near(cells[count - 1].x, 1100.0, 1e-9));
    CHECK(near(cells[count - 1].y, 600.0, 1e-9));
    // The bottom row leaves first: its delay is zero, the top row's is six rows of stagger.
    CHECK(near(cells[count - 1].delay, 0.0, 1e-9));
    CHECK(near(cells[0].delay, 6.0 * kRevealRowStagger, 1e-9));
}

TEST_CASE("a curtain square waits, then falls with gravity") {
    using namespace farlands::ui::curtain;
    CHECK(near(fall_offset(0.02, 0.05), 0.0, 1e-9));
    CHECK(near(fall_offset(0.05, 0.05), 0.0, 1e-9));
    const double half = fall_offset(0.05 + 0.1, 0.05);
    CHECK(near(half, 0.5 * kRevealAccel * 0.01, 1e-6));
    CHECK_FALSE(has_fallen(0.0, 100.0, 0.05, 0.05, 700.0));
    CHECK(has_fallen(600.0, 100.0, 1.0, 0.0, 700.0));
}

TEST_CASE("a curtain blast slows under drag") {
    using namespace farlands::ui::curtain;
    const double near = blast_offset(kBlastSpeed, 0.05);
    const double far = blast_offset(kBlastSpeed, 0.5);
    CHECK(near > 0.0);
    CHECK(far > near);
    // Every extra fifth of a second adds less than the one before it.
    CHECK(blast_offset(kBlastSpeed, 0.4) - blast_offset(kBlastSpeed, 0.3) >
          blast_offset(kBlastSpeed, 0.5) - blast_offset(kBlastSpeed, 0.4));
    CHECK(blast_offset(kBlastSpeed, 0.0) == 0.0);
    CHECK(blast_on_screen(400.0, 300.0, 60.0, kBlastMargin, 1200.0, 700.0));
    CHECK_FALSE(blast_on_screen(-100.0, 300.0, 60.0, kBlastMargin, 1200.0, 700.0));
}

TEST_CASE("the lattice's squares each carry their own drift and turn") {
    using namespace farlands::ui::curtain;
    double jitter[12 * 8]{};
    Cell cells[12 * 8]{};
    const int32_t count = build_lattice(cells, 12 * 8, 1200.0, 700.0, jitter);
    CHECK(count == 12 * 7);
    // The rolls are the game's randf_range answers kept per square: inside the spreads,
    // different between neighbours, and the same on a rebuild.
    bool any_drift = false;
    for (int32_t i = 0; i < count; ++i) {
        CHECK(std::abs(cells[i].drift) <= kRevealDrift + 1e-9);
        CHECK(std::abs(cells[i].spin) <= kRevealSpin + 1e-9);
        any_drift = any_drift || cells[i].drift != 0.0;
    }
    CHECK(any_drift);
    Cell again[12 * 8]{};
    CHECK(build_lattice(again, 12 * 8, 1200.0, 700.0, jitter) == count);
    CHECK(near(again[3].drift, cells[3].drift, 1e-9));
    CHECK(near(again[3].spin, cells[3].spin, 1e-9));
    // A press throws every square away from it: delays cleared, speeds inside the spread,
    // and a corner cell's direction points away from the press.
    blast_lattice(cells, count, 600.0, 350.0);
    for (int32_t i = 0; i < count; ++i) {
        CHECK(cells[i].delay == 0.0);
        CHECK(cells[i].blast_speed >= kBlastSpeed * (1.0 - kBlastVary) - 1e-6);
        CHECK(cells[i].blast_speed <= kBlastSpeed * (1.0 + kBlastVary) + 1e-6);
        CHECK(std::abs(cells[i].blast_spin) <= kBlastSpin + 1e-9);
    }
    const Cell& corner = cells[count - 1];   // bottom-right, far from a centre press
    CHECK(corner.blast_dx > 0.0);
    CHECK(corner.blast_dy > 0.0);
}

TEST_CASE("a shatter throws one square per texel and drops them") {
    using namespace farlands::ui::shatter;
    uint8_t mask[8 * 8]{};
    fill_mask(mask, 8 * 8);
    // A hole: the corner texel is not part of the art.
    mask[0] = 0;
    const uint8_t ink[4] = {200, 40, 40, 255};
    Burst burst;
    burst.seed = 0x1234567u;
    burst_mask(burst, mask, 8, 8, 10.0f, 20.0f, 2.0f, ink, nullptr, 0.0f, 1.0f);
    CHECK(burst.count == 63);
    // The first shard is at its own texel's corner; its lift takes it up the screen.
    CHECK(burst.shards[0].size == 2.0f);
    CHECK(burst.shards[0].vy < 0.0f);
    CHECK(burst.shards[0].r == 200);
    CHECK(burst.shards[0].life > 0.0f);
    CHECK(burst.shards[0].life <= kLife);

    // A burst with the same seed is the same burst, which is what makes a run repeatable.
    Burst again;
    again.seed = 0x1234567u;
    burst_mask(again, mask, 8, 8, 10.0f, 20.0f, 2.0f, ink, nullptr, 0.0f, 1.0f);
    CHECK(again.count == burst.count);
    CHECK(near(again.shards[7].vx, burst.shards[7].vx, 1e-6));
    CHECK(near(again.shards[7].life, burst.shards[7].life, 1e-6));

    // The cap holds however often it is asked.
    for (int32_t i = 0; i < 20; ++i) {
        burst_mask(burst, mask, 8, 8, 0.0f, 0.0f, 1.0f, ink, nullptr, 0.0f, 1.0f);
    }
    CHECK(burst.count == kMaxFragments);
}

TEST_CASE("a shard fades over the last of its life and is dropped after it") {
    using namespace farlands::ui::shatter;
    Burst burst;
    uint8_t mask[2 * 2]{};
    fill_mask(mask, 4);
    const uint8_t ink[4] = {255, 255, 255, 255};
    burst_mask(burst, mask, 2, 2, 0.0f, 0.0f, 1.0f, ink, nullptr, 1.0f, 1.0f);
    CHECK(burst.count == 4);
    for (auto& shard : burst.shards) shard.life = 1.0f;
    CHECK(near(fade_of(burst.shards[0]), 1.0, 1e-9));
    burst.shards[0].age = 0.95f;
    CHECK(near(fade_of(burst.shards[0]), 1.0 / 3.0, 1e-5));
    burst.shards[0].age = 1.0f;
    CHECK(near(fade_of(burst.shards[0]), 0.0, 1e-9));
    // A step past every shard's life drops them all, and the burst reports itself empty.
    CHECK_FALSE(advance(burst, 1.5));
    CHECK(burst.count == 0);
    CHECK_FALSE(advance(burst, 0.016));
}

TEST_CASE("a shard lands on its floor, bounces and settles there") {
    using namespace farlands::ui::shatter;
    uint8_t mask[1 * 1]{1};
    const uint8_t ink[4] = {255, 0, 0, 255};
    Burst burst;
    burst.floor_y = 40.0f;
    burst_mask(burst, mask, 1, 1, 0.0f, 0.0f, 2.0f, ink, nullptr, 1.0f, 3.0f);
    CHECK(burst.count == 1);
    for (auto& shard : burst.shards) shard.life = 20.0f;
    for (int32_t frame = 0; frame < 600; ++frame) farlands::ui::shatter::advance(burst, 1.0 / 60.0);
    CHECK(burst.count == 1);
    CHECK(burst.shards[0].resting);
    // The square stands on the floor, not through it -- within the game's own settle
    // epsilon of it, which is as close as `UIShatter::bounce` ever pulls a shard up --
    // and it stays put once it has landed.
    CHECK(burst.shards[0].y + burst.shards[0].size <= 40.0 + 1e-3);
    CHECK(burst.shards[0].y + burst.shards[0].size >=
          40.0 - farlands::ui::shatter::floor_epsilon(burst.shards[0].size));
    const float rest_y = burst.shards[0].y;
    farlands::ui::shatter::advance(burst, 1.0 / 60.0);
    CHECK(near(burst.shards[0].y, rest_y, 1e-6));
}

TEST_CASE("a shard lands on its own column's edge and falls through a gap") {
    using namespace farlands::ui::shatter;
    Burst burst;
    burst.seed = 0x13579BDFu;
    // Two columns of scanned art: column 0's first opaque texel is row 2, column 1 is all
    // gap -- the shape `UIShatterSurface::from_top_edge` reads off the hotbar's own art.
    burst.floor_columns = 2;
    burst.floor_origin_x = 0.0f;
    burst.floor_origin_y = 100.0f;
    burst.floor_texel = 10.0f;
    burst.floor_top[0] = 2;
    burst.floor_top[1] = -1;
    // A 20x1 art on a 1-unit texel: texel 0 stands in column 0, texel 15 in column 1.
    uint8_t mask[20] = {};
    mask[0] = 1;
    mask[15] = 1;
    const uint8_t ink[4] = {255, 0, 0, 255};
    burst_mask(burst, mask, 20, 1, 0.0f, 0.0f, 1.0f, ink, nullptr, 1.0f, 1.0f);
    CHECK(burst.count == 2);
    for (auto& shard : burst.shards) {
        shard.life = 100.0f;
        // No sideways drift: a shard that wanders into the gap column falls through it,
        // which is the rule working, not what this case pins.
        shard.vx = 0.0f;
    }
    for (int32_t frame = 0; frame < 600; ++frame) farlands::ui::shatter::advance(burst, 1.0 / 60.0);
    CHECK(burst.count == 2);
    // The column-0 shard rests with its bottom on the art's top edge: 100 + 2 * 10, within
    // the settle epsilon as the flat floor's own case allows.
    CHECK(burst.shards[0].resting);
    CHECK(burst.shards[0].y + burst.shards[0].size <= 120.0 + 1e-3);
    CHECK(burst.shards[0].y + burst.shards[0].size >=
          120.0 - farlands::ui::shatter::floor_epsilon(burst.shards[0].size));
    // The column-1 shard has no floor: it falls through the gap and never settles.
    CHECK_FALSE(burst.shards[1].resting);
    CHECK(burst.shards[1].y > 120.0f);
}

TEST_CASE("one hit rolls one throw strength, and a bigger hit throws further") {
    using namespace farlands::ui::shatter;
    Burst a;
    a.seed = 0x2468ACEu;
    Burst b;
    b.seed = 0x2468ACEu;
    CHECK(near(roll_strength(a), roll_strength(b), 1e-6));
    // The scale multiplies one roll, so every piece of one hit's art travels on the same number.
    Burst one;
    one.seed = 0x2468ACEu;
    Burst twice;
    twice.seed = 0x2468ACEu;
    const float single = roll_strength(one, 1.0f);
    CHECK(near(roll_strength(twice, 2.0f), single * 2.0f, 1e-5));
    CHECK(single > 0.0f);
}

TEST_CASE("the reticle card draws the settings' own marks") {
    using namespace VoxelEngine::crosshair_preview;
    Settings settings;
    settings.thickness = 2;
    settings.segment = 9;
    settings.gap = 0;
    const VoxelEngine::CrosshairShape shape = shape_in(100, 100, 64, settings);
    CHECK(shape.has_cross);
    // No gap and no dot to reference: one unbroken arm line, the short right arm and the top
    // line, which is the shape's own rule.
    CHECK(shape.span_count == 3);
    CHECK(shape.thickness == 2);
    // The card's centre, not the screen's: (100 + 32).
    // A two-pixel arm's centre offset is zero (`centre_offset(2)`), so the line runs from the
    // centre less its length to the centre plus it.
    CHECK(shape.spans[0].x0 == 132 - 9);
    // The right end is the arm's own last column (`left + width - 1`), then its length.
    CHECK(shape.spans[0].x1 == 132 + 2 - 1 + 9);
    // Off is off, and the dot is its own switch.
    Settings off;
    off.cross_on = false;
    CHECK_FALSE(shape_in(0, 0, 64, off).has_cross);
    off.cross_on = true;
    off.dot_on = true;
    off.dot_size = 3;
    const VoxelEngine::CrosshairShape dotted = shape_in(0, 0, 64, off);
    CHECK(dotted.has_dot);
    CHECK(dotted.dot_size == 3);
    // A referenced dot puts every arm in gap mode, so all four spans are separate.
    CHECK(dotted.span_count == 4);
}

TEST_CASE("the reticle card's signature moves when a field does") {
    using namespace VoxelEngine::crosshair_preview;
    Settings settings;
    const int64_t base = signature(settings, 64);
    CHECK(signature(settings, 64) == base);
    settings.segment += 1;
    CHECK(signature(settings, 64) != base);
    settings = Settings{};
    settings.dot_on = true;
    CHECK(signature(settings, 64) != base);
    settings = Settings{};
    CHECK(signature(settings, 65) != base);
}

TEST_CASE("the title's plate is a grid of whole-pixel squares") {
    using namespace farlands::ui::title_wind;
    CHECK(near(cell_size(648.0f), 16.0f, 1e-6));   // 648 / 40 = 16.2, rounded
    CHECK(near(cell_size(10.0f), 2.0f, 1e-6));     // never below two pixels
    // The noise is stable for a cell and different between neighbours.
    CHECK(near(hash01(3, 4), hash01(3, 4), 1e-9));
    CHECK(hash01(3, 4) != hash01(4, 3));
    CHECK(hash01(0, 0) >= 0.0f);
    CHECK(hash01(0, 0) <= 1.0f);
}

TEST_CASE("the title's plate is full under the labels and gone past them") {
    using namespace farlands::ui::title_wind;
    CHECK(near(scrim_shade(0.0f, 40.0f, 2.0f), kPlateAlpha, 1e-6));
    CHECK(scrim_shade(40.0f * 2.0f + kColumn * 2.0f + kPlateTail * 2.0f, 40.0f, 2.0f) <= 0.0f);
    CHECK(scrim_shade(100.0f, 40.0f, 2.0f) < scrim_shade(0.0f, 40.0f, 2.0f));
    CHECK(scrim_shade(100.0f, 40.0f, 2.0f) > 0.0f);
    // The noise is a share of the plate: none where there is no tone.
    CHECK(near(jitter_at(0, 0, 0.0f), 0.0, 1e-6));
    CHECK(std::abs(jitter_at(0, 0, kPlateAlpha)) <= kNoiseAlpha + 1e-6f);
}

TEST_CASE("the title's wind lifts a square, carries it and heals the hole") {
    using namespace farlands::ui::title_wind;
    Wind wind;
    build(wind, 1200.0f, 648.0f);
    CHECK(wind.grid_w == 75);   // 1200 / 16
    CHECK(wind.grid_h == 41);   // 648 / 16 = 40.5, rounded up
    CHECK(wind.lift_count == 0);
    // A tenth of a second is one launch.
    advance(wind, 0.1);
    CHECK(wind.lift_count == 1);
    const int32_t index = wind.lifts[0].index;
    CHECK(lifted(wind, index));
    // It is carried right, at seven cells a second.
    const float before = wind.lifts[0].x;
    advance(wind, 0.1);
    CHECK(wind.lifts[0].x > before);
    // Past its life the square is gone and its hole is healing.
    advance(wind, kLiftLife + 0.01);
    CHECK_FALSE(lifted(wind, index));
    CHECK(healing(wind, index));
    CHECK(heal_share(wind, index) < 1.0f);
    advance(wind, kHealTime);
    CHECK_FALSE(healing(wind, index));
    CHECK(near(heal_share(wind, index), 1.0, 1e-9));
}

TEST_CASE("a lifted square fades over the last of its flight") {
    using namespace farlands::ui::title_wind;
    Lift lift;
    lift.age = 0.0f;
    CHECK(near(lift_fade(lift), 1.0, 1e-6));
    lift.age = kLiftLife * (1.0f - kLiftFade) - 0.01f;
    CHECK(near(lift_fade(lift), 1.0, 1e-6));
    lift.age = kLiftLife * 0.9f;
    CHECK(lift_fade(lift) < 1.0f);
    CHECK(lift_fade(lift) > 0.0f);
}
