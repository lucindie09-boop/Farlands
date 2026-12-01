// Merging one pile into another, taking a pile back, the collect flight, and the
// queries a mob's loot errand asks. Split from dropped_items.cpp so the frame and
// this stay each under the size cap.

#include "godot_bindings/dropped_items.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/mob_body.hpp"
#include "godot_bindings/player_controller.hpp"

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

// The inventory's own stack cap (src/core/inventory.cpp): what one pile can hold,
// and so the most two items can merge into.
constexpr int32_t kMaxStack = 64;
// How close two items of one kind must be to merge: sideways air, and vertical air
// measured on its own, so a block coming down onto a pile joins it as it lands while
// the same kind a storey below is left alone.
constexpr double kMergeGap = 0.5;
constexpr double kMergeDropGap = 0.25;
// Under this speed a body counts as lying still, whatever its rest timer says.
constexpr double kMergeStillSpeed = 0.1;
// The pop a merge plays on the drawn size: a half sine, so it starts and ends flat.
constexpr double kPopTime = 0.2;
// The item is picked up when the player's feet are within this of it, and not
// before the throw that put it there has had time to leave.
constexpr double kPickupRadius = 1.2;
constexpr double kPickupDelay = 0.6;
// The collect flight: seconds, the height it lifts above the straight line, how
// small it shrinks, and how high up the body it is pulled to (the chest).
constexpr double kCollectTime = 0.16;
constexpr double kCollectLift = 0.45;
constexpr double kCollectShrink = 0.15;
constexpr double kCollectHeight = 1.1;
constexpr double kBaseScale = 0.5;

inline double dmax(double a, double b) { return a > b ? a : b; }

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
bool DroppedItems::can_merge(const Dictionary& a, const Dictionary& b) const {
    if (static_cast<int32_t>(a["block_id"]) != static_cast<int32_t>(b["block_id"])) {
        return false;
    }
    if (static_cast<int32_t>(a["count"]) + static_cast<int32_t>(b["count"]) > kMaxStack) {
        return false;
    }
    const Vector3 pa = a["position"];
    const Vector3 pb = b["position"];
    const Vector3 ha = a["half"];
    const Vector3 hb = b["half"];
    const double gap_x = dmax(std::abs(pa.x - pb.x) - ha.x - hb.x, 0.0);
    const double gap_z = dmax(std::abs(pa.z - pb.z) - ha.z - hb.z, 0.0);
    if (Vector2(gap_x, gap_z).length() > kMergeGap) {
        return false;
    }
    return dmax(std::abs(pa.y - pb.y) - ha.y - hb.y, 0.0) <= kMergeDropGap;
}

// Which of a pair takes the other on: the fuller pile, and on a tie the older one.
// A full tie goes to the item that was there first -- a comparison answers this,
// never a swap, so two drops of the same size and age stay where the first one fell.
bool DroppedItems::is_more(const Dictionary& a, const Dictionary& b) {
    if (static_cast<int32_t>(a["count"]) != static_cast<int32_t>(b["count"])) {
        return static_cast<int32_t>(a["count"]) > static_cast<int32_t>(b["count"]);
    }
    return static_cast<double>(a["age"]) > static_cast<double>(b["age"]);
}

// The merge: the counts add, the pile takes the younger of the two clocks, and the
// survivor's body becomes the pile's own -- size, boxes, shape row and mesh, exactly
// as if this many had been dropped at once.
void DroppedItems::join(Dictionary survivor, Dictionary joining) {
    combine_motion(survivor, joining);
    // An item's age is both its pickup delay and its lifetime, and the pile takes
    // the younger of the two: a merge cannot be collected the instant the newer part
    // lands, and the whole pile lives out the newer part's own time.
    survivor["age"] = static_cast<double>(survivor["age"]) < static_cast<double>(joining["age"]) ? static_cast<double>(survivor["age"]) : static_cast<double>(joining["age"]);
    set_count(survivor,
              static_cast<int32_t>(survivor["count"]) + static_cast<int32_t>(joining["count"]));
}

// Give one pile a new COUNT: its size, boxes, shape row, mesh scale and pop are all
// derived from it, so nothing is ever drawn or solved as a size the pile no longer
// is. Two callers, and they are the two directions a count moves: join adds one pile
// onto another, and take_one takes a single item off.
void DroppedItems::set_count(Dictionary item, int32_t count) {
    item["count"] = count;
    const int32_t block_id = static_cast<int32_t>(item["block_id"]);
    const double body_scale = kBaseScale * merge_scale(count);
    const Array boxes = boxes_of(block_id, body_scale);
    const Vector3 centre = body_centre(boxes);
    const Array offsets = box_offsets(boxes, centre);
    const Array halves = box_halves(boxes);
    const Array points = body_points(boxes, centre);
    item["size"] = body_size(boxes);
    item["half"] = static_cast<Vector3>(item["size"]) * 0.5;
    item["inertia"] = inertia_of(boxes, centre);
    item["radius"] = body_reach(boxes, centre);
    item["shape"] = shape_row(block_id, count, offsets, halves, points);
    Node3D* node = live_node(item);
    if (node != nullptr) {
        MeshInstance3D* mesh_instance = child_mesh(node);
        if (mesh_instance != nullptr) {
            mesh_instance->set_scale(Vector3(1, 1, 1) * body_scale);
            mesh_instance->set_position(-mesh_centre(block_id) * body_scale);
        }
    }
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
void DroppedItems::combine_motion(Dictionary survivor, Dictionary joining) {
    const Vector3 va = survivor["velocity"];
    const Vector3 vb = joining["velocity"];
    const bool a_moving = va.length() > kMergeStillSpeed;
    const bool b_moving = vb.length() > kMergeStillSpeed;
    if (a_moving && b_moving) {
        const double weight_a = static_cast<double>(static_cast<int32_t>(survivor["count"]));
        const double weight_b = static_cast<double>(static_cast<int32_t>(joining["count"]));
        const double total = weight_a + weight_b;
        survivor["velocity"] = (va * weight_a + vb * weight_b) / total;
        survivor["spin"] = (static_cast<Vector3>(survivor["spin"]) * weight_a
                            + static_cast<Vector3>(joining["spin"]) * weight_b) / total;
    } else if (b_moving && !a_moving) {
        survivor["velocity"] = vb;
        survivor["spin"] = joining["spin"];
    }
}

// Whether the player is close enough to take the item back. The inventory's own
// answer decides: a full inventory leaves the item on the ground rather than
// destroying it. Asked with can_add_block() before give_block(), never the other way
// round -- give_block() fills what it can and only then reports whether ALL of it
// fitted, so a refused pickup would keep the part that did and hand it over again.
bool DroppedItems::try_pickup(const Dictionary& item) const {
    if (static_cast<double>(item["age"]) < kPickupDelay || player_ == nullptr) {
        return false;
    }
    const Vector3 at = item["position"];
    const Vector3 feet = player_->get_global_position();
    const double flat = Vector2(at.x - feet.x, at.z - feet.z).length();
    if (flat > kPickupRadius || std::abs(at.y - feet.y) > kPickupRadius + 1.0) {
        return false;
    }
    if (!player_->has_method("can_add_block") || !player_->has_method("give_block")) {
        return false;
    }
    const int32_t block_id = static_cast<int32_t>(item["block_id"]);
    const int32_t count = static_cast<int32_t>(item["count"]);
    if (player_->has_method("can_add_block")
        && !static_cast<bool>(player_->call("can_add_block", block_id, count))) {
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
    flight["node"] = node;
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
        const double stepped = static_cast<double>(flight["t"]) + delta / (kCollectTime > 0.001 ? kCollectTime : 0.001);
        const double t = stepped < 1.0 ? stepped : 1.0;
        flight["t"] = t;
        // Quick off the ground, settling into the chest: the arc is the throw's
        // quadratic and the ease is the arrival's.
        const double e = 1.0 - std::pow(1.0 - t, 3.0);
        const Vector3 from = flight["from"];
        const Vector3 to = flight["to"];
        const Vector3 control = (from + to) * 0.5 + Vector3(0, kCollectLift, 0);
        Node3D* node = live_node(flight);
        if (node != nullptr) {
            node->set_global_position(from.lerp(control, e).lerp(control.lerp(to, e), e));
            MeshInstance3D* mesh_instance = child_mesh(node);
            if (mesh_instance != nullptr) {
                mesh_instance->set_scale(Vector3(1, 1, 1) * static_cast<double>(flight["scale"])
                                         * (1.0 + (kCollectShrink - 1.0) * e));
            }
        }
        if (t >= 1.0) {
            if (node != nullptr) {
                node->queue_free();
            }
            collecting_.remove_at(i);
        }
    }
}

// Where a collected item is headed: the player's chest, or (with no player) where it
// already is, so the flight degrades to shrinking in place.
Vector3 DroppedItems::collect_target(const Vector3& at) const {
    if (player_ == nullptr) {
        return at;
    }
    return player_->get_global_position() + Vector3(0, kCollectHeight, 0);
}

// The nearest pile a body could take from. `radius` is a FLAT distance and `max_dy`
// a bound on the height, which are two questions because they are two different
// things: how far it is to WALK, and how far above or below the asker the pile lies.
Dictionary DroppedItems::nearest_item(const Vector3& at, double radius, double max_dy) const {
    const int64_t index = nearest_index(at, radius, max_dy, 0);
    if (index < 0) {
        return Dictionary();
    }
    const Dictionary found = items_[index];
    Dictionary answer;
    answer["id"] = found["id"];
    answer["block_id"] = found["block_id"];
    answer["count"] = found["count"];
    answer["position"] = found["position"];
    return answer;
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
            Dictionary answer;
            answer["id"] = item["id"];
            answer["block_id"] = item["block_id"];
            answer["count"] = item["count"];
            answer["position"] = item["position"];
            return answer;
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
    DroppedItems* self = const_cast<DroppedItems*>(this);
    if (self->cells_.is_null()) {
        if (self->chunks_ == nullptr) {
            return false;
        }
        self->cells_ = self->chunks_->make_mob_body();
    }
    if (self->cells_.is_null()) {
        return false;
    }
    return self->cells_->is_liquid_at(static_cast<int32_t>(std::floor(at.x)),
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
