// Putting things into the world: the single-cell place path (its aim test, the
// merge rules and the mud variant) and the bucket's pour/fill at the aim point.
// Kept apart from godot_bindings/player_controller_interact.cpp, which takes things
// out again.

#include "godot_bindings/player_controller.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "core/item_registry.hpp"
#include "engine/voxel_engine_controller.hpp"
#include "world/block_placement.hpp"
#include "world/chunk_world.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cmath>
#include <string>

using namespace godot;
using namespace VoxelEngine;

namespace {

// Whether a cell is inside the player's body, which is the one write a placement
// and a pour both refuse — otherwise aiming at your own feet walls you in.
bool cell_hits_player_body(const Vector3& player_pos, int bx, int by, int bz) {
    const int px = static_cast<int>(std::floor(player_pos.x));
    const int py = static_cast<int>(std::floor(player_pos.y));
    const int pz = static_cast<int>(std::floor(player_pos.z));
    return bx == px && bz == pz && (by == py || by == py + 1);
}

// The placement rules themselves -- the held offer, the slab merge, the stair's rotation from
// the face and the player's position, and the wall's thickening -- are
// `world/block_placement.cpp`, so V1 places the block this adapter would. What stays here is
// only the engine's part: turning the raycast Dictionary into plain values and writing through
// `ChunkManager`.
[[nodiscard]] farlands::Vec3 to_farlands(const Vector3& v) {
    return farlands::Vec3{v.x, v.y, v.z};
}

} // namespace

void PlayerController::place_block() {
    Node* cm_node = get_node_or_null(NodePath("/root/Main/ChunkManager"));
    if (!cm_node) return;
    ChunkManager* cm = Object::cast_to<ChunkManager>(cm_node);
    if (!cm) return;

    // Vanilla container behavior: right-clicking a crafting table uses it
    // (opens its 3x3 menu via the crafting_table_used signal) instead of
    // placing a block against it.
    Dictionary hit = cm->raycast_from_camera(10.0);
    if (hit.get("success", false)) {
        Vector3 hit_pos = hit["position"];
        const int target = cm->get_block(static_cast<int>(std::floor(hit_pos.x)),
                                         static_cast<int>(std::floor(hit_pos.y)),
                                         static_cast<int>(std::floor(hit_pos.z)));
        if (target == static_cast<int>(VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name("crafting_table"))) {
            emit_signal("crafting_table_used");
            return;
        }
    }

    const BlockID held = inventory_.get_selected_block();

    // Check if we have enough
    if (inventory_.get_selected_count() <= 0) return;

    Dictionary result = cm->raycast_from_camera(10.0);
    if (!result.get("success", false)) return;

    // The raycast's Dictionary becomes plain values once, and every decision after this point
    // is the engine-free rule V1 also runs.
    placement::Aim aim;
    const Vector3 place_pos = result["place_position"];
    aim.cell[0] = static_cast<int32_t>(std::floor(place_pos.x));
    aim.cell[1] = static_cast<int32_t>(std::floor(place_pos.y));
    aim.cell[2] = static_cast<int32_t>(std::floor(place_pos.z));
    const Vector3 hit_pos = result["position"];
    aim.hit_cell[0] = static_cast<int32_t>(std::floor(hit_pos.x));
    aim.hit_cell[1] = static_cast<int32_t>(std::floor(hit_pos.y));
    aim.hit_cell[2] = static_cast<int32_t>(std::floor(hit_pos.z));
    aim.hit_normal = to_farlands(Vector3(result["hit_normal"]));
    aim.hit_point = to_farlands(Vector3(result["hit_point"]));
    aim.target_block = cm->get_block(aim.cell[0], aim.cell[1], aim.cell[2]);
    aim.hit_block = cm->get_block(aim.hit_cell[0], aim.hit_cell[1], aim.hit_cell[2]);

    const placement::Offer offer =
        placement::offer_from_held(held, ItemRegistry::get_instance(), aim.hit_normal);
    if (offer.block == 0) return; // nothing selected, or nothing placeable in hand

    const placement::Result decision = placement::resolve(
        BlockRegistry::get_instance(), offer.block, aim, to_farlands(get_global_position()));
    if (decision.block == 0) return; // an occupied cell with no merge to make

    Vector3 ppos = get_global_position();
    if (cell_hits_player_body(ppos, decision.cell[0], decision.cell[1], decision.cell[2])) return;

    // Place the block, then verify it actually landed before consuming
    cm->set_block(decision.cell[0], decision.cell[1], decision.cell[2],
                  static_cast<BlockID>(decision.block));
    BlockID placed = static_cast<BlockID>(
        cm->get_block(decision.cell[0], decision.cell[1], decision.cell[2]));
    if (placed != static_cast<BlockID>(decision.block)) return;

    // Consume what was actually held: a placed item consumes the ITEM, not the
    // block it put in the world.
    inventory_.consume_block(offer.from_item ? held : static_cast<BlockID>(offer.block), 1);

    // Notify that a block actually landed (drives the place swing animation).
    emit_signal("block_placed");

    // Increment edit counter to invalidate block outline
    block_edit_counter_++;
}


bool PlayerController::pour_fluid_at_aim(VoxelEngine::BlockID fluid_block) {
    // A pour target of AIR means items.json named a block that does not exist;
    // that already printed a warning at load, so this is just the guard.
    if (fluid_block == VoxelEngine::BlockIDs::AIR) return false;

    Node* cm_node = get_node_or_null(NodePath("/root/Main/ChunkManager"));
    if (!cm_node) return false;
    ChunkManager* cm = Object::cast_to<ChunkManager>(cm_node);
    if (!cm) return false;

    // Aim at the cell a block would be placed in, so a pour and a placement
    // always agree on where the crosshair is pointing.
    Dictionary result = cm->raycast_from_camera(10.0);
    if (!result.get("success", false)) return false;
    Vector3 place_pos = result["place_position"];
    int bx = static_cast<int>(std::floor(place_pos.x));
    int by = static_cast<int>(std::floor(place_pos.y));
    int bz = static_cast<int>(std::floor(place_pos.z));

    // Same two guards the block path uses: never write into the body, and only
    // into a free cell (a pour has no shape-merging cases, so an occupied cell is
    // simply refused).
    if (cell_hits_player_body(get_global_position(), bx, by, bz)) return false;
    if (cm->get_block(bx, by, bz) != 0) return false;

    cm->set_block(bx, by, bz, fluid_block);
    if (static_cast<VoxelEngine::BlockID>(cm->get_block(bx, by, bz)) != fluid_block) return false;

    // Same feedback as a placement (drives the place swing), and the outline's
    // edit counter so the crosshair target refreshes.
    emit_signal("block_placed");
    block_edit_counter_++;
    return true;
}

bool PlayerController::fill_bucket_at_aim() {
    Node* cm_node = get_node_or_null(NodePath("/root/Main/ChunkManager"));
    if (!cm_node) return false;
    ChunkManager* cm = Object::cast_to<ChunkManager>(cm_node);
    if (!cm) return false;

    Dictionary result = cm->raycast_from_camera(10.0);
    if (!result.get("success", false)) return false;

    const Vector3 hit_pos = result["position"];
    const Vector3 front_pos = result["place_position"];
    const int32_t hit_x = static_cast<int32_t>(std::floor(hit_pos.x));
    const int32_t hit_y = static_cast<int32_t>(std::floor(hit_pos.y));
    const int32_t hit_z = static_cast<int32_t>(std::floor(hit_pos.z));
    const int32_t front_x = static_cast<int32_t>(std::floor(front_pos.x));
    const int32_t front_y = static_cast<int32_t>(std::floor(front_pos.y));
    const int32_t front_z = static_cast<int32_t>(std::floor(front_pos.z));

    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    // A source a bucket can take: a declared fluid state at depth 0 that is not
    // the falling column (a fall is full strength but it is not a source, and
    // taking one would only leave a hole the column refills). Generated ocean
    // water is refused because it is not a fluid state at all — the simulation
    // never ticks it, so the hole would be permanent.
    const auto pickable_at = [&](int32_t x, int32_t y, int32_t z,
                                 VoxelEngine::BlockID& out_source,
                                 VoxelEngine::FluidKind& out_kind) {
        const int raw = cm->get_block(x, y, z);
        if (raw <= 0) return false;
        const VoxelEngine::BlockType& bt =
            registry.get_block_fast(static_cast<VoxelEngine::BlockID>(raw));
        if (!bt.is_fluid_state() || bt.fluid_depth != 0 || bt.fluid_falling) return false;
        out_source = static_cast<VoxelEngine::BlockID>(raw);
        out_kind = bt.fluid_kind;
        return true;
    };

    // Two cells can be the one under the crosshair, and both are needed. A
    // fluid is a short block, so looking steeply down lands on the fluid itself;
    // looking flat across a pool passes over its surface and hits the floor
    // under it, where the source is the free cell in front of that floor's face.
    VoxelEngine::BlockID source = VoxelEngine::BlockIDs::AIR;
    VoxelEngine::FluidKind kind = VoxelEngine::FluidKind::None;
    int32_t bx = hit_x, by = hit_y, bz = hit_z;
    if (!pickable_at(hit_x, hit_y, hit_z, source, kind)) {
        if (!pickable_at(front_x, front_y, front_z, source, kind)) return false;
        bx = front_x;
        by = front_y;
        bz = front_z;
    }

    // What the empty container becomes, by name, so the mapping stays in data:
    // water -> water_bucket. No matching item means there is nothing to hand
    // back, so the pickup is refused rather than spilling the fluid.
    std::string filled_name(VoxelEngine::fluid_kind_name(kind));
    filled_name += "_bucket";
    const VoxelEngine::BlockID filled =
        VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(filled_name.c_str());
    if (filled == VoxelEngine::BlockIDs::AIR) {
        WARN_PRINT("bucket pickup: no item named \"" + String(filled_name.c_str())
                   + "\" for that fluid, so nothing was taken");
        return false;
    }

    // Room for the swap first: emptying the cell and only then discovering the
    // filled bucket does not fit would lose the fluid.
    const VoxelEngine::BlockID held = inventory_.get_selected_block();
    const int slot = inventory_.get_selected_slot();
    const int held_count = inventory_.get_hotbar_slot(slot).count;
    if (held_count > 1 && !inventory_.can_add_block(filled, 1)) return false;

    // Empty the cell. The edit notifies the fluid simulation (see
    // ChunkWorld::add_block_edit), so the neighbours wake and settle: a gap in a
    // stream is filled back in by the water around it.
    cm->set_block(bx, by, bz, 0);
    if (cm->get_block(bx, by, bz) != 0) return false;

    if (held_count > 1) {
        inventory_.set_hotbar_slot(slot, held, held_count - 1);
        inventory_.add_block(filled, 1);
    } else {
        inventory_.set_hotbar_slot(slot, filled, 1);
    }

    // Same feedback as a placement (drives the place swing), and the outline's
    // edit counter so the crosshair target refreshes.
    emit_signal("block_placed");
    block_edit_counter_++;
    return true;
}
