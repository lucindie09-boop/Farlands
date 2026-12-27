// The edit write path: break and place one aimed cell, and the log line that reports it.
// Split from `vk_edit.cpp`, which owns the aim ray and the frame's button dispatch.

#include "src/client/player/vk_edit.hpp"

#include "src/client/player/vk_player.hpp"

#include "core/block_types.hpp"
#include "core/inventory.hpp"
#include "core/item_registry.hpp"
#include "core/mining.hpp"
#include "src/client/platform/vk_audio.hpp"
#include "world/block_editor.hpp"
#include "world/block_placement.hpp"

#include <cstdio>
#include <cstring>

namespace vk1 {
namespace detail {
namespace {

// The placement rule: a cell that holds the player's body is the one write a placement
// refuses. It is the box test rather than a floor() comparison of the cell, because the
// body stands half a block off the grid.
[[nodiscard]] bool cell_hits_body(const PlayerBody* body, int32_t bx, int32_t by, int32_t bz) {
    if (body == nullptr || !body->spawned()) {
        return false;
    }
    const farlands::Vec3 feet = body->position();
    const farlands::Vec3 size = VoxelEngine::PlayerSim::STANDING_SIZE;
    const float min_x = static_cast<float>(bx);
    const float min_y = static_cast<float>(by);
    const float min_z = static_cast<float>(bz);
    const bool apart = min_x + 1.0f <= feet.x || min_x >= feet.x + size.x ||
                       min_y + 1.0f <= feet.y || min_y >= feet.y + size.y ||
                       min_z + 1.0f <= feet.z || min_z >= feet.z + size.z;
    return !apart;
}

} // namespace

EditOutcome break_block(VoxelEngine::BlockEditor& editor, const AimResult& aim, int32_t held,
                        VoxelEngine::Inventory& inventory) {
    EditOutcome outcome;
    if (!aim.hit) {
        return outcome;
    }
    const int32_t x = static_cast<int32_t>(aim.position.x);
    const int32_t y = static_cast<int32_t>(aim.position.y);
    const int32_t z = static_cast<int32_t>(aim.position.z);
    outcome.before = editor.query_block(x, y, z);
    if (outcome.before == VoxelEngine::BlockIDs::AIR) {
        return outcome;
    }
    // The drop rule, and its room check: the thing the gate asks about is exactly the
    // thing the break hands over.
    const VoxelEngine::BlockDrop drop = VoxelEngine::resolve_block_drop(
        static_cast<VoxelEngine::BlockID>(outcome.before),
        static_cast<VoxelEngine::BlockID>(held));
    if (!inventory.can_add_block(drop.id, drop.count)) {
        std::printf("[v1] collect: pack full, %d x%d would not fit, block %d left whole\n",
                    static_cast<int>(drop.id), drop.count, outcome.before);
        std::fflush(stdout);
        return outcome;
    }
    editor.place_block(x, y, z, VoxelEngine::BlockIDs::AIR);
    outcome.after = editor.query_block(x, y, z);
    outcome.ok = outcome.before != outcome.after;
    if (outcome.ok) {
        inventory.add_block(drop.id, drop.count);
        std::printf("[v1] collect: %d x%d into the pack\n", static_cast<int>(drop.id), drop.count);
        std::fflush(stdout);
    }
    return outcome;
}

EditOutcome place_block(VoxelEngine::BlockEditor& editor, const AimResult& aim, int block,
                        const PlayerBody* body, const farlands::Vec3& player_pos,
                        VoxelEngine::Inventory* inventory) {
    EditOutcome outcome;
    if (!aim.hit || block <= 0) {
        return outcome;
    }
    // The hand's offer first: a held id is a block only when the item table says it is one,
    // and an item states the block it puts in the world (a torch becomes a torch block, a
    // pickaxe places nothing). A block id of 1024 or more is an ITEM id and the block table
    // has no such row, so this is also the guard that kept the crash out.
    const VoxelEngine::placement::Offer offer = VoxelEngine::placement::offer_from_held(
        block, VoxelEngine::ItemRegistry::get_instance(), aim.hit_normal);
    if (offer.block == 0) {
        return outcome;
    }
    // An empty stack has nothing to place with.
    if (inventory != nullptr && inventory->get_total_count(static_cast<VoxelEngine::BlockID>(
                                 block)) <= 0) {
        return outcome;
    }
    // The placement decision, not a second copy: the slab merge (which may move the write onto
    // the half it joins), the stair's rotation and the wall's thickening run on plain values.
    VoxelEngine::placement::Aim placement;
    placement.cell[0] = static_cast<int32_t>(aim.place_position.x);
    placement.cell[1] = static_cast<int32_t>(aim.place_position.y);
    placement.cell[2] = static_cast<int32_t>(aim.place_position.z);
    placement.hit_cell[0] = static_cast<int32_t>(aim.position.x);
    placement.hit_cell[1] = static_cast<int32_t>(aim.position.y);
    placement.hit_cell[2] = static_cast<int32_t>(aim.position.z);
    placement.hit_normal = aim.hit_normal;
    placement.hit_point = aim.hit_point;
    placement.target_block = editor.query_block(placement.cell[0], placement.cell[1],
                                                placement.cell[2]);
    placement.hit_block = aim.block_id;
    const VoxelEngine::placement::Result decision = VoxelEngine::placement::resolve(
        VoxelEngine::BlockRegistry::get_instance(), offer.block, placement, player_pos);
    if (decision.block == 0) {
        // An occupied cell a merge does not change is refused rather than overwritten.
        return outcome;
    }
    const int32_t x = decision.cell[0];
    const int32_t y = decision.cell[1];
    const int32_t z = decision.cell[2];
    if (cell_hits_body(body, x, y, z)) {
        return outcome;
    }
    outcome.before = editor.query_block(x, y, z);
    editor.place_block(x, y, z, static_cast<VoxelEngine::BlockID>(decision.block));
    outcome.after = editor.query_block(x, y, z);
    outcome.ok = outcome.before != outcome.after;
    outcome.written = decision.block;
    outcome.merged = decision.merged;
    // Consume only what really landed, and consume what was HELD: an item in hand spends the
    // item, and a block spends the block OFFERED, not the one the slab, stair or wall rule
    // resolved it to.
    if (outcome.ok && inventory != nullptr) {
        inventory->consume_block(
            static_cast<VoxelEngine::BlockID>(offer.from_item ? block : offer.block), 1);
    }
    return outcome;
}

void print_edit(const char* what, const AimResult& aim, const EditOutcome& outcome) {
    if (!aim.hit) {
        std::printf("[v1] edit: %s aimed at nothing within %.1f blocks\n", what, kReach);
        std::fflush(stdout);
        return;
    }
    std::printf("[v1] edit: %s at %.0f,%.0f,%.0f (place %.0f,%.0f,%.0f, block %d), "
                "%s, block %d -> %d, wrote %d%s\n",
                what, static_cast<double>(aim.position.x), static_cast<double>(aim.position.y),
                static_cast<double>(aim.position.z),
                static_cast<double>(aim.place_position.x),
                static_cast<double>(aim.place_position.y),
                static_cast<double>(aim.place_position.z), aim.block_id,
                outcome.ok ? "changed" : "refused", outcome.before, outcome.after,
                outcome.written, outcome.merged ? " (merge)" : "");
    // A block going in or out makes its sound from the cell it changed, not from the ears: the
    // listener is the camera, so the same edit across a valley is quieter and one behind the
    // player comes from behind. Played here because this is where an edit reports that it really
    // changed a cell.
    if (outcome.ok) {
        audio().play_at(std::strcmp(what, "placed") == 0 ? farlands::core::sound::Event::Place
                                                          : farlands::core::sound::Event::Break,
                         aim.place_position);
    }
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
