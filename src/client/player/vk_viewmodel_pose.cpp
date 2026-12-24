// The hand's live pose values, the equip clock and the game's F12 adjuster. Split out of
// `vk_viewmodel.cpp`, which is at the 500-line cap; the arithmetic itself stays in
// `core/viewmodel_math.hpp`, which is the game's own.
//
// The adjuster's numbers are the game's (`viewmodel_hud.cpp`): five modes, seven values a mode,
// and the key map the frame loop owns. V1 keeps the values live and prints the readout; the keys
// are `vk_hud_input.cpp`'s to read, and it calls the three functions below.

#include "src/client/player/vk_viewmodel.hpp"

#include "core/viewmodel_math.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace vk1 {
namespace detail {

namespace {

// The five modes, cycled by the game's B key: ARM -> BLOCK -> ITEM -> ITEM2 -> ITEM3 -> ARM.
constexpr const char* kModes[5] = {"ARM", "BLOCK", "ITEM", "ITEM2", "ITEM3"};

// The ITEM table's Z term, lowered per pose: `kItem2ZDelta` -90, `kItem3ZDelta` -40, and the
// table's own 422 degree rest -- 62 degrees of tilt once the turn is taken out, which is the
// difference between the three that a cube can show.
[[nodiscard]] double mode_tilt(const char* mode) {
    if (mode != nullptr && mode[0] == 'I') {
        if (mode[4] == '2') return -90.0;
        if (mode[4] == '3') return -40.0;
    }
    return 0.0;
}

[[nodiscard]] int32_t mode_index(const char* mode) {
    for (int32_t i = 0; i < 5; ++i) {
        if (mode != nullptr && std::strcmp(mode, kModes[i]) == 0) return i;
    }
    return 0;
}

} // namespace

// The seat follows the item that is held, not the mode the adjuster is on: ITEM2 tilts 90
// degrees further than ITEM whatever the panel is showing.
double Viewmodel::item_seat_z() const { return mode_tilt(pose_) + item_tilt_[2]; }

void Viewmodel::note_swap() {
    prev_held_id_ = held_id_;
    prev_held_is_item_ = held_is_item_;
    prev_pose_ = pose_;
    std::memcpy(prev_layers_, layers_, sizeof(prev_layers_));
    equip_ = 0.0;
    is_swapping_ = true;
}

void Viewmodel::step_equip(double dt) {
    // `equip_ = Math::move_toward(equip_, 1.0, delta / 0.25)`: one quarter second from the swap
    // to rest, and the swap is over when it arrives.
    equip_ = std::min(1.0, equip_ + dt / 0.25);
    if (equip_ >= 1.0) is_swapping_ = false;
}

void Viewmodel::held_transform(double s, double angle) {
    // The game's two tables, chosen by what is DRAWN this frame -- a swap's first
    // half still swings with the outgoing id's seat, as `refresh_held_item` applies
    // the displayed id's pose.
    //
    // ITEM: rot (0,-692,422), pos (0,0.09,0.46), peak_rot (-20,-660,372),
    // peak_pos (-0.66,-0.03,-0.16); ITEM2 and ITEM3 lower the Z term of the rest
    // and the peak by 90 and 40 degrees (`kItem2ZDelta`, `kItem3ZDelta`).
    // BLOCK: rot (0,-7,0), pos (0.15,-0.36,0.23), peak_rot (-70,30,45),
    // peak_pos (-0.65,-0.02,-0.16) -- `viewmodel_internal.hpp`'s peak helpers.
    const bool shown_prev = is_swapping_ && equip_ < 0.5;
    const bool item = shown_prev ? prev_held_is_item_ : held_is_item_;
    const char* pose = shown_prev ? prev_pose_ : pose_;
    const double tilt = (item ? mode_tilt(pose) : 0.0) + (item ? item_tilt_[2] : 0.0);

    double rest_pos[3];
    double rest_rot[3];
    double peak_pos[3];
    double peak_rot[3];
    if (item) {
        rest_pos[0] = item_rest_pos_[0];
        rest_pos[1] = item_rest_pos_[1];
        rest_pos[2] = item_rest_pos_[2];
        rest_rot[0] = 0.0;
        rest_rot[1] = -692.0;
        rest_rot[2] = 422.0 + tilt;
        peak_pos[0] = item_peak_pos_[0];
        peak_pos[1] = item_peak_pos_[1];
        peak_pos[2] = item_peak_pos_[2];
        peak_rot[0] = -20.0;
        peak_rot[1] = -660.0;
        peak_rot[2] = 372.0 + tilt;
    } else {
        rest_pos[0] = block_rest_pos_[0];
        rest_pos[1] = block_rest_pos_[1];
        rest_pos[2] = block_rest_pos_[2];
        rest_rot[0] = block_rest_rot_[0];
        rest_rot[1] = block_rest_rot_[1];
        rest_rot[2] = block_rest_rot_[2];
        peak_pos[0] = -0.65;
        peak_pos[1] = -0.02;
        peak_pos[2] = -0.16;
        peak_rot[0] = -70.0;
        peak_rot[1] = 30.0;
        peak_rot[2] = 45.0;
    }
    double out_pos[3];
    double out_rot[3];
    VoxelEngine::compute_swing_transform(s, angle, rest_pos[0], rest_pos[1], rest_pos[2],
                                         rest_rot[0], rest_rot[1], rest_rot[2], peak_pos,
                                         peak_rot, out_pos, out_rot);
    for (int i = 0; i < 3; ++i) {
        block_pos_[i] = out_pos[i];
        block_rot_[i] = out_rot[i];
    }
}

void Viewmodel::set_arm_tone(float r, float g, float b) {
    arm_tone_[0] = std::clamp(r, 0.0f, 1.0f);
    arm_tone_[1] = std::clamp(g, 0.0f, 1.0f);
    arm_tone_[2] = std::clamp(b, 0.0f, 1.0f);
}

void Viewmodel::toggle_pose_adjuster() {
    adjust_visible_ = !adjust_visible_;
    std::printf("[v1] viewmodel: pose adjuster %s, mode %s -- %s\n",
                adjust_visible_ ? "up" : "down", adjust_mode_, pose_adjust_text().c_str());
    std::fflush(stdout);
}

void Viewmodel::cycle_pose_mode() {
    adjust_mode_ = kModes[(mode_index(adjust_mode_) + 1) % 5];
    std::printf("[v1] viewmodel: pose adjuster mode %s -- %s\n", adjust_mode_,
                pose_adjust_text().c_str());
    std::fflush(stdout);
}

void Viewmodel::pose_adjust(int32_t index, double delta) {
    if (index < 0 || index > 6 || delta == 0.0) return;
    double* rot = arm_rest_rot_;
    double* pos = arm_rest_pos_;
    double* scale = &arm_scale_;
    if (adjust_mode_[0] == 'B') {
        rot = block_rest_rot_;
        pos = block_rest_pos_;
        scale = &block_scale_;
    } else if (adjust_mode_[0] == 'I') {
        rot = item_tilt_;
        pos = item_rest_pos_;
        scale = &item_scale_;
    }
    if (index < 3) {
        rot[index] += delta;
    } else if (index == 3) {
        *scale = std::max(0.01, *scale + delta);
    } else {
        pos[index - 4] += delta;
    }
    std::printf("[v1] viewmodel: pose adjuster mode %s -- %s\n", adjust_mode_,
                pose_adjust_text().c_str());
    std::fflush(stdout);
}

std::string Viewmodel::pose_adjust_text() const {
    const bool block = adjust_mode_[0] == 'B';
    const bool item = adjust_mode_[0] == 'I';
    const double* rot = item ? item_tilt_ : (block ? block_rest_rot_ : arm_rest_rot_);
    const double* pos = item ? item_rest_pos_ : (block ? block_rest_pos_ : arm_rest_pos_);
    const double scale = item ? item_scale_ : (block ? block_scale_ : arm_scale_);
    // The item modes report the table's own numbers, so the readout matches what the game's
    // panel shows for that pose; the tilt is the part this frame applies.
    char line[192] = {};
    if (item) {
        const double tilt = mode_tilt(adjust_mode_) + item_tilt_[2];
        std::snprintf(line, sizeof(line),
                      "%s: rot 0.0,-692.0,%.1f (tilt %.1f) | scale %.2f | pos %.2f,%.2f,%.2f",
                      adjust_mode_, 422.0 + tilt, tilt, scale, pos[0], pos[1], pos[2]);
    } else {
        std::snprintf(line, sizeof(line),
                      "%s: rot %.1f,%.1f,%.1f | scale %.2f | pos %.2f,%.2f,%.2f", adjust_mode_,
                      rot[0], rot[1], rot[2], scale, pos[0], pos[1], pos[2]);
    }
    return std::string(line);
}

} // namespace detail
} // namespace vk1
