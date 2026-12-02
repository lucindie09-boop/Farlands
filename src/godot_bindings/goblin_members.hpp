#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_MEMBERS_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_MEMBERS_HPP

// The goblin's own state, moved out of `goblin.hpp` verbatim so the class
// declaration stays readable: the node's fields, in the script's own order and
// under the script's own names.
//
// Included INSIDE `class Goblin` at the point the fields were declared, so the
// access is exactly what it was there (the private section the methods above
// opened). Nothing here is declared `static` and nothing here is a godot-cpp
// type at namespace scope -- the file is a class body, not a translation unit.

    // --- State --------------------------------------------------------------------------------
    // The mob this body IS: the key of its entry in data/mobs.json. The attributes, the
    // behaviour profile and the loot table are all read by this name, which is what makes a
    // second mob a second entry rather than a second branch in any of them.
    godot::String mob_type_ = godot::String(goblin_cfg::kDefaultMobType);
    godot::String speed_state_ = "idle";
    double health_ = 12.0;
    // The item this body's data names for its offhand, and the chance it spawns holding one.
    // The goblin's entry states torch at a quarter; a mob whose entry states neither is
    // empty-handed, and the goblin's constants are only the fallback for a body with no entry.
    godot::String offhand_name_ = godot::String(goblin_cfg::kOffhandItem);
    double offhand_chance_ = goblin_cfg::kOffhandChance;
    int32_t offhand_item_ = 0;
    int32_t main_hand_item_ = 0;

    int32_t loot_target_id_ = 0;
    godot::Vector3 loot_target_;
    godot::Vector3 loot_path_to_;
    int32_t loot_repath_ticks_ = 0;
    int32_t loot_deadline_ = 0;
    int32_t loot_near_until_ = 0;
    int32_t inspect_ticks_ = 0;
    godot::Vector3 loot_ignore_at_;
    int32_t loot_ignore_until_ = 0;
    double loot_ignore_reach_ = 2.0;
    int32_t loot_scan_ticks_ = 0;
    // The hunting profile's sight clock: a body with no target asks for one every
    // `kHuntScanTicks`, not every tick.
    int32_t hunt_scan_ticks_ = 0;

    double max_health_ = 12.0;
    double damage_ = 2.0;
    double movement_speed_ = 0.30;
    double follow_range_ = 35.0;
    double alert_box_ = 32.0;
    int32_t anger_min_ticks_ = 400;
    int32_t anger_max_ticks_ = 799;
    double step_height_ = 0.6;
    double body_height_ = 1.4375;
    double safe_fall_distance_ = 3.0;
    double fall_damage_multiplier_ = 1.0;
    double armor_ = 0.0;
    double knockback_resistance_ = 0.0;

    SimView sim_;
    // The mob this body runs, from `data/behaviors.json`, and the place it belongs to when its
    // profile gives it one. Both are data: the goblin's profile is `goblin`, and its territory is
    // `none`, so neither is a second behaviour.
    VoxelEngine::BehaviorProfile behavior_;
    godot::Vector3 home_;
    bool has_home_ = false;
    // The two needs flags a body may satisfy: a fed goblin and a tamed one. Both are what
    // `suppressed_by` names, so a conditional hostility ends when one of them is set -- and they
    // are fields rather than a branch, so feeding a wolf is a flag and not a mob's own rule.
    bool fed_ = false;
    bool tamed_ = false;
    // What was last done TO it, which is a rule about being hurt and not about
    // who it is fighting: a passive body runs from a hit without taking the
    // puncher as a target, so this is the direction a no-target run-away uses.
    // `_give_up` clears both, the same place it drops the target.
    bool provoked_ = false;
    godot::Vector3 threat_at_;
    VoxelEngine::ChunkManager* chunks_ = nullptr;
    // The same node as `Node`, because a probe's stub world is a plain Node with the methods on
    // its script and not a real ChunkManager. The script held one untyped reference; the typed one
    // is the fast path when the node really is the engine's.
    godot::Node* chunk_node_ = nullptr;
    uint64_t crowd_id_ = 0;

    double sleep_seconds_ = 0.0;
    double sleep_check_ = 0.0;
    bool sleep_far_ = true;
    double sleep_window_ = 0.0;
    double sleep_support_ = 0.0;
    bool sleep_slept_ = false;
    bool asleep_ = false;
    bool render_on_ = true;
    bool busy_pushed_ = false;
    uint64_t sleep_player_id_ = 0;
    int64_t last_ticks_ = 0;

    godot::Vector3 drawn_prev_;
    godot::Vector3 drawn_cur_;
    godot::Vector3 wish_;
    bool jump_ = false;

    int32_t idle_ticks_ = 0;
    int32_t job_ = 0;
    int32_t job_tick_ = 0;
    std::vector<godot::Vector3> route_;
    int32_t next_ = 0;
    double closest_ = std::numeric_limits<double>::infinity();
    int32_t stuck_ticks_ = 0;
    godot::Vector3 goal_;
    godot::Vector3 planned_goal_;
    godot::Vector3 planned_from_;
    bool needs_replan_ = false;
    bool flowing_ = false;
    int32_t blocked_ticks_ = 0;
    int32_t lip_ticks_ = 0;
    godot::Vector3 rise_head_;
    double rise_gap_ = std::numeric_limits<double>::infinity();
    int32_t rise_ticks_ = 0;
    godot::Vector3 refused_head_;
    int32_t refused_until_ = 0;
    bool stroll_reaimed_ = false;
    int32_t strokes_ = 0;
    bool in_reach_ = false;
    bool closing_ = false;
    int32_t runup_ticks_ = 0;
    godot::Vector3 runup_dir_;
    godot::Vector3 runup_cell_;
    int32_t runups_used_ = 0;
    int32_t chase_wait_ticks_ = 0;

    uint64_t trace_node_id_ = 0;
    godot::String plan_role_ = "idle";
    double chase_ms_ = 24.0;
    int32_t goal_expansions_ = 4000;
    double goal_max_ms_ = 8.0;
    godot::String replan_reason_;
    int32_t jumps_ = 0;
    godot::Vector3 leap_target_;

    uint64_t model_id_ = 0;
    double yaw_ = 0.0;
    double yaw_target_ = 0.0;
    bool yaw_ready_ = false;
    int32_t look_ticks_ = 0;
    godot::Vector3 look_point_;
    bool looking_ = false;
    bool gazing_ = false;
    int32_t gaze_ticks_ = 0;
    double sway_ = 0.0;

    uint64_t enemy_id_ = 0;
    bool fleeing_ = false;
    int32_t anger_ticks_ = 0;
    int32_t attack_ticks_ = 0;
    int32_t repath_ticks_ = 0;
    godot::Vector3 shore_cell_;
    int32_t shore_ticks_ = 0;
    bool wet_target_ = false;

    bool profiling_ = false;
    int64_t tick_us_ = 0;
    int64_t push_us_ = 0;
    int64_t steer_us_ = 0;
    int64_t step_us_ = 0;
    int64_t poll_us_ = 0;
    int64_t hold_us_ = 0;
    int64_t drain_us_ = 0;
#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_MEMBERS_HPP
