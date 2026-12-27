#ifndef FARLANDS_BLOCK_TYPES_HPP
#define FARLANDS_BLOCK_TYPES_HPP
#include <cstdint>
#include <array>
#include <cassert>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/block_properties.hpp"
#include "core/block_shape_types.hpp"
#include "core/block_types_ids.hpp"

namespace VoxelEngine {

namespace schematic { class JsonValue; }
struct BlockModel;

// -----------------------------------------------------------------------------
// Block Type Definition
// -----------------------------------------------------------------------------
struct BlockType {
    BlockID id = 0;
    const char* name = nullptr;
    BlockProperty properties = BlockProperty::None;
    std::array<bool, 6> visible_faces{};   // +X, -X, +Y, -Y, +Z, -Z
    std::array<int, 6> texture_indices{};    // +X, -X, +Y, -Y, +Z, -Z (resolved layer index)
    uint8_t light_level = 0;
    uint8_t light_r = 0;
    uint8_t light_g = 0;
    uint8_t light_b = 0;
    LightEmissionPattern light_pattern = LightEmissionPattern::Diamond;

    // Light levels this block removes from light crossing it, on top of the
    // usual -1 per step every block's neighbour costs. Opaque blocks stop
    // light outright; transparent ones have an opacity — air 0, glass 0,
    // water/acid 3 (the classic behaviour: a pool darkens fast with depth,
    // a torch is dimmer a couple of cells into water than in air), lava 15
    // (light enters the surface cell and no further). Parsed from
    // block_definitions.json "light_opacity"; the default-registry helpers
    // set it per substance. Consumed by the sky-light column scans and both
    // block-light BFS paths, which is every place light meets a block.
    uint8_t light_opacity = 0;

    // Mesh behaviour: blocks visually lower than full height (water, mud, etc.)
    float top_face_offset = 0.0f;
    // If false, side faces are rendered even against same-type neighbours.
    bool cull_against_same = true;
    // Vanilla slipperiness (0.6 = stone, 0.6 = dirt, 0.98 = ice, 0.98 = packed_ice, etc.)
    float slipperiness = 0.6f;

    // Break time while holding LMB, in seconds (0.5 = dirt, 1.5 = stone).
    // -1.0 = unbreakable (bedrock, water) — never cracks or breaks.
    float hardness = 1.0f;

    // Half-hearts this block deals to a body whose box touches it, per contact
    // tick (block_definitions.json "contact_damage"; 0 = harmless). Cactus is
    // the block that declares it. Read by CollisionResolver::contact_damage_for_aabb;
    // the receiving model decides the cadence (the hurt window paces it).
    int contact_damage = 0;

    // Tool class this block is mined fastest with ("pickaxe", "axe", "shovel",
    // ...). Empty = no preference, bare-hand speed. Parsed from
    // block_definitions.json.
    std::string preferred_tool;
    // Minimum tool tier needed to actually receive the preferred-tool speed
    // bonus (0 = any tier). A matching-class tool below this tier mines at
    // bare-hand speed instead.
    int32_t min_tier = 0;

    // Block a HAMMER leaves behind instead of this one (block_definitions.json
    // "crush_result"; 0 = AIR = not crushable). This one field is the hammer's
    // whole contract: a block that names a crush_result is mined faster by a
    // hammer (see mining.hpp) and drops that block in its place, so cobblestone
    // becomes gravel and gravel becomes sand.
    BlockID crush_result = 0;

    // Block this one yields when broken, whatever the tool (block_definitions.json
    // "drops"; 0 = AIR = drop this block itself). Deliberately separate from
    // crush_result: `drops` is what ANY break yields (stone -> cobblestone),
    // while crush_result is what only a hammer makes of it. Like crush_result
    // it is resolved from its NAME after every block is registered, because the
    // target is normally declared later in the file than the block naming it.
    BlockID drops = 0;

    // Texture filename per face (populated by load_from_json, used by TextureArrayGenerator).
    // Placed last so existing aggregate initializers are unaffected.
    std::array<std::string, 6> texture_names{};

    // Emissive texture filename per face (empty = no emissive contribution).
    std::array<std::string, 6> emissive_texture_names{};
    std::array<int, 6> emissive_texture_indices{};  // resolved by TextureArrayGenerator

    // Collision / selection shape: one or more AABBs in block-local [0,1] space.
    // Empty vector = full cube (default). Used by collision, raycast, outline, and mesh builder.
    std::vector<BlockAABB> selection_boxes{};

    // Optional override for collision only. When non-empty, collision queries use this
    // instead of selection_boxes. Raycast, mesh, and outline still use selection_boxes.
    std::vector<BlockAABB> collision_boxes{};

    // Shape parts, when the shape is neighbour-dependent (a fence's arms). Empty
    // for every shape that is pure geometry: a consumer that finds this empty
    // uses selection_boxes/collision_boxes directly and never calls the resolver.
    // With parts, the two lists above hold the canonical flattening, so a
    // consumer with no world to look at still draws the right model.
    std::vector<ShapePart> parts{};

    // Drawn as two crossed planes instead of its boxes (a plant): the planes' height
    // in cell units, 0 for every ordinary block. Set from the shape's
    // "cross_height", so a block only names `"shape": "cross"`. The boxes stay the
    // raycast/outline/collision target; the mesher is the one place that swaps the
    // model.
    float cross_height = 0.0f;

    [[nodiscard]] bool is_cross() const noexcept { return cross_height > 0.0f; }

    // A baked model (data/block_models.json, "model" in block_definitions.json):
    // textured boxes and free quads for geometry the shape vocabulary cannot
    // spell. When set, the mesher draws THIS instead of the shape's boxes; the
    // selection/collision boxes still come from the shape path, so raycast,
    // outline and collision are unchanged. Null for every ordinary block.
    const BlockModel* model = nullptr;

    // The block a right-click on this one swaps it for (block_definitions.json
    // "toggle_block"; 0 = none). The campfire's on/off pair is the first user:
    // the aimed cell's id is replaced by this one, which is also what makes the
    // lit state reachable without a second item.
    BlockID toggle_with = 0;

    // The rule this block is recognised BY, for a neighbour asking "are you the
    // same kind of thing I am?": two fence woods connect, a fence and a pane do
    // not. A shape that mixes rules reports the first rule-bearing part (the
    // loader warns: a connector answers exactly one question).
    ShapeRule connector = ShapeRule::None;

    // For a stair: which cell face its step (the half that is twice as tall as a
    // slab) sits against, as a ShapeFace value; kNoStairFace for everything else.
    // A neighbouring stair's corner rule asks this, which is why it is data on the
    // block rather than a lookup into the stair family table: the rule then needs
    // only the neighbour's BlockType. Set at load from the shape name (`stair/n` →
    // -Z), the same string the stair family table is built from; the built-in
    // default registry never sets it, and it has no real stair shapes to corner
    // with anyway.
    uint8_t stair_step_face = kNoStairFace;

    // ...and whether that step hangs from the top of the cell instead of standing
    // on the floor. The rules are identical either way — a turn is a turn — but the
    // two families are MIRRORED, so they never turn with each other: a stair that
    // climbs meets a stair that hangs along a side with a step-shaped gap between
    // them rather than an inside corner. The guard is therefore part of every
    // stair rule's question, and it lives here, next to the step face, because a
    // neighbour's rule can only read the block it is looking at.
    bool stair_hanging = false;

    // Cached flag: true when selection_boxes is a single full cube [0,0,0,1,1,1].
    // Checked on hot paths (greedy meshing, collision, AO) for zero-overhead fast path.
    bool full_cube_ = true;

    // Fluid state (block_definitions.json "fluid": {"kind": "water", "depth":
    // 0, "falling": false}). `fluid_kind == FluidKind::None` for anything that
    // is not a fluid. depth 0 means full strength (a source, or a falling
    // cell); 1..7 is runoff that many steps from a source.
    FluidKind fluid_kind = FluidKind::None;
    uint8_t fluid_depth = 0;
    bool fluid_falling = false;

    // True when this block is a fluid at all.
    [[nodiscard]] bool is_fluid_state() const noexcept { return fluid_kind != FluidKind::None; }

    // True when fluid cannot occupy this cell or pass through it. Air, liquids
    // and anything without collision let fluid through; a solid fills at least
    // part of the cell, so fluid goes around it and sits on top rather than
    // inside. This is the single answer the flow rules ask about a cell
    // (FluidWorld::blocked), so the flow rules and the collider cannot disagree
    // about what is in the way.
    //
    // Deliberately NOT `is_full_cube()` on its own, and deliberately not a plain
    // "is it air" test either: in the built-in default registry (what the tests
    // and headless tools run on) `full_cube_` is TRUE for air, because it is only
    // recomputed from real shapes once block_definitions.json loads. Classifying
    // on that flag alone makes air solid, so nothing ever flows — the same trap
    // pathfinding/block_class.hpp exists to avoid. `Solid` is the property that
    // actually separates air and fluids from everything else.
    [[nodiscard]] bool blocks_fluid() const noexcept {
        // A liquid the simulation owns lets flow through and into it (its own
        // cells are read with FluidWorld::fluid_at instead) ...
        if (is_fluid_state()) return false;
        // ...but a liquid it does not own is a mass it may not displace. That is
        // generated ocean water: not a fluid state (see block_types.cpp), "liquid"
        // in every other sense, and a wall here. Without this a poured bucket at
        // the waterline would write runoff over ocean cells, which would then find
        // no supply of their own and delete themselves — holes in the sea.
        if (is_liquid()) return true;
        if (!HasProperty(properties, BlockProperty::Solid)) return false;
        if (full_cube_) return true;
        return !get_collision_boxes().empty();
    }

    // Cached flag: true when the block can participate in greedy meshing.
    // True for full cubes or bottom-anchored full-XZ columns whose height is
    // 1 - top_face_offset (water, mud, wet_sand). Slabs, walls, poles, and
    // multi-box stairs are excluded — they emit via per-AABB geometry.
    //
    // This describes the SHAPE, not who draws it: liquids are always drawn by the
    // fluid surface pass (mesh_fluid.hpp), whatever this says, because their
    // surface has four independent corner heights and a merged run has one. See
    // MeshBuilder::is_fluid_drawn, which is the exclusion every generic emitter
    // makes.
    bool greedy_mergeable = true;

    [[nodiscard]] bool is_full_cube() const noexcept { return full_cube_; }

    // Returns collision_boxes if set, otherwise falls back to selection_boxes.
    [[nodiscard]] const std::vector<BlockAABB>& get_collision_boxes() const noexcept {
        return collision_boxes.empty() ? selection_boxes : collision_boxes;
    }

    // A liquid cell, whatever shape it is drawn with.
    [[nodiscard]] bool is_liquid() const noexcept {
        return HasProperty(properties, BlockProperty::Liquid);
    }

    // True when this cell has to be drawn by the liquid surface pass
    // (mesh_builder_fluid.cpp) rather than the generic emitters: a declared
    // fluid state, or generated ocean water, which is kept out of the fluid
    // state table on purpose but is liquid to look at. The same rule as
    // mesh_fluid::family_of returning anything but None — a unit test asserts
    // the two agree for every registered block, so this cannot drift. Used to
    // count a chunk's liquid cells exactly (ChunkData::liquid_count), which is
    // what the renderer's "this chunk has liquid, so it must have liquid
    // geometry on the GPU" invariant is checked against.
    //
    // Defined after BlockIDs below, because generated ocean water is named by id.
    [[nodiscard]] bool draws_fluid_surface() const noexcept;

    // True when a body is STOPPED by this block. A liquid's shape is a surface,
    // not a wall: water is drawn 14/16 tall so the surface has a height, but a
    // body swims through it, so collision must not treat that shape as solid.
    //
    // A block that is not Solid stops nothing either, whatever shape it draws.
    // The placed torch is the case: data/block_definitions.json leaves Solid off
    // it on purpose, so its shape is decoration -- the player walks through it,
    // and a dropped item passes through it the same way. Treating every cell that
    // is not air as a wall is what had a torch hold a dropped block off at the
    // cell boundary.
    //
    // This is the single place that answer lives, because three callers have to
    // agree: the collision resolver, the pathfinder's cell classification and
    // the sneak edge-guard. Before it existed the collider called a liquid box
    // solid while the pathfinder called the same cell passable, and the visible
    // symptom is a poured bucket becoming a walkable step (see AGENTS.md).
    [[nodiscard]] bool stops_bodies() const noexcept {
        if (is_liquid()) return false;
        return HasProperty(properties, BlockProperty::Solid);
    }
};

// BlockType::draws_fluid_surface, out of line because the cell it names —
// generated ocean water — is identified by id.
inline bool BlockType::draws_fluid_surface() const noexcept {
    return is_fluid_state() || id == BlockIDs::SURFACE_WATER ||
           id == BlockIDs::SURFACE_LAVA || id == BlockIDs::SURFACE_ACID;
}

} // namespace VoxelEngine

// The registry singleton, in its own header: block_types.hpp is the entry point
// every includer already has, so BlockRegistry stays reachable from here.
#include "core/block_types_registry.hpp"

#endif // FARLANDS_BLOCK_TYPES_HPP
