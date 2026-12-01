#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_HPP

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <limits>
#include <vector>

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/goblin_sim_view.hpp"
#include "godot_bindings/mob_body.hpp"

// A spawned goblin: six hearts, the player's own movement physics, and something to do with itself.
//
// This is `scripts/goblin.gd` ported to the extension, one method for one method. The script was
// 3,556 lines of GDScript on the main thread, about 10 us a body a physics frame -- 4.5 of it the
// 20 Hz decision layer -- and a hundred of them is ~1.8 ms of the frame. Nothing about the design
// changed in the move: the movement is still `MobBody`/`PlayerSim` (the same call the player's own
// node makes), the crowd's push and the sleep policy are still `scripts/mob_crowd.gd`'s, the model
// is still `scripts/goblin_model.gd`, the route is still the engine's own ground planner on a
// worker, and the loot is still `scripts/dropped_items.gd`.
//
// WHAT IS HERE is only what the script owned: the decision layer (a wish and a jump per tick), the
// wander/loot/fight state machines, the route bookkeeping (standing cell, hop, corner press, rise
// refusal, swim), the sleep path, damage and drops, and the facing. The long notes -- why a stroll
// is a chance rather than a timer, why a hop is timed off its lip, why the levelled route test is
// not the drop test -- live in docs/mob-plan.md and are not copied into the code.
//
// The fields are `double`, not `float`, wherever the script held a `var`: GDScript floats are
// doubles and the turn/clock arithmetic has to land on the same numbers. Positions and directions
// are `Vector3`, whose components are the engine's `real_t`, exactly as in the script.
//
// Probe / tooling surface: the script's private fields are exposed as properties under their own
// names (`_idle_ticks`, `_route`, `_sim`, ...) because the behaviour probes drive a body by setting
// exactly those fields. That is why `_bind_methods` carries a property for each of them.
class Goblin : public godot::Node3D {
    GDCLASS(Goblin, godot::Node3D)

public:
    Goblin();
    ~Goblin() override = default;

    void _enter_tree() override;
    void _ready() override;
    void _exit_tree() override;
    void _physics_process(double delta) override;
    void _process(double delta) override;

    // --- What the rest of the game asks it ---------------------------------------------------
    // The box this body is solved as, for the debug hitbox overlay.
    godot::Vector3 body_size() const;
    // Set off on a stroll now, without waiting for the roll. Answers the plan's job id, or 0.
    int32_t stroll_now();
    // Put the body somewhere else with no velocity (a probe, a future respawn).
    void teleport(const godot::Vector3& to);
    // A punch, from PlayerController. The shove and the damage share the sim's hurt window.
    void apply_knockback(const godot::Vector3& attacker_position,
                         const godot::Vector3& extra_velocity = godot::Vector3(0, 0, 0),
                         double damage = 1.0);
    // Turn on an attacker without having been hit: another goblin's fight sends this.
    void take_anger(godot::Node3D* attacker);
    void take_damage(double amount);
    void die();

    int32_t get_offhand_item() const { return offhand_item_; }
    int32_t get_main_hand_item() const { return main_hand_item_; }
    godot::Vector3 get_main_hand_position() const;
    godot::Vector3 get_offhand_position() const;
    double get_health() const { return health_; }
    double get_max_health() const { return max_health_; }
    double get_move_speed() const;
    double get_speed_multiplier() const;
    godot::Vector3 get_velocity() const;
    bool is_on_ground() const;

    // Ask the planner for a route to `target` and walk it when it arrives.
    int32_t walk_to(const godot::Vector3& target, int32_t expansions = 4000,
                    double max_ms = 8.0);
    // The trace's once-a-second sample line.
    godot::String trace_state() const;

    // --- The frame, split as the script split it ---------------------------------------------
    // One body's physics frame: the crowd poll, the sleep test, then the decision layer and sim.
    void _frame_body(double delta);
    // The rest of a body's frame: the 20 Hz decision layer, steering, the sim step.
    void _body_step(double delta, int64_t start);
    void _advance_ticks(int32_t ticks);
    void _steer();
    void _walk();
    void _swim(const godot::Vector3& feet);
    bool _swim_along(const godot::Vector3& feet);
    void _lip_clock(const godot::Vector3& feet);
    void _update_enemy(int32_t ticks);
    void _update_gaze(int32_t ticks);
    void _pick_walk_look(const godot::Vector3& dir);
    void _take_route(const godot::Dictionary& result, const godot::String& source = "plan");
    bool _hop_ahead(const godot::Vector3& cell, const godot::Vector3& feet);
    bool _route_level_ok(const godot::Vector3& cell, const godot::Vector3& feet) const;
    bool _steps_down(const godot::Vector3& cell, const godot::Vector3& feet) const;
    godot::Vector3 _standing_cell(const godot::Vector3& feet);
    godot::Vector3 _stand_over(int32_t x, int32_t z, double feet_y);
    bool _rise_clock(const godot::Vector3& feet, const godot::Vector3& cell);
    void _abandon_route();
    void _give_up();
    void _cancel_loot();
    void _loot_look(int32_t ticks);
    void _set_look(const godot::Vector3& point);
    void _clear_look();
    void _set_inspect_pose(bool on);
    godot::Array _held_items() const;

    // --- The native policies' own callbacks ---------------------------------------------------
    // The crowd parked this body (no physics until it is woken), and the policy woke it.
    void _on_native_park();
    void _on_native_wake();
    // A hit amount from the native sleep pass (a parked body still drains damage).
    void _take_hurt(double amount);

protected:
    static void _bind_methods();

private:
    // --- Lifecycle helpers -------------------------------------------------------------------
    void apply_attributes();
    void apply_body_numbers();
    bool install_trace();
    godot::Node* get_trace() const;
    void trace_say(const godot::String& text) const;
    void trace_route_dropped();
    void trace_plan_asked(int32_t job, const godot::Vector3& from, const godot::Vector3& target,
                          int32_t expansions, double max_ms) const;
    void trace_plan_answered(int32_t job, const godot::Dictionary& result) const;

    // --- Nodes ------------------------------------------------------------------------------
    godot::Node* crowd() const;
    godot::Node3D* model() const;
    godot::Node3D* enemy() const;
    godot::Node* dropped_items() const;
    godot::Node3D* player() const;
    godot::Node3D* polled_player();
    godot::Vector3 polled_eyes(godot::Node3D* player);

    // --- Sleep ------------------------------------------------------------------------------
    bool sleep_frame(double delta);
    bool sleep_hold(double delta);
    double sleep_distance();
    double sleep_awake_distance();
    bool sleep_parked(double distance, double line);
    bool sleep_support_pass(double delta);
    bool sleep_wake_slot();
    bool native_sleep() const;
    void drain_parked_damage();
    void set_asleep(bool on);
    void push_busy(bool force = false);
    godot::Dictionary sleep_knobs() const;

    // --- Facing / look ----------------------------------------------------------------------
    double look_yaw() const;
    void pick_look();
    void render_frames(bool on);
    void turn(double delta);
    godot::Vector3 tick_feet() const;

    // --- Routes and the ground ----------------------------------------------------------------
    bool wet_cell(const godot::Vector3& cell);
    godot::Vector3 shore_from(const godot::Vector3& feet);
    double water_top(const godot::Vector3& feet);
    double _swim_surface(const godot::Vector3& feet);
    godot::Vector3 dry_stand(int32_t x, int32_t cy, int32_t z, double top);
    bool has_floor(const godot::Vector3& cell, const godot::Vector3& feet);
    bool has_floor_under(const godot::Vector3& cell);
    bool steps_up(const godot::Vector3& cell, const godot::Vector3& feet) const;
    bool blocked(const godot::Vector3& dir, const godot::Vector3& feet, double reach) const;
    bool climbable(const godot::Vector3& dir, const godot::Vector3& feet) const;
    bool slide_around(const godot::Vector3& dir, const godot::Vector3& feet,
                      const godot::Vector3& cell);
    bool stands_after(const godot::Vector3& dir, const godot::Vector3& feet, double reach) const;
    void hop_from_lip(const godot::Vector3& dir, const godot::Vector3& feet,
                      const godot::Vector3& cell);
    double face_distance(const godot::Vector3& dir, const godot::Vector3& cell,
                         const godot::Vector3& feet) const;
    double lip_distance(const godot::Vector3& dir, const godot::Vector3& feet) const;
    void stop_walking();
    void step_at(const godot::Vector3& feet, const godot::Vector3& target);
    bool sees(const godot::Vector3& feet, const godot::Vector3& enemy_at) const;
    double eye_height() const;
    int32_t chase_expansion_cap() const;

    // --- Loot ---------------------------------------------------------------------------------
    void start_loot();
    void loot_travel();
    bool refresh_loot_target(godot::Node* dropped);
    void loot_repath();
    void take_up(int32_t id);
    void inspect_tick(int32_t ticks);
    void decide_loot();
    void loot_forget(godot::Vector3 at, double reach = 2.0);
    bool loot_ignored(const godot::Vector3& at);
    godot::Vector3 main_hand_point() const;
    bool is_tool(int32_t id) const;
    int32_t torch_id() const;
    bool drop_one(int32_t id, const godot::Vector3& at);

    // --- Combat / damage ----------------------------------------------------------------------
    void swing(const godot::Vector3& feet);
    void run_away(const godot::Vector3& feet, const godot::Vector3& enemy_at, int32_t ticks);
    void alert_nearby(godot::Node3D* attacker);
    void drop_held();
    void drop_loot();
    godot::Vector3 drop_point() const;

    // --- Plan bookkeeping ---------------------------------------------------------------------
    void expire_plan(int32_t now);
    bool flow_route(const godot::Vector3& target);
    godot::Vector3 stroll_target(const godot::Vector3& feet, double up) const;
    void reaim_stroll();
    void stroll();
    godot::Vector3 flat(const godot::Vector3& cell, const godot::Vector3& feet) const;

    // --- State --------------------------------------------------------------------------------
    godot::String speed_state_ = "idle";
    double health_ = 12.0;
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

    // The probe-facing properties' accessors. Declared here so `_bind_methods` can name them; the
    // definitions are generated in goblin_properties.cpp, one pair per script field.
    void set_prop_speed_state(const godot::String& v) { speed_state_ = v; }
    godot::String get_prop_speed_state() const { return speed_state_; }
    void set_prop_health(double v) { health_ = v; }
    double get_prop_health() const { return health_; }
    void set_prop_max_health(double v) { max_health_ = v; }
    double get_prop_max_health() const { return max_health_; }
    void set_prop_offhand_item(int32_t v) { offhand_item_ = v; }
    int32_t get_prop_offhand_item() const { return offhand_item_; }
    void set_prop_main_hand_item(int32_t v) { main_hand_item_ = v; }
    int32_t get_prop_main_hand_item() const { return main_hand_item_; }
    void set_prop_idle_ticks(int32_t v) { idle_ticks_ = v; }
    int32_t get_prop_idle_ticks() const { return idle_ticks_; }
    void set_prop_job(int32_t v) { job_ = v; }
    int32_t get_prop_job() const { return job_; }
    void set_prop_next(int32_t v) { next_ = v; }
    int32_t get_prop_next() const { return next_; }
    void set_prop_route(const godot::Array& v);
    godot::Array get_prop_route() const;
    void set_prop_wish(const godot::Vector3& v) { wish_ = v; }
    godot::Vector3 get_prop_wish() const { return wish_; }
    void set_prop_jump(bool v) { jump_ = v; }
    bool get_prop_jump() const { return jump_; }
    void set_prop_jumps(int32_t v) { jumps_ = v; }
    int32_t get_prop_jumps() const { return jumps_; }
    void set_prop_closest(double v) { closest_ = v; }
    double get_prop_closest() const { return closest_; }
    void set_prop_needs_replan(bool v) { needs_replan_ = v; }
    bool get_prop_needs_replan() const { return needs_replan_; }
    void set_prop_blocked_ticks(int32_t v) { blocked_ticks_ = v; }
    int32_t get_prop_blocked_ticks() const { return blocked_ticks_; }
    void set_prop_replan_reason(const godot::String& v) { replan_reason_ = v; }
    godot::String get_prop_replan_reason() const { return replan_reason_; }
    void set_prop_planned_from(const godot::Vector3& v) { planned_from_ = v; }
    godot::Vector3 get_prop_planned_from() const { return planned_from_; }
    void set_prop_runup_cell(const godot::Vector3& v) { runup_cell_ = v; }
    godot::Vector3 get_prop_runup_cell() const { return runup_cell_; }
    void set_prop_runup_ticks(int32_t v) { runup_ticks_ = v; }
    int32_t get_prop_runup_ticks() const { return runup_ticks_; }
    void set_prop_runups_used(int32_t v) { runups_used_ = v; }
    int32_t get_prop_runups_used() const { return runups_used_; }
    void set_prop_refused_head(const godot::Vector3& v) { refused_head_ = v; }
    godot::Vector3 get_prop_refused_head() const { return refused_head_; }
    void set_prop_refused_until(int32_t v) { refused_until_ = v; }
    int32_t get_prop_refused_until() const { return refused_until_; }
    void set_prop_anger_ticks(int32_t v) { anger_ticks_ = v; }
    int32_t get_prop_anger_ticks() const { return anger_ticks_; }
    void set_prop_attack_ticks(int32_t v) { attack_ticks_ = v; }
    int32_t get_prop_attack_ticks() const { return attack_ticks_; }
    void set_prop_enemy(godot::Node3D* v);
    godot::Node3D* get_prop_enemy() const;
    void set_prop_fleeing(bool v) { fleeing_ = v; }
    bool get_prop_fleeing() const { return fleeing_; }
    void set_prop_closing(bool v) { closing_ = v; }
    bool get_prop_closing() const { return closing_; }
    void set_prop_in_reach(bool v) { in_reach_ = v; }
    bool get_prop_in_reach() const { return in_reach_; }
    void set_prop_chase_wait_ticks(int32_t v) { chase_wait_ticks_ = v; }
    int32_t get_prop_chase_wait_ticks() const { return chase_wait_ticks_; }
    void set_prop_gazing(bool v) { gazing_ = v; }
    bool get_prop_gazing() const { return gazing_; }
    void set_prop_gaze_ticks(int32_t v) { gaze_ticks_ = v; }
    int32_t get_prop_gaze_ticks() const { return gaze_ticks_; }
    void set_prop_look_point(const godot::Vector3& v) { look_point_ = v; }
    godot::Vector3 get_prop_look_point() const { return look_point_; }
    void set_prop_look_ticks(int32_t v) { look_ticks_ = v; }
    int32_t get_prop_look_ticks() const { return look_ticks_; }
    void set_prop_sway(double v) { sway_ = v; }
    double get_prop_sway() const { return sway_; }
    void set_prop_yaw(double v) { yaw_ = v; }
    double get_prop_yaw() const { return yaw_; }
    void set_prop_yaw_target(double v) { yaw_target_ = v; }
    double get_prop_yaw_target() const { return yaw_target_; }
    void set_prop_yaw_ready(bool v) { yaw_ready_ = v; }
    bool get_prop_yaw_ready() const { return yaw_ready_; }
    void set_prop_loot_target(const godot::Vector3& v) { loot_target_ = v; }
    godot::Vector3 get_prop_loot_target() const { return loot_target_; }
    void set_prop_loot_target_id(int32_t v) { loot_target_id_ = v; }
    int32_t get_prop_loot_target_id() const { return loot_target_id_; }
    void set_prop_loot_ignore_at(const godot::Vector3& v) { loot_ignore_at_ = v; }
    godot::Vector3 get_prop_loot_ignore_at() const { return loot_ignore_at_; }
    void set_prop_loot_ignore_until(int32_t v) { loot_ignore_until_ = v; }
    int32_t get_prop_loot_ignore_until() const { return loot_ignore_until_; }
    void set_prop_loot_scan_ticks(int32_t v) { loot_scan_ticks_ = v; }
    int32_t get_prop_loot_scan_ticks() const { return loot_scan_ticks_; }
    void set_prop_inspect_ticks(int32_t v) { inspect_ticks_ = v; }
    int32_t get_prop_inspect_ticks() const { return inspect_ticks_; }
    void set_prop_plan_role(const godot::String& v) { plan_role_ = v; }
    godot::String get_prop_plan_role() const { return plan_role_; }
    void set_prop_sim(const godot::Ref<godot::RefCounted>& v) { sim_.set(v); }
    godot::Ref<godot::RefCounted> get_prop_sim() const { return sim_.ref(); }
    void set_prop_chunk_manager(godot::Node* v);
    godot::Node* get_prop_chunk_manager() const;
    void set_prop_drawn_cur(const godot::Vector3& v) { drawn_cur_ = v; }
    godot::Vector3 get_prop_drawn_cur() const { return drawn_cur_; }
    void set_prop_drawn_prev(const godot::Vector3& v) { drawn_prev_ = v; }
    godot::Vector3 get_prop_drawn_prev() const { return drawn_prev_; }
    void set_prop_last_ticks(int64_t v) { last_ticks_ = v; }
    int64_t get_prop_last_ticks() const { return last_ticks_; }
    void set_prop_sleep_support(double v) { sleep_support_ = v; }
    double get_prop_sleep_support() const { return sleep_support_; }
    bool get_prop_asleep() const { return asleep_; }
    void set_prop_asleep(bool v) { set_asleep(v); }
    void set_prop_trace_node(godot::Node* v);
    godot::Node* get_prop_trace_node() const;
    void set_prop_alert_box(double v) { alert_box_ = v; }
    double get_prop_alert_box() const { return alert_box_; }
    void set_prop_anger_min_ticks(int32_t v) { anger_min_ticks_ = v; }
    int32_t get_prop_anger_min_ticks() const { return anger_min_ticks_; }
    void set_prop_anger_max_ticks(int32_t v) { anger_max_ticks_ = v; }
    int32_t get_prop_anger_max_ticks() const { return anger_max_ticks_; }
    void set_prop_damage(double v) { damage_ = v; }
    double get_prop_damage() const { return damage_; }
    void set_prop_follow_range(double v) { follow_range_ = v; }
    double get_prop_follow_range() const { return follow_range_; }
    // The remaining 51 fields, from the script's own list, as `set_state_*`/`get_state_*` pairs that
    // `_bind_methods` exposes under the `_name` probes write. A GDScript `var _x` was a property, so
    // `body.set("_wet_target", ...)` has to keep working. Included INSIDE the class on purpose: the
    // accessors need the private members above, and a separate .cpp would need 102 declarations here
    // and a second file to keep in step.
    #include "godot_bindings/goblin_state_fields.hpp"
};

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_HPP
