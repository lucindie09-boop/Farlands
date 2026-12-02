#ifndef FARLANDS_GODOT_BINDINGS_BODY_POSE_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_BODY_POSE_INTERNAL_HPP

#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/string.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// What the two pose translation units share: one rig's baked clips, one batch's slot states, and
// the three reads that turn a phase into a quaternion. Split out when `crowd_frame` grew into its
// own file (AGENTS.md's 500-line cap, docs/file_size_plan.md's recipe: `<name>_internal.hpp`).
//
// A slot's sim, cached so a frame reads a typed pointer rather than calling the script for a
// number the sim already holds. Forward-declared here (the definition lives in
// godot_bindings/mob_body.hpp) because this header is included by two translation units.
class MobBody;

// Nothing here may be a godot-cpp variable at namespace scope: `PoseTables` and `PoseStore`
// live in FUNCTION-LOCAL static maps, built on first use, and every member
// inside it is a std type or a plain float -- no `Variant`, no `String`, no `PackedStringArray`
// (their constructors call the gdextension interface, which is a null table at DLL load).
namespace body_pose {

// One slot's carried state: the two clocks, the eased light, its last cell, and the neck.
//
// `step_q` is a `godot::Quaternion`, which is a plain four-float math type with no interface call
// in it -- the same reason `Vector3` is fine in a `std::vector` -- and it is still only ever built
// inside the function-local map, never at namespace scope.
struct BodyState {
    // Which body this state belongs to: the MODEL node's instance id, compared every frame.
    //
    // This is what makes the rest of the struct safe to carry between frames. A slot can be freed
    // and taken again without `crowd_frame` ever seeing it null -- `BodyBatch._process` runs at
    // priority 1000, after every body, so a goblin that dies and a goblin that spawns between two
    // frames unregister and register the same slot in the gap -- and the bug that leaves is the
    // cached `sim` pointing at the freed body's sim (at best the new body moves at the old one's
    // speed, at worst a freed read). Ids, not lifetimes, are what a slot can be asked about.
    uint64_t model_id = 0;
    double run_time = 0.0;
    double idle_time = 0.0;
    double light_clock = 0.0;
    float cell[3] = {0.0F, 0.0F, 0.0F};
    bool height_known = false;
    bool light_ready = false;
    float light[4] = {0.0F, 0.0F, 0.0F, 0.0F};
    float light_target[4] = {0.0F, 0.0F, 0.0F, 0.0F};
    float pushed[4] = {-1.0F, -1.0F, -1.0F, -1.0F};
    float body_height = 0.9F;
    // The neck: the tick's own step and the clock that spends it (`goblin_model._turn_head`).
    //
    // IDENTITY, spelled out: `godot::Quaternion()` is the ZERO quaternion in this binding, not the
    // identity, and a slerp toward it is a NaN that then lands on every head in the crowd (the
    // engine reports "the end quaternion (nan, nan, nan, nan) must be normalized").
    double head_accum = 0.0;
    // How long until this body's part quaternions are written again (`pose_seconds`): 0 means every
    // frame, which is what a body has always done.
    double pose_clock = 0.0;
    godot::Quaternion step_q{0.0F, 0.0F, 0.0F, 1.0F};
    // The two hand ids as last seen, so a hand that did not change costs a comparison.
    int64_t off_id = 0;
    int64_t main_id = 0;
        // The body's sim, resolved from its `_sim` once: `get_velocity` used to be a `call()` into
    // GDScript (which then called `MobBody::get_velocity`) on every body every render frame. It is
    // only ever used while `model_id` still matches the slot's model (see the field above).
    ::MobBody* sim = nullptr;
    // The walk amount's speed, held between sim ticks: velocity only moves on a 20 Hz tick, so a
    // render frame reads it when `speed_tick` changed and keeps the value otherwise.
    int64_t speed_tick = -1;
    double speed = 0.0;
    // The hand material feed's own clock (`HAND_FEED_SECONDS`).
    double feed_clock = 0.0;
    // The body's LANE: real seconds owed to its heavy pass since it last ran, and how many it waits
    // before the next. `crowd_frame` runs a body's property reads, eases and neck at
    // `body_seconds` rather than every render frame, with the whole owed time as its delta, so the
    // clocks and the `exp(-dt/tau)` eases land where per-frame stepping would have put them. The
    // first wait is shortened by a slot-dependent fraction, which is what spreads a crowd that
    // spawned on one frame across the lane instead of running it all on the same render frames.
    double lane_since = 0.0;
    double lane_due = 0.0;
    bool lane_seeded = false;
};

// The crowd's part quaternions and its slot states, one row a slot, held by the batch that
// owns them.
//
// A part standing OUT of the scene graph (`goblin_model._free_part_nodes`) has no child and no
// subscriber: its node was only ever a mailbox for the quaternion the pose writes. Writing it there
// costs a transform notification, a RenderingServer instance update and a change signal -- some six
// hundred a frame for a crowd -- so for a loose part the pose writes HERE instead, and
// `Bodies.draw_crowd` composes `body x part` from it. `written` marks the cells the pose has
// actually filled: a part the rig does not animate (or a body a script is posing by hand) must keep
// the basis its node was installed with, so the draw falls back to the node for it.
struct PoseStore {
    int64_t slots = 0;
    int64_t parts = 0;
    std::vector<godot::Quaternion> quat;
    std::vector<uint8_t> written;
    // One slot's carried state, PER BATCH: the tables are shared by every crowd of a rig, and
    // the states must not be (see `pose_resets`).
    std::vector<BodyState> state;
};

inline std::unordered_map<uint64_t, PoseStore>& pose_stores() {
    static std::unordered_map<uint64_t, PoseStore> stores;
    return stores;
}

// One batch's store, or null: the lookup a probe reads through, and it must NOT create a store
// (a read that did would give a crowd a state it never had).
inline const PoseStore* find_store(uint64_t batch) {
    auto& stores = pose_stores();
    const auto it = stores.find(batch);
    return it == stores.end() ? nullptr : &it->second;
}

// How many slot states this process has started from scratch, across every batch. A slot starts
// one when the body in it is not the body that was there, which is once per body that lives in a
// slot -- so a probe reads this to prove that a second crowd of the same rig did not restart the
// first crowd's slots (`probe_crowd_pair`: a second crowd adds exactly one per slot, once, and
// then nothing). It used to grow a hundred a frame for two crowds, because the state was the
// TABLES' (keyed by the rig) rather than the BATCH's.
inline uint64_t& pose_resets() {
    static uint64_t count = 0;
    return count;
}

// The store for one batch, grown to `slots` rows of quaternions and slot states. A grow keeps
// every row already written -- the layout is slot-major and `parts` did not change, so the old
// prefix is still where it belongs -- while a different part count throws the lot away, because
// the rows no longer line up.
inline PoseStore& pose_store(uint64_t batch, int64_t slots, int64_t parts) {
    PoseStore& store = pose_stores()[batch];
    if (store.parts != parts) {
        store.parts = parts;
        store.slots = 0;
        store.quat.clear();
        store.written.clear();
        store.state.clear();
    }
    if (store.slots < slots) {
        store.quat.resize(static_cast<std::size_t>(slots * parts),
                          godot::Quaternion(0.0F, 0.0F, 0.0F, 1.0F));
        store.written.resize(static_cast<std::size_t>(slots * parts), 0);
        store.state.resize(static_cast<std::size_t>(slots));
        store.slots = slots;
    }
    return store;
}

struct PoseTables {
    std::vector<std::string> parts;
    std::vector<std::uint8_t> animated;  // parts: 1 where the clips turn it at all
    std::vector<float> rest;             // parts * 4
    std::vector<float> run;              // parts * samples * 4
    std::vector<float> idle;             // parts * samples * 4
    int run_samples = 0;
    int idle_samples = 0;
    float run_length = 1.0F;
    float idle_length = 1.0F;
    // Which part is the head, or -1: the one part no clip turns, and the one the neck owns.
    int head_part = -1;
};

// Every rig's baked tables, keyed by the rig string the caller baked under. The slot states
// are NOT here: they belong to the batch that owns them (`PoseStore`), because two crowds of
// one rig are two batches.
inline std::unordered_map<std::string, PoseTables>& tables() {
    static std::unordered_map<std::string, PoseTables> map;
    return map;
}

// The angle between two unit quaternions, in radians.
//
// NOT `Quaternion::angle_to`. That one is `acos(d * d * 2 - 1)` with no clamp on the argument (its
// comment says acos does the clamping, and acos answers NaN -- rather than clamping -- for a value
// past 1). Two unit quaternions a hair apart round that argument to just above 1, so `angle_to`
// reads NaN for a neck that has ARRIVED at its target, which is the steady state of every head
// that has been looking at something for two frames. The neck then took `step / gap` with a NaN
// gap, went NaN itself, and every frame after printed a NaN part quaternion (`docs/mob-plan.md`
// item 30: the ladder's 7,093 "end quaternion (nan, nan, nan, nan)" errors). `2 acos(|d|)` is the
// same angle without the cancellation, and it is in range by construction once the dot is clamped.
inline double quaternion_gap(const godot::Quaternion& a, const godot::Quaternion& b) {
    const double dot = std::clamp(static_cast<double>(a.dot(b)), -1.0, 1.0);
    return 2.0 * std::acos(std::abs(dot));
}

inline godot::Quaternion table_quaternion(const std::vector<float>& table, std::size_t index) {
    const float* at = table.data() + index * 4;
    return godot::Quaternion(at[0], at[1], at[2], at[3]);
}

// The clip's pose for part `p` at `phase` in [0, 1): slerp between the two samples it falls
// between, wrapping the cycle, so the table never shows its own sampling rate.
inline godot::Quaternion sample_part(const std::vector<float>& table, int samples, int part,
                                     double phase) {
    double cycle = phase - std::floor(phase);
    const double scaled = cycle * static_cast<double>(samples);
    const int index = static_cast<int>(scaled) % samples;
    const int next = (index + 1) % samples;
    const float frac = static_cast<float>(scaled - std::floor(scaled));
    const godot::Quaternion a = table_quaternion(
        table, static_cast<std::size_t>(part) * static_cast<std::size_t>(samples) +
                   static_cast<std::size_t>(index));
    const godot::Quaternion b = table_quaternion(
        table, static_cast<std::size_t>(part) * static_cast<std::size_t>(samples) +
                   static_cast<std::size_t>(next));
    return a.slerp(b, frac);
}

inline const PoseTables* find(const godot::String& rig, bool half) {
    auto& map = tables();
    const std::string base(rig.utf8().get_data());
    if (half) {
        const auto it = map.find(base + "|half");
        if (it != map.end()) return &it->second;
    }
    const auto it = map.find(base);
    return it == map.end() ? nullptr : &it->second;
}

}  // namespace body_pose

#endif  // FARLANDS_GODOT_BINDINGS_BODY_POSE_INTERNAL_HPP
