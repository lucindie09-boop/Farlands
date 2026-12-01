#ifndef FARLANDS_NAV_BLOCK_CLASS_HPP
#define FARLANDS_NAV_BLOCK_CLASS_HPP

// -----------------------------------------------------------------------------
// Maps a block to the planner's cell classification.
//
// Deliberately does NOT consult BlockType::is_full_cube(): the built-in default
// block set registers every block — air included — as a full cube, because that
// flag is only recomputed from real shapes when data/block_definitions.json is
// loaded under the game runtime. Collision boxes and the Solid property are
// accurate in both paths, so the shape is taken from those — and a block that
// stops no body is air however it is drawn (see `stops_bodies()` below).
//
// This is the single place block -> nav cell conversion lives, so the in-game
// source and the standalone probe tools cannot drift apart. `classify_type` is
// the pure half of it, so a test can classify a block built from the data file
// without registering it in the engine's registry.
// -----------------------------------------------------------------------------

#include "core/block_types.hpp"
#include "pathfinding/nav_types.hpp"

#include <algorithm>
#include <cstdint>

namespace VoxelEngine {
namespace nav {

[[nodiscard]] inline Cell classify_type(const BlockType& block) {
    if (HasProperty(block.properties, BlockProperty::Liquid)) {
        // Water is a liquid a body can be in (it floats, and the walker swims), so a column of it
        // is somewhere a route may go. Lava and acid are the same navigation class and must never
        // be entered, and the fluid kind is the only thing that separates them -- so the flag is
        // set here, where that kind is still known.
        //
        // Generated ocean water is water too, and carries no fluid state on purpose (it is inert:
        // only poured water ticks and spreads), so its id is named as well. The mesh's own
        // `mesh_fluid::family_of` makes exactly that exception, and without it here the sea -- the
        // one liquid a body is most likely to meet -- read as lava: the collider walked a body
        // through it and the swimmer swam in it, while every ocean column was a wall to the
        // planner, so no goblin ever crossed a shore.
        const bool water = block.fluid_kind == FluidKind::Water ||
                           block.id == BlockIDs::SURFACE_WATER;
        return Cell{CellClass::Liquid, 0.0f, 0.0f, water};
    }

    // A block that stops no body is not in the way, whatever shape it draws.
    // The placed torch is the case: data/block_definitions.json gives it the
    // torch shape (a 2/16 post, which the raycast and the outline still need) and
    // deliberately leaves Solid off, so the collider walks a body through it.
    // Classifying by shape alone made that same cell a 0.625-high surface the
    // planner climbed at and a wall it walked around — "goblins treat torches as
    // impassable even though they have no collision". `stops_bodies()` is the one
    // predicate the collider, the sneak edge-guard and this conversion share.
    if (!block.stops_bodies()) {
        return Cell{CellClass::Air, 0.0f, 0.0f};
    }

    const auto& boxes = block.get_collision_boxes();
    if (boxes.empty()) {
        // Solid and no explicit boxes: the whole cell, which is also the answer
        // for the built-in default registry, where a full cube declares none.
        return Cell{CellClass::Solid, 0.0f, 1.0f};
    }

    // Partial shapes (slabs, stairs, snow layers, fences) report the union of
    // their collision boxes along y within the cell.
    float lo = 1.0f;
    float hi = 0.0f;
    for (const auto& box : boxes) {
        lo = std::min(lo, box.min[1]);
        hi = std::max(hi, box.max[1]);
    }
    return Cell{CellClass::Partial, lo, hi};
}

[[nodiscard]] inline Cell classify_block(BlockID id) {
    if (id == BlockIDs::AIR) return Cell{CellClass::Air, 0.0f, 0.0f};
    return classify_type(BlockRegistry::get_instance().get_block_fast(id));
}

} // namespace nav
} // namespace VoxelEngine

#endif // FARLANDS_NAV_BLOCK_CLASS_HPP
