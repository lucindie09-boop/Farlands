// The F12 adjustment HUD: the panel and its labels, the keys that nudge the arm, the
// block and the three item resting positions, and the punch on a captured left click.
// Ported from scripts/viewmodel.gd's `_create_hud`, `_input`, `_update_hud_labels` and
// `_edit_item_pose`.

#include "godot_bindings/viewmodel.hpp"

#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

// F12 key -> [value index, delta] shared by the ITEM and ITEM2/ITEM3 modes. Index 0..6
// is rot xyz, scale, pos xyz -- the order the HUD prints. One table, so the modes
// cannot drift from each other.
struct PoseKey {
    Key key;
    int32_t index;
    double delta;
};

constexpr PoseKey kPoseKeys[] = {
    {KEY_R, 0, -5.0},   {KEY_F, 0, 5.0},    {KEY_A, 1, -1.0},   {KEY_D, 1, 1.0},
    {KEY_W, 2, -5.0},   {KEY_S, 2, 5.0},    {KEY_T, 3, -0.01},  {KEY_G, 3, 0.01},
    {KEY_I, 4, -0.01},  {KEY_K, 4, 0.01},   {KEY_J, 5, -0.01},  {KEY_L, 5, 0.01},
    {KEY_U, 6, -0.01},  {KEY_O, 6, 0.01},
};

} // namespace

void Viewmodel::create_hud() {
    hud_panel_ = memnew(Control);
    hud_panel_->set_name("ArmAdjustmentHUD");
    hud_panel_->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
    hud_panel_->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    hud_panel_->set_visible(false);
    add_child(hud_panel_);

    Label* label = memnew(Label);
    label->set_text("Arm/Block/Item Adjustments (F12 to toggle, B to cycle mode)");
    label->set_position(Vector2(10, 10));
    label->add_theme_font_size_override("font_size", 16);
    hud_panel_->add_child(label);

    Label* instructions = memnew(Label);
    instructions->set_text("R/F: X rot | A/D: Y rot | W/S: Z rot | T/G: Scale | I/K/J/L/U/O: "
                           "Position | B: Cycle Arm/Block/Item/Item2/Item3");
    instructions->set_position(Vector2(10, 30));
    instructions->add_theme_font_size_override("font_size", 12);
    hud_panel_->add_child(instructions);

    int32_t offset_y = 60;
    Label* mode_label = memnew(Label);
    mode_label->set_text("Mode: ARM");
    mode_label->set_position(Vector2(10, offset_y));
    mode_label->set_name("ModeLabel");
    hud_panel_->add_child(mode_label);
    offset_y += 25;

    const char* axes[] = {"X Rot", "Y Rot", "Z Rot", "Scale", "Pos X", "Pos Y", "Pos Z"};
    const double values[] = {rotation_x_, rotation_y_, rotation_z_, arm_scale_,
                             arm_position_x_, arm_position_y_, arm_position_z_};
    for (int i = 0; i < 7; ++i) {
        Label* axis_label = memnew(Label);
        axis_label->set_text(String(axes[i]) + " : " + UtilityFunctions::str(values[i]));
        axis_label->set_position(Vector2(10, offset_y));
        axis_label->set_name("AxisLabel" + String::num_int64(i));
        hud_panel_->add_child(axis_label);
        offset_y += 25;
    }
}

void Viewmodel::_input(const Ref<InputEvent>& event) {
    const Ref<InputEventKey> key = Object::cast_to<InputEventKey>(event.ptr());
    if (key.is_valid()) {
        const Key code = key->get_keycode();
        const bool pressed = key->is_pressed();
        if (code == KEY_F12 && pressed) {
            hud_visible_ = !hud_visible_;
            hud_panel_->set_visible(hud_visible_);
        } else if (code == KEY_B && pressed && hud_visible_) {
            // Cycle ARM -> BLOCK -> ITEM -> ITEM2 -> ITEM3 -> ARM.
            if (adjustment_mode_ == "ARM") {
                adjustment_mode_ = "BLOCK";
            } else if (adjustment_mode_ == "BLOCK") {
                adjustment_mode_ = "ITEM";
            } else if (adjustment_mode_ == "ITEM") {
                adjustment_mode_ = "ITEM2";
            } else if (adjustment_mode_ == "ITEM2") {
                adjustment_mode_ = "ITEM3";
            } else {
                adjustment_mode_ = "ARM";
            }
            update_hud_labels();
        } else if (hud_visible_) {
            bool changed = false;
            if (adjustment_mode_ == "ARM") {
                if (code == KEY_R && pressed) {
                    rotation_x_ -= 5.0;
                    changed = true;
                } else if (code == KEY_F && pressed) {
                    rotation_x_ += 5.0;
                    changed = true;
                } else if (code == KEY_A && pressed) {
                    rotation_y_ -= 1.0;
                    changed = true;
                } else if (code == KEY_D && pressed) {
                    rotation_y_ += 1.0;
                    changed = true;
                } else if (code == KEY_W && pressed) {
                    rotation_z_ -= 5.0;
                    changed = true;
                } else if (code == KEY_S && pressed) {
                    rotation_z_ += 5.0;
                    changed = true;
                } else if (code == KEY_T && pressed) {
                    arm_scale_ -= 0.01;
                    changed = true;
                } else if (code == KEY_G && pressed) {
                    arm_scale_ += 0.01;
                    changed = true;
                } else if (code == KEY_I && pressed) {
                    arm_position_x_ -= 0.01;
                    changed = true;
                } else if (code == KEY_K && pressed) {
                    arm_position_x_ += 0.01;
                    changed = true;
                } else if (code == KEY_J && pressed) {
                    arm_position_y_ -= 0.01;
                    changed = true;
                } else if (code == KEY_L && pressed) {
                    arm_position_y_ += 0.01;
                    changed = true;
                } else if (code == KEY_U && pressed) {
                    arm_position_z_ -= 0.01;
                    changed = true;
                } else if (code == KEY_O && pressed) {
                    arm_position_z_ += 0.01;
                    changed = true;
                }
            } else if (adjustment_mode_ == "BLOCK") {
                if (code == KEY_R && pressed) {
                    block_rotation_x_ -= 5.0;
                    changed = true;
                } else if (code == KEY_F && pressed) {
                    block_rotation_x_ += 5.0;
                    changed = true;
                } else if (code == KEY_A && pressed) {
                    block_rotation_y_ -= 1.0;
                    changed = true;
                } else if (code == KEY_D && pressed) {
                    block_rotation_y_ += 1.0;
                    changed = true;
                } else if (code == KEY_W && pressed) {
                    block_rotation_z_ -= 5.0;
                    changed = true;
                } else if (code == KEY_S && pressed) {
                    block_rotation_z_ += 5.0;
                    changed = true;
                } else if (code == KEY_T && pressed) {
                    block_scale_ -= 0.01;
                    changed = true;
                } else if (code == KEY_G && pressed) {
                    block_scale_ += 0.01;
                    changed = true;
                } else if (code == KEY_I && pressed) {
                    block_position_x_ -= 0.01;
                    changed = true;
                } else if (code == KEY_K && pressed) {
                    block_position_x_ += 0.01;
                    changed = true;
                } else if (code == KEY_J && pressed) {
                    block_position_y_ -= 0.01;
                    changed = true;
                } else if (code == KEY_L && pressed) {
                    block_position_y_ += 0.01;
                    changed = true;
                } else if (code == KEY_U && pressed) {
                    block_position_z_ -= 0.01;
                    changed = true;
                } else if (code == KEY_O && pressed) {
                    block_position_z_ += 0.01;
                    changed = true;
                }
            } else if (adjustment_mode_ == "ITEM" || adjustment_mode_ == "ITEM2" ||
                       adjustment_mode_ == "ITEM3") {
                if (pressed) {
                    changed = edit_item_pose(code);
                }
            }

            if (changed) {
                if (adjustment_mode_ == "ARM") {
                    update_arm_rotation();
                } else if (adjustment_mode_ == "BLOCK") {
                    update_block_transform();
                } else {
                    update_item_transform();
                }
                update_hud_labels();
            }
        }
    }

    // Raw mouse motion for the viewmodel sway effect.
    const Ref<InputEventMouseMotion> motion = Object::cast_to<InputEventMouseMotion>(event.ptr());
    if (motion.is_valid()) {
        mouse_delta_ = motion->get_relative();
    }

    // Trigger/spam the punch immediately on every left-click press, but never while a
    // UI is open (mouse released = inventory/chat/settings/crafting): clicking slots
    // must not make the hand punch.
    const Ref<InputEventMouseButton> button =
        Object::cast_to<InputEventMouseButton>(event.ptr());
    if (button.is_valid() && button->get_button_index() == MOUSE_BUTTON_LEFT &&
        button->is_pressed() &&
        Input::get_singleton()->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED) {
        punch();
    }
}

void Viewmodel::update_hud_labels() {
    const Array labels = hud_panel_->find_children("", "Label", false, false);

    // The mode label, as the script found it: labels[0]. (The panel's first label in
    // tree order is the title, so this writes the mode over it -- kept as it was.)
    if (labels.size() >= 1) {
        Label* first = Object::cast_to<Label>(labels[0]);
        if (first != nullptr) {
            first->set_text("Mode: " + adjustment_mode_);
        }
    }

    if (labels.size() >= 8) {
        Label* slots[8] = {};
        for (int i = 0; i < 8; ++i) {
            slots[i] = Object::cast_to<Label>(labels[i]);
        }
        const char* names[] = {"X Rot", "Y Rot", "Z Rot", "Scale", "Pos X", "Pos Y", "Pos Z"};
        double values[7] = {};
        if (adjustment_mode_ == "ARM") {
            const double arm_values[] = {rotation_x_, rotation_y_, rotation_z_, arm_scale_,
                                         arm_position_x_, arm_position_y_, arm_position_z_};
            for (int i = 0; i < 7; ++i) {
                values[i] = arm_values[i];
            }
        } else if (adjustment_mode_ == "BLOCK") {
            const double block_values[] = {block_rotation_x_, block_rotation_y_,
                                           block_rotation_z_, block_scale_, block_position_x_,
                                           block_position_y_, block_position_z_};
            for (int i = 0; i < 7; ++i) {
                values[i] = block_values[i];
            }
        } else {
            const Dictionary pose = item_poses_[adjustment_mode_];
            const Vector3 rot = pose["rot"];
            const Vector3 pos = pose["pos"];
            const double item_values[] = {rot.x,         rot.y,         rot.z,
                                          pose["scale"], pos.x,         pos.y,
                                          pos.z};
            for (int i = 0; i < 7; ++i) {
                values[i] = item_values[i];
            }
        }
        for (int i = 1; i < 8; ++i) {
            if (slots[i] != nullptr) {
                slots[i]->set_text(String(names[i - 1]) + " : " +
                                   UtilityFunctions::str(values[i - 1]));
            }
        }
    }
}

bool Viewmodel::edit_item_pose(int64_t keycode) {
    const Key key = static_cast<Key>(keycode);
    for (const PoseKey& spec : kPoseKeys) {
        if (spec.key != key) {
            continue;
        }
        // A Dictionary is shared storage, so writing through this copy edits the table.
        Dictionary pose = item_poses_[adjustment_mode_];
        const double delta = spec.delta;
        switch (spec.index) {
            case 0: pose["rot"] = Vector3(pose["rot"]) + Vector3(delta, 0.0, 0.0); break;
            case 1: pose["rot"] = Vector3(pose["rot"]) + Vector3(0.0, delta, 0.0); break;
            case 2: pose["rot"] = Vector3(pose["rot"]) + Vector3(0.0, 0.0, delta); break;
            case 3: pose["scale"] = static_cast<double>(pose["scale"]) + delta; break;
            case 4: pose["pos"] = Vector3(pose["pos"]) + Vector3(delta, 0.0, 0.0); break;
            case 5: pose["pos"] = Vector3(pose["pos"]) + Vector3(0.0, delta, 0.0); break;
            case 6: pose["pos"] = Vector3(pose["pos"]) + Vector3(0.0, 0.0, delta); break;
            default: break;
        }
        return true;
    }
    return false;
}
