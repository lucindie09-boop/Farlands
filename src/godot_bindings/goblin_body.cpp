#include "godot_bindings/goblin.hpp"

#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"
#include "godot_bindings/loot_tables.hpp"

using namespace godot;
using namespace goblin_cfg;

// Taking a hit, dying, and what the rest of the game reads off this body.
//
// The shove and the damage share the sim's hurt window, so a resisted hit is neither knockback nor
// damage. A hit does NOT cancel what the goblin was doing: a mob in the game keeps its path through
// one, staggering for a step, and a hit that ended the stroll read as a stun the game does not have.

void Goblin::apply_knockback(const Vector3& attacker_position, const Vector3& extra_velocity,
                             double damage) {
    if (!sim_.valid()) return;
    if (!sim_.shove(attacker_position, extra_velocity)) return;
    if (asleep_) {
        // A parked body runs no sim step, so a shove taken from outside the aggro range would be a
        // velocity nothing integrates: awake it for the same window a support break opens.
        sleep_window_ = kSleepWakeFor;
        set_asleep(false);
    }
    // `damage` is the attacker's swing -- the held item's own number, or the bare hand's punch
    // (the default, which a caller with no weapon of its own -- a probe -- still gets).
    // The hit is remembered whether or not the disposition lets it take the
    // puncher as a target: a passive body runs from where it was hit, and the
    // goblin takes the puncher whenever its profile allows (which is always
    // inside its aggro range).
    provoked_ = true;
    threat_at_ = attacker_position;
    take_damage(damage);
    // And it takes it personally, the way a mob keeps a revenge target: the puncher becomes the
    // one to walk at -- or, under the profile's own threshold, the one to run from. Whether it
    // takes the anger AT ALL is the profile's: a passive body does not, and a neutral one only
    // from here, which is the policy's answer rather than a branch on the mob.
    Node3D* who = player();
    if (who != nullptr &&
        who->get_global_position().distance_to(sim_.get_tick_position()) <=
            behavior_.aggro_range) {
        VoxelEngine::BehaviorState state = behavior_state(nullptr);
        state.provoked = true;
        if (VoxelEngine::BehaviorPolicy::decide(behavior_, state).may_target) {
            enemy_id_ = who->get_instance_id();
            fleeing_ = behavior_.flee && health_ <= behavior_.flee_threshold(max_health_);
            anger_ticks_ = static_cast<int32_t>(
                UtilityFunctions::randi_range(anger_min_ticks_, anger_max_ticks_));
            chase_ms_ = kChaseMaxMs;
            trace_say(String("hit: enemy taken, health ") + String::num(health_, 0) +
                      ", fleeing=" + UtilityFunctions::str(fleeing_));
            attack_ticks_ = 0;
            repath_ticks_ = 0;
            chase_wait_ticks_ = 0;
            _abandon_route();
            // ...and it shouts. One goblin hurt by a player wakes its pack, which is what turns a
            // row of separate fights into one.
            alert_nearby(who);
        }
    }
    // An enemy is one of the sleep policy's wake events, and this body may be parked: the flag has
    // to go out now, not on the next frame it does not have.
    push_busy(true);
}

// Every goblin within the alert box of this one turns on the same attacker. The shout is the alert,
// not a fight of its own: each body takes the anger the way it takes a hit's.
void Goblin::alert_nearby(Node3D* attacker) {
    // Whether it shouts at all is the POLICY's answer (a profile with no pack has
    // nobody to reach), and how far is the profile's radius. The goblin's own
    // profile is a pack that shouts across its alert box, which is what it always
    // did.
    if (!VoxelEngine::BehaviorPolicy::idle(behavior_).shout) return;
    if (attacker == nullptr || !sim_.valid() || !is_inside_tree()) return;
    SceneTree* tree = get_tree();
    if (tree == nullptr) return;
    const double reach = static_cast<double>(behavior_.shout_radius(static_cast<float>(alert_box_)));
    const Vector3 here = sim_.get_tick_position();
    const Array others = tree->get_nodes_in_group(StringName("goblin"));
    for (int64_t i = 0; i < others.size(); ++i) {
        Node3D* other = Object::cast_to<Node3D>(others[i]);
        if (other == nullptr || other == this || !other->has_method("take_anger")) continue;
        const Vector3 at = other->get_global_position();
        if (std::fabs(static_cast<double>(at.x) - here.x) > reach) continue;
        if (std::fabs(static_cast<double>(at.z) - here.z) > reach) continue;
        if (std::fabs(static_cast<double>(at.y) - here.y) > reach) continue;
        other->call("take_anger", attacker);
    }
}

// Turn on an attacker without having been hit: the alert another goblin's fight sends out. A goblin
// already badly hurt still runs rather than joins, the same rule its own hits follow.
void Goblin::take_anger(Node3D* attacker) {
    if (!sim_.valid() || attacker == nullptr) return;
    // The same gate a hit has: a passive body is not woken by its neighbours'
    // shout either, which is the difference between a passive mob and a shy one.
    VoxelEngine::BehaviorState state = behavior_state(nullptr);
    state.provoked = true;
    if (!VoxelEngine::BehaviorPolicy::decide(behavior_, state).may_target) return;
    enemy_id_ = attacker->get_instance_id();
    fleeing_ = behavior_.flee && health_ <= behavior_.flee_threshold(max_health_);
    anger_ticks_ = static_cast<int32_t>(
        UtilityFunctions::randi_range(anger_min_ticks_, anger_max_ticks_));
    chase_ms_ = kChaseMaxMs;
    trace_say(String("alerted: enemy taken, health ") + String::num(health_, 0));
    attack_ticks_ = 0;
    repath_ticks_ = 0;
    chase_wait_ticks_ = 0;
    _abandon_route();
    // An alert can land on a PARKED body -- the pack's shout does not care whether it is awake -- so
    // the policy is told here rather than waiting for a frame this body does not run.
    push_busy(true);
}

void Goblin::take_damage(double amount) {
    _take_hurt(amount);
}

// The one place half-hearts come off, whether they were thrown by a fist or by the ground it landed
// on: a fall is health like a punch is, so it can kill and it drops what the body was carrying.
void Goblin::_take_hurt(double amount) {
    if (health_ <= 0.0) return;
    const double cost =
        sim_.valid() ? static_cast<double>(sim_.mitigate(static_cast<float>(amount))) : amount;
    health_ = std::max(health_ - cost, 0.0);
    UtilityFunctions::print(String("Goblin hit: ") + String::num(health_, 0) + " of " +
                            String::num(max_health_, 0) + " half-hearts left");
    if (health_ <= 0.0) die();
}

// At zero it goes: what it was carrying falls where it stood, then the loot table's roll, and then
// the body is freed, which the spawn tool notices on its next frame.
void Goblin::die() {
    UtilityFunctions::print("Goblin dies");
    drop_held();
    drop_loot();
    _give_up();
    queue_free();
}

// The items the body is holding, MAIN HAND FIRST: a tool it decided to keep is carried in that
// hand, so `die()` drops it before the offhand torch with no rule of its own.
Array Goblin::_held_items() const {
    Array held;
    if (main_hand_item_ > 0) held.append(main_hand_item_);
    if (offhand_item_ > 0) held.append(offhand_item_);
    return held;
}

// Everything it held, where it fell: the same out-of-the-body point the loot roll uses.
void Goblin::drop_held() {
    Node* dropped = dropped_items();
    if (dropped == nullptr || !dropped->has_method("spawn_at")) return;
    const Vector3 at = drop_point();
    const Array held = _held_items();
    for (int64_t i = 0; i < held.size(); ++i) {
        dropped->call("spawn_at", static_cast<int32_t>(held[i]), 1, at);
    }
    // An empty hand from here, so nothing is drawn again in the frame before the body goes.
    main_hand_item_ = 0;
    offhand_item_ = 0;
}

// What a dead mob leaves: its own table's answer, dropped where it fell -- the table is data
// (`data/loot_tables.json`, keyed by the same name as its data/mobs.json entry), not three rolls
// written here.
void Goblin::drop_loot() {
    Node* dropped = dropped_items();
    if (dropped == nullptr || !dropped->has_method("spawn_at")) return;
    const Vector3 at = drop_point();
    const Array drops = LootTables::roll(mob_type_);
    for (int64_t i = 0; i < drops.size(); ++i) {
        if (drops[i].get_type() != Variant::DICTIONARY) continue;
        const Dictionary drop = drops[i];
        dropped->call("spawn_at", static_cast<int32_t>(drop.get("block_id", 0)),
                      static_cast<int32_t>(drop.get("count", 0)), at);
    }
}

// Where its drops start: out of the body, not out of its feet, so the pile falls and settles where
// the goblin was standing instead of starting under the ground it lies on.
Vector3 Goblin::drop_point() const {
    if (sim_.valid()) {
        return sim_.get_tick_position() + Vector3(0, static_cast<real_t>(0.9), 0);
    }
    return get_global_position();
}

// --- What the rest of the game reads -----------------------------------------------------------

Vector3 Goblin::get_main_hand_position() const {
    Node3D* m = model();
    if (m != nullptr && m->has_method("get_main_hand_global_position")) {
        const Vector3 at = m->call("get_main_hand_global_position");
        if (at != Vector3(0, 0, 0)) return at;
    }
    return get_global_position() + Vector3(0, 1, 0);
}

Vector3 Goblin::get_offhand_position() const {
    Node3D* m = model();
    if (m != nullptr && m->has_method("get_offhand_global_position")) {
        const Vector3 at = m->call("get_offhand_global_position");
        if (at != Vector3(0, 0, 0)) return at;
    }
    return get_global_position() + Vector3(0, 1, 0);
}

// Blocks a second this state asks for. The table's own multiplier, or 1.0 for a state it does not
// name -- which is the script's `SPEED_STATES.get(speed_state, 1.0)`.
double Goblin::get_move_speed() const {
    const CharString state = speed_state_.utf8();
    return movement_speed_ * kBlocksPerSecond * speed_state_multiplier(state.get_data());
}

// The sim's own parameter for that pace: 1.0 is the player's own walk.
double Goblin::get_speed_multiplier() const {
    return get_move_speed() / kPlayerWalkSpeed;
}

// Blocks per tick, from the sim the body actually moved with.
Vector3 Goblin::get_velocity() const {
    return sim_.valid() ? sim_.get_velocity() : Vector3(0, 0, 0);
}

bool Goblin::is_on_ground() const {
    return sim_.valid() && sim_.is_on_ground();
}

// Where this body is and what its route is doing, for the trace's once-a-second sample: one line and
// no newlines, because it is read in a column beside the player's own position.
String Goblin::trace_state() const {
    if (!sim_.valid()) {
        return String("goblin@") + UtilityFunctions::str(String(get_name())) +
               " state=" + speed_state_ + " (no body)";
    }
    String enemy_at = "none";
    Node3D* target = enemy();
    if (target != nullptr) enemy_at = UtilityFunctions::str(target->get_global_position());
    const Vector3 at = sim_.get_tick_position();
    // The ground around the feet, in the same 3x3 the player's step track uses: whether the lip the
    // body is standing on has anything beyond it is the question a fall cannot answer.
    String map = "?";
    Node* trace = get_trace();
    if (trace != nullptr && trace->has_method("column_map")) {
        map = UtilityFunctions::str(trace->call("column_map", at));
    }
    String next = "none";
    if (!route_.empty() && next_ < static_cast<int32_t>(route_.size())) {
        next = UtilityFunctions::str(route_[static_cast<size_t>(next_)]);
    }
    const Vector3 velocity = sim_.get_velocity();
    return String("goblin@") + UtilityFunctions::str(String(get_name())) + " state=" +
           speed_state_ + " at=" + UtilityFunctions::str(at) + " enemy=" + enemy_at +
           " planned=" + UtilityFunctions::str(planned_goal_) + " next=" + next +
           " 3x3=" + map + " route=" + String::num_int64(next_) + "/" +
           String::num_int64(static_cast<int64_t>(route_.size())) + " wait=" +
           String::num_int64(chase_wait_ticks_) + "/" + String::num_int64(kChaseWaitTicks) +
           " reach=" + UtilityFunctions::str(in_reach_) + " job=" + String::num_int64(job_) +
           " blocked=" + String::num_int64(blocked_ticks_) + " stuck=" +
           String::num_int64(stuck_ticks_) + " jumps=" + String::num_int64(jumps_) +
           " ground=" + UtilityFunctions::str(sim_.is_on_ground()) + " wish=(" +
           String::num(wish_.x, 2) + ", " + String::num(wish_.z, 2) + ") vy=" +
           String::num(velocity.y, 2) + " wet=" + UtilityFunctions::str(sim_.is_in_water()) +
           " lip=" + String::num_int64(lip_ticks_) + " strokes=" + String::num_int64(strokes_);
}
