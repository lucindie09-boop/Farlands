// The item half of the Godot-facing physics API: the dropped items' own rigid
// bodies, against the world and each other. One call per substep, whatever the
// pile's size -- see engine/item_body_solver.hpp and engine/item_pair_solver.hpp
// for the maths and why it is not GDScript.
//
// The state is the caller's, passed as one dictionary of parallel packed arrays
// and written back into the same keys, so a substep costs no dictionary per body
// and no Variant per contact. The shapes of the bodies travel with it too (the
// same table every substep): a dropped block's boxes and points do not move, so
// they are not re-sent per body per substep.
//
// Kept out of chunk_manager_world_api.cpp (which is the world's own surface)
// and chunk_manager.cpp (the node's lifecycle), like the other split TUs.

#include "godot_bindings/chunk_manager.hpp"

#include "godot_bindings/convert.hpp"
#include "engine/item_body_solver.hpp"
#include "engine/item_pair_solver.hpp"
#include "engine/voxel_engine_controller.hpp"

#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/packed_vector4_array.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

using namespace godot;
using namespace VoxelEngine;

namespace {

// The shape table of one call: the caller's own flattened shapes, held here so
// the pointers the solver reads through stay valid for the length of the call.
struct ShapeTableArrays {
    PackedVector3Array box_offsets;
    PackedVector3Array box_halves;
    PackedVector3Array points;
    PackedInt32Array box_start;
    PackedInt32Array box_count;
    PackedInt32Array point_start;
    PackedInt32Array point_count;

    // Whether every row points inside its own flattened boxes and points. A
    // caller that gathered a half-updated table would otherwise be read past its
    // end; a pass that does not add up is skipped, and the bodies simply do not
    // collide that substep.
    bool fits() const {
        const int64_t shapes = box_count.size();
        if (point_count.size() != shapes || box_start.size() != shapes
            || point_start.size() != shapes) {
            return false;
        }
        for (int64_t s = 0; s < shapes; ++s) {
            const int64_t boxes_start = box_start[s];
            const int64_t boxes = box_count[s];
            if (boxes_start < 0 || boxes < 0 || boxes_start + boxes > box_offsets.size()
                || boxes_start + boxes > box_halves.size()) {
                return false;
            }
            const int64_t points_start = point_start[s];
            const int64_t shape_points = point_count[s];
            if (points_start < 0 || shape_points < 0
                || points_start + shape_points > points.size()) {
                return false;
            }
        }
        return true;
    }

    ItemShapeTable pointers() {
        // The solver reads farlands:: types and the dictionary carries
        // PackedVector3Array, so the table is materialised here -- once per call,
        // and the pointers below stay valid for the call's length.
        core_box_offsets.resize(static_cast<size_t>(box_offsets.size()));
        core_box_halves.resize(static_cast<size_t>(box_halves.size()));
        core_points.resize(static_cast<size_t>(points.size()));
        for (size_t i = 0; i < core_box_offsets.size(); ++i) {
            core_box_offsets[i] = convert::to_farlands(box_offsets[static_cast<int64_t>(i)]);
        }
        for (size_t i = 0; i < core_box_halves.size(); ++i) {
            core_box_halves[i] = convert::to_farlands(box_halves[static_cast<int64_t>(i)]);
        }
        for (size_t i = 0; i < core_points.size(); ++i) {
            core_points[i] = convert::to_farlands(points[static_cast<int64_t>(i)]);
        }
        ItemShapeTable table;
        table.box_offsets = core_box_offsets.data();
        table.box_halves = core_box_halves.data();
        table.box_start = box_start.ptr();
        table.box_count = box_count.ptr();
        table.points = core_points.data();
        table.point_start = point_start.ptr();
        table.point_count = point_count.ptr();
        table.shape_count = static_cast<int32_t>(box_count.size());
        return table;
    }

    std::vector<farlands::Vec3> core_box_offsets;
    std::vector<farlands::Vec3> core_box_halves;
    std::vector<farlands::Vec3> core_points;
};

ShapeTableArrays take_shapes(const Dictionary& state) {
    ShapeTableArrays shapes;
    shapes.box_offsets = state.get("box_offsets", PackedVector3Array());
    shapes.box_halves = state.get("box_halves", PackedVector3Array());
    shapes.points = state.get("points", PackedVector3Array());
    shapes.box_start = state.get("box_start", PackedInt32Array());
    shapes.box_count = state.get("box_count", PackedInt32Array());
    shapes.point_start = state.get("point_start", PackedInt32Array());
    shapes.point_count = state.get("point_count", PackedInt32Array());
    return shapes;
}

// The bodies of one call, in the same terms: the caller's parallel arrays, and
// the pointers the solver writes through. `world` is the world step's half --
// the rest timer and the grounded output -- which the pair solve does not need.
struct BodyArrays {
    PackedVector3Array positions;
    PackedVector4Array rotations;
    PackedVector3Array velocities;
    PackedVector3Array spins;
    PackedVector3Array inertia;
    PackedFloat32Array reach;
    PackedInt32Array shape_rows;
    PackedByteArray asleep;
    PackedFloat32Array rest;
    PackedByteArray touched;
    PackedByteArray woken;
    PackedByteArray grounded;
    int64_t count = 0;

    ItemBodies pointers(bool world) {
        touched.resize(count);
        woken.resize(count);
        gather();
        ItemBodies bodies;
        bodies.positions = core_positions.data();
        bodies.rotations = core_rotations.data();
        bodies.velocities = core_velocities.data();
        bodies.spins = core_spins.data();
        bodies.inertia = core_inertia.data();
        bodies.reach = reach.ptr();
        bodies.shapes = shape_rows.ptr();
        bodies.asleep = asleep.ptrw();
        bodies.touched = touched.ptrw();
        bodies.woken = woken.ptrw();
        bodies.count = static_cast<int32_t>(count);
        if (world) {
            bodies.rest = rest.ptrw();
            bodies.grounded = grounded.ptrw();
        }
        return bodies;
    }

    // The engine's packed arrays in, the core's arrays out, and the four the
    // solver WRITES converted back after it has run: the state is the core's for
    // the length of the solve, and the dictionary is only ever written once.
    void gather() {
        const size_t n = static_cast<size_t>(count);
        core_positions.resize(n);
        core_rotations.resize(n);
        core_velocities.resize(n);
        core_spins.resize(n);
        core_inertia.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const int64_t at = static_cast<int64_t>(i);
            core_positions[i] = convert::to_farlands(positions[at]);
            core_rotations[i] = convert::to_farlands(rotations[at]);
            core_velocities[i] = convert::to_farlands(velocities[at]);
            core_spins[i] = convert::to_farlands(spins[at]);
            core_inertia[i] = convert::to_farlands(inertia[at]);
        }
    }

    void scatter() {
        for (size_t i = 0; i < core_positions.size(); ++i) {
            const int64_t at = static_cast<int64_t>(i);
            positions.set(at, convert::to_godot(core_positions[i]));
            rotations.set(at, convert::to_godot(core_rotations[i]));
            velocities.set(at, convert::to_godot(core_velocities[i]));
            spins.set(at, convert::to_godot(core_spins[i]));
        }
    }

    std::vector<farlands::Vec3> core_positions;
    std::vector<farlands::Vec4> core_rotations;
    std::vector<farlands::Vec3> core_velocities;
    std::vector<farlands::Vec3> core_spins;
    std::vector<farlands::Vec3> core_inertia;
};

// Reads the body arrays. The count is what EVERY per-body array can answer for:
// a caller that gathered one array shorter than the others gets its shortest
// body set solved rather than a read past an end.
BodyArrays take_bodies(const Dictionary& state, bool world) {
    BodyArrays bodies;
    bodies.positions = state.get("positions", PackedVector3Array());
    bodies.rotations = state.get("rotations", PackedVector4Array());
    bodies.velocities = state.get("velocities", PackedVector3Array());
    bodies.spins = state.get("spins", PackedVector3Array());
    bodies.inertia = state.get("inertia", PackedVector3Array());
    bodies.reach = state.get("reach", PackedFloat32Array());
    bodies.shape_rows = state.get("shapes", PackedInt32Array());
    bodies.asleep = state.get("asleep", PackedByteArray());
    bodies.count = bodies.positions.size();
    bodies.count = std::min(bodies.count, bodies.rotations.size());
    bodies.count = std::min(bodies.count, bodies.velocities.size());
    bodies.count = std::min(bodies.count, bodies.spins.size());
    bodies.count = std::min(bodies.count, bodies.inertia.size());
    bodies.count = std::min(bodies.count, bodies.reach.size());
    bodies.count = std::min(bodies.count, bodies.shape_rows.size());
    bodies.count = std::min(bodies.count, bodies.asleep.size());
    if (world) {
        bodies.rest = state.get("rest", PackedFloat32Array());
        bodies.grounded.resize(bodies.count);
        bodies.count = std::min(bodies.count, bodies.rest.size());
    }
    return bodies;
}

void store_bodies(Dictionary& state, const BodyArrays& bodies, bool world) {
    state["positions"] = bodies.positions;
    state["rotations"] = bodies.rotations;
    state["velocities"] = bodies.velocities;
    state["spins"] = bodies.spins;
    state["asleep"] = bodies.asleep;
    if (world) {
        state["rest"] = bodies.rest;
        state["grounded"] = bodies.grounded;
    }
}

} // namespace

void ChunkManager::solve_item_pairs(Dictionary state, float delta) {
    // `state` is the caller's own dictionary (Godot dictionaries are shared, not
    // copied), so the solved arrays are handed back by writing the same keys.
    ShapeTableArrays shapes = take_shapes(state);
    if (!shapes.fits()) {
        return;
    }
    BodyArrays bodies = take_bodies(state, false);
    if (bodies.count < 2) {
        return;  // nothing to pair
    }
    if (item_pair_solver == nullptr) {
        item_pair_solver = std::make_unique<ItemPairSolver>();
    }
    const ItemShapeTable table = shapes.pointers();
    ItemBodies raw = bodies.pointers(false);
    item_pair_solver->solve(table, raw, delta);
    bodies.scatter();
    store_bodies(state, bodies, false);
    state["touched"] = bodies.touched;
    state["woken"] = bodies.woken;
}

void ChunkManager::solve_item_bodies(Dictionary state, float delta) {
    ShapeTableArrays shapes = take_shapes(state);
    if (!shapes.fits()) {
        return;
    }
    BodyArrays bodies = take_bodies(state, true);
    if (bodies.count < 1) {
        return;
    }
    if (item_body_solver == nullptr) {
        item_body_solver = std::make_unique<ItemBodySolver>(
            &controller->get_collision_resolver());
    }
    const ItemShapeTable table = shapes.pointers();
    ItemBodies raw = bodies.pointers(true);
    item_body_solver->step(table, raw, delta);
    bodies.scatter();
    store_bodies(state, bodies, true);
    state["touched"] = bodies.touched;
    state["woken"] = bodies.woken;
}
