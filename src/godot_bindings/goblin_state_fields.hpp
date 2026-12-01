#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_STATE_FIELDS_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_STATE_FIELDS_HPP

// The script's private fields as properties, under the names probes use.
//
// A GDScript `var _lip_ticks := 0` is a property, so `body.set("_lip_ticks", 3)` reaches it from
// any probe -- and several probes drive the body that way rather than through a method:
// `probe_swim_route` writes `_wet_target` before calling `_swim`, `probe_goblin_corner` its own
// blocked-tick counters. GDExtension has no `_set` hook to catch them with, so each one is a real
// property here, generated once from the script's own list rather than hand-written
// fifty times. This header is included INSIDE `class Goblin`, after its members, and is
// `public:` so `_bind_methods` can name the accessors.

public:
    void set_state_job_tick(int32_t v) { job_tick_ = v; }
    [[nodiscard]] int32_t get_state_job_tick() const { return job_tick_; }
    void set_state_goal_expansions(int32_t v) { goal_expansions_ = v; }
    [[nodiscard]] int32_t get_state_goal_expansions() const { return goal_expansions_; }
    void set_state_lip_ticks(int32_t v) { lip_ticks_ = v; }
    [[nodiscard]] int32_t get_state_lip_ticks() const { return lip_ticks_; }
    void set_state_loot_deadline(int32_t v) { loot_deadline_ = v; }
    [[nodiscard]] int32_t get_state_loot_deadline() const { return loot_deadline_; }
    void set_state_loot_near_until(int32_t v) { loot_near_until_ = v; }
    [[nodiscard]] int32_t get_state_loot_near_until() const { return loot_near_until_; }
    void set_state_loot_repath_ticks(int32_t v) { loot_repath_ticks_ = v; }
    [[nodiscard]] int32_t get_state_loot_repath_ticks() const { return loot_repath_ticks_; }
    void set_state_repath_ticks(int32_t v) { repath_ticks_ = v; }
    [[nodiscard]] int32_t get_state_repath_ticks() const { return repath_ticks_; }
    void set_state_rise_ticks(int32_t v) { rise_ticks_ = v; }
    [[nodiscard]] int32_t get_state_rise_ticks() const { return rise_ticks_; }
    void set_state_shore_ticks(int32_t v) { shore_ticks_ = v; }
    [[nodiscard]] int32_t get_state_shore_ticks() const { return shore_ticks_; }
    void set_state_strokes(int32_t v) { strokes_ = v; }
    [[nodiscard]] int32_t get_state_strokes() const { return strokes_; }
    void set_state_stuck_ticks(int32_t v) { stuck_ticks_ = v; }
    [[nodiscard]] int32_t get_state_stuck_ticks() const { return stuck_ticks_; }
    void set_state_tick_us(int64_t v) { tick_us_ = v; }
    [[nodiscard]] int64_t get_state_tick_us() const { return tick_us_; }
    void set_state_push_us(int64_t v) { push_us_ = v; }
    [[nodiscard]] int64_t get_state_push_us() const { return push_us_; }
    void set_state_steer_us(int64_t v) { steer_us_ = v; }
    [[nodiscard]] int64_t get_state_steer_us() const { return steer_us_; }
    void set_state_step_us(int64_t v) { step_us_ = v; }
    [[nodiscard]] int64_t get_state_step_us() const { return step_us_; }
    void set_state_poll_us(int64_t v) { poll_us_ = v; }
    [[nodiscard]] int64_t get_state_poll_us() const { return poll_us_; }
    void set_state_hold_us(int64_t v) { hold_us_ = v; }
    [[nodiscard]] int64_t get_state_hold_us() const { return hold_us_; }
    void set_state_drain_us(int64_t v) { drain_us_ = v; }
    [[nodiscard]] int64_t get_state_drain_us() const { return drain_us_; }
    void set_state_armor(double v) { armor_ = v; }
    [[nodiscard]] double get_state_armor() const { return armor_; }
    void set_state_body_height(double v) { body_height_ = v; }
    [[nodiscard]] double get_state_body_height() const { return body_height_; }
    void set_state_chase_ms(double v) { chase_ms_ = v; }
    [[nodiscard]] double get_state_chase_ms() const { return chase_ms_; }
    void set_state_fall_damage_multiplier(double v) { fall_damage_multiplier_ = v; }
    [[nodiscard]] double get_state_fall_damage_multiplier() const { return fall_damage_multiplier_; }
    void set_state_goal_max_ms(double v) { goal_max_ms_ = v; }
    [[nodiscard]] double get_state_goal_max_ms() const { return goal_max_ms_; }
    void set_state_knockback_resistance(double v) { knockback_resistance_ = v; }
    [[nodiscard]] double get_state_knockback_resistance() const { return knockback_resistance_; }
    void set_state_loot_ignore_reach(double v) { loot_ignore_reach_ = v; }
    [[nodiscard]] double get_state_loot_ignore_reach() const { return loot_ignore_reach_; }
    void set_state_movement_speed(double v) { movement_speed_ = v; }
    [[nodiscard]] double get_state_movement_speed() const { return movement_speed_; }
    void set_state_rise_gap(double v) { rise_gap_ = v; }
    [[nodiscard]] double get_state_rise_gap() const { return rise_gap_; }
    void set_state_safe_fall_distance(double v) { safe_fall_distance_ = v; }
    [[nodiscard]] double get_state_safe_fall_distance() const { return safe_fall_distance_; }
    void set_state_sleep_check(double v) { sleep_check_ = v; }
    [[nodiscard]] double get_state_sleep_check() const { return sleep_check_; }
    void set_state_sleep_seconds(double v) { sleep_seconds_ = v; }
    [[nodiscard]] double get_state_sleep_seconds() const { return sleep_seconds_; }
    void set_state_sleep_window(double v) { sleep_window_ = v; }
    [[nodiscard]] double get_state_sleep_window() const { return sleep_window_; }
    void set_state_step_height(double v) { step_height_ = v; }
    [[nodiscard]] double get_state_step_height() const { return step_height_; }
    void set_state_busy_pushed(bool v) { busy_pushed_ = v; }
    [[nodiscard]] bool get_state_busy_pushed() const { return busy_pushed_; }
    void set_state_flowing(bool v) { flowing_ = v; }
    [[nodiscard]] bool get_state_flowing() const { return flowing_; }
    void set_state_looking(bool v) { looking_ = v; }
    [[nodiscard]] bool get_state_looking() const { return looking_; }
    void set_state_profiling(bool v) { profiling_ = v; }
    [[nodiscard]] bool get_state_profiling() const { return profiling_; }
    void set_state_render_on(bool v) { render_on_ = v; }
    [[nodiscard]] bool get_state_render_on() const { return render_on_; }
    void set_state_sleep_far(bool v) { sleep_far_ = v; }
    [[nodiscard]] bool get_state_sleep_far() const { return sleep_far_; }
    void set_state_sleep_slept(bool v) { sleep_slept_ = v; }
    [[nodiscard]] bool get_state_sleep_slept() const { return sleep_slept_; }
    void set_state_stroll_reaimed(bool v) { stroll_reaimed_ = v; }
    [[nodiscard]] bool get_state_stroll_reaimed() const { return stroll_reaimed_; }
    void set_state_wet_target(bool v) { wet_target_ = v; }
    [[nodiscard]] bool get_state_wet_target() const { return wet_target_; }
    void set_state_goal(const godot::Vector3& v) { goal_ = v; }
    [[nodiscard]] godot::Vector3 get_state_goal() const { return goal_; }
    void set_state_planned_goal(const godot::Vector3& v) { planned_goal_ = v; }
    [[nodiscard]] godot::Vector3 get_state_planned_goal() const { return planned_goal_; }
    void set_state_runup_dir(const godot::Vector3& v) { runup_dir_ = v; }
    [[nodiscard]] godot::Vector3 get_state_runup_dir() const { return runup_dir_; }
    void set_state_shore_cell(const godot::Vector3& v) { shore_cell_ = v; }
    [[nodiscard]] godot::Vector3 get_state_shore_cell() const { return shore_cell_; }
    void set_state_rise_head(const godot::Vector3& v) { rise_head_ = v; }
    [[nodiscard]] godot::Vector3 get_state_rise_head() const { return rise_head_; }
    void set_state_leap_target(const godot::Vector3& v) { leap_target_ = v; }
    [[nodiscard]] godot::Vector3 get_state_leap_target() const { return leap_target_; }
    void set_state_loot_path_to(const godot::Vector3& v) { loot_path_to_ = v; }
    [[nodiscard]] godot::Vector3 get_state_loot_path_to() const { return loot_path_to_; }
    void set_state_crowd(godot::Node* v) { crowd_id_ = v != nullptr ? v->get_instance_id() : 0; }
    [[nodiscard]] godot::Node* get_state_crowd() const { return godot::Object::cast_to<godot::Node>(godot::ObjectDB::get_instance(crowd_id_)); }
    void set_state_model(godot::Node* v) { model_id_ = v != nullptr ? v->get_instance_id() : 0; }
    [[nodiscard]] godot::Node* get_state_model() const { return godot::Object::cast_to<godot::Node>(godot::ObjectDB::get_instance(model_id_)); }
    void set_state_sleep_player_node(godot::Node* v) { sleep_player_id_ = v != nullptr ? v->get_instance_id() : 0; }
    [[nodiscard]] godot::Node* get_state_sleep_player_node() const { return godot::Object::cast_to<godot::Node>(godot::ObjectDB::get_instance(sleep_player_id_)); }

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_STATE_FIELDS_HPP
