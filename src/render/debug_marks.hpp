#ifndef FARLANDS_RENDER_DEBUG_MARKS_HPP
#define FARLANDS_RENDER_DEBUG_MARKS_HPP

// -----------------------------------------------------------------------------
// The two debug overlays' geometry, without a renderer: the chunk lattice and a body's box.
//
// The game draws chunk borders (`src/godot_bindings/chunk_borders.cpp`) and entity hitboxes
// (`hitbox_overlay.cpp`) as line boxes in the world. Both are the same shape -- a box from a
// minimum corner to a maximum one -- and both are decided by arithmetic: which chunk cells are
// near enough to draw, and where a body's box sits above its feet.
//
// This header is that arithmetic, so a test can pin the count and the corners. The drawing is
// the adapter's (`src/client/render/vk_debug_marks.cpp`), and the chunk width is a parameter rather than
// a constant because the build knob changes it (`-DFARLANDS_CHUNK_SIZE=...`).
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

#include <cmath>
#include <cstdint>

namespace VoxelEngine::debug_marks {

// A box in world blocks: the corner with the smallest coordinates, and the one with the largest.
struct Box {
    farlands::Vec3 min;
    farlands::Vec3 max;
};

// The game's own body size: 0.6 wide, 1.8 tall, feet at the bottom centre. The player and a
// goblin share it, which is why one box serves both.
inline constexpr farlands::Vec3 kBodySize{0.6f, 1.8f, 0.6f};

// The chunk cell a world coordinate falls in. `floor`, not a cast: a coordinate of -0.5 is in
// cell -1, and a cast would put it in cell 0.
[[nodiscard]] inline int32_t chunk_of(float world, int32_t chunk_width) {
    if (chunk_width <= 0) return 0;
    return static_cast<int32_t>(std::floor(world / static_cast<float>(chunk_width)));
}

// One box a chunk cell, for every cell within `radius` of the camera's own: a lattice the player
// can count. The boxes run from `y_min` to `y_max`, so a border is a column rather than the whole
// 1024-block height. The count is `(2r+1)^2`; `capacity` bounds the write, and the number
// returned is what was written.
[[nodiscard]] inline int32_t chunk_boxes(float x, float z, int32_t radius, int32_t chunk_width,
                                         float y_min, float y_max, Box* out, int32_t capacity) {
    if (out == nullptr || capacity <= 0 || radius < 0 || chunk_width <= 0) return 0;
    const int32_t centre_x = chunk_of(x, chunk_width);
    const int32_t centre_z = chunk_of(z, chunk_width);
    int32_t count = 0;
    for (int32_t dz = -radius; dz <= radius; ++dz) {
        for (int32_t dx = -radius; dx <= radius; ++dx) {
            if (count >= capacity) return count;
            const float cell_x = static_cast<float>((centre_x + dx) * chunk_width);
            const float cell_z = static_cast<float>((centre_z + dz) * chunk_width);
            Box& box = out[count++];
            box.min = farlands::Vec3{cell_x, y_min, cell_z};
            box.max = farlands::Vec3{cell_x + static_cast<float>(chunk_width), y_max,
                                     cell_z + static_cast<float>(chunk_width)};
        }
    }
    return count;
}

// A body's box from its feet: the feet are the bottom CENTRE, so the box reaches half a body
// sideways from them and the whole height up.
[[nodiscard]] inline Box body_box(const farlands::Vec3& feet,
                                  const farlands::Vec3& size = kBodySize) {
    Box box;
    box.min = farlands::Vec3{feet.x - size.x * 0.5f, feet.y, feet.z - size.z * 0.5f};
    box.max = farlands::Vec3{feet.x + size.x * 0.5f, feet.y + size.y, feet.z + size.z * 0.5f};
    return box;
}

}  // namespace VoxelEngine::debug_marks

#endif  // FARLANDS_RENDER_DEBUG_MARKS_HPP
