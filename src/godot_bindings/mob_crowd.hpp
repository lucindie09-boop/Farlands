#ifndef FARLANDS_GODOT_BINDINGS_MOB_CROWD_HPP
#define FARLANDS_GODOT_BINDINGS_MOB_CROWD_HPP

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

#include "godot_bindings/mob_body.hpp"
#include "godot_bindings/mob_sleep.hpp"

// The crowd's mutual push, solved once per tick for every registered body.
//
// This is the crowd script in native code. The script owned three things: the shared push
// solve, the sleep policy's dispatch (the arithmetic itself is `src/engine/sleep_policy.cpp` over
// `MobSleep`), and the shared per-physics-frame poll. The bodies and the `Goblin` node still call it
// through the same names and read the same properties, so nothing outside this file changes.
//
// The script's `_bodies` was an untyped `Array` of `MobBody` refs; here it is a vector of typed refs,
// which is the only representation change. The sleep slots are keyed by the sim's pointer rather
// than by an object id: a slot must not be inherited by a different body after a free.
class MobCrowd : public godot::Node {
    GDCLASS(MobCrowd, godot::Node)

public:
    // The script's own constants. They are not exported: a probe reads the behaviour, not the
    // numbers, and the numbers live beside the code that uses them.
    static constexpr double kSolveSeconds = 0.05;
    static constexpr int kWakeSlotsPerFrame = 8;
    static constexpr int kSleepBudget = 24;
    static constexpr int kCutoffEvery = 12;

    MobCrowd();
    ~MobCrowd() override = default;

    void _ready() override;
    void _physics_process(double delta) override;

    // --- The surface the bodies and the F3 screen use ---------------------------------------
    void configure_sleep(const godot::Dictionary& knobs);
    // `register` is a C++ keyword; the public name is the script's, bound below.
    void register_body(const godot::Ref<MobBody>& sim, int64_t owner_id = 0);
    void unregister_body(const godot::Ref<MobBody>& sim);
    void set_sleep_busy(const godot::Ref<MobBody>& sim, bool busy);
    void wake_sleep(const godot::Ref<MobBody>& sim, double window);
    void run_native_sleep(double delta);
    void poll_tick();
    void refresh_cutoff(int64_t frame);
    bool take_wake_slot();
    void note_asleep(bool on, const godot::Ref<MobBody>& sim = godot::Ref<MobBody>());
    void push_tick(int64_t tick);
    void solve();
    godot::Node3D* player() const;

    void note_profile(int64_t usec, int64_t tick_us = 0, int64_t push_us = 0,
                      int64_t steer_us = 0, int64_t step_us = 0, int64_t poll_us = 0,
                      int64_t hold_us = 0, int64_t drain_us = 0);
    void note_process(int64_t usec);

    // --- Properties ----------------------------------------------------------------------------
    [[nodiscard]] int64_t get_asleep_count() const { return asleep_count_; }
    [[nodiscard]] int64_t get_solve_usec() const { return solve_usec_; }
    [[nodiscard]] int64_t get_push_solves() const { return push_solves_; }
    [[nodiscard]] int64_t get_sleep_usec() const { return sleep_usec_; }
    [[nodiscard]] int64_t get_sleep_runs() const { return sleep_runs_; }
    [[nodiscard]] int64_t get_process_usec() const { return process_usec_; }
    [[nodiscard]] int64_t get_process_frames() const { return process_frames_; }
    [[nodiscard]] int64_t get_profile_usec() const { return profile_usec_; }
    [[nodiscard]] int64_t get_profile_tick_usec() const { return profile_tick_usec_; }
    [[nodiscard]] int64_t get_profile_steer_usec() const { return profile_steer_usec_; }
    [[nodiscard]] int64_t get_profile_step_usec() const { return profile_step_usec_; }
    [[nodiscard]] int64_t get_profile_push_usec() const { return profile_push_usec_; }
    [[nodiscard]] int64_t get_profile_poll_usec() const { return profile_poll_usec_; }
    [[nodiscard]] int64_t get_profile_hold_usec() const { return profile_hold_usec_; }
    [[nodiscard]] int64_t get_profile_drain_usec() const { return profile_drain_usec_; }
    [[nodiscard]] double get_sleep_cutoff() const { return sleep_cutoff_; }
    [[nodiscard]] godot::Node3D* get_poll_player() const;
    [[nodiscard]] godot::Node* get_poll_items() const;
    [[nodiscard]] godot::Vector3 get_poll_eyes() const { return poll_eyes_; }
    // The script's `_parked` dictionary, rebuilt for the probes that read it. The owning map is
    // `parked_` below; this is the same key set (a sim per parked body) the script exposed.
    [[nodiscard]] godot::Dictionary get_parked() const;

    [[nodiscard]] bool get_native_sleep() const { return native_sleep_; }
    void set_native_sleep(bool on) { native_sleep_ = on; }
    [[nodiscard]] bool get_push_disabled() const { return push_disabled_; }
    void set_push_disabled(bool on) { push_disabled_ = on; }
    [[nodiscard]] bool get_profiling() const { return profiling_; }
    void set_profiling(bool on) { profiling_ = on; }

protected:
    static void _bind_methods();

private:
    bool has_body(const godot::Ref<MobBody>& sim) const;
    void prune_bodies();
    godot::Node3D* resolve_poll_player() const;

    std::vector<godot::Ref<MobBody>> bodies_;
    int64_t last_frame_ = -1;
    double solve_accum_ = 0.0;
    int next_phase_ = 0;
    int64_t asleep_count_ = 0;

    // Pointer keys, with the Ref owning the body: a parked body cannot be freed and have its
    // address reused while it is an obstacle. `note_asleep(false)` is the only eraser; the script's
    // `unregister` did not clear this set either, so a re-registered body stays parked.
    std::unordered_map<const MobBody*, godot::Ref<MobBody>> parked_;
    bool push_disabled_ = false;
    int64_t solve_usec_ = 0;
    int64_t push_solves_ = 0;

    bool native_sleep_ = true;
    int64_t sleep_usec_ = 0;
    int64_t sleep_runs_ = 0;
    godot::Ref<MobSleep> sleep_policy_;
    // Borrowed keys: `bodies_` owns the sim, and `unregister` erases the slot. `parked_` owns its
    // Refs separately because a parked body may be unregistered and re-registered while parked.
    std::unordered_map<const MobBody*, int64_t> sleep_slot_;

    int64_t poll_player_id_ = 0;
    godot::Vector3 poll_eyes_;
    int64_t poll_items_id_ = 0;
    int64_t poll_frame_ = -1;
    double sleep_cutoff_ = std::numeric_limits<double>::infinity();
    int64_t cutoff_frame_ = -1000000;

    int64_t wake_frame_ = -1;
    int wake_used_ = 0;

    bool profiling_ = false;
    int64_t profile_usec_ = 0;
    int64_t profile_tick_usec_ = 0;
    int64_t profile_steer_usec_ = 0;
    int64_t profile_step_usec_ = 0;
    int64_t profile_push_usec_ = 0;
    int64_t profile_poll_usec_ = 0;
    int64_t profile_hold_usec_ = 0;
    int64_t profile_drain_usec_ = 0;
    int64_t profile_sum_ = 0;
    int64_t profile_tick_sum_ = 0;
    int64_t profile_steer_sum_ = 0;
    int64_t profile_step_sum_ = 0;
    int64_t profile_push_sum_ = 0;
    int64_t profile_poll_sum_ = 0;
    int64_t profile_hold_sum_ = 0;
    int64_t profile_drain_sum_ = 0;
    int64_t profile_frame_ = -1;

    int64_t process_usec_ = 0;
    int64_t process_frames_ = 0;
    int64_t process_frame_ = -1;
};

#endif // FARLANDS_GODOT_BINDINGS_MOB_CROWD_HPP
