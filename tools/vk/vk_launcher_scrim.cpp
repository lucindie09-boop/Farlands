// The title's dark half: the plate behind the menu's column, a square at a time, and the
// curtain that covers the screen when the world changes. See `ui/title_wind.hpp` and
// `ui/curtain_math.hpp` for the rules; this file is the drawing and the two clocks.
//
// The plate was three flat bands, "the same shape as the game's scrim" as vk_launcher.cpp said.
// The game's scrim is a grid of squares with per-square noise and a wind, and this is that grid.
// The curtain was one page of black; the game's is a lattice of twelve columns that leaves from
// underneath, and this is that lattice. The game's pile of physics blocks before the lattice is
// not ported -- V1 has no 2D physics -- and the row says so.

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
    if (!active_) return;
    const float width = static_cast<float>(extent_.width);
    const float height = static_cast<float>(extent_.height);
    if (width <= 0.0f || height <= 0.0f) return;
    const float scale = scale_;
    if (width != wind_width_ || height != wind_height_ || scale != wind_.scale) {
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
    farlands::ui::title_wind::advance(wind_, dt);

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
    if (cover_ <= 0.0f || curtain_cells_ <= 0) return;
    // PLAY sets the cover to 1 and the driver eases it down; the lattice falls over the same
    // window, so the world arrives between squares rather than through a fade.
    const float width = static_cast<float>(extent_.width);
    const float height = static_cast<float>(extent_.height);
    const double age = static_cast<double>(1.0f - cover_) *
                       farlands::ui::curtain::kRevealGuard;
    for (int32_t i = 0; i < curtain_cells_; ++i) {
        const farlands::ui::curtain::Cell& cell = curtain_[i];
        const double fallen =
            farlands::ui::curtain::fall_offset(age, cell.delay);
        const double drift =
            (static_cast<double>(farlands::ui::title_wind::hash01(i % 12, i / 12)) - 0.5) *
            farlands::ui::curtain::kRevealDrift * age;
        const double y = cell.y + fallen;
        if (y >= static_cast<double>(height)) continue;
        // A square a pixel larger than its cell while it is still in place, so the tiling has
        // no seams; once it falls, the same pixel is the gap between neighbours.
        const float size = static_cast<float>(cell.size) + (fallen > 0.0 ? 0.0f : 1.0f);
        ui.add_rect(static_cast<float>(cell.x + drift), static_cast<float>(y), size, size,
                    UiColour{0, 0, 0, 255});
    }
    (void)width;
}

} // namespace detail
} // namespace vk1
