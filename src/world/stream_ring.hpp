#ifndef FARLANDS_STREAM_RING_HPP
#define FARLANDS_STREAM_RING_HPP

// Which columns a streamed world keeps around the player, and in which order it offers
// them.
//
// This is the sweep list's own rule, moved out of `world_updater_streaming.cpp` so that a
// second reader can ask it: the parity run needs the columns the game streams and the
// order it offers them in, and a copy of that rule in a harness is exactly the copy this
// tree keeps out. The updater still owns the bands, the carry and the walk; what is here
// is the disc and its order, which is a pure function of the radius.
//
// The order is total -- squared distance, then `dx`, then `dz` -- so no two columns can
// swap between runs, two machines or two processes.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace VoxelEngine {
namespace stream_ring {

// Every radius the ring accepts: a render distance of 512 chunks is not a world, but the
// column offsets are `int16_t` (the updater's own record) and this keeps that honest.
inline constexpr int32_t kMaxRadius = 512;

struct Column {
    int16_t dx = 0;
    int16_t dz = 0;
};

[[nodiscard]] inline bool in_disc(int32_t dx, int32_t dz, int32_t radius) noexcept {
    return dx * dx + dz * dz <= radius * radius;
}

// The disc's columns, nearest first. The order INSIDE one ring is `dx` then `dz`
// ascending, which is the order the sweep list has always been sorted into.
inline void build_disc(int32_t radius, std::vector<Column>& out) {
    out.clear();
    if (radius < 0) return;
    const int32_t r = radius > kMaxRadius ? kMaxRadius : radius;
    const int32_t side = 2 * r + 1;
    out.reserve(static_cast<size_t>(side) * static_cast<size_t>(side));
    for (int32_t dx = -r; dx <= r; ++dx) {
        for (int32_t dz = -r; dz <= r; ++dz) {
            if (!in_disc(dx, dz, r)) continue;
            out.push_back(Column{static_cast<int16_t>(dx), static_cast<int16_t>(dz)});
        }
    }
    std::sort(out.begin(), out.end(), [](const Column& a, const Column& b) {
        const int32_t ha = static_cast<int32_t>(a.dx) * a.dx + static_cast<int32_t>(a.dz) * a.dz;
        const int32_t hb = static_cast<int32_t>(b.dx) * b.dx + static_cast<int32_t>(b.dz) * b.dz;
        if (ha != hb) return ha < hb;
        if (a.dx != b.dx) return a.dx < b.dx;
        return a.dz < b.dz;
    });
}

} // namespace stream_ring
} // namespace VoxelEngine

#endif // FARLANDS_STREAM_RING_HPP
