#include "godot_bindings/goblin.hpp"

#include <godot_cpp/core/class_db.hpp>

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/goblin_config.hpp"

using namespace godot;
using namespace goblin_cfg;

// The bound surface: what GDScript sees, which is the script it replaces.
//
// The script's public methods are bound under their own names, and its private fields -- the ones
// the behaviour probes drive a body by writing -- are bound as properties under the script's own
// names too (`_idle_ticks`, `_route`, ...). That is not a debugging surface bolted on afterwards:
// `probes/probe_goblin_*.gd` set those fields directly, so the port keeps them reachable or the
// proof that it behaves identically cannot be run at all.
//
// The four that are not plain fields have real setters here: `_route` converts between the
// `Array[Vector3]` a probe writes and the `std::vector<Vector3>` the walk loops over, `_enemy` and
// `_chunk_manager` and `_trace_node` hold instance ids rather than raw pointers, and `_sim` takes
// the Ref directly.

// --- The mob's identity ----------------------------------------------------------------------
// The key of its entry in data/mobs.json. The body reads it at spawn (attributes, behaviour
// profile, loot table, equipment), so a spawner names the mob before adding the body. Writing it
// later re-reads those four (a debug hook), but NOT the model or the groups: the look is the
// spawner's, so changing it means spawning another body. The equipment is ROLLED again, not
// kept: a body that becomes a zombie must not still be holding the goblin's torch (and one
// that becomes a goblin gets its entry's own chance).

void Goblin::set_prop_mob_type(const String& v) {
    const String wanted = v.strip_edges();
    mob_type_ = wanted.is_empty() ? String(kDefaultMobType) : wanted;
    if (is_inside_tree()) {
        apply_attributes();
        roll_offhand();
    }
}

String Goblin::get_prop_mob_type() const {
    return mob_type_;
}

// --- The four non-trivial properties ----------------------------------------------------------

void Goblin::set_prop_route(const Array& v) {
    route_.clear();
    route_.reserve(static_cast<size_t>(v.size()));
    for (int64_t i = 0; i < v.size(); ++i) {
        if (v[i].get_type() == Variant::VECTOR3) route_.push_back(v[i]);
    }
}

Array Goblin::get_prop_route() const {
    Array out;
    out.resize(static_cast<int64_t>(route_.size()));
    for (size_t i = 0; i < route_.size(); ++i) out.set(static_cast<int64_t>(i), route_[i]);
    return out;
}

void Goblin::set_prop_enemy(Node3D* v) {
    enemy_id_ = v != nullptr ? v->get_instance_id() : 0;
}

Node3D* Goblin::get_prop_enemy() const {
    return enemy();
}

void Goblin::set_prop_chunk_manager(Node* v) {
    chunk_node_ = v;
    chunks_ = Object::cast_to<VoxelEngine::ChunkManager>(v);
}

Node* Goblin::get_prop_chunk_manager() const {
    return chunk_node_;
}

void Goblin::set_prop_trace_node(Node* v) {
    trace_node_id_ = v != nullptr ? v->get_instance_id() : 0;
}

Node* Goblin::get_prop_trace_node() const {
    return get_trace();
}

void Goblin::_bind_methods() {
    // --- What the game calls ------------------------------------------------------------------
    ClassDB::bind_method(D_METHOD("body_size"), &Goblin::body_size);
    ClassDB::bind_method(D_METHOD("stroll_now"), &Goblin::stroll_now);
    ClassDB::bind_method(D_METHOD("teleport", "to"), &Goblin::teleport);
    ClassDB::bind_method(D_METHOD("apply_knockback", "attacker_position", "extra_velocity",
                                  "damage"),
                         &Goblin::apply_knockback, DEFVAL(Vector3(0, 0, 0)),
                         DEFVAL(kPunchDamage));
    ClassDB::bind_method(D_METHOD("take_anger", "attacker"), &Goblin::take_anger);
    ClassDB::bind_method(D_METHOD("take_damage", "amount"), &Goblin::take_damage);
    ClassDB::bind_method(D_METHOD("die"), &Goblin::die);
    ClassDB::bind_method(D_METHOD("get_offhand_item"), &Goblin::get_offhand_item);
    ClassDB::bind_method(D_METHOD("get_main_hand_item"), &Goblin::get_main_hand_item);
    ClassDB::bind_method(D_METHOD("get_main_hand_position"), &Goblin::get_main_hand_position);
    ClassDB::bind_method(D_METHOD("get_offhand_position"), &Goblin::get_offhand_position);
    ClassDB::bind_method(D_METHOD("get_health"), &Goblin::get_health);
    ClassDB::bind_method(D_METHOD("get_max_health"), &Goblin::get_max_health);
    ClassDB::bind_method(D_METHOD("get_move_speed"), &Goblin::get_move_speed);
    ClassDB::bind_method(D_METHOD("get_speed_multiplier"), &Goblin::get_speed_multiplier);
    ClassDB::bind_method(D_METHOD("get_velocity"), &Goblin::get_velocity);
    ClassDB::bind_method(D_METHOD("is_on_ground"), &Goblin::is_on_ground);
    ClassDB::bind_method(D_METHOD("walk_to", "target", "expansions", "max_ms"), &Goblin::walk_to,
                         DEFVAL(kStrollExpansions), DEFVAL(kStrollMaxMs));
    ClassDB::bind_method(D_METHOD("trace_state"), &Goblin::trace_state);

    // --- The pieces the probes drive directly -------------------------------------------------
    ClassDB::bind_method(D_METHOD("_advance_ticks", "ticks"), &Goblin::_advance_ticks);
    ClassDB::bind_method(D_METHOD("_steer"), &Goblin::_steer);
    ClassDB::bind_method(D_METHOD("_walk"), &Goblin::_walk);
    ClassDB::bind_method(D_METHOD("_swim", "feet"), &Goblin::_swim);
    ClassDB::bind_method(D_METHOD("_swim_along", "feet"), &Goblin::_swim_along);
    ClassDB::bind_method(D_METHOD("_lip_clock", "feet"), &Goblin::_lip_clock);
    ClassDB::bind_method(D_METHOD("_update_enemy", "ticks"), &Goblin::_update_enemy);
    ClassDB::bind_method(D_METHOD("_update_gaze", "ticks"), &Goblin::_update_gaze);
    ClassDB::bind_method(D_METHOD("_pick_walk_look", "dir"), &Goblin::_pick_walk_look);
    ClassDB::bind_method(D_METHOD("_take_route", "result", "source"), &Goblin::_take_route,
                         DEFVAL(String("plan")));
    ClassDB::bind_method(D_METHOD("_hop_ahead", "cell", "feet"), &Goblin::_hop_ahead);
    ClassDB::bind_method(D_METHOD("_route_level_ok", "cell", "feet"), &Goblin::_route_level_ok);
    ClassDB::bind_method(D_METHOD("_steps_down", "cell", "feet"), &Goblin::_steps_down);
    ClassDB::bind_method(D_METHOD("_standing_cell", "feet"), &Goblin::_standing_cell);
    ClassDB::bind_method(D_METHOD("_stand_over", "x", "z", "feet_y"), &Goblin::_stand_over);
    ClassDB::bind_method(D_METHOD("_rise_clock", "feet", "cell"), &Goblin::_rise_clock);
    ClassDB::bind_method(D_METHOD("_abandon_route"), &Goblin::_abandon_route);
    ClassDB::bind_method(D_METHOD("_give_up"), &Goblin::_give_up);
    ClassDB::bind_method(D_METHOD("_cancel_loot"), &Goblin::_cancel_loot);
    ClassDB::bind_method(D_METHOD("_loot_look", "ticks"), &Goblin::_loot_look);
    ClassDB::bind_method(D_METHOD("_set_look", "point"), &Goblin::_set_look);
    ClassDB::bind_method(D_METHOD("_clear_look"), &Goblin::_clear_look);
    ClassDB::bind_method(D_METHOD("_set_inspect_pose", "on"), &Goblin::_set_inspect_pose);
    ClassDB::bind_method(D_METHOD("_held_items"), &Goblin::_held_items);
    ClassDB::bind_method(D_METHOD("_on_native_park"), &Goblin::_on_native_park);
    ClassDB::bind_method(D_METHOD("_on_native_wake"), &Goblin::_on_native_wake);
    ClassDB::bind_method(D_METHOD("_take_hurt", "amount"), &Goblin::_take_hurt);

    // The script's own names for the sleep hooks. Every GDScript function was callable by name, so
    // `probe_goblin_swarm.gd` parks bodies through `_set_asleep` and reads `_sleep_awake_distance`;
    // the port's un-prefixed spellings stay bound beside them for the C++ side's own calls.
    ClassDB::bind_method(D_METHOD("_set_asleep", "on"), &Goblin::set_asleep);
    ClassDB::bind_method(D_METHOD("_sleep_awake_distance"), &Goblin::sleep_awake_distance);
    // The probe's door into "it was hit": a passive body runs from a blow it never
    // took a target for, and `apply_knockback` would push a stub body that has no
    // `shove`.
    ClassDB::bind_method(D_METHOD("provoke", "at"), &Goblin::provoke);

    // --- The script's fields, under the script's own names -------------------------------------
#define GOBLIN_BIND_PROP(name, type)                                                     \
    ClassDB::bind_method(D_METHOD("set_prop_" #name, "value"), &Goblin::set_prop_##name); \
    ClassDB::bind_method(D_METHOD("get_prop_" #name), &Goblin::get_prop_##name);          \
    ADD_PROPERTY(PropertyInfo(Variant::type, "_" #name), "set_prop_" #name, "get_prop_" #name)

// Three of the script's fields were PUBLIC (`var speed_state`, `var main_hand_item`, `var
// offhand_item`), so the probes write their bare names -- `probe_goblin_loot` arms a body with
// `body.set("offhand_item", torch)` before killing it. Underscoring those would silently set
// nothing and read back as an empty-handed goblin.
#define GOBLIN_BIND_PUBLIC(name, type)                                                   \
    ClassDB::bind_method(D_METHOD("set_prop_" #name, "value"), &Goblin::set_prop_##name); \
    ClassDB::bind_method(D_METHOD("get_prop_" #name), &Goblin::get_prop_##name);          \
    ADD_PROPERTY(PropertyInfo(Variant::type, #name), "set_prop_" #name, "get_prop_" #name)

    GOBLIN_BIND_PROP(health, FLOAT);
    GOBLIN_BIND_PROP(max_health, FLOAT);
    GOBLIN_BIND_PROP(idle_ticks, INT);
    GOBLIN_BIND_PROP(loot_target, VECTOR3);
    GOBLIN_BIND_PROP(sim, OBJECT);
    GOBLIN_BIND_PROP(yaw, FLOAT);
    GOBLIN_BIND_PROP(yaw_target, FLOAT);
    GOBLIN_BIND_PROP(yaw_ready, BOOL);
    GOBLIN_BIND_PROP(look_ticks, INT);
    GOBLIN_BIND_PROP(look_point, VECTOR3);
    GOBLIN_BIND_PROP(sway, FLOAT);
    GOBLIN_BIND_PROP(route, ARRAY);
    GOBLIN_BIND_PROP(wish, VECTOR3);
    GOBLIN_BIND_PROP(next, INT);
    GOBLIN_BIND_PROP(job, INT);
    GOBLIN_BIND_PROP(jump, BOOL);
    GOBLIN_BIND_PROP(jumps, INT);
    GOBLIN_BIND_PROP(closest, FLOAT);
    GOBLIN_BIND_PROP(blocked_ticks, INT);
    GOBLIN_BIND_PROP(needs_replan, BOOL);
    GOBLIN_BIND_PROP(replan_reason, STRING);
    GOBLIN_BIND_PROP(planned_from, VECTOR3);
    GOBLIN_BIND_PROP(runup_cell, VECTOR3);
    GOBLIN_BIND_PROP(runup_ticks, INT);
    GOBLIN_BIND_PROP(runups_used, INT);
    GOBLIN_BIND_PROP(refused_head, VECTOR3);
    GOBLIN_BIND_PROP(refused_until, INT);
    GOBLIN_BIND_PROP(anger_ticks, INT);
    GOBLIN_BIND_PROP(attack_ticks, INT);
    GOBLIN_BIND_PROP(enemy, OBJECT);
    GOBLIN_BIND_PROP(fleeing, BOOL);
    GOBLIN_BIND_PROP(closing, BOOL);
    GOBLIN_BIND_PROP(in_reach, BOOL);
    GOBLIN_BIND_PROP(chase_wait_ticks, INT);
    GOBLIN_BIND_PROP(gazing, BOOL);
    GOBLIN_BIND_PROP(gaze_ticks, INT);
    GOBLIN_BIND_PROP(loot_target_id, INT);
    GOBLIN_BIND_PROP(loot_ignore_at, VECTOR3);
    GOBLIN_BIND_PROP(loot_ignore_until, INT);
    GOBLIN_BIND_PROP(loot_scan_ticks, INT);
    GOBLIN_BIND_PROP(inspect_ticks, INT);
    GOBLIN_BIND_PROP(plan_role, STRING);
    GOBLIN_BIND_PROP(chunk_manager, OBJECT);
    GOBLIN_BIND_PROP(drawn_cur, VECTOR3);
    GOBLIN_BIND_PROP(drawn_prev, VECTOR3);
    GOBLIN_BIND_PROP(last_ticks, INT);
    GOBLIN_BIND_PROP(sleep_support, FLOAT);
    GOBLIN_BIND_PROP(asleep, BOOL);
    GOBLIN_BIND_PROP(trace_node, OBJECT);
    GOBLIN_BIND_PROP(alert_box, FLOAT);
    GOBLIN_BIND_PROP(anger_min_ticks, INT);
    GOBLIN_BIND_PROP(anger_max_ticks, INT);
    GOBLIN_BIND_PROP(damage, FLOAT);
    GOBLIN_BIND_PROP(follow_range, FLOAT);
    // The behaviour the body runs, from data/behaviors.json: `_behavior` writing a profile name
    // re-resolves the whole thing, which is how a probe gives a spawned body another mob's
    // behaviour without a second body class.
    GOBLIN_BIND_PROP(behavior, STRING);
    // The mob the body is, by its data/mobs.json key: a goblin unless the spawner says otherwise.
    GOBLIN_BIND_PUBLIC(mob_type, STRING);
    GOBLIN_BIND_PROP(home, VECTOR3);
    GOBLIN_BIND_PROP(has_home, BOOL);
    GOBLIN_BIND_PROP(fed, BOOL);
    GOBLIN_BIND_PROP(tamed, BOOL);
    GOBLIN_BIND_PUBLIC(speed_state, STRING);
    GOBLIN_BIND_PUBLIC(main_hand_item, INT);
    GOBLIN_BIND_PUBLIC(offhand_item, INT);

    // --- the script's private fields, as properties under the script's names --------------------
#define GOBLIN_BIND_STATE(name, type) \
    ClassDB::bind_method(D_METHOD("set_state_" #name, "value"), &Goblin::set_state_##name); \
    ClassDB::bind_method(D_METHOD("get_state_" #name), &Goblin::get_state_##name); \
    ADD_PROPERTY(PropertyInfo(Variant::type, "_" #name), "set_state_" #name, "get_state_" #name)

    GOBLIN_BIND_STATE(job_tick, INT);
    GOBLIN_BIND_STATE(goal_expansions, INT);
    GOBLIN_BIND_STATE(lip_ticks, INT);
    GOBLIN_BIND_STATE(loot_deadline, INT);
    GOBLIN_BIND_STATE(loot_near_until, INT);
    GOBLIN_BIND_STATE(loot_repath_ticks, INT);
    GOBLIN_BIND_STATE(repath_ticks, INT);
    GOBLIN_BIND_STATE(rise_ticks, INT);
    GOBLIN_BIND_STATE(shore_ticks, INT);
    GOBLIN_BIND_STATE(strokes, INT);
    GOBLIN_BIND_STATE(stuck_ticks, INT);
    GOBLIN_BIND_STATE(tick_us, INT);
    GOBLIN_BIND_STATE(push_us, INT);
    GOBLIN_BIND_STATE(steer_us, INT);
    GOBLIN_BIND_STATE(step_us, INT);
    GOBLIN_BIND_STATE(poll_us, INT);
    GOBLIN_BIND_STATE(hold_us, INT);
    GOBLIN_BIND_STATE(drain_us, INT);
    GOBLIN_BIND_STATE(armor, FLOAT);
    GOBLIN_BIND_STATE(body_height, FLOAT);
    GOBLIN_BIND_STATE(chase_ms, FLOAT);
    GOBLIN_BIND_STATE(fall_damage_multiplier, FLOAT);
    GOBLIN_BIND_STATE(goal_max_ms, FLOAT);
    GOBLIN_BIND_STATE(knockback_resistance, FLOAT);
    GOBLIN_BIND_STATE(loot_ignore_reach, FLOAT);
    GOBLIN_BIND_STATE(movement_speed, FLOAT);
    GOBLIN_BIND_STATE(rise_gap, FLOAT);
    GOBLIN_BIND_STATE(safe_fall_distance, FLOAT);
    GOBLIN_BIND_STATE(sleep_check, FLOAT);
    GOBLIN_BIND_STATE(sleep_seconds, FLOAT);
    GOBLIN_BIND_STATE(sleep_window, FLOAT);
    GOBLIN_BIND_STATE(step_height, FLOAT);
    GOBLIN_BIND_STATE(busy_pushed, BOOL);
    GOBLIN_BIND_STATE(flowing, BOOL);
    GOBLIN_BIND_STATE(looking, BOOL);
    GOBLIN_BIND_STATE(profiling, BOOL);
    GOBLIN_BIND_STATE(render_on, BOOL);
    GOBLIN_BIND_STATE(sleep_far, BOOL);
    GOBLIN_BIND_STATE(sleep_slept, BOOL);
    GOBLIN_BIND_STATE(stroll_reaimed, BOOL);
    GOBLIN_BIND_STATE(wet_target, BOOL);
    GOBLIN_BIND_STATE(goal, VECTOR3);
    GOBLIN_BIND_STATE(planned_goal, VECTOR3);
    GOBLIN_BIND_STATE(runup_dir, VECTOR3);
    GOBLIN_BIND_STATE(shore_cell, VECTOR3);
    GOBLIN_BIND_STATE(rise_head, VECTOR3);
    GOBLIN_BIND_STATE(leap_target, VECTOR3);
    GOBLIN_BIND_STATE(loot_path_to, VECTOR3);
    GOBLIN_BIND_STATE(crowd, OBJECT);
    GOBLIN_BIND_STATE(model, OBJECT);
    GOBLIN_BIND_STATE(sleep_player_node, OBJECT);
#undef GOBLIN_BIND_PROP
}
