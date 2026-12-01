#include "godot_bindings/mob_crowd.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/core/object.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace godot;

namespace {

// `roundi` from the script, without the float-to-int ambiguity of a cast.
int64_t round_ticks(double value) {
    return static_cast<int64_t>(std::llround(value));
}

} // namespace

MobCrowd::MobCrowd() {
    // Before any body's `_ready` can call `configure_sleep` or `register`. The script built this in
    // its own `_ready`; a body's ready is ordered after the crowd in the scene, but a probe can add
    // a body at any time, so the policy is made here.
    sleep_policy_ = Ref<MobSleep>(memnew(MobSleep));
}

void MobCrowd::_ready() {
    last_frame_ = -1;
    // Before every body, or the countdown is decremented on the frame after they asked and every
    // cycle pays one frame too many: 0.05 s is three frames at 60 Hz, which read as 15 Hz.
    set_physics_process_priority(-1000);
}

void MobCrowd::_bind_methods() {
    ClassDB::bind_method(D_METHOD("configure_sleep", "knobs"), &MobCrowd::configure_sleep);
    ClassDB::bind_method(D_METHOD("register", "sim", "owner_id"), &MobCrowd::register_body,
                         DEFVAL(0));
    ClassDB::bind_method(D_METHOD("unregister", "sim"), &MobCrowd::unregister_body);
    ClassDB::bind_method(D_METHOD("set_sleep_busy", "sim", "busy"), &MobCrowd::set_sleep_busy);
    ClassDB::bind_method(D_METHOD("wake_sleep", "sim", "window"), &MobCrowd::wake_sleep);
    ClassDB::bind_method(D_METHOD("_run_native_sleep", "delta"), &MobCrowd::run_native_sleep);
    ClassDB::bind_method(D_METHOD("poll_tick"), &MobCrowd::poll_tick);
    ClassDB::bind_method(D_METHOD("_refresh_cutoff", "frame"), &MobCrowd::refresh_cutoff);
    ClassDB::bind_method(D_METHOD("take_wake_slot"), &MobCrowd::take_wake_slot);
    ClassDB::bind_method(D_METHOD("note_asleep", "on", "sim"), &MobCrowd::note_asleep,
                         DEFVAL(Variant()));
    ClassDB::bind_method(D_METHOD("push_tick", "tick"), &MobCrowd::push_tick);
    ClassDB::bind_method(D_METHOD("_solve"), &MobCrowd::solve);
    ClassDB::bind_method(D_METHOD("_player"), &MobCrowd::player);
    ClassDB::bind_method(D_METHOD("note_profile", "usec", "tick_us", "push_us", "steer_us",
                                  "step_us", "poll_us", "hold_us", "drain_us"),
                         &MobCrowd::note_profile, DEFVAL(0), DEFVAL(0), DEFVAL(0), DEFVAL(0),
                         DEFVAL(0), DEFVAL(0), DEFVAL(0));
    ClassDB::bind_method(D_METHOD("note_process", "usec"), &MobCrowd::note_process);

    ClassDB::bind_method(D_METHOD("_get_asleep_count"), &MobCrowd::get_asleep_count);
    ClassDB::bind_method(D_METHOD("_get_solve_usec"), &MobCrowd::get_solve_usec);
    ClassDB::bind_method(D_METHOD("_get_push_solves"), &MobCrowd::get_push_solves);
    ClassDB::bind_method(D_METHOD("_get_sleep_usec"), &MobCrowd::get_sleep_usec);
    ClassDB::bind_method(D_METHOD("_get_sleep_runs"), &MobCrowd::get_sleep_runs);
    ClassDB::bind_method(D_METHOD("_get_process_usec"), &MobCrowd::get_process_usec);
    ClassDB::bind_method(D_METHOD("_get_process_frames"), &MobCrowd::get_process_frames);
    ClassDB::bind_method(D_METHOD("_get_profile_usec"), &MobCrowd::get_profile_usec);
    ClassDB::bind_method(D_METHOD("_get_profile_tick_usec"), &MobCrowd::get_profile_tick_usec);
    ClassDB::bind_method(D_METHOD("_get_profile_steer_usec"), &MobCrowd::get_profile_steer_usec);
    ClassDB::bind_method(D_METHOD("_get_profile_step_usec"), &MobCrowd::get_profile_step_usec);
    ClassDB::bind_method(D_METHOD("_get_profile_push_usec"), &MobCrowd::get_profile_push_usec);
    ClassDB::bind_method(D_METHOD("_get_profile_poll_usec"), &MobCrowd::get_profile_poll_usec);
    ClassDB::bind_method(D_METHOD("_get_profile_hold_usec"), &MobCrowd::get_profile_hold_usec);
    ClassDB::bind_method(D_METHOD("_get_profile_drain_usec"), &MobCrowd::get_profile_drain_usec);
    ClassDB::bind_method(D_METHOD("_get_sleep_cutoff"), &MobCrowd::get_sleep_cutoff);
    ClassDB::bind_method(D_METHOD("_get_poll_player"), &MobCrowd::get_poll_player);
    ClassDB::bind_method(D_METHOD("_get_poll_items"), &MobCrowd::get_poll_items);
    ClassDB::bind_method(D_METHOD("_get_poll_eyes"), &MobCrowd::get_poll_eyes);
    ClassDB::bind_method(D_METHOD("_get_parked"), &MobCrowd::get_parked);
    ClassDB::bind_method(D_METHOD("_get_native_sleep"), &MobCrowd::get_native_sleep);
    ClassDB::bind_method(D_METHOD("_set_native_sleep", "on"), &MobCrowd::set_native_sleep);
    ClassDB::bind_method(D_METHOD("_get_push_disabled"), &MobCrowd::get_push_disabled);
    ClassDB::bind_method(D_METHOD("_set_push_disabled", "on"), &MobCrowd::set_push_disabled);
    ClassDB::bind_method(D_METHOD("_get_profiling"), &MobCrowd::get_profiling);
    ClassDB::bind_method(D_METHOD("_set_profiling", "on"), &MobCrowd::set_profiling);

    ADD_PROPERTY(PropertyInfo(Variant::INT, "asleep_count"), "", "_get_asleep_count");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "solve_usec"), "", "_get_solve_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "push_solves"), "", "_get_push_solves");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "sleep_usec"), "", "_get_sleep_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "sleep_runs"), "", "_get_sleep_runs");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "process_usec"), "", "_get_process_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "process_frames"), "", "_get_process_frames");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "profile_usec"), "", "_get_profile_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "profile_tick_usec"), "", "_get_profile_tick_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "profile_steer_usec"), "", "_get_profile_steer_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "profile_step_usec"), "", "_get_profile_step_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "profile_push_usec"), "", "_get_profile_push_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "profile_poll_usec"), "", "_get_profile_poll_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "profile_hold_usec"), "", "_get_profile_hold_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "profile_drain_usec"), "", "_get_profile_drain_usec");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "sleep_cutoff"), "", "_get_sleep_cutoff");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "poll_player"), "", "_get_poll_player");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "poll_items"), "", "_get_poll_items");
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "poll_eyes"), "", "_get_poll_eyes");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_parked"), "", "_get_parked");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "native_sleep"), "_set_native_sleep",
                 "_get_native_sleep");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "push_disabled"), "_set_push_disabled",
                 "_get_push_disabled");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "profiling"), "_set_profiling", "_get_profiling");
}

void MobCrowd::_physics_process(double delta) {
    // Capped at one period plus this frame. Uncapped, every second in which no body ticked (none
    // spawned yet, or all parked) was owed afterwards, and bodies that tick on every physics frame
    // would pay it off at one solve a FRAME: three pushes a tick until the debt was gone.
    solve_accum_ = std::min(solve_accum_ + delta, kSolveSeconds + delta);
    if (native_sleep_) run_native_sleep(delta);
}

void MobCrowd::configure_sleep(const Dictionary& knobs) {
    if (sleep_policy_.is_valid()) sleep_policy_->configure(knobs);
}

bool MobCrowd::has_body(const Ref<MobBody>& sim) const {
    if (!sim.is_valid()) return false;
    for (const Ref<MobBody>& body : bodies_) {
        if (body.ptr() == sim.ptr()) return true;
    }
    return false;
}

void MobCrowd::register_body(const Ref<MobBody>& sim, int64_t owner_id) {
    if (!sim.is_valid() || has_body(sim)) return;
    bodies_.push_back(sim);
    // Deals the crowd's thinking out over the physics frames of one tick (three at 60 Hz). A batch
    // spawned on one frame otherwise decides on the same frame for as long as it stays awake.
    const int64_t rate = Engine::get_singleton()->get_physics_ticks_per_second();
    const int64_t frames = std::max<int64_t>(round_ticks(static_cast<double>(rate) * kSolveSeconds), 1);
    sim->set_tick_phase((static_cast<double>(next_phase_ % frames) + 0.5) / static_cast<double>(frames));
    ++next_phase_;
    if (sleep_policy_.is_valid() && owner_id != 0) {
        const int64_t slot = sleep_policy_->register_body(sim, owner_id);
        if (slot >= 0) sleep_slot_[sim.ptr()] = slot;
    }
}

void MobCrowd::unregister_body(const Ref<MobBody>& sim) {
    if (!sim.is_valid()) return;
    const MobBody* key = sim.ptr();
    // Only the named sim, as the script's `Array.erase` did. Other invalid refs are pruned by the
    // next solve; removing them here would be a second, differently-timed cleanup.
    bodies_.erase(std::remove_if(bodies_.begin(), bodies_.end(),
                                 [key](const Ref<MobBody>& body) { return body.ptr() == key; }),
                  bodies_.end());
    // Deliberately NOT `parked_.erase(key)`: the script's `unregister` did not either, and a body
    // unregistered while parked and then re-registered without `note_asleep(false)` must stay an
    // obstacle. A freed key is dropped by `prune_bodies` on the next solve.
    const auto found = sleep_slot_.find(key);
    if (found != sleep_slot_.end()) {
        if (sleep_policy_.is_valid()) sleep_policy_->unregister(found->second);
        sleep_slot_.erase(found);
    }
}

void MobCrowd::set_sleep_busy(const Ref<MobBody>& sim, bool busy) {
    if (!sim.is_valid() || !sleep_policy_.is_valid()) return;
    const auto found = sleep_slot_.find(sim.ptr());
    if (found != sleep_slot_.end()) sleep_policy_->set_busy(found->second, busy);
}

void MobCrowd::wake_sleep(const Ref<MobBody>& sim, double window) {
    if (!sim.is_valid() || !sleep_policy_.is_valid()) return;
    const auto found = sleep_slot_.find(sim.ptr());
    if (found != sleep_slot_.end()) {
        sleep_policy_->wake(found->second, static_cast<float>(window));
    }
}

void MobCrowd::run_native_sleep(double delta) {
    if (!sleep_policy_.is_valid()) return;
    // The shared poll resolves the player for everybody, and nothing else calls it on this path.
    poll_tick();
    Node3D* who = resolve_poll_player();
    const bool has_player = who != nullptr;
    const Vector3 at = has_player ? who->get_global_position() : Vector3(0, 0, 0);
    const int64_t mark = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    const PackedInt32Array events =
        sleep_policy_->run(static_cast<float>(delta), at, has_player);
    const PackedFloat32Array hurts = sleep_policy_->get_hurt();
    sleep_usec_ += static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - mark;
    ++sleep_runs_;
    // `slot * 4 + kind`: 1 park, 2 wake, 3 hurt. A node that went away between the pass and the
    // dispatch is skipped -- the slot is freed on the body's own `_exit_tree`, which can run after
    // this frame's pass has already read the body.
    for (int64_t i = 0; i < events.size(); ++i) {
        const int32_t code = events[static_cast<int>(i)];
        const int64_t owner = sleep_policy_->get_owner(code >> 2);
        Node* node = Object::cast_to<Node>(ObjectDB::get_instance(owner));
        if (node == nullptr || !node->is_inside_tree()) continue;
        switch (code & 3) {
            case 1:
                node->call("_on_native_park");
                break;
            case 2:
                node->call("_on_native_wake");
                break;
            case 3: {
                const double hurt =
                    i < hurts.size() ? static_cast<double>(hurts[static_cast<int>(i)]) : 0.0;
                node->call("_take_hurt", hurt);
                break;
            }
            default:
                break;
        }
    }
}

Node3D* MobCrowd::resolve_poll_player() const {
    return Object::cast_to<Node3D>(ObjectDB::get_instance(poll_player_id_));
}

Node3D* MobCrowd::get_poll_player() const { return resolve_poll_player(); }

Node* MobCrowd::get_poll_items() const {
    return Object::cast_to<Node>(ObjectDB::get_instance(poll_items_id_));
}

Dictionary MobCrowd::get_parked() const {
    Dictionary out;
    for (const auto& entry : parked_) {
        if (entry.second.is_valid()) out[entry.second] = true;
    }
    return out;
}

void MobCrowd::poll_tick() {
    const int64_t frame = static_cast<int64_t>(Engine::get_singleton()->get_physics_frames());
    if (frame == poll_frame_) return;
    poll_frame_ = frame;
    if (profiling_) {
        if (profile_frame_ < 0) {
            // The frame this window opens on. This is the only writer of `profile_frame_`, so
            // leaving it to the publish branch below is a latch that never opens.
            profile_frame_ = frame;
        } else if (frame != profile_frame_) {
            profile_usec_ = profile_sum_;
            profile_tick_usec_ = profile_tick_sum_;
            profile_steer_usec_ = profile_steer_sum_;
            profile_step_usec_ = profile_step_sum_;
            profile_push_usec_ = profile_push_sum_;
            profile_poll_usec_ = profile_poll_sum_;
            profile_hold_usec_ = profile_hold_sum_;
            profile_drain_usec_ = profile_drain_sum_;
            profile_sum_ = 0;
            profile_tick_sum_ = 0;
            profile_steer_sum_ = 0;
            profile_step_sum_ = 0;
            profile_push_sum_ = 0;
            profile_poll_sum_ = 0;
            profile_hold_sum_ = 0;
            profile_drain_sum_ = 0;
            profile_frame_ = frame;
        }
    }
    SceneTree* tree = get_tree();
    if (tree == nullptr) return;
    Node* scene = tree->get_current_scene();
    poll_player_id_ = 0;
    if (scene != nullptr) {
        if (Node3D* found = Object::cast_to<Node3D>(scene->get_node_or_null(NodePath("Player")))) {
            poll_player_id_ = found->get_instance_id();
        }
    }
    // The eye point is the player's OWN (`PlayerController.get_aim_origin`), not a copy of a height
    // constant kept here: a goblin looking at a crouching player has to look at where the eyes are.
    poll_eyes_ = Vector3(0, 0, 0);
    if (Node3D* found = resolve_poll_player()) {
        if (found->has_method("get_aim_origin")) {
            poll_eyes_ = found->call("get_aim_origin");
        } else {
            poll_eyes_ = found->get_global_position();
        }
    }
    poll_items_id_ = 0;
    if (tree->get_root() != nullptr) {
        if (Node* items = tree->get_root()->get_node_or_null(NodePath("DroppedItems"))) {
            poll_items_id_ = items->get_instance_id();
        }
    }
    refresh_cutoff(frame);
}

void MobCrowd::refresh_cutoff(int64_t frame) {
    if (frame - cutoff_frame_ < kCutoffEvery) return;
    cutoff_frame_ = frame;
    Node3D* who = resolve_poll_player();
    if (who == nullptr || static_cast<int64_t>(bodies_.size()) <= kSleepBudget) {
        sleep_cutoff_ = std::numeric_limits<double>::infinity();
        return;
    }
    const Vector3 here = who->get_global_position();
    std::vector<float> distances;
    distances.reserve(bodies_.size());
    for (const Ref<MobBody>& sim : bodies_) {
        if (!sim.is_valid()) continue;
        distances.push_back(
            static_cast<float>(sim->get_tick_position().distance_to(here)));
    }
    if (static_cast<int64_t>(distances.size()) <= kSleepBudget) {
        sleep_cutoff_ = std::numeric_limits<double>::infinity();
        return;
    }
    const int nth = kSleepBudget - 1;
    std::nth_element(distances.begin(), distances.begin() + nth, distances.end());
    sleep_cutoff_ = distances[static_cast<size_t>(nth)];
}

bool MobCrowd::take_wake_slot() {
    const int64_t frame = static_cast<int64_t>(Engine::get_singleton()->get_physics_frames());
    if (frame != wake_frame_) {
        wake_frame_ = frame;
        wake_used_ = 0;
    }
    if (wake_used_ >= kWakeSlotsPerFrame) return false;
    ++wake_used_;
    return true;
}

void MobCrowd::note_asleep(bool on, const Ref<MobBody>& sim) {
    asleep_count_ = std::max<int64_t>(asleep_count_ + (on ? 1 : -1), 0);
    if (!sim.is_valid()) return;
    if (on) {
        parked_[sim.ptr()] = sim;
    } else {
        parked_.erase(sim.ptr());
    }
}

void MobCrowd::note_profile(int64_t usec, int64_t tick_us, int64_t push_us, int64_t steer_us,
                            int64_t step_us, int64_t poll_us, int64_t hold_us, int64_t drain_us) {
    profile_sum_ += usec;
    profile_tick_sum_ += tick_us;
    profile_push_sum_ += push_us;
    profile_steer_sum_ += steer_us;
    profile_step_sum_ += step_us;
    profile_poll_sum_ += poll_us;
    profile_hold_sum_ += hold_us;
    profile_drain_sum_ += drain_us;
}

void MobCrowd::note_process(int64_t usec) {
    process_usec_ += usec;
    const int64_t frame = static_cast<int64_t>(Engine::get_singleton()->get_process_frames());
    if (frame != process_frame_) {
        process_frame_ = frame;
        ++process_frames_;
    }
}

void MobCrowd::prune_bodies() {
    std::vector<Ref<MobBody>> live;
    live.reserve(bodies_.size());
    for (const Ref<MobBody>& sim : bodies_) {
        if (sim.is_valid()) live.push_back(sim);
    }
    if (live.size() == bodies_.size()) return;
    bodies_ = std::move(live);
    // Only an invalid Ref is dropped. A valid body that was unregistered while parked stays in
    // the map, exactly as the script's dictionary kept it, so re-registering it is still parked.
    for (auto it = parked_.begin(); it != parked_.end();) {
        if (!it->second.is_valid()) {
            it = parked_.erase(it);
        } else {
            ++it;
        }
    }
}
