#ifndef FARLANDS_MOB_LOOT_HPP
#define FARLANDS_MOB_LOOT_HPP

// -----------------------------------------------------------------------------
// A body's loot run: is the pile in reach, and what happens to what it took.
//
// Ported from `Goblin::loot_travel` and `Goblin::decide_loot` (src/godot_bindings/goblin_loot.cpp:
// 81-180). The game's numbers are the reach and the height the take is gated on
// (`goblin_config.hpp:82-83`, 1.3 blocks flat and 1.2 blocks of level) and the three seconds the
// body looks at what it took (`:88`, 60 ticks).
//
// The decision is the game's: a TOOL stays in the hand for good; a torch is the one item whose
// kept hand is the offhand, so a free offhand takes it; anything else is thrown back on the ground
// in front of the body. A kept item stops every further errand, because a goblin's main hand holds
// one thing and there is no inventory.
//
// Engine-free and header-only: the reach, the look and the decision.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace VoxelEngine {
namespace mob_loot {

// The game's own two bounds on the take (goblin_config.hpp:82-83).
inline constexpr double kReach = 1.3;
inline constexpr double kTakeHeight = 1.2;
// How long the body looks at what it took (goblin_config.hpp:88).
inline constexpr int32_t kInspectTicks = 60;

// Is a pile this far away, and this far off the feet's level, in reach? Both bounds are the
// game's, and the height bound is symmetric: a pile below the feet counts as much as one above.
[[nodiscard]] inline bool in_reach(double flat, double dy) noexcept {
    const double level = dy < 0.0 ? -dy : dy;
    return flat <= kReach && level <= kTakeHeight;
}

// What the look ends in.
enum class Decision : uint8_t {
    kKeep,             // a tool stays in the main hand
    kKeepTorchOffhand,  // a torch moves to a free offhand
    kThrowBack,        // everything else goes back on the ground
};

// The keep/drop decision. `offhand_free` is what makes a torch's answer different: with the
// offhand already holding something, a torch is just another kept tool.
[[nodiscard]] inline Decision decide(bool is_tool, bool is_torch, bool offhand_free) noexcept {
    if (!is_tool) return Decision::kThrowBack;
    if (is_torch && offhand_free) return Decision::kKeepTorchOffhand;
    return Decision::kKeep;
}

} // namespace mob_loot
} // namespace VoxelEngine

#endif // FARLANDS_MOB_LOOT_HPP
