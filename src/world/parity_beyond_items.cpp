// The item drops, from world/parity_beyond.hpp.
//
// What runs here is the game's own: `engine/item_body_solver.hpp` moves the bodies,
// `core/item_body_shape.*` is the body each one is, `core/item_drop_life.*` is the merge,
// the collect flight and the fade, and `core/inventory.hpp` answers the pickup. Nothing is
// a model of a rule; the phase only decides where the two piles start and when each rule is
// asked.
//
// The shape rows are built from the registry's own boxes for "stone" by NAME, not by id:
// the extension's controller numbers its blocks from data/block_definitions.json and the
// binary's from the built-in table, so an id would name two different blocks in the two
// legs.

#include "world/parity_beyond_internal.hpp"

#include "core/inventory.hpp"
#include "core/item_body_shape.hpp"
#include "core/item_drop_life.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/item_body_solver.hpp"

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace VoxelEngine {
namespace parity_detail {
namespace {

// One body of the drop solver, plus the life the drop-life rule needs.
struct Pile {
    farlands::Vec3 position;
    farlands::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
    farlands::Vec3 velocity;
    farlands::Vec3 spin;
    farlands::Vec3 inertia;
    farlands::Vec3 half;
    float reach = 0.0f;
    float rest = 0.0f;
    uint8_t asleep = 0;
    int32_t count = 1;
    int32_t shape = 0;
    double age = 0.0;
};

// The shape rows, flattened the way `ItemShapeTable` reads them: one contiguous run of
// boxes and points per count, built by the core's own shape rule.
struct ShapeRows {
    std::vector<item_body::Box> cell_boxes;
    std::vector<item_body::Shape> shapes;
    std::vector<int32_t> counts;
    std::vector<farlands::Vec3> box_offsets;
    std::vector<farlands::Vec3> box_halves;
    std::vector<int32_t> box_start;
    std::vector<int32_t> box_count;
    std::vector<farlands::Vec3> points;
    std::vector<int32_t> point_start;
    std::vector<int32_t> point_count;

    int32_t row_for(int32_t count) {
        for (size_t row = 0; row < counts.size(); ++row) {
            if (counts[row] == count) return static_cast<int32_t>(row);
        }
        shapes.push_back(item_body::build(cell_boxes, item_body::body_scale(count)));
        counts.push_back(count);
        return static_cast<int32_t>(shapes.size()) - 1;
    }

    // Called once the rows are final: the table hands out pointers into these runs, so
    // they must not grow again while a step is running.
    void flatten() {
        box_offsets.clear();
        box_halves.clear();
        box_start.clear();
        box_count.clear();
        points.clear();
        point_start.clear();
        point_count.clear();
        for (const item_body::Shape& shape : shapes) {
            box_start.push_back(static_cast<int32_t>(box_offsets.size()));
            box_count.push_back(static_cast<int32_t>(shape.offsets.size()));
            box_offsets.insert(box_offsets.end(), shape.offsets.begin(), shape.offsets.end());
            box_halves.insert(box_halves.end(), shape.halves.begin(), shape.halves.end());
            point_start.push_back(static_cast<int32_t>(points.size()));
            point_count.push_back(static_cast<int32_t>(shape.points.size()));
            points.insert(points.end(), shape.points.begin(), shape.points.end());
        }
    }

    [[nodiscard]] ItemShapeTable table() const {
        ItemShapeTable out;
        out.box_offsets = box_offsets.data();
        out.box_halves = box_halves.data();
        out.box_start = box_start.data();
        out.box_count = box_count.data();
        out.points = points.data();
        out.point_start = point_start.data();
        out.point_count = point_count.data();
        out.shape_count = static_cast<int32_t>(shapes.size());
        return out;
    }
};

// The pile a drop-life rule reads, from the body the solver moves. The block id is left at
// zero: both piles are one kind, and a rule that compares kinds is never asked here.
item_body::Pile life_of(const Pile& pile) {
    item_body::Pile out;
    out.block_id = 0;
    out.count = pile.count;
    out.position = pile.position;
    out.half = pile.half;
    out.age = pile.age;
    out.velocity = pile.velocity;
    out.spin = pile.spin;
    return out;
}

// The bodies' numbers, from the shape row a count belongs to: a merge rebuilds them the
// same way a pile dropped at that count would have them.
void apply_shape(Pile& pile, ShapeRows& rows) {
    pile.shape = rows.row_for(pile.count);
    const item_body::Shape& shape = rows.shapes[static_cast<size_t>(pile.shape)];
    pile.inertia = shape.inertia;
    pile.reach = shape.reach;
    pile.half = shape.half;
    pile.asleep = 0;
}

// `seconds` of the game's own substep, on the game's own solver.
void step_piles(ItemBodySolver& solver, const ShapeRows& rows, std::vector<Pile>& piles,
                float seconds) {
    const float slice = item_body::kMaxSubstep;
    const int32_t slices = static_cast<int32_t>(std::lroundf(seconds / slice));
    std::vector<farlands::Vec3> positions(piles.size());
    std::vector<farlands::Vec4> rotations(piles.size());
    std::vector<farlands::Vec3> velocities(piles.size());
    std::vector<farlands::Vec3> spins(piles.size());
    std::vector<farlands::Vec3> inertias(piles.size());
    std::vector<float> reaches(piles.size());
    std::vector<int32_t> shapes(piles.size());
    std::vector<uint8_t> asleep(piles.size());
    std::vector<float> rests(piles.size());
    std::vector<uint8_t> touched(piles.size());
    std::vector<uint8_t> woken(piles.size());
    std::vector<uint8_t> grounded(piles.size());
    for (int32_t slice_index = 0; slice_index < slices; ++slice_index) {
        for (size_t i = 0; i < piles.size(); ++i) {
            positions[i] = piles[i].position;
            rotations[i] = piles[i].rotation;
            velocities[i] = piles[i].velocity;
            spins[i] = piles[i].spin;
            inertias[i] = piles[i].inertia;
            reaches[i] = piles[i].reach;
            shapes[i] = piles[i].shape;
            asleep[i] = piles[i].asleep;
            rests[i] = piles[i].rest;
        }
        ItemBodies bodies;
        bodies.positions = positions.data();
        bodies.rotations = rotations.data();
        bodies.velocities = velocities.data();
        bodies.spins = spins.data();
        bodies.inertia = inertias.data();
        bodies.reach = reaches.data();
        bodies.shapes = shapes.data();
        bodies.asleep = asleep.data();
        bodies.rest = rests.data();
        bodies.touched = touched.data();
        bodies.woken = woken.data();
        bodies.grounded = grounded.data();
        bodies.count = static_cast<int32_t>(piles.size());
        solver.step(rows.table(), bodies, slice);
        for (size_t i = 0; i < piles.size(); ++i) {
            piles[i].position = positions[i];
            piles[i].rotation = rotations[i];
            piles[i].velocity = velocities[i];
            piles[i].spin = spins[i];
            piles[i].asleep = asleep[i];
            piles[i].rest = rests[i];
            piles[i].age += static_cast<double>(slice);
        }
    }
}

} // namespace

int32_t item_phase(std::string& out, Region& region, BeyondParityReport& report) {
    const BlockRegistry& registry = BlockRegistry::get_instance();
    const BlockID stone = registry.get_block_id_by_name("stone");
    ShapeRows rows;
    for (const BlockAABB& box : registry.get_block(stone).get_collision_boxes()) {
        rows.cell_boxes.push_back(item_body::Box{farlands::Vec3{box.min[0], box.min[1], box.min[2]},
                                                 farlands::Vec3{box.max[0], box.max[1], box.max[2]}});
    }
    if (rows.cell_boxes.empty()) {
        rows.cell_boxes.push_back(item_body::Box{farlands::Vec3{0.0f, 0.0f, 0.0f},
                                                 farlands::Vec3{1.0f, 1.0f, 1.0f}});
    }

    CollisionResolver resolver(&region.map);
    ItemBodySolver solver(&resolver);
    // Two blocks over the pad's floor, which is where a hand would let a pile go.
    const float drop_y = static_cast<float>(region.pad_y) + 2.0f;
    const float base_x = static_cast<float>(kCentreX) + 0.5f;
    const float base_z = static_cast<float>(kCentreZ) + 0.5f;
    std::vector<Pile> piles(2);
    // Two spills of one kind, a hand's width apart, so they land touching and the merge
    // rule is asked a real pair rather than two piles placed on top of each other.
    for (size_t i = 0; i < piles.size(); ++i) {
        Pile& pile = piles[i];
        pile.count = 4;
        // One block apart: the boxes are clear of each other at that distance (their halves
        // add to 0.75) and the gap between them is inside the merge rule's half block, so
        // the pair is exactly the case the rule exists for rather than one pushed together
        // by the pair solve.
        pile.position = farlands::Vec3{base_x + static_cast<float>(i) * 1.00f, drop_y, base_z};
        pile.velocity = farlands::Vec3{0.0f, 0.0f, 0.0f};
        pile.spin = farlands::Vec3{0.0f, 1.6f, 0.7f};
        pile.age = 0.0;
        apply_shape(pile, rows);
    }
    rows.flatten();

    uint64_t hash = block_hash_detail::kOffsetBasis;
    const auto sample = [&](const char* label) {
        uint64_t sample_hash = hash;
        for (const Pile& pile : piles) {
            sample_hash = hash_vec(sample_hash, pile.position);
            sample_hash = block_hash_detail::mix(sample_hash, static_cast<uint64_t>(pile.count));
            sample_hash = block_hash_detail::mix(sample_hash, pile.asleep);
        }
        add(out, "[parity] items %s piles=%d count=%d at=%.3f,%.3f,%.3f hash=%016llx", label,
            static_cast<int>(piles.size()), piles.empty() ? 0 : piles[0].count,
            piles.empty() ? 0.0f : piles[0].position.x,
            piles.empty() ? 0.0f : piles[0].position.y,
            piles.empty() ? 0.0f : piles[0].position.z,
            static_cast<unsigned long long>(sample_hash));
        hash = sample_hash;
    };

    sample("t=0.00");
    step_piles(solver, rows, piles, 0.50f);
    sample("t=0.50");
    step_piles(solver, rows, piles, 0.50f);
    sample("t=1.00");
    step_piles(solver, rows, piles, 0.50f);

    // The merge, through the rule the game's drop node and the client both ask. Both
    // positions are printed whether or not the rule says yes: a pair that did not merge has
    // to be explainable from the text, not only visible as a count that stayed at two.
    int32_t merges = 0;
    bool mergeable = false;
    if (piles.size() == 2) {
        const item_body::Pile a = life_of(piles[0]);
        const item_body::Pile b = life_of(piles[1]);
        mergeable = item_body::can_merge(a, b);
        add(out, "[parity] items merge can=%d at=%.3f,%.3f,%.3f and=%.3f,%.3f,%.3f gap=%.3f",
            mergeable ? 1 : 0, a.position.x, a.position.y, a.position.z, b.position.x,
            b.position.y, b.position.z,
            std::sqrt((a.position.x - b.position.x) * (a.position.x - b.position.x) +
                      (a.position.z - b.position.z) * (a.position.z - b.position.z)));
    }
    if (mergeable) {
        const item_body::Pile a = life_of(piles[0]);
        const item_body::Pile b = life_of(piles[1]);
        const bool second_wins = item_body::is_more(b, a);
        const size_t keeper = second_wins ? 1 : 0;
        const size_t joiner = second_wins ? 0 : 1;
        const item_body::Motion motion =
            item_body::merge_motion(second_wins ? b : a, second_wins ? a : b);
        piles[keeper].velocity = motion.velocity;
        piles[keeper].spin = motion.spin;
        piles[keeper].age = item_body::merged_age(a, b);
        piles[keeper].count = a.count + b.count;
        apply_shape(piles[keeper], rows);
        rows.flatten();
        // Two piles, one survivor: copy the keeper over the joiner and drop the
        // tail. Written without erase() because GCC 15's -Warray-bounds misreads
        // the inlined memmove inside vector::erase for a two-element vector.
        piles[static_cast<size_t>(joiner)] = piles[static_cast<size_t>(keeper)];
        piles.pop_back();
        ++merges;
    }
    sample("merged");

    // The pickup, through the reach rule and the inventory's own answer. The body is taken
    // standing an arm's length from the pile, which is what the reach is measured against.
    int32_t taken = 0;
    farlands::Vec3 flight_at{0.0f, 0.0f, 0.0f};
    float flight_scale = 1.0f;
    if (!piles.empty()) {
        const Pile& pile = piles[0];
        const farlands::Vec3 feet{pile.position.x + 0.8f, pile.position.y, pile.position.z};
        Inventory inventory;
        if (item_body::within_pickup(pile.position, pile.age, feet) &&
            inventory.can_add_block(stone, pile.count)) {
            inventory.add_block(stone, pile.count);
            item_body::Flight flight;
            flight.from = pile.position;
            flight.to = item_body::collect_target(feet);
            flight.t = item_body::flight_progress(flight, 0.08f);
            flight_at = item_body::flight_position(flight, 0.5f);
            flight_scale = item_body::flight_scale(flight, 0.5f);
            taken = inventory.get_total_count(stone);
            piles.clear();
        }
    }
    sample("taken");

    report.item_piles = static_cast<int32_t>(piles.size());
    report.item_count = piles.empty() ? 0 : piles[0].count;
    report.item_merged = merges;
    report.item_taken = taken;
    add(out,
        "[parity] items final piles=%d count=%d merged=%d taken=%d flight=%.3f,%.3f,%.3f "
        "scale=%.3f fade=%.3f hash=%016llx",
        report.item_piles, report.item_count, merges, taken, flight_at.x, flight_at.y,
        flight_at.z, flight_scale, item_body::fade_of(296.0),
        static_cast<unsigned long long>(hash));
    return merges;
}

} // namespace parity_detail
} // namespace VoxelEngine
