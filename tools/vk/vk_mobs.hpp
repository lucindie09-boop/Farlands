#ifndef FARLANDS_VK_MOBS_HPP
#define FARLANDS_VK_MOBS_HPP

// -----------------------------------------------------------------------------
// V1's mob bodies: the game's own `PlayerSim`, the game's own mob data, the game's own model.
//
// A goblin is not a second mover: `data/mobs.json`'s numbers go into a `PlayerSim` (its height,
// step height, fall distances, armor and knockback resistance) and its pace is `core/mob_pace.*`,
// the rule the goblin node reads. Only the wish direction comes from here, because a route and a
// policy are not ported yet. The walk is `core/mob_rig.*`: the game's own amount, ease, cycle and
// the 80/57 degrees vanilla swings, bent about each limb's own joint, because V1 has no
// AnimationTree to blend a clip with.
//
// The body is `assets/models/Goblin.obj`, read by `core/obj_model.*` and drawn as its own
// triangles -- eleven parts, 90 of them -- through the overlay's flat-shaded pipeline, because
// that is the one V1 already has for world-space geometry that is not a chunk. What is missing is
// the rig: the parts are drawn in the pose the file stores, so the body is a body standing still,
// not one walking. `.mtl` is not read either, so each part takes a tint from its place in the
// file and its faces are lit by one fixed light.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "core/mob_attributes.hpp"
#include "core/mob_rig.hpp"
#include "core/obj_model.hpp"
#include "engine/player_controller.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace VoxelEngine {
class CollisionResolver;
}

namespace vk1 {

class Overlay;

namespace detail {

class Mobs {
public:
    // Reads `data/mobs.json` and `data/behaviors.json` through the game's own two-file loader and
    // `assets/models/Goblin.obj` through the core's reader, so a mob V1 walks is the mob the game
    // describes and the body it draws is the file the game imports. False with a printed reason
    // when a file is missing or does not parse; a silent fallback is the failure this exists to
    // catch.
    bool load();

    // One frame. The first call puts `name`'s body on the ground beside `eye`, once the world has
    // settled; after that every body walks `wish` (a flat direction) with its own pace.
    void drive(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
               const farlands::Vec3& eye, const farlands::Vec3& wish, double delta,
               bool world_settled, const std::string& name);

    // Every body's parts as triangles in world space, back to front so a near part is drawn over
    // a far one (the overlay's pipeline tests depth but does not write it). Call before
    // `Overlay::draw_frame`.
    void draw_parts(Overlay& overlay, const farlands::Vec3& eye) const;

    [[nodiscard]] bool empty() const { return bodies_.empty(); }
    void print_summary() const;

    // What the model came out as, for the run's own line: a body whose file lost its parts would
    // otherwise look like a thin thing nobody could see.
    [[nodiscard]] size_t part_count() const { return model_.parts.size(); }
    [[nodiscard]] size_t triangle_count() const { return model_.triangle_count(); }

private:
    struct Body {
        std::string name;
        VoxelEngine::PlayerSim sim;
        const VoxelEngine::MobAttributes* attributes = nullptr;
        farlands::Vec3 spawn{};
        // How far it is from where it was put, on the ground plane.
        double walked = 0.0;
        // The walk: how much of it is on, and how far into the cycle the limbs are.
        VoxelEngine::mob_rig::Swing swing;
        double speed = 0.0;  // blocks a second, this frame's own
        bool reported = false;
    };

    std::vector<std::unique_ptr<Body>> bodies_;
    VoxelEngine::obj::Model model_;
    bool loaded_ = false;
    bool model_loaded_ = false;
    // A name the file does not hold is said once: the frame loop would otherwise repeat it.
    bool missing_reported_ = false;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOBS_HPP
