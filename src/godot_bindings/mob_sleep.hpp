#ifndef FARLANDS_GODOT_BINDINGS_MOB_SLEEP_HPP
#define FARLANDS_GODOT_BINDINGS_MOB_SLEEP_HPP

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <vector>

#include "engine/sleep_policy.hpp"
#include "godot_bindings/mob_body.hpp" // Ref<MobBody> member: complete type required.

// The crowd's sleep policy, for GDScript: one object per crowd, one call per physics frame.
//
// `MobCrowd` owns one of these and runs it from its own `_physics_process` (priority -1000, so
// before any body). Nothing here decides what a park or a wake LOOKS like -- it answers which slot
// changed and why, and the crowd node dispatches that to the body's node, which stops or starts its
// physics. The arithmetic is src/engine/sleep_policy.cpp, which has no scene in it and is pinned by
// `tests/test_mob_sleep.cpp`.
//
// Slots are stable indices handed out by `register_body` and reused by the next registration after
// `unregister`: a spawn into a freed slot must not inherit the old body's state, so `register_body`
// resets it. The sim is held as a `godot::Ref<MobBody>` and not a pointer, because a slot outliving
// its body is exactly the dangling reference a raw pointer would make possible.
class MobSleep : public godot::RefCounted {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(MobSleep, godot::RefCounted)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The `SLEEP_*` numbers, from the script that owns them: `radius`, `hysteresis`, `still_speed`,
    // `freeze_radius`, `idle_before_park`, `wake_every`, `wake_for`, `support_every`, `check_every`,
    // `near_margin`, `wake_slots` (the per-frame wake budget) and `cutoff_budget` (how many bodies
    // may stay awake, `MobCrowd.SLEEP_BUDGET`). Missing keys keep the policy's own defaults.
    void configure(const godot::Dictionary& knobs);

    // Answers the slot, or -1 for a null sim. `owner_id` is the body NODE's instance id, so the
    // crowd can find the node to park or wake without keeping a second table of its own.
    int64_t register_body(const godot::Ref<MobBody>& sim, int64_t owner_id);
    void unregister(int64_t slot);
    // The three wake events, pushed when they change rather than every frame: a route, a plan in
    // flight, an enemy. `wake` opens an awake window on top (a hit, a support break).
    void set_busy(int64_t slot, bool busy);
    void wake(int64_t slot, float window);

    // One physics frame for the whole crowd. Answers the events as `slot * 4 + kind`, where kind is
    // 1 park, 2 wake, 3 hurt (see `get_hurt` for the amounts, slot-aligned).
    godot::PackedInt32Array run(float delta, const godot::Vector3& player, bool has_player);

    // The hurt amounts from the last `run`: index by the same i as the event, meaningful for a hurt
    // event and zero otherwise. A parked body is not stepped and not collided, so the drain here is
    // what makes a hit land on one at all.
    godot::PackedFloat32Array get_hurt() const;

    [[nodiscard]] int64_t get_owner(int64_t slot) const;
    [[nodiscard]] int64_t get_count() const;
    [[nodiscard]] int64_t get_parked() const;
    // The crowd's own awake line after the last ranking, or INF when its budget does not bind.
    [[nodiscard]] float get_cutoff() const;

protected:
    static void _bind_methods();

private:
    struct Entry {
        godot::Ref<MobBody> sim;
        int64_t owner = 0;
    };

    static bool ground_solid(void* ctx, int slot);
    bool slot_live(int64_t slot) const;

    std::vector<Entry> entries_;
    std::vector<VoxelEngine::SleepSlot> policy_;
    std::vector<int64_t> free_slots_;
    VoxelEngine::SleepKnobs knobs_;
    godot::PackedFloat32Array hurt_;
    int cutoff_budget_ = 24;
    float cutoff_ = 0.0f;
    int cutoff_countdown_ = 0;
    int64_t parked_ = 0;
};

#endif // FARLANDS_GODOT_BINDINGS_MOB_SLEEP_HPP
