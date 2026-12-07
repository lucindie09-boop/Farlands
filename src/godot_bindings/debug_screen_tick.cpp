#include "godot_bindings/debug_screen.hpp"

#include "godot_bindings/debug_tick_marker.hpp"

#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <array>

using namespace godot;

// The last window's ticks as one number, and the markers readied for the next window.
void DebugScreen::sample_tick() {
    if (tick_end_ == nullptr ||
        !UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(tick_end_->get_instance_id()))) {
        return;
    }
    const int64_t ticks = tick_end_->get_ticks();
    if (ticks <= 0) {
        return;
    }
    tick_ms_ = static_cast<double>(tick_end_->get_total_us()) / static_cast<double>(ticks) / 1000.0;
    tick_end_->reset_totals();
}

// Add or remove the two markers. Only while the screen is up: two nodes in the physics tick is
// nothing, but a clock nobody reads is still two nodes, and this screen is session state.
void DebugScreen::set_tick_clock(bool on) {
    if (on) {
        if (tick_clock_ != nullptr &&
            UtilityFunctions::is_instance_id_valid(
                static_cast<int64_t>(tick_clock_->get_instance_id()))) {
            return;
        }
        SceneTree* const tree = get_tree();
        if (tree == nullptr) {
            return;
        }
        tick_clock_ = memnew(DebugTickMarker);
        tick_clock_->set_name("DebugTickClock");
        tick_end_ = memnew(DebugTickMarker);
        tick_end_->set_name("DebugTickEnd");
        tick_end_->set_is_end(true);
        tick_end_->set_clock(tick_clock_);
        // Deferred: this runs from input, where the tree cannot take a new child right now.
        Node* const root = tree->get_root();
        root->call_deferred("add_child", tick_clock_);
        root->call_deferred("add_child", tick_end_);
        return;
    }
    const std::array<DebugTickMarker*, 2> nodes{tick_end_, tick_clock_};
    for (DebugTickMarker* const node : nodes) {
        if (node != nullptr &&
            UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(node->get_instance_id()))) {
            node->queue_free();
        }
    }
    tick_end_ = nullptr;
    tick_clock_ = nullptr;
    tick_ms_ = -1.0;
    tick_window_ = 0.0;
}
