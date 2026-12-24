#include "src/client/render/vk_break_chips.hpp"

#include "src/client/ui/vk_item_art.hpp"
#include "src/client/mobs/vk_mobs_shade.hpp"
#include "src/client/makers/vk_skin_pass.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

// The chips a broken block throws. See the header.
//
// The motion is `CPUParticles3D`'s own, read off `cpu_particles_3d.cpp`: an even spread in
// the emission box, a direction cone of `spread` degrees around +Y, speed 1.4..2.6, gravity
// as a -18 acceleration applied before the damping, and a damping that bleeds the speed
// down linearly to a stop. The game's `ROTATE_Y` flag spins nothing here -- its angle
// parameters are all zero and no angle curve is set, so every chip's turn is the identity.
// The size is the shrink curve (held to the end, then down to 0.05) times the particle's
// own 0.6..1.1 roll, over the 0.08 mesh.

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

// The chip mesh is a 0.08 cube (`kChipSize` in the game), so its half extent is 0.04.
constexpr float kChipHalf = 0.04f;
// `CPUParticles3D`'s parameters for the burst, from `block_break_particles.cpp`.
constexpr float kEmissionHalf = 0.45f;   // emission_box_extents
constexpr float kSpreadDegrees = 85.0f;  // spread, flatness 0
constexpr float kSpeedMin = 1.4f;        // PARAM_INITIAL_LINEAR_VELOCITY
constexpr float kSpeedMax = 2.6f;
constexpr float kGravity = -18.0f;       // set_gravity
constexpr float kDampingMin = 0.6f;      // PARAM_DAMPING
constexpr float kDampingMax = 1.6f;
constexpr float kScaleMin = 0.6f;        // PARAM_SCALE
constexpr float kScaleMax = 1.1f;

// The shrink curve `burst` installs: held at 1.0 to 70% of the life, then down to 0.05.
float shrink_curve(float tv) {
    if (tv <= 0.7f) {
        return 1.0f;
    }
    return 1.0f + (0.05f - 1.0f) * ((tv - 0.7f) / 0.3f);
}

// The block's side texture as an atlas layer: `BlockTextures::get_texture` reads
// `texture_names[kSideFaceIndex]` -- face 0, the +X side -- and item ids resolve to their
// sprite layer instead. -1 is the game's null material: no burst at all.
int32_t chip_layer(int32_t block_id) {
    const auto block = static_cast<VoxelEngine::BlockID>(block_id);
    if (VoxelEngine::ItemRegistry::get_instance().is_item(block)) {
        return item_art::layer_for_item_id(block_id);
    }
    if (block_id <= 0 ||
        static_cast<size_t>(block_id) >= VoxelEngine::BlockRegistry::get_instance().get_count()) {
        return -1;
    }
    return VoxelEngine::BlockRegistry::get_instance().get_block(block).texture_indices[0];
}

// One box face: corner indices into the eight below (bit 0 high x, bit 1 high y, bit 2
// high z), its outward normal for the face shade, and its uv corners.
constexpr int32_t kFaces[6][4] = {
    {1, 5, 6, 2}, {3, 7, 4, 0}, {4, 7, 6, 5}, {0, 1, 2, 3}, {2, 6, 7, 3}, {1, 0, 4, 5},
};
constexpr float kFaceNormals[6][3] = {
    {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
    {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f},  {0.0f, 0.0f, -1.0f},
};
constexpr float kFaceUVs[4][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};

} // namespace

void BreakChips::spawn(int32_t block_id, int x, int y, int z) {
    const int32_t layer = chip_layer(block_id);
    if (layer < 0) {
        return;
    }
    if (static_cast<int32_t>(bursts_.size()) >= kMaxBursts) {
        bursts_.erase(bursts_.begin());
    }
    Lcg random(seed_of(block_id, x, y, z));
    Burst burst;
    burst.layer = layer;
    burst.chips.reserve(kChipCount);
    const float centre[3] = {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f,
                             static_cast<float>(z) + 0.5f};
    for (int32_t index = 0; index < kChipCount; ++index) {
        Chip chip;
        // The emission box: even inside the block's own volume, extents 0.45.
        chip.x = centre[0] + random.between(-kEmissionHalf, kEmissionHalf);
        chip.y = centre[1] + random.between(-kEmissionHalf, kEmissionHalf);
        chip.z = centre[2] + random.between(-kEmissionHalf, kEmissionHalf);
        // The spread cone: `cpu_particles_3d.cpp`'s 3D direction, direction +Y, spread 85,
        // flatness 0. Its basis collapses to binormal +Z and normal -X for an upward
        // direction, leaving velocity = speed * (-sin a2, cos a1*cos a2, sin a1*cos a2).
        const float a1 = random.between(-kSpreadDegrees, kSpreadDegrees) *
                         0.017453292519943295f;
        const float a2 = random.between(-kSpreadDegrees, kSpreadDegrees) *
                         0.017453292519943295f;
        const float speed = random.between(kSpeedMin, kSpeedMax);
        chip.vx = -std::sin(a2) * speed;
        chip.vy = std::cos(a1) * std::cos(a2) * speed;
        chip.vz = std::sin(a1) * std::cos(a2) * speed;
        chip.damping = random.between(kDampingMin, kDampingMax);
        chip.scale = random.between(kScaleMin, kScaleMax);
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
            // `cpu_particles_3d.cpp`'s order: the gravity force lands on the velocity, the
            // damping bleeds the speed linearly to a stop, then the position takes the new
            // velocity. A stopped chip stays stopped.
            chip.vy += kGravity * step;
            const float speed = std::sqrt(chip.vx * chip.vx + chip.vy * chip.vy +
                                          chip.vz * chip.vz);
            float kept = speed - chip.damping * step;
            if (kept <= 0.0f) {
                chip.vx = chip.vy = chip.vz = 0.0f;
            } else {
                const float k = kept / speed;
                chip.vx *= k;
                chip.vy *= k;
                chip.vz *= k;
            }
            chip.x += chip.vx * step;
            chip.y += chip.vy * step;
            chip.z += chip.vz * step;
        }
    }
    bursts_.erase(std::remove_if(bursts_.begin(), bursts_.end(),
                                 [](const Burst& burst) { return burst.age >= kChipLifetime; }),
                  bursts_.end());
}

void BreakChips::draw(SkinPass& skins) const {
    for (const Burst& burst : bursts_) {
        const float tv = static_cast<float>(burst.age / kChipLifetime);
        const float curve = shrink_curve(tv);
        for (const Chip& chip : burst.chips) {
            const float half = kChipHalf * curve * chip.scale;
            const farlands::Vec3 corner[8] = {
                {chip.x - half, chip.y - half, chip.z - half},
                {chip.x + half, chip.y - half, chip.z - half},
                {chip.x + half, chip.y - half, chip.z + half},
                {chip.x - half, chip.y - half, chip.z + half},
                {chip.x - half, chip.y + half, chip.z - half},
                {chip.x + half, chip.y + half, chip.z - half},
                {chip.x + half, chip.y + half, chip.z + half},
                {chip.x - half, chip.y + half, chip.z + half},
            };
            for (int32_t face = 0; face < 6; ++face) {
                // The game's own face shade, as the drops' boxes take it: the item shader's
                // continuous normal-based term, and the cell light is the pass's own.
                const float shade = mob_shade::face_shade(
                    farlands::Vec3{kFaceNormals[face][0], kFaceNormals[face][1],
                                   kFaceNormals[face][2]});
                const float colour[3] = {shade, shade, shade};
                skins.add_quad(corner[kFaces[face][0]], corner[kFaces[face][1]],
                               corner[kFaces[face][2]], corner[kFaces[face][3]], kFaceUVs,
                               colour, burst.layer, 1);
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
