// The title's dark half: the plate behind the menu's column, a square at a time, and the
// curtain that covers the screen when the world changes. See `ui/title_wind.hpp` and
// `ui/curtain_math.hpp` for the rules; this file is the drawing and the two clocks.
//
// The plate was three flat bands, "the same shape as the game's scrim" as vk_launcher.cpp said.
// The game's scrim is a grid of squares with per-square noise and a wind, and this is that grid.
// The curtain was one page of black; the game's is a pile of blocks that falls, seals, and
// then a lattice of twelve columns that leaves from underneath. The pile is V1's own small
// falling-square rule (`ui/curtain_fall.hpp`, not Godot's 2D solver); the hold and the reveal
// are the game's lattice (`ui/curtain_math.hpp`).

#include "tools/vk/vk_launcher.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The margin the title's column starts at: `ui/launcher_state.hpp`'s own 40 units, which is the
// plate's ramp as well as the labels' left edge.
constexpr float kMargin = 40.0f;

} // namespace

void Launcher::advance(double dt) {
    // The title's plate runs only while the title is up; the curtain outlives it, so the pile
    // and the reveal keep their own clock after PLAY has closed the title.
    const float width = static_cast<float>(extent_.width);
    const float height = static_cast<float>(extent_.height);
    if (width <= 0.0f || height <= 0.0f) return;
    const float scale = scale_;
    if (active_ && (width != wind_width_ || height != wind_height_ || scale != wind_.scale)) {
        wind_width_ = width;
        wind_height_ = height;
        farlands::ui::title_wind::build(wind_, width, height);
        wind_.margin = kMargin;
        wind_.scale = scale;
        std::printf("[v1] title: scrim %d x %d squares at %.0f px, wind every %.2f s\n",
                    wind_.grid_w, wind_.grid_h, static_cast<double>(wind_.cell),
                    farlands::ui::title_wind::kLiftEvery);
        std::fflush(stdout);
    }
    if (active_) farlands::ui::title_wind::advance(wind_, dt);

    // The curtain's lattice: rebuilt with the window, because a square is a twelfth of its
    // width. The jitter is the plate's own hash, so two runs of the same window are the same
    // lattice.
    if (width != curtain_width_ || height != curtain_height_) {
        curtain_width_ = width;
        curtain_height_ = height;
        const int32_t rows = farlands::ui::curtain::row_count(width, height);
        double jitter[12 * 96]{};
        const int32_t capacity = 12 * 96;
        for (int32_t i = 0; i < rows * 12 && i < capacity; ++i) {
            jitter[i] = static_cast<double>(
                farlands::ui::title_wind::hash01(i % 12, i / 12));
        }
        curtain_cells_ =
            farlands::ui::curtain::build_lattice(curtain_, capacity, width, height, jitter);
        // The lattice is built with the window, so the line says what the cover will be made of
        // before any cover is raised.
        if (curtain_cells_ > 0) {
            std::printf("[v1] curtain: %d x %d lattice, %d squares, row stagger %.3f s\n",
                        farlands::ui::curtain::kColumns, curtain_cells_ / 12, curtain_cells_,
                        farlands::ui::curtain::kRevealRowStagger);
            std::fflush(stdout);
        }
    }

    // The curtain's phases: the cover starts the drop, the drop settles (or its fuse ends),
    // the lattice closes over the pile and holds, then the rows fall away. The reveal keeps the
    // game's own length, `kRevealGuard`.
    namespace curtain = farlands::ui::curtain;
    if (cover_ <= 0.0f) curtain_done_ = false;
    if (cover_ > 0.0f && curtain_phase_ == 0 && !curtain_done_) {
        curtain_phase_ = 1;
        curtain_clock_ = 0.0;
        curtain::build_fall(fall_, static_cast<double>(width), static_cast<double>(height),
                            0x7a11u);
        // A viewport too small to take one cell of the rule has no cover to draw.
        if (fall_.count <= 0) curtain_phase_ = 0;
    }
    if (curtain_phase_ == 1) {
        curtain_clock_ += dt;
        curtain::step_fall(fall_, dt);
        if (fall_.covered) {
            if (!curtain_reported_) {
                curtain_reported_ = true;
                std::printf("[v1] curtain: %d blocks, %.2f covered, settled in %.2f s\n",
                            fall_.count, fall_.filled, fall_.age);
                std::fflush(stdout);
            }
            curtain_phase_ = 2;
            curtain_clock_ = 0.0;
        }
    } else if (curtain_phase_ == 2) {
        curtain_clock_ += dt;
        if (curtain_clock_ >= curtain::kHoldTime) {
            curtain_phase_ = 3;
            curtain_clock_ = 0.0;
        }
    } else if (curtain_phase_ == 3) {
        curtain_clock_ += dt;
        if (curtain_clock_ >= curtain::kRevealGuard) {
            curtain_phase_ = 0;
            curtain_clock_ = 0.0;
            curtain_done_ = true;
        }
    }
}

void Launcher::draw_scrim(UiRenderer& ui) const {
    if (wind_.grid_w <= 0 || wind_.grid_h <= 0) return;
    const float scale = wind_.scale;
    const int32_t total = wind_.grid_w * wind_.grid_h;
    for (int32_t row = 0; row < wind_.grid_h; ++row) {
        const float y = static_cast<float>(row) * wind_.cell;
        for (int32_t col = 0; col < wind_.grid_w; ++col) {
            const int32_t index = row * wind_.grid_w + col;
            const float shade = farlands::ui::title_wind::scrim_shade(
                (static_cast<float>(col) + 0.5f) * wind_.cell, kMargin, scale);
            float alpha = shade + farlands::ui::title_wind::jitter_at(col, row, shade);
            if (alpha <= 0.0f) continue;
            // A square in the air is not on the plate; the hole it left fades shut.
            if (farlands::ui::title_wind::lifted(wind_, index)) continue;
            if (farlands::ui::title_wind::healing(wind_, index)) {
                alpha *= farlands::ui::title_wind::heal_share(wind_, index);
            }
            if (alpha <= 0.0f) continue;
            const auto byte = static_cast<uint8_t>(
                std::min(alpha * 255.0f, 255.0f));
            ui.add_rect(static_cast<float>(col) * wind_.cell, y, wind_.cell, wind_.cell,
                        UiColour{4, 5, 7, byte});
        }
    }
    (void)total;
    // What has lifted: the same flat square, carried right on the wind and fading out.
    for (int32_t i = 0; i < wind_.lift_count; ++i) {
        const farlands::ui::title_wind::Lift& lift = wind_.lifts[i];
        const float fade = farlands::ui::title_wind::lift_fade(lift);
        if (fade <= 0.0f) continue;
        const auto byte = static_cast<uint8_t>(
            std::min(lift.alpha * fade * 255.0f, 255.0f));
        ui.add_rect(lift.x, lift.y, wind_.cell, wind_.cell, UiColour{4, 5, 7, byte});
    }
}

void Launcher::draw_curtain(UiRenderer& ui) const {
    if (curtain_phase_ == 0 || curtain_cells_ <= 0) return;
    namespace curtain = farlands::ui::curtain;
    const float height = static_cast<float>(extent_.height);
    // The drop and the hold: the pile where the rule left it, one black square a cell.
    if (curtain_phase_ == 1 || curtain_phase_ == 2) {
        const double side = fall_.side;
        for (int32_t i = 0; i < fall_.count; ++i) {
            const curtain::FallBlock& block = fall_.blocks[i];
            ui.add_rect(static_cast<float>(block.x - side * 0.5),
                        static_cast<float>(block.y - side * 0.5), static_cast<float>(side) + 1.0f,
                        static_cast<float>(side) + 1.0f, UiColour{0, 0, 0, 255});
        }
    }
    // The hold and the reveal are the lattice: the wall closed over the pile, then the rows
    // leaving from underneath, the bottom row first as the game's does.
    if (curtain_phase_ == 2 || curtain_phase_ == 3) {
        const double age = curtain_phase_ == 3 ? curtain_clock_ : 0.0;
        for (int32_t i = 0; i < curtain_cells_; ++i) {
            const curtain::Cell& cell = curtain_[i];
            const double fallen = curtain::fall_offset(age, cell.delay);
            const double drift =
                (static_cast<double>(farlands::ui::title_wind::hash01(i % 12, i / 12)) - 0.5) *
                curtain::kRevealDrift * age;
            const double y = cell.y + fallen;
            if (y >= static_cast<double>(height)) continue;
            // A square a pixel larger than its cell while it is still in place, so the tiling
            // has no seams; once it falls, the same pixel is the gap between neighbours.
            const float size = static_cast<float>(cell.size) + (fallen > 0.0 ? 0.0f : 1.0f);
            ui.add_rect(static_cast<float>(cell.x + drift), static_cast<float>(y), size, size,
                        UiColour{0, 0, 0, 255});
        }
    }
}

} // namespace detail
} // namespace vk1
