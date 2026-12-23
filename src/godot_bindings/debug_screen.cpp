#include "godot_bindings/debug_screen.hpp"

#include "godot_bindings/debug_format.hpp"
#include "godot_bindings/debug_tick_marker.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace screen = debug_screen;

void DebugScreen::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_open", "on"), &DebugScreen::set_open);
    ClassDB::bind_method(D_METHOD("is_open"), &DebugScreen::is_open);
    ClassDB::bind_method(D_METHOD("set_report_open", "on"), &DebugScreen::set_report_open);
    ClassDB::bind_method(D_METHOD("is_report_open"), &DebugScreen::is_report_open);
    // The frame bodies and the rows a probe pins, by the script's own names.
    ClassDB::bind_method(D_METHOD("step", "delta"), &DebugScreen::step);
    ClassDB::bind_method(D_METHOD("_refresh"), &DebugScreen::refresh);
    ClassDB::bind_method(D_METHOD("_vram_reading", "used_mb", "total_mb"),
                         &DebugScreen::vram_reading);
    ClassDB::bind_method(D_METHOD("_close_window"), &DebugScreen::close_window);
    ClassDB::bind_method(D_METHOD("_sample_tick"), &DebugScreen::sample_tick);
    ClassDB::bind_method(D_METHOD("_set_tick_clock", "on"), &DebugScreen::set_tick_clock);
    ClassDB::bind_method(D_METHOD("_refresh_report"), &DebugScreen::refresh_report);
    ClassDB::bind_method(D_METHOD("_layout_report"), &DebugScreen::layout_report);
}

void DebugScreen::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    // Found relative to this node rather than by an absolute path: the counter is the HUD
    // sibling this screen replaces while it is up, and the player is the HUD's own sibling
    // (HUD -> Main -> Player), so a probe's fixture works too.
    Node* const parent = get_parent();
    if (parent != nullptr) {
        fps_counter_ = Object::cast_to<CanvasItem>(parent->get_node_or_null("FPSCounter"));
        Node* const main = parent->get_parent();
        if (main != nullptr) {
            player_ = Object::cast_to<Node3D>(main->get_node_or_null("Player"));
            chunk_manager_ = main->get_node_or_null("ChunkManager");
        }
    }
    // The GPU row's measurement has to be switched on for this viewport; the engine answers 0
    // for a viewport nobody asked to measure.
    Viewport* const viewport = get_viewport();
    if (viewport != nullptr) {
        viewport_rid_ = viewport->get_viewport_rid();
        RenderingServer::get_singleton()->viewport_set_measure_render_time(viewport_rid_, true);
    }
    build_sections();
    // Before the SPECS lines: the RAM row carries the modules' own description, which only the
    // native object can read.
    stats_ = create_stats();
    warm_stats();
    build_specs_lines();
    apply_scale();
    // The report is laid out to the screen, so a resize while it is up lays it out again.
    connect("resized", callable_mp(this, &DebugScreen::layout_report));
    set_visible(false);
    set_process(false);
}

void DebugScreen::_unhandled_input(const Ref<InputEvent>& event) {
    if (event.is_null()) {
        return;
    }
    // The report key is this screen's while it is up, and never otherwise: with the screen closed
    // P is the pose debug tool's route planner. Consumed even with the mouse released (chat over
    // the screen), so nothing underneath reads it as well.
    if (event->is_action_pressed(screen::kReportAction) && !event->is_echo() && open_) {
        Viewport* const viewport = get_viewport();
        if (viewport != nullptr) {
            viewport->set_input_as_handled();
        }
        if (Input::get_singleton()->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED) {
            set_report_open(!report_open_);
        }
        return;
    }
    if (!event->is_action_pressed(screen::kToggleAction) || event->is_echo()) {
        return;
    }
    // Gameplay only, like the other debug keys: with the mouse released the key belongs to
    // whatever is open.
    if (Input::get_singleton()->get_mouse_mode() != Input::MOUSE_MODE_CAPTURED) {
        return;
    }
    set_open(!open_);
}

void DebugScreen::_process(double delta) {
    if (std::abs(ui_scale() - last_scale_) > 1e-6) {
        apply_scale();
    }
    ++frames_;
    window_ += delta;
    frame_ms_total_ += delta * 1000.0;
    sample_frame_costs();
    if (window_ >= screen::kFpsWindow) {
        close_window();
    }
    tick_window_ += delta;
    if (tick_window_ >= screen::kTickWindow) {
        tick_window_ = 0.0;
        sample_tick();
    }
    readout_timer_ += delta;
    if (readout_timer_ >= screen::kReadoutInterval) {
        // Subtract rather than zero, so the refresh keeps the tick rate's phase on average
        // instead of drifting a little later every frame. One refresh is enough however late it
        // is: two ticks in one frame is one visible step.
        readout_timer_ = std::max(readout_timer_ - screen::kReadoutInterval, 0.0);
        refresh_readout();
    }
    if (report_open_) {
        report_timer_ += delta;
        if (report_timer_ >= screen::kReportInterval) {
            report_timer_ = std::max(report_timer_ - screen::kReportInterval, 0.0);
            refresh_report();
        }
    }
}

void DebugScreen::set_open(bool on) {
    if (on == open_) {
        return;
    }
    open_ = on;
    set_visible(on);
    // The crowd times each body only while this screen is up. FIRST, before the clock nodes
    // below: the screen can be opened on the title screen, where the crowd does not exist yet,
    // and one-shot wiring at open time then had nothing to wire.
    ensure_profiling(on);
    set_process(on);
    set_tick_clock(on);
    if (fps_counter_ != nullptr) {
        // The counter and this screen share the corner, and this screen reports the frame rate:
        // two readouts over one another is not a reading.
        if (on) {
            fps_counter_was_visible_ = fps_counter_->is_visible();
            fps_counter_->set_visible(false);
        } else {
            fps_counter_->set_visible(fps_counter_was_visible_);
        }
    }
    if (!on) {
        // The report is a page of this screen, not a window of its own.
        set_report_open(false);
        return;
    }
    // The current numbers, not the last ones from the previous time it was up. The rate and
    // frame time open on the engine's rolling average so the lines are readings from the first
    // frame; the first counted window replaces them.
    const double engine_fps = std::max(Engine::get_singleton()->get_frames_per_second(), 1.0);
    fps_ = static_cast<int32_t>(engine_fps);
    fps_line_ = debug_fmt("FPS: %d", fps_);
    frame_line_ = debug_fmt("Frame: %.2f ms", 1000.0 / engine_fps);
    frames_ = 0;
    window_ = 0.0;
    frame_ms_total_ = 0.0;
    readout_timer_ = 0.0;
    // The CPU clock's baseline belongs to the screen: opening it again must not count the hidden
    // frames' work.
    cpu_clock_seeded_ = false;
    crowd_seeded_ = false;
    crowd_prev_.clear();
    crowd_line_ = String("  Mob draw:     -");
    // And the speed's: a baseline from before the screen closed would average the time it was
    // down into the next reading.
    speed_measured_ = false;
    cpu_ms_total_ = 0.0;
    cpu_samples_ = 0;
    gpu_measured_ms_total_ = 0.0;
    gpu_measured_samples_ = 0;
    refresh_readout();
}

void DebugScreen::set_report_open(bool on) {
    if (on == report_open_) {
        return;
    }
    report_open_ = on;
    if (left_column_ != nullptr) {
        left_column_->set_visible(!on);
    }
    if (right_column_ != nullptr) {
        right_column_->set_visible(!on);
    }
    for (size_t i = 0; i < report_columns_.size(); ++i) {
        report_columns_[i]->set_visible(on && i == 0);
    }
    report_timer_ = 0.0;
    if (!on || report_columns_.empty()) {
        return;
    }
    report_build_ms_ = -1.0;
    report_build_max_ms_ = 0.0;
    // Seed the engine's window and throw the answer away: the first report covers the time since
    // the previous call, which on a session that never called it is the whole session.
    (void)call_report();
    // Throw that answer away, but lay the page out on the report that replaces it: the
    // font/column pairing is cached from this layout.
    refresh_report();
}
