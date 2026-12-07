#include "godot_bindings/ui_block_curtain.hpp"

#include "godot_bindings/ui_block_curtain_internal.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input_event_joypad_button.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;
namespace curtain = VoxelEngine::curtain;

void UIBlockCurtain::_bind_methods() {
    ClassDB::bind_method(D_METHOD("play_cover", "reduce_motion"), &UIBlockCurtain::play_cover,
                         DEFVAL(false));
    ClassDB::bind_method(D_METHOD("play_reveal"), &UIBlockCurtain::play_reveal);
    ClassDB::bind_method(D_METHOD("skip", "from"), &UIBlockCurtain::skip,
                         DEFVAL(curtain::no_point()));
    ClassDB::bind_method(D_METHOD("is_active"), &UIBlockCurtain::is_active);
    ClassDB::bind_method(D_METHOD("step", "delta"), &UIBlockCurtain::step);
    ClassDB::bind_method(D_METHOD("step_physics", "delta"), &UIBlockCurtain::step_physics);
    ClassDB::bind_method(D_METHOD("handle_input", "event"), &UIBlockCurtain::handle_input);
    ClassDB::bind_method(D_METHOD("get_phase"), &UIBlockCurtain::get_phase);
    ClassDB::bind_method(D_METHOD("get_draw_scale"), &UIBlockCurtain::get_draw_scale);
    ClassDB::bind_method(D_METHOD("is_sealed"), &UIBlockCurtain::is_sealed);
    ClassDB::bind_method(D_METHOD("get_side"), &UIBlockCurtain::get_side);
    ClassDB::bind_method(D_METHOD("get_cell_count"), &UIBlockCurtain::get_cell_count);
    ClassDB::bind_method(D_METHOD("get_body_count"), &UIBlockCurtain::get_body_count);
    ClassDB::bind_method(D_METHOD("is_grid_up"), &UIBlockCurtain::is_grid_up);
    ClassDB::bind_method(D_METHOD("cell_states"), &UIBlockCurtain::cell_states);
    ClassDB::bind_method(D_METHOD("body_states"), &UIBlockCurtain::body_states);
    ClassDB::bind_method(D_METHOD("coverage", "columns", "rows"), &UIBlockCurtain::coverage);
    ClassDB::bind_method(D_METHOD("scanline_coverage", "step", "slack"),
                         &UIBlockCurtain::scanline_coverage);
    ADD_SIGNAL(MethodInfo("covered"));
    ADD_SIGNAL(MethodInfo("revealed"));
}

void UIBlockCurtain::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    // No anchors: the parent is a CanvasLayer, which is not a Control, so there is no
    // parent rect to anchor against — a full-rect preset would only make the layout
    // overwrite the size `fit` sets. The viewport is the authority, and `size_changed`
    // keeps it current.
    get_viewport()->connect("size_changed", callable_mp(this, &UIBlockCurtain::fit));
    fit();
    set_process(false);
    set_physics_process(false);
    // A native override is only called once the node asks for it.
    set_process_unhandled_input(true);
    hide();
}

void UIBlockCurtain::fit() {
    set_size(get_viewport()->get_visible_rect().size);
}

// A curtain freed mid-transition must not leave the project at the transition's physics
// rate. The body and wall pointers go with the children the engine is about to free.
void UIBlockCurtain::_exit_tree() {
    restore_physics_rate();
    bodies_.clear();
    still_anchor_.clear();
    still_time_.clear();
    walls_.clear();
    cells_.clear();
    floor_ = nullptr;
}

void UIBlockCurtain::play_cover(bool reduce_motion) {
    clear_world();
    // The wall is built for the rectangle the node has now, which the viewport's resize
    // signal keeps current.
    reduce_motion_ = reduce_motion;
    phase_ = kPhaseCover;
    elapsed_ = 0.0;
    started_ms_ = Time::get_singleton()->get_ticks_msec();
    hold_ms_ = started_ms_;
    hold_ = 0.0;
    backing_ = 0.0;
    has_emitted_ = false;
    reveal_requested_ = false;
    draw_scale_ = curtain::kFallScale;
    sealed_ = false;
    seal_timer_ = 0.0;
    sealed_at_ = -1.0;
    grid_up_ = false;
    blast_ = false;
    blast_from_ = curtain::no_point();
    cells_.clear();
    show();
    if (!reduce_motion_) {
        build_world();
        set_physics_rate(curtain::kCoverTicks);
    }
    set_process(true);
    set_physics_process(true);
    queue_redraw();
}

void UIBlockCurtain::play_reveal() {
    reveal_requested_ = true;
    if (phase_ == kPhaseCovered) {
        begin_reveal();
    }
}

void UIBlockCurtain::skip(const Vector2& from) {
    if (phase_ == kPhaseIdle) {
        return;
    }
    if (phase_ == kPhaseReveal) {
        finish_reveal();
        return;
    }
    blast_ = true;
    blast_from_ = from;
    if (phase_ != kPhaseCovered) {
        phase_ = kPhaseCovered;
        // Emitting runs the menu's continuation, which asks for the reveal and rewrites
        // the phase, so the check has to come after it.
        emit_covered();
        if (phase_ == kPhaseCovered) {
            begin_reveal();
        }
        return;
    }
    reveal_requested_ = false;
    begin_reveal();
}

void UIBlockCurtain::_unhandled_input(const Ref<InputEvent>& event) {
    // Wall clock, like the fuses: a click on the row that started the transition arrives
    // within a frame or two and must not read as a request to skip it.
    if (Time::get_singleton()->get_ticks_msec() - started_ms_ < 80) {
        return;
    }
    if (phase_ != kPhaseCover && phase_ != kPhaseHold) {
        return;
    }
    bool pressed = false;
    Vector2 from = curtain::no_point();
    const Ref<InputEventKey> key = event;
    const Ref<InputEventMouseButton> button = event;
    const Ref<InputEventJoypadButton> pad = event;
    if (key.is_valid()) {
        pressed = key->is_pressed() && !key->is_echo();
    } else if (button.is_valid()) {
        pressed = button->is_pressed();
        // Where the player pressed IS the blast: the wall comes apart around it.
        from = button->get_position();
    } else if (pad.is_valid()) {
        pressed = pad->is_pressed();
    }
    if (pressed) {
        skip(from);
        get_viewport()->set_input_as_handled();
    }
}

void UIBlockCurtain::_process(double delta) {
    elapsed_ += delta;
    if (reduce_motion_) {
        process_fade(delta);
    } else if (phase_ == kPhaseReveal) {
        process_reveal(delta);
    }
    queue_redraw();
}

// The cover and the hold are driven by physics ticks, not render frames: this is motion,
// and physics is the loop the pile itself is animated by, so the two cannot disagree
// about time — a frame that renders without a step would otherwise count as a frame in
// which nothing moved.
void UIBlockCurtain::_physics_process(double delta) {
    if (reduce_motion_) {
        return;
    }
    if (phase_ == kPhaseCover) {
        process_cover(delta);
    } else if (phase_ == kPhaseHold) {
        process_hold(delta);
    }
}

// Reduce motion: one rect, a hold of the same length, and back again. No bodies exist in
// this mode, so none of the physics phases apply.
void UIBlockCurtain::process_fade(double delta) {
    if (phase_ == kPhaseCover) {
        backing_ = std::min(backing_ + delta / curtain::kBackingTime, 1.0);
        if (backing_ >= 1.0) {
            phase_ = kPhaseHold;
            hold_ = 0.0;
        }
    } else if (phase_ == kPhaseHold) {
        hold_ += delta;
        if (hold_ >= curtain::kHoldTime) {
            phase_ = kPhaseCovered;
            emit_covered();
        }
    } else if (phase_ == kPhaseReveal) {
        backing_ = std::max(backing_ - delta / curtain::kRevealBackingTime, 0.0);
        if (backing_ <= 0.0) {
            finish_reveal();
        }
    }
}

// The transition's own physics rate, remembered so it can be put back exactly. The step
// ceiling goes up with it: at 300 Hz a 20 fps frame needs fifteen steps, and the default
// eight would run the whole fall in slow motion — which on a first entry, with the world
// streaming in, is exactly when the frame rate is lowest.
void UIBlockCurtain::set_physics_rate(int32_t ticks) {
    if (ticks <= 0) {
        return;
    }
    Engine* engine = Engine::get_singleton();
    if (saved_ticks_ == 0) {
        saved_ticks_ = engine->get_physics_ticks_per_second();
        saved_steps_ = engine->get_max_physics_steps_per_frame();
    }
    engine->set_physics_ticks_per_second(std::max(saved_ticks_, ticks));
    engine->set_max_physics_steps_per_frame(std::max(saved_steps_, 16));
}

void UIBlockCurtain::restore_physics_rate() {
    Engine* engine = Engine::get_singleton();
    if (saved_ticks_ != 0) {
        engine->set_physics_ticks_per_second(saved_ticks_);
        saved_ticks_ = 0;
    }
    if (saved_steps_ != 0) {
        engine->set_max_physics_steps_per_frame(saved_steps_);
        saved_steps_ = 0;
    }
}

void UIBlockCurtain::enter_hold() {
    phase_ = kPhaseHold;
    hold_ = 0.0;
    hold_ms_ = Time::get_singleton()->get_ticks_msec();
}

void UIBlockCurtain::emit_covered() {
    if (has_emitted_) {
        return;
    }
    has_emitted_ = true;
    emit_signal("covered");
}

void UIBlockCurtain::finish_reveal() {
    if (phase_ == kPhaseIdle) {
        return;
    }
    phase_ = kPhaseIdle;
    clear_world();
    grid_up_ = false;
    blast_ = false;
    blast_from_ = curtain::no_point();
    cells_.clear();
    restore_physics_rate();
    backing_ = 0.0;
    set_process(false);
    set_physics_process(false);
    hide();
    emit_signal("revealed");
}
