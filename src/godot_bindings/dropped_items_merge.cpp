// Merging one pile into another, taking a pile back, the collect flight, and the
// queries a mob's loot errand asks. Split from dropped_items.cpp so the frame and
// this stay each under the size cap.

#include "godot_bindings/dropped_items.hpp"
#include "godot_bindings/variant_util.hpp"

#include "core/item_drop_life.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/dropped_items_internal.hpp"
#include "godot_bindings/mob_body.hpp"

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

using namespace dropped_items;

namespace {

// The life rules read a pile as numbers, not as a record of Variants: this is one item's
// row as the core's `Pile`. The fields are the body module's own answers (`half`), so
// nothing here decides a size either.
VoxelEngine::item_body::Pile pile_of(const Dictionary& item) {
    const Vector3 position = item["position"];
    const Vector3 half = item["half"];
    const Vector3 velocity = item["velocity"];
    const Vector3 spin = item["spin"];
    VoxelEngine::item_body::Pile pile;
    pile.block_id = static_cast<int32_t>(item["block_id"]);
    pile.count = static_cast<int32_t>(item["count"]);
    pile.position = farlands::Vec3{position.x, position.y, position.z};
    pile.half = farlands::Vec3{half.x, half.y, half.z};
    pile.age = static_cast<double>(item["age"]);
    pile.velocity = farlands::Vec3{velocity.x, velocity.y, velocity.z};
    pile.spin = farlands::Vec3{spin.x, spin.y, spin.z};
    return pile;
}

} // namespace

// The frame's merges: two items of one kind lying next to each other become the one
// pile their counts add up to, when that fits in a stack. It runs after the bodies
// have moved, so a pair is merged where it has actually come to rest.
void DroppedItems::merge_pass() {
    if (items_.size() < 2) {
        return;
    }
    int64_t i = 0;
    while (i < items_.size()) {
        // The item at `i` keeps taking on the items after it. Each join makes it
        // bigger, and the next candidate is judged against the size it has now, so
        // three of one kind in a heap become one pile in this one pass.
        Dictionary first = items_[i];
        int64_t j = i + 1;
        while (j < items_.size()) {
            Dictionary second = items_[j];
            if (!can_merge(first, second)) {
                j += 1;
                continue;
            }
            // The fuller pile is the one that STAYS: its place, its lean and its
            // tumble are what the merged body keeps, and the other joins it.
            Dictionary survivor = first;
            Dictionary joining = second;
            if (is_more(second, first)) {
                survivor = second;
                joining = first;
                items_[i] = second;
                items_[j] = first;
                first = second;
            }
            join(survivor, joining);
            remove_at(j);
        }
        i += 1;
    }
}

// Whether two items are one pile waiting to happen: the same kind, counts that add
// up inside a stack, and their boxes lying close enough to read as touching. The
// test is on the boxes the world solves, so two heaps meet where they nearly touch.
// The rule is `core/item_drop_life.hpp`'s, so V1 merges at the same distance this does
// instead of from a second copy of the arithmetic.
bool DroppedItems::can_merge(const Dictionary& a, const Dictionary& b) const {
    return VoxelEngine::item_body::can_merge(pile_of(a), pile_of(b));
}

// Which of a pair takes the other on: the fuller pile, and on a tie the older one.
// A full tie goes to the item that was there first -- a comparison answers this,
// never a swap, so two drops of the same size and age stay where the first one fell.
bool DroppedItems::is_more(const Dictionary& a, const Dictionary& b) {
    return VoxelEngine::item_body::is_more(pile_of(a), pile_of(b));
}

// The merge: the counts add, the pile takes the younger of the two clocks, and the
// survivor's body becomes the pile's own -- size, boxes, shape row and mesh, exactly
// as if this many had been dropped at once.
void DroppedItems::join(Dictionary survivor, Dictionary joining) {
    combine_motion(survivor, joining);
    // An item's age is both its pickup delay and its lifetime, and the pile takes
    // the younger of the two: a merge cannot be collected the instant the newer part
    // lands, and the whole pile lives out the newer part's own time. The rule is the
    // core's (`merged_age`), like the distance and the motion around it.
    survivor["age"] = VoxelEngine::item_body::merged_age(pile_of(survivor), pile_of(joining));
    set_count(survivor,
              static_cast<int32_t>(survivor["count"]) + static_cast<int32_t>(joining["count"]));
}

// Give one pile a new COUNT: its size, boxes, shape row, mesh scale and pop are all
// derived from it, so nothing is ever drawn or solved as a size the pile no longer
// is. Two callers, and they are the two directions a count moves: join adds one pile
// onto another, and take_one takes a single item off.
void DroppedItems::set_count(Dictionary item, int32_t count) {
    item["count"] = count;
    rebuild_body(item, static_cast<int32_t>(item["block_id"]), count);
    // The body is a different size than whatever it was resting on and has just been
    // handed a motion: it is awake again, and the next slice finds its new rest.
    item["asleep"] = false;
    // And the news is drawn: the size pops past the new one and settles onto it.
    item["pop"] = kPopTime;
    bodies_static_dirty_ = true;
}

// What the merged body does with the two motions. When both were moving, the
// momenta add -- each weighted by its own count -- so two stacks meeting carry on
// somewhere between the two. When only one was moving it carries: a pile lying on
// the ground has no business pulling a moving stack to a stop.
void DroppedItems::combine_motion(Dictionary survivor, const Dictionary& joining) {
    // The rule is `core/item_drop_life.hpp`'s (`merge_motion`), the arithmetic V1 runs too.
    // It answers with the survivor's own motion when neither was moving, so writing both
    // fields back always is the same answer the three branches here gave before.
    const VoxelEngine::item_body::Motion motion =
        VoxelEngine::item_body::merge_motion(pile_of(survivor), pile_of(joining));
    survivor["velocity"] = Vector3(motion.velocity.x, motion.velocity.y, motion.velocity.z);
    survivor["spin"] = Vector3(motion.spin.x, motion.spin.y, motion.spin.z);
}

// Whether the player is close enough to take the item back. The inventory's own
// answer decides: a full inventory leaves the item on the ground rather than
// destroying it. Asked with can_add_block() before give_block(), never the other way
// round -- give_block() fills what it can and only then reports whether ALL of it
// fitted, so a refused pickup would keep the part that did and hand it over again.
bool DroppedItems::try_pickup(const Dictionary& item) const {
    if (player_ == nullptr) {
        // A scene that installed the player after this node's _ready, or replaced it:
        // neither the script nor this may dereference a stale pointer every frame.
        player_ = Object::cast_to<Node3D>(get_node_or_null(NodePath("../Player")));
        if (player_ == nullptr) {
            return false;
        }
    }
    const Vector3 at = item["position"];
    const Vector3 feet = player_->get_global_position();
    // The reach itself is the core's (`item_body::within_pickup`), so V1 collects a pile from
    // the same distance this node does instead of from a second copy of the rule.
    if (!VoxelEngine::item_body::within_pickup(farlands::Vec3{at.x, at.y, at.z},
                                              static_cast<double>(item["age"]),
                                              farlands::Vec3{feet.x, feet.y, feet.z})) {
        return false;
    }
    if (!player_->has_method("can_add_block") || !player_->has_method("give_block")) {
        return false;
    }
    const int32_t block_id = static_cast<int32_t>(item["block_id"]);
    const int32_t count = static_cast<int32_t>(item["count"]);
    if (!static_cast<bool>(player_->call("can_add_block", block_id, count))) {
        return false;
    }
    player_->call("give_block", block_id, count);
    return true;
}

// The item was just handed to the inventory (so nothing can lose it); this takes the
// body out of the simulation and gives its node the short flight to the chest
// instead of freeing it where it lay. It leaves items_ entirely, which is what keeps
// the solver, the pairs, the merge pass and the pickup from touching a body that is
// no longer there.
void DroppedItems::begin_collect(int64_t index) {
    if (index < 0 || index >= items_.size()) {
        return;
    }
    const Dictionary item = items_[index];
    Node3D* node = live_node(item);
    double drawn = 1.0;
    if (node != nullptr) {
        MeshInstance3D* mesh_instance = child_mesh(node);
        if (mesh_instance != nullptr) {
            drawn = mesh_instance->get_scale().x;
        }
    }
    Dictionary flight;
    flight["node"] = as_variant(node);
    flight["node_id"] = item["node_id"];
    flight["block_id"] = item["block_id"];
    flight["from"] = node != nullptr ? node->get_global_position() : Vector3(item["position"]);
    // The target is fixed when the flight starts, not followed every frame: a player
    // walking through a collection should not drag it around.
    flight["to"] = collect_target(Vector3(flight["from"]));
    flight["t"] = 0.0;
    flight["scale"] = drawn;
    collecting_.append(flight);
    items_.remove_at(index);
    // The body arrays are indexed like items_, so the row that just left has to be
    // gathered again before the next pair solve.
    bodies_static_dirty_ = true;
}

// One frame of every collect flight: a quadratic from where the item lay to the
// chest, lifted above the straight line so it comes up out of the ground and in
// rather than sliding through it. The drawn size shrinks toward the arrival, and the
// node is freed at the end.
void DroppedItems::advance_collect(double delta) {
    for (int64_t i = collecting_.size() - 1; i >= 0; --i) {
        Dictionary flight = collecting_[i];
        const Vector3 from = flight["from"];
        const Vector3 to = flight["to"];
        // The clock, the arc and the shrink are `core/item_drop_life.hpp`'s, so the pile
        // arrives at the same moment and over the same curve in either renderer. The
        // flight's own fields are the record's, so a probe still reads `t` as it did.
        VoxelEngine::item_body::Flight path;
        path.from = farlands::Vec3{from.x, from.y, from.z};
        path.to = farlands::Vec3{to.x, to.y, to.z};
        // Two steps on purpose: the record holds doubles, and a Variant converts to several
        // arithmetic types, so the exact one is named first.
        path.t = static_cast<float>(static_cast<double>(flight["t"]));
        path.scale = static_cast<float>(static_cast<double>(flight["scale"]));
        path.t = VoxelEngine::item_body::flight_progress(path, static_cast<float>(delta));
        flight["t"] = static_cast<double>(path.t);
        const farlands::Vec3 at = VoxelEngine::item_body::flight_position(path, path.t);
        const float drawn = VoxelEngine::item_body::flight_scale(path, path.t);
        Node3D* node = live_node(flight);
        if (node != nullptr) {
            node->set_global_position(Vector3(at.x, at.y, at.z));
            MeshInstance3D* mesh_instance = child_mesh(node);
            if (mesh_instance != nullptr) {
                mesh_instance->set_scale(Vector3(1, 1, 1) * static_cast<double>(drawn));
            }
        }
        if (path.t >= 1.0f) {
            if (node != nullptr) {
                node->queue_free();
            }
            collecting_.remove_at(i);
        }
    }
}

// Where a collected item is headed: the player's chest, or (with no player) where it
// already is, so the flight degrades to shrinking in place.
Dictionary DroppedItems::summary(const Dictionary& item) {
    Dictionary answer;
    answer["id"] = item["id"];
    answer["block_id"] = item["block_id"];
    answer["count"] = item["count"];
    answer["position"] = item["position"];
    return answer;
}

Vector3 DroppedItems::collect_target(const Vector3& at) const {
    if (player_ == nullptr) {
        return at;
    }
    // Where the chest is, is the core's answer (`item_body::collect_target`), so V1's
    // flights end at the same height this one's do.
    const Vector3 feet = player_->get_global_position();
    const farlands::Vec3 target =
        VoxelEngine::item_body::collect_target(farlands::Vec3{feet.x, feet.y, feet.z});
    return Vector3(target.x, target.y, target.z);
}

// The nearest pile a body could take from. `radius` is a FLAT distance and `max_dy`
// a bound on the height, which are two questions because they are two different
// things: how far it is to WALK, and how far above or below the asker the pile lies.
Dictionary DroppedItems::nearest_item(const Vector3& at, double radius, double max_dy) const {
    const int64_t index = nearest_index(at, radius, max_dy, 0);
    if (index < 0) {
        return Dictionary();
    }
    return summary(items_[index]);
}

// Where one named pile is right now, or {} when that pile is gone. A merge keeps the
// survivor's id and retires the joining one, so an errand following the latter sees
// exactly what happened rather than a point where a pile used to be.
Dictionary DroppedItems::item_position(int32_t id) const {
    if (id <= 0) {
        return Dictionary();
    }
    for (int64_t i = 0; i < items_.size(); ++i) {
        const Dictionary item = items_[i];
        if (static_cast<int32_t>(item["id"]) == id) {
            return summary(item);
        }
    }
    return Dictionary();
}

// Which pile nearest_item would answer, or -1. One loop, two callers: take_one has
// to find the same pile the search just picked, and a second loop could disagree.
// `only_id` narrows the answer to one named pile.
int64_t DroppedItems::nearest_index(const Vector3& at, double radius, double max_dy,
                                    int32_t only_id) const {
    int64_t best = -1;
    double best_flat = INFINITY;
    for (int64_t i = 0; i < items_.size(); ++i) {
        const Dictionary item = items_[i];
        if (only_id > 0 && static_cast<int32_t>(item["id"]) != only_id) {
            continue;
        }
        if (static_cast<double>(item["age"]) < kPickupDelay) {
            continue;
        }
        const Vector3 p = item["position"];
        if (std::abs(p.y - at.y) > max_dy) {
            continue;
        }
        const double flat = Vector2(p.x - at.x, p.z - at.z).length();
        if (flat > radius || flat >= best_flat) {
            continue;
        }
        if (in_liquid(p)) {
            continue;
        }
        best = i;
        best_flat = flat;
    }
    return best;
}

// Whether a world point is inside a liquid cell. Asked through MobBody::is_liquid_at,
// the same predicate the goblins wade and swim by, on a body of our own that runs no
// simulation -- it is only a view of the chunk map's cells.
bool DroppedItems::in_liquid(const Vector3& at) const {
    if (cells_.is_null()) {
        if (chunks_ == nullptr) {
            return false;
        }
        cells_ = chunks_->make_mob_body();
    }
    if (cells_.is_null()) {
        return false;
    }
    return cells_->is_liquid_at(static_cast<int32_t>(std::floor(at.x)),
                                static_cast<int32_t>(std::floor(at.y)),
                                static_cast<int32_t>(std::floor(at.z)));
}

// Take exactly ONE item out of the nearest pile nearest_item would answer, and hand
// back what was taken. `only_id` names one pile to take from instead -- the one the
// errand chose -- so a nearer pile that appeared during the walk is not taken by
// mistake. A pile holding more than one keeps its place at the smaller count, its
// body rebuilt to that size; the last item takes the pile out of the world.
Dictionary DroppedItems::take_one(const Vector3& at, double radius, double max_dy,
                                  int32_t only_id) {
    const int64_t index = nearest_index(at, radius, max_dy, only_id);
    if (index < 0) {
        return Dictionary();
    }
    const Dictionary item = items_[index];
    const int32_t block_id = static_cast<int32_t>(item["block_id"]);
    if (static_cast<int32_t>(item["count"]) > 1) {
        set_count(item, static_cast<int32_t>(item["count"]) - 1);
    } else {
        remove_at(index);
    }
    Dictionary answer;
    answer["block_id"] = block_id;
    answer["count"] = 1;
    return answer;
}
