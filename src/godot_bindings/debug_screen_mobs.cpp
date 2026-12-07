#include "godot_bindings/debug_screen.hpp"

#include "godot_bindings/debug_format.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <vector>

using namespace godot;

// The crowd's counters, switched on while this screen is up and off when it closes. Idempotent,
// and asserted from `refresh_readout` as well as from `set_open`, because the screen can be opened
// before the crowd exists (the title screen sits over the live world, and the crowd is made with
// the world). A crowd without `profiling` is left alone rather than written to.
void DebugScreen::ensure_profiling(bool on) {
    Node* const crowd = resolve_mob_crowd();
    if (crowd == nullptr) {
        return;
    }
    const Variant value = crowd->get("profiling");
    if (value.get_type() == Variant::NIL) {
        return;
    }
    if (static_cast<bool>(value) != on) {
        crowd->set("profiling", on);
    }
}

// The crowd node, under the root and so not necessarily present at `_ready` (a world reload makes
// a new one): resolved again when the reference goes stale, and null for a world with no crowd.
Node* DebugScreen::resolve_mob_crowd() {
    if (mob_crowd_ != nullptr && UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(mob_crowd_->get_instance_id()))) {
        return mob_crowd_;
    }
    SceneTree* const tree = get_tree();
    mob_crowd_ = tree != nullptr ? tree->get_root()->get_node_or_null("Main/MobCrowd") : nullptr;
    return mob_crowd_;
}

// Every mob's batch, made on the first body's registration and living under the root: resolved by
// group every reading, because a name only finds the first (`BodyBatch2` is the second mob's).
std::vector<Node*> DebugScreen::resolve_batches() {
    std::vector<Node*> out;
    SceneTree* const tree = get_tree();
    if (tree == nullptr) {
        return out;
    }
    const Array nodes = tree->get_nodes_in_group("body_batch");
    for (int64_t i = 0; i < nodes.size(); ++i) {
        Node* const node = Object::cast_to<Node>(nodes[i]);
        if (node != nullptr && UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(node->get_instance_id())) &&
            node->has_method("used_slots")) {
            out.push_back(node);
        }
    }
    return out;
}

// The bodies every batch is drawing, summed: one batch per source mesh.
int32_t DebugScreen::batch_bodies() {
    int32_t bodies = 0;
    for (Node* const batch : resolve_batches()) {
        bodies += static_cast<int32_t>(batch->call("used_slots"));
    }
    return bodies;
}

// The crowd's own body pass this frame -- each batch's pose call and its draw -- averaged over the
// frames since the previous reading, summed across batches and divided by the bodies they drew.
String DebugScreen::crowd_reading() {
    const std::vector<Node*> batches = resolve_batches();
    if (batches.empty()) {
        return String("  Mob draw:     -");
    }
    double frame_ms = 0.0;
    double pose_ms = 0.0;
    double draw_ms = 0.0;
    int32_t bodies = 0;
    bool measured = false;
    const bool seeded = crowd_seeded_;
    crowd_seeded_ = true;
    for (Node* const batch : batches) {
        if (!batch->has_method("get_crowd_clock")) {
            continue;
        }
        const Dictionary clock = batch->call("get_crowd_clock");
        const int64_t key = static_cast<int64_t>(batch->get_instance_id());
        const auto found = crowd_prev_.find(key);
        const Dictionary previous = found != crowd_prev_.end() ? found->second : Dictionary();
        crowd_prev_[key] = clock;
        bodies += static_cast<int32_t>(batch->call("used_slots"));
        if (previous.is_empty() || !seeded) {
            continue;
        }
        const int64_t frames =
            static_cast<int64_t>(clock.get("count", 0)) - static_cast<int64_t>(previous.get("count", 0));
        const int64_t elapsed_us = static_cast<int64_t>(clock.get("total_us", 0)) -
                                   static_cast<int64_t>(previous.get("total_us", 0));
        const int64_t elapsed_pose = static_cast<int64_t>(clock.get("pose_us", 0)) -
                                     static_cast<int64_t>(previous.get("pose_us", 0));
        const int64_t elapsed_draw = static_cast<int64_t>(clock.get("draw_us", 0)) -
                                     static_cast<int64_t>(previous.get("draw_us", 0));
        if (frames <= 0 || elapsed_us < 0) {
            continue;
        }
        frame_ms += (static_cast<double>(elapsed_us) / 1000.0) / static_cast<double>(frames);
        pose_ms += std::max(static_cast<double>(elapsed_pose), 0.0) / 1000.0 /
                   static_cast<double>(frames);
        draw_ms += std::max(static_cast<double>(elapsed_draw), 0.0) / 1000.0 /
                   static_cast<double>(frames);
        measured = true;
    }
    if (!measured) {
        return String("  Mob draw:     -");
    }
    if (bodies <= 0) {
        return debug_fmt("  Mob draw:     %.3f ms (pose %.3f / draw %.3f)", frame_ms, pose_ms,
                         draw_ms);
    }
    return debug_fmt("  Mob draw:     %.3f ms (pose %.3f / draw %.3f, %.1f us a body)", frame_ms,
                     pose_ms, draw_ms, frame_ms * 1000.0 / static_cast<double>(bodies));
}

// The bodies' own render-frame cost: every drawn body's `_process` (the position lerp and the
// turn), summed over the render frames between two readings. Parked bodies are in it: their pose
// is held but their lerp and turn still run.
String DebugScreen::process_reading() {
    Node* const crowd = resolve_mob_crowd();
    if (crowd == nullptr) {
        return String("  Mob update:   -");
    }
    const Variant total_value = crowd->get("process_usec");
    const Variant frame_value = crowd->get("process_frames");
    if (total_value.get_type() == Variant::NIL || frame_value.get_type() == Variant::NIL) {
        return String("  Mob update:   -");
    }
    const int64_t total = static_cast<int64_t>(total_value);
    const int64_t frames = static_cast<int64_t>(frame_value);
    const int64_t elapsed_us = total - process_total_us_;
    const int64_t elapsed_frames = frames - process_count_;
    process_total_us_ = total;
    process_count_ = frames;
    const bool seeded = process_seeded_;
    process_seeded_ = true;
    if (!seeded || elapsed_frames <= 0 || elapsed_us < 0) {
        return String("  Mob update:   -");
    }
    const double frame_ms = (static_cast<double>(elapsed_us) / 1000.0) /
                            static_cast<double>(elapsed_frames);
    const int32_t bodies = batch_bodies();
    if (bodies <= 0) {
        return debug_fmt("  Mob update:   %.3f ms", frame_ms);
    }
    return debug_fmt("  Mob update:   %.3f ms (%.1f us x %d bodies)", frame_ms,
                     frame_ms * 1000.0 / static_cast<double>(bodies), bodies);
}

// The whole crowd's sleep policy, which is one native call a physics frame (`MobSleep`), diffed
// between two readings and divided by the render frames between them.
String DebugScreen::sleep_reading() {
    Node* const crowd = get_node_or_null("/root/Main/MobCrowd");
    const Variant native_sleep = crowd != nullptr ? crowd->get("native_sleep") : Variant();
    if (crowd == nullptr || !crowd->has_method("get") ||
        native_sleep.get_type() == Variant::NIL || !static_cast<bool>(native_sleep)) {
        sleep_seeded_ = true;
        return String("  Sleep policy: - (per body)");
    }
    const Variant total_value = crowd->get("sleep_usec");
    const Variant runs_value = crowd->get("sleep_runs");
    const int64_t frames = static_cast<int64_t>(Engine::get_singleton()->get_physics_frames());
    const int64_t total = total_value.get_type() != Variant::NIL ? static_cast<int64_t>(total_value) : 0;
    const int64_t runs = runs_value.get_type() != Variant::NIL ? static_cast<int64_t>(runs_value) : 0;
    const int64_t elapsed_us = total - sleep_total_us_;
    const int64_t elapsed_frames = frames - sleep_frames_;
    sleep_total_us_ = total;
    sleep_frames_ = frames;
    const bool seeded = sleep_seeded_;
    sleep_seeded_ = true;
    if (!seeded || elapsed_frames <= 0 || elapsed_us < 0) {
        return String("  Sleep policy: - (per body)");
    }
    return debug_fmt("  Sleep policy: %.3f ms (%d runs, %d parked)",
                     static_cast<double>(elapsed_us) / 1000.0 /
                         static_cast<double>(elapsed_frames),
                     static_cast<int32_t>(runs),
                     static_cast<int32_t>(static_cast<int64_t>(crowd->get("asleep_count"))));
}

// The torch gather's own render-frame cost: every goblin visited, both hands asked, the three
// arrays rebuilt and compared. `light spheres in frustum` is the row's own qualifier -- how many
// carriers survived the sphere test on their BODY -- and is not a count of goblins on screen.
String DebugScreen::lights_reading() {
    Node* const lights = resolve_mob_lights();
    if (lights == nullptr) {
        return String("  Mob lights:   -");
    }
    const Variant total_value = lights->get("process_usec");
    const Variant frame_value = lights->get("process_frames");
    if (total_value.get_type() == Variant::NIL || frame_value.get_type() == Variant::NIL) {
        return String("  Mob lights:   -");
    }
    const int64_t total = static_cast<int64_t>(total_value);
    const int64_t frames = static_cast<int64_t>(frame_value);
    const Variant push_value = lights->get("push_usec");
    const int64_t push = push_value.get_type() != Variant::NIL ? static_cast<int64_t>(push_value) : 0;
    const int64_t elapsed_us = total - lights_total_us_;
    const int64_t elapsed_push = push - lights_push_us_;
    const int64_t elapsed_frames = frames - lights_frames_;
    lights_total_us_ = total;
    lights_push_us_ = push;
    lights_frames_ = frames;
    const bool seeded = lights_seeded_;
    lights_seeded_ = true;
    if (!seeded || elapsed_frames <= 0 || elapsed_us < 0) {
        return String("  Mob lights:   -");
    }
    const Variant pass_value = lights->get("frustum_pass");
    const Variant seen_value = lights->get("frustum_seen");
    return debug_fmt(
        "  Mob lights:   %.3f ms (push %.3f, %d/%d light spheres in frustum)",
        (static_cast<double>(elapsed_us) / 1000.0) / static_cast<double>(elapsed_frames),
        std::max(static_cast<double>(elapsed_push), 0.0) / 1000.0 /
            static_cast<double>(elapsed_frames),
        pass_value.get_type() != Variant::NIL ? static_cast<int32_t>(pass_value) : 0,
        seen_value.get_type() != Variant::NIL ? static_cast<int32_t>(seen_value) : 0);
}

// The node that gathers the crowd's torches, under the root beside the crowd itself.
Node* DebugScreen::resolve_mob_lights() {
    if (mob_lights_ != nullptr && UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(mob_lights_->get_instance_id()))) {
        return mob_lights_;
    }
    SceneTree* const tree = get_tree();
    mob_lights_ = tree != nullptr ? tree->get_root()->get_node_or_null("Main/MobLights") : nullptr;
    return mob_lights_;
}

// What the goblins' own physics costs, against the whole physics step and against the bodies that
// are actually awake. `MobCrowd.profile_usec` is the last complete physics frame of
// `_physics_process` time; the per-body figure is that divided by the awake count.
String DebugScreen::goblin_line() {
    Node* const crowd = resolve_mob_crowd();
    if (crowd == nullptr) {
        return String("  Mob physics:  -");
    }
    const int64_t total = static_cast<int64_t>(crowd->get("profile_usec"));
    // Not a fault: the counters publish a WINDOW of frames, so the first refresh after the screen
    // opens has nothing in it yet.
    if (total <= 0 && static_cast<bool>(crowd->get("profiling"))) {
        return String("  Mob physics:  warming up");
    }
    const int32_t parked = static_cast<int32_t>(static_cast<int64_t>(crowd->get("asleep_count")));
    int32_t drawn = batch_bodies();
    if (drawn <= 0) {
        drawn = parked;
    }
    const int32_t awake = std::max(drawn - parked, 0);
    if (total <= 0) {
        return String("  Mob physics:  -");
    }
    if (awake <= 0) {
        return debug_fmt("  Mob physics:  %d us", static_cast<int32_t>(total));
    }
    return debug_fmt("  Mob physics:  %d us (%.1f us x %d awake)", static_cast<int32_t>(total),
                     static_cast<double>(total) / static_cast<double>(awake), awake);
}

// The goblin row, split into the phases a body's frame is made of. Absolute microseconds, so
// `tick + steer + step + rest` is the row above it; a parked body pays only `rest`.
String DebugScreen::goblin_split_line() {
    Node* const crowd = resolve_mob_crowd();
    if (crowd == nullptr) {
        return String("  Mob phases:   -");
    }
    const int64_t total = static_cast<int64_t>(crowd->get("profile_usec"));
    if (total <= 0) {
        return static_cast<bool>(crowd->get("profiling")) ? String("  Mob phases:   warming up")
                                                          : String("  Mob phases:   -");
    }
    const int64_t tick = static_cast<int64_t>(crowd->get("profile_tick_usec"));
    const int64_t steer = static_cast<int64_t>(crowd->get("profile_steer_usec"));
    const int64_t step = static_cast<int64_t>(crowd->get("profile_step_usec"));
    const int64_t push = static_cast<int64_t>(crowd->get("profile_push_usec"));
    const int64_t poll = static_cast<int64_t>(crowd->get("profile_poll_usec"));
    const int64_t hold = static_cast<int64_t>(crowd->get("profile_hold_usec"));
    const int64_t drain = static_cast<int64_t>(crowd->get("profile_drain_usec"));
    const int64_t rest = std::max(total - tick - steer - step, static_cast<int64_t>(0));
    // One row, not four: the sub-boxes are parenthesised next to the phase they come out of, so
    // the whole split adds up in front of you.
    return debug_fmt(
        "  Mob phases:   tick %d (push %d / decide %d) / steer %d / step %d / rest %d "
        "(poll %d / hold %d / drain %d / gap %d) us",
        static_cast<int32_t>(tick), static_cast<int32_t>(push),
        static_cast<int32_t>(std::max(tick - push, static_cast<int64_t>(0))),
        static_cast<int32_t>(steer), static_cast<int32_t>(step), static_cast<int32_t>(rest),
        static_cast<int32_t>(poll), static_cast<int32_t>(hold), static_cast<int32_t>(drain),
        static_cast<int32_t>(std::max(rest - poll - hold - drain, static_cast<int64_t>(0))));
}

// How many goblins the sleep policy has parked right now, against the crowd the batch is drawing.
// A parked goblin is still drawn and still counted, it just is not thinking.
String DebugScreen::asleep_line() {
    Node* const crowd = resolve_mob_crowd();
    if (crowd == nullptr) {
        return String("  Asleep:       -");
    }
    const int32_t parked = static_cast<int32_t>(static_cast<int64_t>(crowd->get("asleep_count")));
    const int32_t drawn = batch_bodies();
    if (drawn <= 0) {
        return debug_fmt("  Asleep:       %d", parked);
    }
    return debug_fmt("  Asleep:       %d / %d", parked, drawn);
}
