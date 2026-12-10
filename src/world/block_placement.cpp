// The placement rules, moved out of the Godot adapter without changing their arithmetic.
// See block_placement.hpp for what this file is and why it is engine-free.

#include "world/block_placement.hpp"

#include <cmath>

namespace VoxelEngine {
namespace placement {

int32_t merge_slab(const BlockRegistry::SlabFamily& family, int32_t block, const Aim& aim,
                   int32_t cell[3]) {
    if (block == static_cast<int32_t>(family.full)) return block;

    const int32_t bottom = static_cast<int32_t>(family.bottom);
    const int32_t top = static_cast<int32_t>(family.top);
    const int32_t full = static_cast<int32_t>(family.full);
    const farlands::Vec3& normal = aim.hit_normal;

    if (aim.target_block == bottom || aim.target_block == top) {
        // The front cell already holds a half of this family: the halves complete each other.
        return full;
    }
    if (std::abs(normal.y) > 0.5f) {
        // A horizontal face. A click on an existing half merges only when the face completes it:
        // the bottom half's top face, or the top half's bottom face.
        if (aim.hit_block == bottom || aim.hit_block == top) {
            const bool merge = (aim.hit_block == bottom && normal.y > 0.0f) ||
                               (aim.hit_block == top && normal.y < 0.0f);
            if (merge) {
                cell[0] = aim.hit_cell[0];
                cell[1] = aim.hit_cell[1];
                cell[2] = aim.hit_cell[2];
                return full;
            }
        }
        // +Y face sits the bottom half on the surface; -Y hugs the ceiling with the top half.
        return normal.y > 0.0f ? bottom : top;
    }
    // A side face: the upper half of the face gets the top half, the lower half the bottom.
    const float frac_y = static_cast<float>(aim.hit_point.y - static_cast<double>(cell[1]));
    return frac_y < 0.5f ? bottom : top;
}

int32_t rotate_stair(const BlockRegistry::StairFamily& family, const Aim& aim,
                     const farlands::Vec3& player_pos) {
    const farlands::Vec3& normal = aim.hit_normal;
    if (std::abs(normal.y) > 0.5f) {
        // A horizontal face: the player-to-target direction decides the quadrant.
        const double dx = player_pos.x - (static_cast<double>(aim.cell[0]) + 0.5);
        const double dz = player_pos.z - (static_cast<double>(aim.cell[2]) + 0.5);
        const bool up = normal.y < 0.0f;  // the bottom face is the upside-down stair
        if (std::abs(dx) > std::abs(dz)) {
            return static_cast<int32_t>(dx > 0.0 ? (up ? family.w_up : family.w)
                                                 : (up ? family.e_up : family.e));
        }
        return static_cast<int32_t>(dz > 0.0 ? (up ? family.n_up : family.base)
                                             : (up ? family.s_up : family.s));
    }
    // A side face: the step goes against the clicked face, and the upper quarter is upside-down.
    const double frac_y = aim.hit_point.y - static_cast<double>(aim.cell[1]);
    const bool up = frac_y > 0.75;
    if (std::abs(normal.x) > std::abs(normal.z)) {
        return static_cast<int32_t>(normal.x > 0.0f ? (up ? family.w_up : family.w)
                                                    : (up ? family.e_up : family.e));
    }
    return static_cast<int32_t>(normal.z > 0.0f ? (up ? family.n_up : family.base)
                                                : (up ? family.s_up : family.s));
}

int32_t merge_wall(const BlockRegistry::WallFamily& family, int32_t block, int32_t target_block) {
    const int32_t full = static_cast<int32_t>(family.full);
    if (full != 0 && block != full && target_block != 0 && target_block != full) {
        // A wall's family is its only shape, so the target can only be the same family. The
        // registry's lookup is what proved that before the call; here the id is enough: the
        // caller only asks when `block` is a wall.
        return full;
    }
    return block;
}

Offer offer_from_held(int32_t held, const ItemRegistry& items, const farlands::Vec3& hit_normal) {
    Offer offer;
    if (held == 0) return offer;
    if (!items.is_item(static_cast<BlockID>(held))) {
        offer.block = held;
        return offer;
    }
    // An item normally stays out of voxels; one that declares the block it places is the bridge.
    const ItemPlace* place = items.get_item_place(static_cast<BlockID>(held));
    if (place == nullptr || place->block == 0) return offer;
    offer.from_item = true;
    offer.block = static_cast<int32_t>(place->resolve(hit_normal.x, hit_normal.y, hit_normal.z));
    return offer;
}

Result resolve(const BlockRegistry& registry, int32_t offered_block, const Aim& aim,
               const farlands::Vec3& player_pos) {
    Result result;
    result.block = offered_block;
    result.cell[0] = aim.cell[0];
    result.cell[1] = aim.cell[1];
    result.cell[2] = aim.cell[2];
    if (offered_block == 0) return result;

    int32_t final_block = offered_block;
    // The game's order, and its guard: each family answers with the id that actually lands.
    if (const auto* slab = registry.get_slab_family(static_cast<BlockID>(offered_block));
        slab != nullptr && offered_block != static_cast<int32_t>(slab->full)) {
        final_block = merge_slab(*slab, offered_block, aim, result.cell);
    }
    if (const auto* stair = registry.get_stair_family(static_cast<BlockID>(offered_block));
        stair != nullptr) {
        final_block = rotate_stair(*stair, aim, player_pos);
    }
    if (const auto* wall = registry.get_wall_family(static_cast<BlockID>(offered_block));
        wall != nullptr) {
        const auto* target = registry.get_wall_family(static_cast<BlockID>(aim.target_block));
        if (target == wall) {
            final_block = merge_wall(*wall, offered_block, aim.target_block);
        }
    }

    result.block = final_block;
    result.merged = final_block != offered_block;
    result.moved = result.cell[0] != aim.cell[0] || result.cell[1] != aim.cell[1] ||
                   result.cell[2] != aim.cell[2];

    // An occupied cell is refused unless a merge changed the block type. When the merge moved
    // the write, the block that matters is the one in the moved cell -- the one being joined.
    const int32_t existing = result.moved ? aim.hit_block : aim.target_block;
    if (existing != 0 && final_block == offered_block) {
        result.block = 0;
    }
    return result;
}

} // namespace placement
} // namespace VoxelEngine
