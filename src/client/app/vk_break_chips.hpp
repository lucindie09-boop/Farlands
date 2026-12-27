#ifndef FARLANDS_VK_BREAK_CHIPS_HPP
#define FARLANDS_VK_BREAK_CHIPS_HPP

// -----------------------------------------------------------------------------
// The chips a broken block throws, for the Vulkan V1 renderer.
//
// Ported from `godot_bindings/block_break_particles.cpp`: one block's break sheds 16 tiny
// cubes through a `CPUParticles3D` -- emitted inside the block's own volume, thrown upward
// and sideways, pulled down at 18 blocks/s^2 and damped toward a stop, wearing the block's
// side texture through the item shader and shrinking out over the last 30% of a half-second
// life. Sixteen bursts may be alive at once; the oldest is dropped past that.
//
// The chips are drawn through the skin pass's textured world-space quads -- the same path a
// drop's boxes take -- so a chip is lit by the cell it is in and hidden by terrain in front
// of it, as the game's `item_shader` chips are. The one deliberate difference: the game pins
// every chip's `item_light` to the cell that broke, where the skin pass reads the cell each
// quad is in now; a chip's half-second flight makes that a corner case.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <vector>

namespace vk1 {

class SkinPass;

namespace detail {

class BreakChips {
public:
    // One block's worth of debris, at its integer cell, in `block_id`'s burst. A block with
    // no side texture sheds nothing, as the game's `material_for` miss returns early.
    void spawn(int32_t block_id, int x, int y, int z);
    // Move the chips on and drop the dead ones.
    void update(double dt);
    // Add this frame's chips to the skin pass, before the pass records its frame.
    void draw(SkinPass& skins) const;

    [[nodiscard]] int32_t count() const;
    [[nodiscard]] int32_t bursts() const { return static_cast<int32_t>(bursts_.size()); }

    // How many chips one block sheds and how long one lives, in the game's own numbers.
    static constexpr int32_t kChipCount = 16;
    static constexpr double kChipLifetime = 0.5;
    // Bursts allowed alive at once. Past this the OLDEST is dropped.
    static constexpr int32_t kMaxBursts = 16;

private:
    struct Chip {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float vz = 0.0f;
        // The particle's own damping (0.6..1.6, blocks/s^2 of speed it bleeds off) and its
        // scale roll (0.6..1.1 of the chip mesh), both `CPUParticles3D` parameters.
        float damping = 1.0f;
        float scale = 1.0f;
    };

    struct Burst {
        double age = 0.0;
        // The block array layer every chip's faces sample, resolved once at the break.
        int32_t layer = -1;
        std::vector<Chip> chips;
    };

    // Oldest first, so the cap knows what to drop.
    std::vector<Burst> bursts_;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_BREAK_CHIPS_HPP
