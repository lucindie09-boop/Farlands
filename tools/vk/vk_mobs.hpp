#ifndef FARLANDS_VK_MOBS_HPP
#define FARLANDS_VK_MOBS_HPP

// -----------------------------------------------------------------------------
// V1's mob bodies: the game's own `PlayerSim`, the game's own mob data.
//
// The first half of step 5's larger half. A goblin is not a second mover: `data/mobs.json`'s
// numbers go into a `PlayerSim` (its own height, step height, fall distances, armor and knockback
// resistance) and its pace is `core/mob_pace.*`, which is the rule the goblin node reads. Only the
// wish direction comes from here, because a route and a policy are not ported yet.
//
// What is NOT here: the model. A goblin is `assets/models/Goblin.obj`, and V1 has no OBJ reader,
// so the body is drawn as a rectangle the size of its own box -- a proxy that shows where the body
// is, not what it looks like. The numbers below are the ones that prove the movement.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "core/mob_attributes.hpp"
#include "engine/player_controller.hpp"
#include "tools/vk/vk_ui.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

namespace VoxelEngine {
class CollisionResolver;
}

namespace vk1 {
namespace detail {

class Mobs {
public:
    // Reads `data/mobs.json` and `data/behaviors.json` through the game's own two-file loader, so
    // a mob V1 walks is the mob the game describes. False when either file is missing or does not
    // parse; the reason is printed, because a silent fallback to defaults is the failure this is
    // meant to catch.
    bool load();

    // One frame. The first call puts `name`'s body on the ground beside `eye`, once the world has
    // settled; after that every body walks `wish` (a flat direction) with its own pace.
    void drive(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
               const farlands::Vec3& eye, const farlands::Vec3& wish, double delta,
               bool world_settled, const std::string& name);

    // Each body as a rectangle of its own box size, projected into the frame. Returns how many
    // were drawn.
    int32_t draw(UiRenderer& ui, VkExtent2D extent, const float view_projection[16]) const;

    [[nodiscard]] bool empty() const { return bodies_.empty(); }
    void print_summary() const;

private:
    struct Body {
        std::string name;
        VoxelEngine::PlayerSim sim;
        const VoxelEngine::MobAttributes* attributes = nullptr;
        farlands::Vec3 spawn{};
        // Blocks walked on the ground, along the wish: the number that says the sim moved it.
        double walked = 0.0;
        bool reported = false;
    };

    std::vector<std::unique_ptr<Body>> bodies_;
    bool loaded_ = false;
    // A name the file does not hold is said once: the frame loop would otherwise repeat it.
    bool missing_reported_ = false;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOBS_HPP
