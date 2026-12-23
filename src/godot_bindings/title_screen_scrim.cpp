// The scrim behind the menu, as a grid of SQUARES: one cell size on both axes,
// a continuous tone sampled once per cell and filled flat, a little per-square
// darkness keyed on (col, row) so the plate reads as a surface rather than a
// printed gradient, and the wind — every so often one square lifts off the plate
// and is carried right, leaving the world showing through the hole until it fades
// back in.

#include "godot_bindings/title_screen.hpp"

#include "godot_bindings/title_screen_internal.hpp"

#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace godot;

namespace {

constexpr double kFallbackScale = 2.0;

double global_scale(Node* owner) {
    Node* const ui_scale = owner->get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return kFallbackScale;
    }
    return static_cast<double>(ui_scale->get("value"));
}

}  // namespace

// The two design constants a probe holds the plate to, which used to be script
// constants (`Title.COLUMN`, `Title.PLATE_TAIL`).
double TitleScreen::get_column() {
    return title_ui::kColumn;
}

double TitleScreen::get_plate_tail() {
    return title_ui::kPlateTail;
}

// A stable pseudo-random 0..1 for a cell: the noise has to be the same every
// build, or the plate would reshuffle on a window resize.
double TitleScreen::hash01(int32_t x, int32_t y) {
    int64_t h = static_cast<int64_t>(x) * 374761393 + static_cast<int64_t>(y) * 668265263;
    h = (h ^ (h >> 13)) * 1274126177;
    h = h ^ (h >> 16);
    return static_cast<double>(h & 0x7fffffff) / 2147483647.0;
}

// One cell's side, in pixels: square by construction, whole pixels, and the same
// in both axes.
double TitleScreen::cell_size() const {
    return std::max(2.0, std::round(get_size().y / 40.0));
}

// The scrim's tone at a point, as an alpha: one plate, from the left edge to
// nothing just past the column. Separate from the draw loop so the question "how
// dark is it there?" has an answer a probe can ask instead of one it has to
// re-implement.
double TitleScreen::scrim_shade(double x) {
    const double s = std::max(global_scale(this), 1.0);
    const double reach = (margin_ + title_ui::kColumn + title_ui::kPlateTail) * s;
    const double t = std::clamp(x / std::max(reach, 1.0), 0.0, 1.0);
    // Smoothstep eases both ends: the full strength holds under the start of the
    // labels, the shallow part is where the eye reads a gradient, and the last of
    // it disappears just past the buttons.
    return title_ui::kPlateAlpha * (1.0 - Math::smoothstep(0.0, 1.0, t));
}

// One square's tone: the plate's ramp where it sits, plus its own share of the
// noise.
double TitleScreen::cell_alpha(int32_t col, int32_t row) {
    const int32_t index = row * grid_w_ + col;
    if (index < 0 || index >= jitter_.size()) {
        return 0.0;
    }
    return std::max(scrim_shade((static_cast<double>(col) + 0.5) * cell_) + jitter_[index],
                    0.0);
}

// Rebuild the grid for the current window: the cells are a function of the
// height, so a resize changes every one of them. The noise is keyed on (col, row)
// rather than on a running random, so the plate looks the same after a resize as
// before it.
void TitleScreen::build_grid() {
    cell_ = cell_size();
    grid_w_ = std::max(1, static_cast<int32_t>(std::ceil(get_size().x / cell_)));
    grid_h_ = std::max(1, static_cast<int32_t>(std::ceil(get_size().y / cell_)));
    jitter_.resize(static_cast<int64_t>(grid_w_) * grid_h_);
    for (int32_t row = 0; row < grid_h_; ++row) {
        for (int32_t col = 0; col < grid_w_; ++col) {
            const double base = scrim_shade((static_cast<double>(col) + 0.5) * cell_);
            // Scaled by the plate, so the lit end of the falloff is not noisy and
            // the dark end is not patchy: the same relative variation everywhere.
            const double amount =
                title_ui::kNoiseAlpha * std::clamp(base / title_ui::kPlateAlpha, 0.0, 1.0);
            jitter_.set(static_cast<int64_t>(row) * grid_w_ + col,
                        static_cast<float>((hash01(col, row) * 2.0 - 1.0) * amount));
        }
    }
    // A flight is a position in pixels of the old grid, so it is dropped rather
    // than teleported; the plate refills on its own within a second.
    lifted_.clear();
    healing_.clear();
}

// The wind, one step. Corrected for the delta rather than for a frame count: a
// square's life is in seconds, so a hitch in the frame rate moves it further,
// not for longer.
void TitleScreen::advance(double delta) {
    const Array healing_keys = healing_.keys();
    for (int32_t i = 0; i < healing_keys.size(); ++i) {
        const Variant& key = healing_keys[i];
        const double age = static_cast<double>(healing_.get(key, 0.0)) + delta;
        if (age >= title_ui::kHealTime) {
            healing_.erase(key);
        } else {
            healing_[key] = age;
        }
    }
    const Array lifted_keys = lifted_.keys();
    for (int32_t i = 0; i < lifted_keys.size(); ++i) {
        const Variant& key = lifted_keys[i];
        const Dictionary lift = lifted_.get(key, Dictionary());
        double age = static_cast<double>(lift.get("age", 0.0)) + delta;
        if (age >= title_ui::kLiftLife) {
            lifted_.erase(key);
            healing_[key] = 0.0;
        } else {
            Dictionary updated = lift;
            updated["age"] = age;
            lifted_[key] = updated;
        }
    }
    emit_ += delta;
    while (emit_ >= title_ui::kLiftEvery) {
        emit_ -= title_ui::kLiftEvery;
        launch_one();
    }
}

// Pick one square off the plate and give it a velocity. Picks are random over the
// whole plate rather than along an edge, so the wind arrives from everywhere at
// once; a square already in the air, or still fading back in, is skipped, so the
// plate never tears open.
void TitleScreen::launch_one() {
    if (jitter_.is_empty()) {
        return;
    }
    for (int32_t attempt = 0; attempt < 8; ++attempt) {
        const int32_t col = rng_->randi_range(0, grid_w_ - 1);
        const int32_t row = rng_->randi_range(0, grid_h_ - 1);
        const int32_t index = row * grid_w_ + col;
        if (lifted_.has(index) || healing_.has(index)) {
            continue;
        }
        const double alpha = cell_alpha(col, row);
        if (alpha <= 0.02) {
            continue;
        }
        const double speed =
            cell_ * title_ui::kLiftCellsPerSec * rng_->randf_range(0.7, 1.3);
        const double drift = cell_ * title_ui::kLiftDrift * rng_->randf_range(-1.0, 1.0);
        Dictionary lift;
        lift["age"] = 0.0;
        lift["alpha"] = alpha;
        lift["origin"] = Vector2(static_cast<double>(col) * cell_,
                                 static_cast<double>(row) * cell_);
        lift["velocity"] = Vector2(speed, drift);
        lifted_[index] = lift;
        return;
    }
}
