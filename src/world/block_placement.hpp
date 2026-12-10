#ifndef FARLANDS_BLOCK_PLACEMENT_HPP
#define FARLANDS_BLOCK_PLACEMENT_HPP

// One placement's decision, as plain values: which id lands in which cell.
//
// The rule used to live only in `godot_bindings/player_controller_place.cpp`, where a second
// client could not call it: the slab merge, the stair's rotation from the face and the player's
// position, and the wall's thickening into a solid block. Everything here is arithmetic on ids
// and three floats, so V1 places the block the game would and there is one implementation to
// keep true. The caller owns the world: it fills the two cells and the two ids in `Aim`.
//
// No engine type appears here, and no registry is stored: the family tables are read from the
// `BlockRegistry` passed in, which the game and V1 both build.

#include "core/base_types.hpp"
#include "core/block_types.hpp"
#include "core/item_registry.hpp"

#include <cstdint>

namespace VoxelEngine {
namespace placement {

// What the eye ray found. `cell` is the front cell (`place_position`), `hit_cell` the block the
// ray struck, and the two ids are the blocks in those cells at the time of the call.
struct Aim {
    int32_t cell[3] = {0, 0, 0};
    int32_t hit_cell[3] = {0, 0, 0};
    int32_t target_block = 0;
    int32_t hit_block = 0;
    farlands::Vec3 hit_normal{};
    farlands::Vec3 hit_point{};
};

// The three family rules on their own, each taking its table rather than a registry, so a test
// can pin them without building a block table. `block` is the offered id; the cell and the
// player's position are the caller's. Each returns the id that actually lands.
[[nodiscard]] int32_t merge_slab(const BlockRegistry::SlabFamily& family, int32_t block,
                                 const Aim& aim, int32_t cell[3]);
[[nodiscard]] int32_t rotate_stair(const BlockRegistry::StairFamily& family, const Aim& aim,
                                   const farlands::Vec3& player_pos);
[[nodiscard]] int32_t merge_wall(const BlockRegistry::WallFamily& family, int32_t block,
                                 int32_t target_block);

// The hand's offer: a block placed as itself, or an item that declares the block it puts in the
// world (a torch), with the variant the clicked face asks for.
struct Offer {
    int32_t block = 0;       // 0: nothing placeable is held
    bool from_item = false;  // the inventory consumes the ITEM, not this block
};

// Resolves a held id (a block id or an item id) to the block it would place.
[[nodiscard]] Offer offer_from_held(int32_t held, const ItemRegistry& items,
                                    const farlands::Vec3& hit_normal);

struct Result {
    int32_t block = 0;  // the id to write; 0 refuses (occupied with no merge, or AIR offered)
    int32_t cell[3] = {0, 0, 0};
    bool merged = false;  // two halves became a full block, or a wall became its solid form
    bool moved = false;   // the write lands in the cell that was hit, not the front cell
};

// The single-block rule the game runs, in the game's own order: the held offer's face variant,
// then slab, stair and wall. A target cell that already holds a block is refused unless one of
// those rules changed what would land there.
[[nodiscard]] Result resolve(const BlockRegistry& registry, int32_t offered_block, const Aim& aim,
                             const farlands::Vec3& player_pos);

} // namespace placement
} // namespace VoxelEngine

#endif // FARLANDS_BLOCK_PLACEMENT_HPP
