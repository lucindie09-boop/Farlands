// The title's dark half: the plate behind the menu's column, a square at a time, and the
// curtain that covers the screen when the world changes. See `ui/title_wind.hpp`,
// `ui/curtain_bodies.hpp` and `ui/curtain_math.hpp` for the rules; this file is the drawing
// and the clocks.
//
// The plate was three flat bands, "the same shape as the game's scrim" as vk_launcher.cpp said.
// The game's scrim is a grid of squares with per-square noise and a wind, and this is that grid.
// The curtain was one page of black; the game's is a pile of blocks that falls, seals, and
// then a lattice of twelve columns that leaves from underneath -- all three now the game's
// own shape: `curtain_bodies.hpp` is the pile (gravity, contacts, the still freeze, the
// coverage read, the seal swell), `curtain_math.hpp` is the lattice and the blast.

#include "src/client/ui/vk_launcher.hpp"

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
    // the pile seals under its own swell and the lattice takes over for the hold, then the
    // rows fall away. The reveal keeps the game's own length, `kRevealGuard`.
    namespace curtain = farlands::ui::curtain;
    if (cover_ <= 0.0f) curtain_done_ = false;
    if (curtain_phase_ != 0) curtain_wall_ += dt;
    if (cover_ > 0.0f && curtain_phase_ == 0 && !curtain_done_) {
        curtain_phase_ = 1;
        curtain_clock_ = 0.0;
        curtain_wall_ = 0.0;
        curtain::build_bodies(bodies_, static_cast<double>(width), static_cast<double>(height),
                              0x7a11u);
        // A viewport too small to take one cell of the rule has no cover to draw.
        if (bodies_.count <= 0) curtain_phase_ = 0;
    }
    if (curtain_phase_ == 1) {
        curtain_clock_ += dt;
        curtain::step_bodies(bodies_, dt);
        if (bodies_.covered) {
            if (!curtain_reported_) {
                curtain_reported_ = true;
                std::printf("[v1] curtain: %d blocks, %.2f covered, settled in %.2f s\n",
                            bodies_.count, bodies_.filled, bodies_.age);
                std::fflush(stdout);
            }
            curtain::freeze_bodies(bodies_);
            curtain_phase_ = 2;
            curtain_clock_ = 0.0;
        }
    } else if (curtain_phase_ == 2) {
        curtain_clock_ += dt;
        curtain::step_seal(bodies_, dt);
        // The hold ends once the swell has sealed and both of the game's clocks have run:
        // kHoldTime since the pile froze and kSealedHold since the wall went exact.
        if (bodies_.sealed && bodies_.hold_clock >= curtain::kHoldTime &&
            bodies_.hold_clock - bodies_.sealed_at >= curtain::kSealedHold) {
            curtain_phase_ = 3;
            curtain_clock_ = 0.0;
        }
    } else if (curtain_phase_ == 3) {
        curtain_clock_ += dt;
        if (curtain_clock_ >= curtain::kRevealGuard) {
            curtain_phase_ = 0;
            curtain_clock_ = 0.0;
            curtain_wall_ = 0.0;
            curtain_done_ = true;
        }
    }
}

// One black square at four corners, turned `angle` about its centre: what the pile's blocks
// and the lattice's cells both are once they are not axis-aligned.
namespace {

void add_turn(UiRenderer& ui, double cx, double cy, double half, double angle) {
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    float corners[4][2];
    const double local[4][2] = {{-half, -half}, {half, -half}, {half, half}, {-half, half}};
    for (int32_t i = 0; i < 4; ++i) {
        corners[i][0] = static_cast<float>(cx + local[i][0] * c - local[i][1] * s);
        corners[i][1] = static_cast<float>(cy + local[i][0] * s + local[i][1] * c);
    }
    ui.add_solid_quad(corners, UiColour{0, 0, 0, 255});
}

} // namespace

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
    if (curtain_phase_ == 0) return;
    namespace curtain = farlands::ui::curtain;
    const float height = static_cast<float>(extent_.height);
    // The drop, and the hold until the seal: the pile where the bodies left it, each block a
    // turned square at the game's own drawn scale (0.92 of its cell, swelling to 3.4 as the
    // seal runs). Once the seal says the wall is exact the lattice takes over -- it tiles
    // the screen by construction, which is what covers the last hairlines.
    if (curtain_phase_ == 1 || (curtain_phase_ == 2 && !bodies_.sealed)) {
        const double half = bodies_.side * bodies_.draw_scale * 0.5;
        for (int32_t i = 0; i < bodies_.count; ++i) {
            const curtain::BodyBlock& block = bodies_.blocks[i];
            add_turn(ui, block.x, block.y, half, block.angle);
        }
    }
    if ((curtain_phase_ == 2 && bodies_.sealed) || curtain_phase_ == 3) {
        const double age = curtain_phase_ == 3 ? curtain_clock_ : 0.0;
        const double reach = curtain::cell_side(static_cast<double>(extent_.width)) *
                             curtain::kMaxScale * 0.75;
        for (int32_t i = 0; i < curtain_cells_; ++i) {
            const curtain::Cell& cell = curtain_[i];
            double cx = cell.x + cell.size * 0.5;
            double cy = cell.y + cell.size * 0.5;
            double angle = 0.0;
            if (cell.blast_speed > 0.0) {
                // The blast: thrown from the press, slowing under drag, still turning.
                const double gone = curtain::blast_offset(cell.blast_speed, age,
                                                          curtain::kBlastDamp);
                cx += cell.blast_dx * gone;
                cy += cell.blast_dy * gone;
                angle = cell.blast_spin * age;
                const double half = cell.size * 0.5 + 0.5;
                if (!curtain::blast_on_screen(cx, cy, cell.size, curtain::kBlastMargin,
                                              static_cast<double>(extent_.width),
                                              static_cast<double>(height))) {
                    continue;
                }
                add_turn(ui, cx, cy, half, angle);
                continue;
            }
            // The reveal: a wait, then the constant acceleration, the cell's own drift and
            // turn. `age` is the reveal's clock; the wait is the delay's.
            const double t = age - cell.delay;
            if (t <= 0.0) {
                // Still waiting out its delay: it holds its place, upright and a pixel
                // larger than its cell so the tiling has no seams -- the game's own draw.
                add_turn(ui, cx, cy, cell.size * 0.5 + 0.5, 0.0);
                continue;
            }
            const double fallen = 0.5 * curtain::kRevealAccel * t * t;
            cx += cell.drift * t;
            cy += fallen;
            angle = cell.spin * t;
            // Gone once its middle has passed the bottom edge, turn or no turn.
            if (cy - reach > static_cast<double>(height)) continue;
            if (cx + reach < 0.0 || cx - reach > static_cast<double>(extent_.width)) continue;
            add_turn(ui, cx, cy, cell.size * 0.5 + 0.5, angle);
        }
    }
}

void Launcher::curtain_press(double x, double y) {
    // The game's `_unhandled_input`: only the cover and the hold take a press, and only
    // after the 80 ms that keeps the starting click from reading as a skip.
    if (curtain_phase_ == 0 || curtain_wall_ < 0.08) return;
    if (curtain_phase_ == 3) {
        // A second press ends the reveal outright: the game's finish_reveal.
        curtain_phase_ = 0;
        curtain_clock_ = 0.0;
        curtain_wall_ = 0.0;
        curtain_done_ = true;
        return;
    }
    if (curtain_cells_ <= 0) return;
    // The wall comes apart around the press: the lattice is thrown, pile or no pile.
    farlands::ui::curtain::blast_lattice(curtain_, curtain_cells_, x, y);
    curtain_phase_ = 3;
    curtain_clock_ = 0.0;
}

} // namespace detail
} // namespace vk1
