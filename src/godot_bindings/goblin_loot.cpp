#include "godot_bindings/goblin.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"

using namespace godot;
using namespace goblin_cfg;

// Looting, which is six beats: notice a pile, walk to it, take one item, look at it for three
// seconds, keep it if it is a tool and throw it back if it is not, and go back to wandering.
//
// Nothing here is a second movement or a second pace: the errand is the wander's own plan-walking at
// the `loot` entry of the speed table, the take is the native `DroppedItems` node's own, and the arm's
// pose is the model's. A goblin's main hand holds ONE item and there is no inventory, which is why a
// kept tool stops every further errand.

void Goblin::_loot_look(int32_t ticks) {
    if (enemy() != nullptr || fleeing_ || main_hand_item_ > 0) return;
    if (!sim_.valid() || !sim_.is_on_ground()) return;
    loot_scan_ticks_ -= ticks;
    if (loot_scan_ticks_ > 0) return;
    loot_scan_ticks_ = kLootScanTicks;
    start_loot();
}

// Set off on the nearest pile: the errand, its budget and the plan that walks it.
//
// There is no second pace mechanism here. `speed_state_` is set to "loot" BEFORE `walk_to`, which
// copies it into `plan_role_` -- so the errand is labelled "loot" in the trace, and paced at the
// table's "loot" because `get_move_speed` reads that one field.
void Goblin::start_loot() {
    Node* dropped = dropped_items();
    if (dropped == nullptr || !dropped->has_method("nearest_item")) return;
    const Vector3 feet = tick_feet();
    const Dictionary found =
        dropped->call("nearest_item", feet, kLootRange, kLootLevel);
    if (found.is_empty()) return;
    const Vector3 at = found["position"];
    if (loot_ignored(at)) return;
    speed_state_ = "loot";
    loot_target_id_ = static_cast<int32_t>(found.get("id", 0));
    loot_target_ = at;
    loot_path_to_ = at;
    loot_repath_ticks_ = 0;
    loot_deadline_ = static_cast<int32_t>(sim_.get_tick_count()) + kLootErrandTicks;
    loot_near_until_ = 0;
    // A pile outranks whatever the body was walking to. The plan is dropped here rather than asked
    // for under a route that `walk_to` would refuse (`job_ != 0`), which is what made a goblin miss
    // loot for the rest of a stroll it happened to be on.
    if (!route_.empty() || job_ != 0) _abandon_route();
    if (walk_to(at, kLootExpansions, kLootMaxMs) == 0) {
        // Nothing was asked -- this world has no planner, or it refused the goal -- so there is no
        // errand, and asking again a quarter second later would get the same nothing.
        loot_forget(at, kLootIgnoreReach);
    }
}

// The walk to the pile: the head stays on it, the take fires inside the reach, and the errand has a
// deadline.
void Goblin::loot_travel() {
    const Vector3 feet = tick_feet();
    Node* dropped = dropped_items();
    if (!refresh_loot_target(dropped)) return;
    _set_look(loot_target_);
    loot_repath_ticks_ = std::max(loot_repath_ticks_ - 1, 0);
    const double flat = Vector2(loot_target_.x - feet.x, loot_target_.z - feet.z).length();
    if (flat <= kLootReach &&
        std::fabs(static_cast<double>(feet.y) - static_cast<double>(loot_target_.y)) <=
            kLootTakeHeight &&
        sim_.is_on_ground()) {
        Dictionary taken;
        if (dropped != nullptr && dropped->has_method("take_one")) {
            // The take is asked from the FEET with the same two bounds this gate just used, so the
            // two windows are one test: whatever the gate calls in reach is what the take can see.
            taken = dropped->call("take_one", feet, kLootReach, kLootTakeHeight, loot_target_id_);
        }
        if (taken.is_empty()) {
            // The pile moved out of the take between the two calls, or its cell turned liquid. Do
            // not remember the point: the pile may be one step away, and a point memory is what used
            // to hide a live pile for ten seconds.
            _cancel_loot();
            loot_scan_ticks_ = 0;
            return;
        }
        take_up(static_cast<int32_t>(taken.get("block_id", 0)));
        return;
    }
    // The pile is still there but has moved off the point the current route was planned to.
    loot_repath();
    // Standing at the pile's own column with nothing left to walk and the take still out of band:
    // the errand's deadline is for a walk that is STILL GOING ON, and this one is not. One second of
    // standing on it is the answer, and the spot is remembered at the PILE's own point so a reachable
    // neighbour is not hidden with it.
    if (flat <= kLootReach && route_.empty() && job_ == 0 && sim_.is_on_ground()) {
        if (loot_near_until_ == 0) {
            loot_near_until_ = static_cast<int32_t>(sim_.get_tick_count()) + kLootNearMissTicks;
        } else if (static_cast<int32_t>(sim_.get_tick_count()) >= loot_near_until_) {
            loot_forget(loot_target_, kLootForgottenReach);
            return;
        }
    } else {
        loot_near_until_ = 0;
    }
    if (static_cast<int32_t>(sim_.get_tick_count()) >= loot_deadline_) {
        // Ten seconds without arriving is an errand that is not going to happen: the pile is where
        // nothing can stand, or the body is stuck behind something. Give up on the place.
        loot_forget(loot_target_, kLootIgnoreReach);
    }
}

// Keep the errand on the PILE, not on the point where it was first seen. A dropped item is a rigid
// body: it can roll, slide and fall after the scan chooses it. False means the pile is gone.
bool Goblin::refresh_loot_target(Node* dropped) {
    if (loot_target_id_ <= 0 || dropped == nullptr || !dropped->has_method("item_position")) {
        return true;
    }
    const Dictionary live = dropped->call("item_position", loot_target_id_);
    if (live.is_empty()) {
        _cancel_loot();
        loot_scan_ticks_ = 0;
        return false;
    }
    loot_target_ = live["position"];
    // The normal route re-plan reads `goal_`; keeping it live means a stuck clock asks where the
    // pile is now rather than where it was when the errand began.
    goal_ = loot_target_;
    return true;
}

// Ask for a fresh route when the pile has moved off the point the current plan was for. The route's
// own re-plan cannot do this: `walk_to` refuses while a job is in flight, so a moving pile would
// leave the goblin walking the first answer.
void Goblin::loot_repath() {
    if (loot_target_id_ <= 0 || loot_repath_ticks_ > 0) return;
    if (!goblin::is_inf(loot_path_to_) &&
        loot_target_.distance_to(loot_path_to_) <= kLootRepathMove) {
        return;
    }
    loot_repath_ticks_ = kLootRepathTicks;
    _abandon_route();
    // Only remember the point once the ask was accepted: a refused ask leaves the old point here,
    // so the cooldown ends with another try rather than with a route that never existed.
    if (walk_to(loot_target_, kLootExpansions, kLootMaxMs) != 0) loot_path_to_ = loot_target_;
}

// Take it into the main hand and start looking at it.
void Goblin::take_up(int32_t id) {
    if (id <= 0) {
        loot_forget(loot_target_, kLootIgnoreReach);
        return;
    }
    main_hand_item_ = id;
    _abandon_route();
    speed_state_ = "idle";
    loot_target_id_ = 0;
    loot_target_ = goblin::inf();
    loot_path_to_ = goblin::inf();
    loot_repath_ticks_ = 0;
    loot_deadline_ = 0;
    loot_near_until_ = 0;
    inspect_ticks_ = kLootInspectTicks;
    // A watch of the player has no claim on the head for these three seconds: it is on the thing in
    // the hand.
    gazing_ = false;
    gaze_ticks_ = 0;
    // The arm comes up now rather than a frame later -- the model reads `main_hand_item_` every
    // frame, so a hand that hangs for a beat before lifting reads as a second decision.
    _set_inspect_pose(true);
}

// One tick of standing with the item in front of its face.
void Goblin::inspect_tick(int32_t ticks) {
    if (main_hand_item_ <= 0) {
        // Nothing in the hand to look at: the item went somewhere it was not this body's.
        inspect_ticks_ = 0;
        _set_inspect_pose(false);
        return;
    }
    // The head on the DRAWN item, not on a remembered point: the hand moves with the arm's own pose,
    // and the point a stub body answers is where a hand would be.
    _set_look(main_hand_point());
    inspect_ticks_ = std::max(inspect_ticks_ - ticks, 0);
    if (inspect_ticks_ > 0) return;
    decide_loot();
}

// The keep/drop decision at the end of the look: a TOOL stays in the hand for good, and anything
// else is thrown back on the ground in front of it.
//
// The rejection is remembered by POSITION -- `spawn_at` builds a new body and a merge may replace the
// node -- which is what stops the goblin picking its own reject straight back up.
void Goblin::decide_loot() {
    const int32_t id = main_hand_item_;
    const Vector3 at = main_hand_point();
    inspect_ticks_ = 0;
    _set_inspect_pose(false);
    speed_state_ = "idle";
    if (id <= 0) return;
    if (is_tool(id)) {
        // Kept: it hangs at its side from here on. `main_hand_item_` staying set is what stops every
        // further loot run, and the item is CARRIED rather than used -- no damage, no mining.
        // A TORCH is the one item whose kept hand is not this one: the offhand is where a goblin's
        // torch lives, so a free offhand takes it and the body then lights the world from its left.
        if (id == torch_id() && offhand_item_ <= 0) {
            offhand_item_ = id;
            main_hand_item_ = 0;
            return;
        }
        return;
    }
    main_hand_item_ = 0;
    if (drop_one(id, at)) {
        loot_ignore_at_ = at;
        loot_ignore_until_ = static_cast<int32_t>(sim_.get_tick_count()) + kLootIgnoreTicks;
        // The WIDE reach: the item is thrown back with a scatter, so the pile it makes is not exactly
        // at the hand it left.
        loot_ignore_reach_ = kLootIgnoreReach;
    }
}

// Cancel the errand, whatever stage it has reached.
//
// An interruption must never leave an undecided item in a hand: one that was still being LOOKED at is
// dropped where the body stands. A kept tool is not -- that decision has already been made.
void Goblin::_cancel_loot() {
    if (goblin::is_inf(loot_target_) && inspect_ticks_ == 0) return;
    if (inspect_ticks_ > 0 && main_hand_item_ > 0) {
        drop_one(main_hand_item_, main_hand_point());
        main_hand_item_ = 0;
    }
    loot_target_id_ = 0;
    loot_target_ = goblin::inf();
    loot_path_to_ = goblin::inf();
    loot_repath_ticks_ = 0;
    loot_deadline_ = 0;
    loot_near_until_ = 0;
    inspect_ticks_ = 0;
    // The pace is only the errand's to put back: a fight has already set its own, and this runs
    // after `_update_enemy` on the tick a fight begins.
    if (enemy() == nullptr) speed_state_ = "idle";
    _set_inspect_pose(false);
    _abandon_route();
}

// Give up on a spot: the errand ends, and that place is left alone for LOOT_IGNORE_TICKS. `reach` is
// how far from the remembered point another pile still counts as that spot.
void Goblin::loot_forget(Vector3 at, double reach) {
    // BY VALUE, and it matters: every caller passes `loot_target_` itself, and `_cancel_loot()`
    // below sets that member to infinity. A `const Vector3&` would follow it there and remember
    // the wrong point -- a pile the body could not reach was forgotten at nothing, so the next
    // scan picked the same pile up again. GDScript's Vector3 is a value; this is the C++ side of
    // that.
    _cancel_loot();
    loot_ignore_at_ = at;
    loot_ignore_until_ = static_cast<int32_t>(sim_.get_tick_count()) + kLootIgnoreTicks;
    loot_ignore_reach_ = reach;
}

bool Goblin::loot_ignored(const Vector3& at) {
    if (goblin::is_inf(loot_ignore_at_)) return false;
    if (static_cast<int32_t>(sim_.get_tick_count()) >= loot_ignore_until_) return false;
    return at.distance_to(loot_ignore_at_) <= loot_ignore_reach_;
}

// Where the DRAWN item in the main hand is, which is what the inspection looks at. A body with no
// model (a stub in a probe) falls back to where a hand would be: a block in front of its feet, a
// block up.
Vector3 Goblin::main_hand_point() const {
    Node3D* m = model();
    if (m != nullptr && m->has_method("get_main_hand_global_position")) {
        const Vector3 at = m->call("get_main_hand_global_position");
        if (at != Vector3(0, 0, 0)) return at;
    }
    return tick_feet() + Vector3(0, 1, 0) +
           Vector3(static_cast<real_t>(-std::sin(yaw_)), 0.0f,
                   static_cast<real_t>(-std::cos(yaw_)));
}

// Whether an id is a TOOL in the item registry -- a pickaxe, an axe, a hammer, a shovel, and (by data
// rather than by a list here) a sword or a torch. `BlockTextures.is_item_tool` is the registry's own
// `ItemToolStats`, so a block, an unknown id and a plain item all answer no.
bool Goblin::is_tool(int32_t id) const {
    if (!ClassDB::class_exists("BlockTextures") ||
        !ClassDB::class_has_method("BlockTextures", "is_item_tool")) {
        return false;
    }
    return BlockTextures::is_item_tool(id);
}

// The item this body treats as its offhand light: the one its own entry names, not the goblin's
// constant -- a mob whose entry names none has no offhand to put a torch into.
int32_t Goblin::torch_id() const {
    if (offhand_name_.is_empty()) return 0;
    const int32_t id = BlockTextures::get_block_id_by_name(offhand_name_);
    return std::max(id, 0);
}

// Throw ONE of `id` on the ground at `at`, through the world's own dropped-item node -- the same body
// a thrown item is. False when this world has none to throw it into.
bool Goblin::drop_one(int32_t id, const Vector3& at) {
    Node* dropped = dropped_items();
    if (dropped == nullptr || !dropped->has_method("spawn_at")) return false;
    dropped->call("spawn_at", id, 1, at);
    return true;
}

// Put the main arm up (or let the clips have it back). Through the model, which owns the pose: it
// stops its own tree for it.
void Goblin::_set_inspect_pose(bool on) {
    Node3D* m = model();
    if (m != nullptr && m->has_method("set_inspect_pose")) {
        m->call("set_inspect_pose", on, kInspectArmPitch);
    }
}
