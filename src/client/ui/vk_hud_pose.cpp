// The F12 pose adjuster, as the HUD reads it: the keys and the one line that says what changed.
//
// The arithmetic is `vk_viewmodel_pose.cpp`'s (`toggle_pose_adjuster`, `cycle_pose_mode`,
// `pose_adjust`, `pose_adjust_text`) and it was written with no caller: the game's own key
// handler is `viewmodel_hud.cpp`'s, and nothing in `src/client` read F12. This file is that
// caller, so the game's dev key exists in V1.
//
// The keys are V1's, not the game's letters. The game uses R/F, A/D, W/S and nine letters,
// which are also the walk keys; V1 reads the digits to pick one of the seven fields and the
// up and down arrows to move it, so the adjuster cannot walk the body while it is open.

#include "src/client/ui/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/player/vk_viewmodel.hpp"
#include "src/client/platform/vk_window.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The seven fields, in `pose_adjust`'s own order: three rotations, the scale, then the three
// positions.
constexpr int32_t kFields = 7;
// One step a press: a degree for a rotation, a hundredth for a scale or a position.
double step_of(int32_t field) { return field < 3 ? 1.0 : 0.01; }

}  // namespace

void Hud::handle_pose_keys(Window* window) {
    if (window == nullptr || viewmodel_ == nullptr) return;
    const auto down = [window, this](Key key) {
        return window->key_down(key) || input_.virtual_key_down(key);
    };
    // The eleven keys, in the order the array holds their edges: F12, B, the seven digits, then
    // up and down.
    auto edge = [this](int32_t slot, bool is_down) {
        const bool pressed = is_down && !pose_key_prev_[slot];
        pose_key_prev_[slot] = is_down;
        return pressed;
    };

    if (edge(0, down(Key::kF12))) {
        viewmodel_->toggle_pose_adjuster();
        return;
    }
    if (!viewmodel_->pose_adjuster_visible()) {
        // Closed: the other keys keep reading their edges, so opening again never sees a held
        // digit as a new press.
        for (int32_t slot = 1; slot < 11; ++slot) (void)edge(slot, down(Key::kUnknown));
        return;
    }
    if (edge(1, down(Key::kB))) {
        viewmodel_->cycle_pose_mode();
        return;
    }
    const int32_t digit = static_cast<int32_t>(Key::k1);
    for (int32_t field = 0; field < kFields; ++field) {
        const auto key = static_cast<Key>(digit + field);
        if (!edge(2 + field, down(key))) continue;
        pose_axis_ = field;
        std::printf("[v1] viewmodel: field %d of %d -- %s\n", field + 1, kFields,
                    viewmodel_->pose_adjust_text().c_str());
        std::fflush(stdout);
        break;
    }
    const bool up = edge(9, down(Key::kUp));
    const bool lower = edge(10, down(Key::kDown));
    if (up) viewmodel_->pose_adjust(pose_axis_, step_of(pose_axis_));
    if (lower) viewmodel_->pose_adjust(pose_axis_, -step_of(pose_axis_));
}

void Hud::draw_pose_tune(VkExtent2D extent) {
    if (viewmodel_ == nullptr || !viewmodel_->pose_adjuster_visible()) return;
    if (!ui_.font_ready() || extent.width == 0 || extent.height == 0) return;
    const float text_scale = scale_ * hud_detail::font_scale(hud_detail::kNameFontUnits);
    const float line = static_cast<float>(ui_.font().line_height) * text_scale;
    // Top left, under the FPS counter (which is a size larger) and clear of the F3 report's own
    // corner.
    const float x = 0.0f;
    float y = line * 3.0f;
    const auto draw = [&](const std::string& text) {
        ui_.add_text(x + text_scale, y + text_scale, text, hud_detail::kShadowColour, text_scale);
        ui_.add_text(x, y, text, hud_detail::kNameColour, text_scale);
        y += line;
    };
    draw("Pose adjuster (F12 closes): 1-7 field, Up/Down change, B mode");
    draw(viewmodel_->pose_adjust_text());
}

}  // namespace detail
}  // namespace vk1
