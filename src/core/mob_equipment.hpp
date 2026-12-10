#ifndef FARLANDS_MOB_EQUIPMENT_HPP
#define FARLANDS_MOB_EQUIPMENT_HPP

// -----------------------------------------------------------------------------
// The dice for what a mob carries: the offhand, and nothing else.
//
// Ported from `MobEquipment::roll_offhand` (src/godot_bindings/mob_equipment.cpp:16-40). The
// game's rule takes the roll as an argument so a probe can hold both sides of the boundary, and
// that is kept here: `carries` is the whole rule, `roll` only pairs it with an id.
//
// The chance is the OPEN end of `[0, chance)`: a roll of exactly the chance leaves the hand
// empty, which is the boundary the game's own comment states and the one a test pins.
//
// The main hand is not here. A goblin's main hand is what it picks up (`goblin_loot.cpp`), so the
// only piece of kit a body carries from its entry is the offhand light.
//
// Engine-free and header-only: two functions and one struct.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace VoxelEngine {
namespace mob_equipment {

// True when a roll of `roll` in [0, 1) carries the item for `chance`. A chance of zero carries
// nothing, and a roll outside the generator's range carries nothing rather than guessing.
[[nodiscard]] inline bool carries(double chance, double roll) noexcept {
    if (!(chance > 0.0) || roll < 0.0) return false;
    return roll < chance;
}

// What one body carries. Only the offhand: see the header's note on the main hand.
struct Kit {
    int32_t offhand = 0;
};

// The id the offhand holds, or 0 for an empty hand. A non-positive id is an empty hand: nothing
// can spawn an id the registry does not know.
[[nodiscard]] inline Kit roll(int32_t offhand_id, double chance, double roll) noexcept {
    Kit kit;
    if (offhand_id > 0 && carries(chance, roll)) kit.offhand = offhand_id;
    return kit;
}

} // namespace mob_equipment
} // namespace VoxelEngine

#endif // FARLANDS_MOB_EQUIPMENT_HPP
