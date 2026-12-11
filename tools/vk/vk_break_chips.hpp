#ifndef FARLANDS_VK_BREAK_CHIPS_HPP
#define FARLANDS_VK_BREAK_CHIPS_HPP

// -----------------------------------------------------------------------------
// The chips a broken block throws, for the Vulkan V1 renderer.
//
// Ported from `godot_bindings/block_break_particles.hpp`: one block's break sheds 16 tiny
// cubes (0.08 of a block), each with its own velocity and gravity, and they live half a
// second. Sixteen bursts may be alive at once; the oldest is dropped past that, so a chain
// of breaks cannot stack emitters without bound.
//
// The chips are drawn through the overlay's world-space triangles -- the same path a mob's
// parts take -- so this adds no pipeline and no buffer of its own, and the chips are hidden
// by terrain in front of them because the overlay tests the world's depth.
//
// What is not ported: the block's own side texture on every face (a chip is a shaded stone
// tone) and the shrink curve (a chip keeps its size for its whole life).
// -----------------------------------------------------------------------------

#include <cstdint>
#include <vector>

namespace vk1 {

class Overlay;

namespace detail {

class BreakChips {
public:
    // One block's worth of debris, at its integer cell, in `block_id`'s burst.
    void spawn(int32_t block_id, int x, int y, int z);
    // Move the chips on and drop the dead ones.
    void update(double dt);
    // Add this frame's chips to the overlay, before the overlay records its frame.
    void draw(Overlay& overlay) const;

    [[nodiscard]] int32_t count() const;
    [[nodiscard]] int32_t bursts() const { return static_cast<int32_t>(bursts_.size()); }

    // How many chips one block sheds, how long one lives, and how big it is, in blocks.
    static constexpr int32_t kChipCount = 16;
    static constexpr double kChipLifetime = 0.5;
    static constexpr float kChipSize = 0.08f;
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
        // A per-chip tone, so a burst is not sixteen identical cubes.
        float shade = 1.0f;
    };

    struct Burst {
        double age = 0.0;
        std::vector<Chip> chips;
    };

    // Oldest first, so the cap knows what to drop.
    std::vector<Burst> bursts_;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_BREAK_CHIPS_HPP
