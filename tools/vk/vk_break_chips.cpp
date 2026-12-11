#include "tools/vk/vk_break_chips.hpp"

#include "tools/vk/vk_overlay.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

// The chips a broken block throws. See the header.

namespace vk1 {
namespace detail {

namespace {

// A small deterministic generator: the same cell and block id always throw the same burst,
// so a run's shot is repeatable and a probe can ask for one twice and compare.
class Lcg {
public:
    explicit Lcg(uint32_t seed) : state_(seed) {}

    // 0..1, from the top bits (the low bits of an LCG are the poor ones).
    float next() {
        state_ = state_ * 1664525u + 1013904223u;
        return static_cast<float>(state_ >> 8) / 16777216.0f;
    }

    float between(float low, float high) { return low + (high - low) * next(); }

private:
    uint32_t state_;
};

uint32_t seed_of(int32_t block_id, int x, int y, int z) {
    uint32_t seed = static_cast<uint32_t>(block_id) * 2654435761u;
    seed ^= static_cast<uint32_t>(x) * 2246822519u;
    seed ^= static_cast<uint32_t>(y) * 3266489917u;
    seed ^= static_cast<uint32_t>(z) * 668265263u;
    return seed == 0u ? 1u : seed;
}

// The stone tone a chip is drawn in, before its own shade and its face's.
constexpr float kChipColour[3] = {0.62f, 0.58f, 0.52f};

// One face of a chip: four corners in order and how much light the face gets. The overlay
// has no light of its own, so the caller shades the face, as a mob's parts are shaded.
struct Face {
    int corners[4];
    float shade;
};

constexpr Face kFaces[6] = {
    {{4, 5, 6, 7}, 1.00f},  // +Y, the top
    {{0, 1, 2, 3}, 0.55f},  // -Y, the underside
    {{1, 5, 7, 3}, 0.80f},  // +X
    {{0, 4, 6, 2}, 0.80f},  // -X
    {{2, 6, 7, 3}, 0.70f},  // +Z
    {{0, 4, 5, 1}, 0.70f},  // -Z
};

} // namespace

void BreakChips::spawn(int32_t block_id, int x, int y, int z) {
    if (static_cast<int32_t>(bursts_.size()) >= kMaxBursts) {
        bursts_.erase(bursts_.begin());
    }
    Lcg random(seed_of(block_id, x, y, z));
    Burst burst;
    burst.chips.reserve(kChipCount);
    for (int32_t index = 0; index < kChipCount; ++index) {
        Chip chip;
        // Out of the cell's middle, not its corner: a break throws from the block.
        chip.x = static_cast<float>(x) + 0.5f + random.between(-0.3f, 0.3f);
        chip.y = static_cast<float>(y) + 0.5f + random.between(-0.3f, 0.3f);
        chip.z = static_cast<float>(z) + 0.5f + random.between(-0.3f, 0.3f);
        chip.vx = random.between(-2.2f, 2.2f);
        chip.vy = random.between(1.5f, 4.0f);
        chip.vz = random.between(-2.2f, 2.2f);
        chip.shade = random.between(0.75f, 1.15f);
        burst.chips.push_back(chip);
    }
    bursts_.push_back(std::move(burst));
}

void BreakChips::update(double dt) {
    if (dt <= 0.0) {
        return;
    }
    const float step = static_cast<float>(dt);
    for (Burst& burst : bursts_) {
        burst.age += dt;
        for (Chip& chip : burst.chips) {
            chip.vy -= 9.8f * step;
            chip.x += chip.vx * step;
            chip.y += chip.vy * step;
            chip.z += chip.vz * step;
        }
    }
    bursts_.erase(std::remove_if(bursts_.begin(), bursts_.end(),
                                 [](const Burst& burst) { return burst.age >= kChipLifetime; }),
                  bursts_.end());
}

void BreakChips::draw(Overlay& overlay) const {
    const float half = kChipSize * 0.5f;
    for (const Burst& burst : bursts_) {
        // A chip shrinks a little as it dies, so a burst thins out instead of vanishing.
        const float life = static_cast<float>(burst.age / kChipLifetime);
        const float size = half * (1.0f - 0.35f * life);
        for (const Chip& chip : burst.chips) {
            const float x = chip.x;
            const float y = chip.y;
            const float z = chip.z;
            const farlands::Vec3 corners[8] = {
                {x - size, y - size, z - size}, {x + size, y - size, z - size},
                {x + size, y - size, z + size}, {x - size, y - size, z + size},
                {x - size, y + size, z - size}, {x + size, y + size, z - size},
                {x + size, y + size, z + size}, {x - size, y + size, z + size},
            };
            for (const Face& face : kFaces) {
                const float colour[3] = {kChipColour[0] * chip.shade * face.shade,
                                         kChipColour[1] * chip.shade * face.shade,
                                         kChipColour[2] * chip.shade * face.shade};
                overlay.add_triangle(corners[face.corners[0]], corners[face.corners[1]],
                                     corners[face.corners[2]], colour);
                overlay.add_triangle(corners[face.corners[0]], corners[face.corners[2]],
                                     corners[face.corners[3]], colour);
            }
        }
    }
}

int32_t BreakChips::count() const {
    int32_t total = 0;
    for (const Burst& burst : bursts_) {
        total += static_cast<int32_t>(burst.chips.size());
    }
    return total;
}

} // namespace detail
} // namespace vk1
