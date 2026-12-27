// The solver slice of `item_drops.cpp`: one fixed step of every pile through
// `ItemBodySolver`, which is where the file's physics lives.

#include "engine/item_drops.hpp"

#include "engine/item_body_solver.hpp"

namespace VoxelEngine {

void ItemDrops::substep(float delta) {
    const size_t count = drops_.size();
    positions_.resize(count);
    rotations_.resize(count);
    velocities_.resize(count);
    spins_.resize(count);
    inertias_.resize(count);
    reaches_.resize(count);
    shapes_.resize(count);
    asleep_.resize(count);
    rests_.resize(count);
    touched_.resize(count);
    woken_.resize(count);
    grounded_.resize(count);
    for (size_t i = 0; i < count; ++i) {
        const ItemDrop& drop = drops_[i];
        positions_[i] = drop.position;
        rotations_[i] = drop.rotation;
        velocities_[i] = drop.velocity;
        spins_[i] = drop.spin;
        inertias_[i] = drop.inertia;
        reaches_[i] = drop.reach;
        shapes_[i] = drop.shape;
        asleep_[i] = drop.asleep;
        rests_[i] = drop.rest;
        touched_[i] = 0;
        woken_[i] = 0;
        grounded_[i] = 0;
    }

    VoxelEngine::ItemShapeTable table;
    table.box_offsets = box_offsets_.data();
    table.box_halves = box_halves_.data();
    table.box_start = box_start_.data();
    table.box_count = box_count_.data();
    table.points = points_.data();
    table.point_start = point_start_.data();
    table.point_count = point_count_.data();
    table.shape_count = static_cast<int32_t>(box_start_.size());

    VoxelEngine::ItemBodies bodies;
    bodies.positions = positions_.data();
    bodies.rotations = rotations_.data();
    bodies.velocities = velocities_.data();
    bodies.spins = spins_.data();
    bodies.inertia = inertias_.data();
    bodies.reach = reaches_.data();
    bodies.shapes = shapes_.data();
    bodies.asleep = asleep_.data();
    bodies.rest = rests_.data();
    bodies.touched = touched_.data();
    bodies.woken = woken_.data();
    bodies.grounded = grounded_.data();
    bodies.count = static_cast<int32_t>(count);

    solver_->step(table, bodies, delta);

    for (size_t i = 0; i < count; ++i) {
        ItemDrop& drop = drops_[i];
        // The pair the draw blends between: this substep's start is the last one's end.
        drop.prev_position = drop.position;
        drop.position = positions_[i];
        drop.rotation = rotations_[i];
        drop.velocity = velocities_[i];
        drop.spin = spins_[i];
        drop.asleep = asleep_[i];
        drop.rest = rests_[i];
    }
}


} // namespace VoxelEngine
