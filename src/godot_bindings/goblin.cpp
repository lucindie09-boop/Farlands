#include "godot_bindings/goblin.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"
#include "godot_bindings/mob_crowd.hpp"
#include "godot_bindings/mobs.hpp"
#include "godot_bindings/nav_trace.hpp"

using namespace godot;
using namespace goblin_cfg;

// Lifecycle, the data file's numbers, and the nodes this body reaches for.
//
// The script's `_enter_tree` / `_ready` / `_apply_attributes` / `_apply_body_numbers` are here and
// in the same order: the offhand roll happens before anything can read it, the sim is made and
// reset to the spawn point the tool put the node at, the crowd registers it (numbers first, then
// the body, then the busy flag), and only then are the attributes read -- five of the file's
// numbers are the sim's and have to be handed to it after the body exists.

Goblin::Goblin() {
    // The script's `INF` initialisers: a vector field left default-constructed is (0, 0, 0), and
    // that is a REAL target -- `_loot_travel` would run on the first tick and give up on an errand
    // it never started, abandoning whatever route the body had just asked for.
    const Vector3 none = goblin::inf();
    loot_target_ = none;
    loot_path_to_ = none;
    loot_ignore_at_ = none;
    planned_from_ = none;
    rise_head_ = none;
    refused_head_ = none;
    runup_cell_ = none;
    leap_target_ = none;
}

void Goblin::_enter_tree() {
    // One roll, before the model's `_ready` can read it, and never re-rolled in a body's life --
    // except by `set_prop_mob_type`, which makes it another mob. A roll of exactly the chance is
    // on the empty side, the helper's own open interval [0, chance). WHICH item, and how likely,
    // is the mob's own entry: a zombie's names neither, so it spawns empty-handed rather than
    // inheriting the goblin's torch. A body with no entry keeps the goblin's constants, like
    // every other field (`apply_attributes`).
    Dictionary attrs;
    if (ClassDB::class_exists("Mobs") && ClassDB::class_has_method("Mobs", "attributes")) {
        attrs = Mobs::attributes(mob_type_);
    }
    read_equipment(attrs);
    roll_offhand();
}

void Goblin::_ready() {
    chunk_node_ = get_node_or_null(NodePath("/root/Main/ChunkManager"));
    chunks_ = Object::cast_to<VoxelEngine::ChunkManager>(chunk_node_);
    // The numbers FIRST, from the body's own entry: the sim and the crowd are configured from
    // them, and a host with no simulation at all (a probe's stub) must still be its mob -- a
    // zombie with no world is a ten-heart zombie, not a goblin on the fallback constants.
    apply_attributes();
    idle_ticks_ = static_cast<int32_t>(UtilityFunctions::randi_range(kIdleHoldMin, kIdleHoldMax));
    if (chunk_node_ != nullptr && chunk_node_->has_method("make_mob_body")) {
        // Through the NODE, not the typed pointer: a probe's stub world is a plain Node whose
        // script answers this, and the script this replaced asked it exactly that way.
        sim_.set(Ref<RefCounted>(Object::cast_to<RefCounted>(chunk_node_->call("make_mob_body"))));
        if (!sim_.valid()) return;
        // Five of the file's numbers are the sim's rather than this body's: hand them over now
        // that there is a body to hand them to.
        apply_body_numbers();
        // Where the spawn tool put it is where the body starts: from here the sim owns the
        // position and the node is only where it is drawn.
        sim_.reset(get_global_position());
        last_ticks_ = sim_.get_tick_count();
        drawn_prev_ = get_global_position();
        drawn_cur_ = drawn_prev_;
    }
    // The crowd's own solve, once per tick, for every registered body in the scene. A probe's stub
    // world has no crowd node, and a body that is not registered is simply not pushed.
    Node* c = get_node_or_null(NodePath("/root/Main/MobCrowd"));
    if (c != nullptr && sim_.valid() && c->has_method("register")) {
        crowd_id_ = c->get_instance_id();
        // The numbers first, once per crowd: the policy's copy of them lives in the binding and the
        // body owns the constants. Then the body, with the node's instance id so the crowd can find
        // it to park or wake -- a parked body has no `_physics_process` to notice for itself.
        if (c->has_method("configure_sleep")) c->call("configure_sleep", sleep_knobs());
        c->call("register", sim_.ref(), get_instance_id());
        push_busy(true);
    }
    // A real world is what a trace is for: a stub body (a probe) has no plans to record.
    if (chunk_node_ != nullptr && chunk_node_->has_method("request_path")) install_trace();
}

// The item a body's offhand is for, and the chance it spawns holding one: its mob entry's two
// keys, read by BOTH the spawn roll (`_enter_tree`, before the model's `_ready` can read the id)
// and `apply_attributes`, so the two readers cannot drift. No entry keeps the goblin's constants.
void Goblin::read_equipment(const Dictionary& attrs) {
    offhand_name_ = String(attrs.get("offhand_item", String(kOffhandItem)));
    offhand_chance_ = static_cast<double>(attrs.get("offhand_chance", kOffhandChance));
}

// The one roll a body makes for what it holds at spawn: skipped entirely for a mob whose entry
// names no item (the zombie), so it neither rolls nor asks the registry for an id.
void Goblin::roll_offhand() {
    offhand_item_ = 0;
    if (offhand_chance_ <= 0.0 || offhand_name_.is_empty()) return;
    if (UtilityFunctions::randf() >= offhand_chance_) return;
    const int32_t id = BlockTextures::get_block_id_by_name(offhand_name_);
    offhand_item_ = id > 0 ? id : 0;
}

void Goblin::apply_attributes() {
    Dictionary attrs;
    if (ClassDB::class_exists("Mobs") && ClassDB::class_has_method("Mobs", "attributes")) {
        attrs = Mobs::attributes(mob_type_);
    }
    max_health_ = static_cast<double>(attrs.get("health", kMaxHealth));
    damage_ = static_cast<double>(attrs.get("damage", kMobAttackDamage));
    movement_speed_ = static_cast<double>(attrs.get("speed", kMovementSpeed));
    follow_range_ = static_cast<double>(attrs.get("follow_range", kChaseLeash));
    alert_box_ = static_cast<double>(attrs.get("alert_box", kAlertRadius));
    const Array window = attrs.get("anger_window", Array());
    if (window.size() == 2) {
        anger_min_ticks_ = static_cast<int32_t>(window[0]);
        anger_max_ticks_ = static_cast<int32_t>(window[1]);
    }
    if (anger_max_ticks_ < anger_min_ticks_) anger_max_ticks_ = anger_min_ticks_;
    step_height_ = static_cast<double>(attrs.get("step_height", kStepHeight));
    body_height_ = static_cast<double>(attrs.get("height", kBodyHeight));
    safe_fall_distance_ = static_cast<double>(attrs.get("safe_fall_distance", kSafeFallDistance));
    fall_damage_multiplier_ =
        static_cast<double>(attrs.get("fall_damage_multiplier", kFallDamageMultiplier));
    armor_ = static_cast<double>(attrs.get("armor", kArmor));
    knockback_resistance_ =
        static_cast<double>(attrs.get("knockback_resistance", kKnockbackResistance));
    read_equipment(attrs);
    health_ = max_health_;
    // The behaviour after the numbers, because a profile's thresholds are in the body's own units
    // (`flee_health` is half-hearts, not a share of this bar) and the body has to exist to hold
    // them. A registry with no entry is a goblin, which is what `apply_behavior` falls back to.
    apply_behavior();
    apply_body_numbers();
}

Vector3 Goblin::body_size() const {
    if (sim_.valid()) return sim_.body_size();
    return Vector3(static_cast<real_t>(kProbeBodyWidth), static_cast<real_t>(body_height_),
                   static_cast<real_t>(kProbeBodyWidth));
}

void Goblin::apply_body_numbers() {
    if (!sim_.valid()) return;
    sim_.set_step_height(static_cast<float>(step_height_));
    sim_.set_body_height(static_cast<float>(body_height_));
    sim_.set_safe_fall_distance(static_cast<float>(safe_fall_distance_));
    sim_.set_fall_damage_multiplier(static_cast<float>(fall_damage_multiplier_));
    sim_.set_knockback_resistance(static_cast<float>(knockback_resistance_));
    sim_.set_armor_points(static_cast<float>(armor_));
}

void Goblin::_exit_tree() {
    Node* c = crowd();
    if (c != nullptr && sim_.valid() && c->has_method("unregister")) {
        c->call("unregister", sim_.ref());
    }
    set_asleep(false);
}

// --- Nodes ------------------------------------------------------------------------------------

Node* Goblin::crowd() const {
    if (crowd_id_ == 0) return nullptr;
    return Object::cast_to<Node>(ObjectDB::get_instance(crowd_id_));
}

// A ClassDB check per frame, not a script dispatch: the crowd is the native `MobCrowd`
// in every scene that has one, and a body that finds it calls its methods directly.
MobCrowd* Goblin::crowd_node() const {
    if (crowd_id_ == 0) return nullptr;
    return Object::cast_to<MobCrowd>(ObjectDB::get_instance(crowd_id_));
}

Node3D* Goblin::model() const {
    if (model_id_ != 0) {
        Node3D* cached = Object::cast_to<Node3D>(ObjectDB::get_instance(model_id_));
        if (cached != nullptr) return cached;
        return nullptr;
    }
    Node3D* found = Object::cast_to<Node3D>(get_node_or_null(NodePath("Model")));
    if (found != nullptr) const_cast<Goblin*>(this)->model_id_ = found->get_instance_id();
    return found;
}

Node3D* Goblin::enemy() const {
    if (enemy_id_ == 0) return nullptr;
    return Object::cast_to<Node3D>(ObjectDB::get_instance(enemy_id_));
}

Node* Goblin::dropped_items() const {
    // The crowd polls the pile node once for every body; a body with none of its own
    // reads what the crowd found rather than walking the tree again.
    if (MobCrowd* c = crowd_node()) {
        Node* piles = c->get_poll_items();
        if (piles != nullptr) return piles;
    }
    return get_node_or_null(NodePath("/root/Main/DroppedItems"));
}

Node3D* Goblin::player() const {
    SceneTree* tree = get_tree();
    if (tree == nullptr) return nullptr;
    Node* scene = tree->get_current_scene();
    if (scene == nullptr) return nullptr;
    return Object::cast_to<Node3D>(scene->get_node_or_null(NodePath("Player")));
}

Node3D* Goblin::polled_player() {
    if (MobCrowd* c = crowd_node()) {
        Node3D* who = c->get_poll_player();
        if (who != nullptr) return who;
    }
    return player();
}

Vector3 Goblin::polled_eyes(Node3D* who) {
    if (MobCrowd* c = crowd_node()) {
        const Vector3 eyes = c->get_poll_eyes();
        if (eyes != Vector3(0, 0, 0)) return eyes;
    }
    return who->get_global_position() + Vector3(0, static_cast<real_t>(kPlayerEyeHeight), 0);
}

Vector3 Goblin::tick_feet() const {
    if (sim_.valid()) return sim_.get_tick_position();
    return get_global_position();
}

// --- The session trace ------------------------------------------------------------------------

bool Goblin::install_trace() {
    SceneTree* tree = get_tree();
    if (tree == nullptr || tree->get_root() == nullptr) return false;
    // The session's recorder is a child of the root so the file has one owner and outlives whichever
    // goblin installed it. Several goblins spawn on one frame and only the first may install one;
    // `NavTrace::claim()` is that guard now, and it is the class's own flag rather than one kept
    // here, so a probe that claims it first really does stop the install.
    if (tree->get_root()->get_node_or_null(NodePath(kTraceNodePath)) != nullptr) return false;
    // Claimed only once the node is known to be missing: the claim is a one-way flag, so spending
    // it on a lookup that was going to fail would disable the trace for the rest of the session.
    if (!NavTrace::claim()) return false;
    NavTrace* const recorder = memnew(NavTrace);
    recorder->set_name(StringName(kTraceNodeName));
    tree->get_root()->call_deferred("add_child", recorder);
    return true;
}

Node* Goblin::get_trace() const {
    if (trace_node_id_ != 0) return Object::cast_to<Node>(ObjectDB::get_instance(trace_node_id_));
    Node* node = Object::cast_to<Node>(get_node_or_null(NodePath(kTraceNodePath)));
    if (node != nullptr) const_cast<Goblin*>(this)->trace_node_id_ = node->get_instance_id();
    return node;
}

void Goblin::trace_say(const String& text) const {
    Node* trace = get_trace();
    if (trace == nullptr || !sim_.valid()) return;
    trace->call("add_line", String("goblin@") + UtilityFunctions::str(sim_.get_tick_position()) +
                                " " + text);
}

void Goblin::trace_plan_asked(int32_t job, const Vector3& from, const Vector3& target,
                              int32_t expansions, double max_ms) const {
    Node* trace = get_trace();
    if (trace != nullptr && job != 0) {
        trace->call("plan_asked", job, plan_role_, from, target, expansions, max_ms);
    }
}

void Goblin::trace_plan_answered(int32_t job, const Dictionary& result) const {
    Node* trace = get_trace();
    if (trace != nullptr && job != 0) trace->call("plan_answered", job, plan_role_, result);
}

void Goblin::trace_route_dropped() {
    if (!sim_.valid() || get_trace() == nullptr) return;
    String at = "none";
    if (!route_.empty() && next_ < static_cast<int32_t>(route_.size())) {
        at = UtilityFunctions::str(route_[static_cast<size_t>(next_)]);
    }
    trace_say(String("route dropped: ") + replan_reason_ + " (at=" +
              UtilityFunctions::str(sim_.get_tick_position()) + " next=" + at + " route=" +
              String::num_int64(next_) + "/" + String::num_int64(static_cast<int64_t>(route_.size())) +
              " blocked=" + String::num_int64(blocked_ticks_) + " stuck=" +
              String::num_int64(stuck_ticks_) + " jumps=" + String::num_int64(jumps_) + ")");
    Node* trace = get_trace();
    if (trace != nullptr) trace->call("note_drop", replan_reason_);
}
