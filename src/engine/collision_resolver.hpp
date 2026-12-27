#ifndef FARLANDS_COLLISION_RESOLVER_HPP
#define FARLANDS_COLLISION_RESOLVER_HPP

// Engine-free: the vectors, boxes and the rotation matrix come from
// `core/base_types.hpp`, so the resolver builds and is tested without an engine. The
// conversion from the client's types happens at the boundary, not here.

#include "core/base_types.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace VoxelEngine {

class ChunkMap;

class CollisionResolver {
public:
    struct CollisionResult {
        farlands::Vec3 position;
        bool collided_x = false;
        bool collided_y = false;
        bool collided_z = false;
        bool on_floor = false;
        bool stepped_up = false;
    };

    explicit CollisionResolver(ChunkMap* cm) : chunk_map_(cm) {}

    CollisionResult resolve(const farlands::Vec3& position,
                            const farlands::Vec3& motion,
                            const farlands::Vec3& size,
                            float step_height = 0.0f) const;
    bool is_aabb_solid(const farlands::Aabb& aabb) const;
    bool is_aabb_solid_fast(const farlands::Aabb& aabb) const;

    // A point of a TURNED body's contact with the world: where it touches, which
    // way that cell pushes it, and how deep it is.
    struct PointContact {
        farlands::Vec3 point;
        farlands::Vec3 normal;
        float depth = 0.0f;
    };

    // Every point of `points` that is inside solid geometry, as one contact each.
    // These are the points a solver takes its torque from -- the velocity of the
    // material point that touched is what makes a body turn, and a sweep's "which
    // axis hit" cannot say that.
    std::vector<PointContact> contacts_for_points(const farlands::Vec3* points, size_t count,
                                                  float radius) const;

    // How deep a turned body is inside the world, with the normal that pushes it
    // out. An EXACT convex test, so it holds along an edge as well as at a corner:
    // sampled points cannot promise that, and a block can sit between two samples
    // and be passed straight through. This is the guard that keeps a body out of
    // the world; the point contacts above are what turn it.
    //
    // The body is a SET of boxes, not one: a stair is two boxes and a fence five,
    // and a body collided as the single box around them is a stair that collides
    // as a full block. Each box's offset is in the body's own space, from its
    // origin, and the rotation is shared.
    struct TurnedContact {
        bool into = false;
        farlands::Vec3 normal;
        float depth = 0.0f;
    };
    TurnedContact turned_boxes_contact(const farlands::Vec3& centre,
                                       const std::vector<farlands::Vec3>& offsets,
                                       const std::vector<farlands::Vec3>& halves,
                                       const farlands::Mat3& basis) const;
    TurnedContact turned_boxes_contact_fast(const farlands::Vec3& centre,
                                            const std::vector<farlands::Vec3>& offsets,
                                            const std::vector<farlands::Vec3>& halves,
                                            const farlands::Mat3& basis) const;

    // True when the cell stops a body. Liquids are NOT solid (see BlockType::stops_bodies).
    bool is_solid_at(int32_t wx, int32_t wy, int32_t wz) const;
    // True when the cell is a full solid cube — the shape that suffocates a body
    // whose head is inside it. A slab, a stair or a liquid is not one: the head
    // sits in the empty part of the cell, which is how the vanilla normal-cube
    // test sees it too.
    bool is_suffocating_at(int32_t wx, int32_t wy, int32_t wz) const;
    // True when the cell holds a liquid, whatever state it is drawn in.
    bool is_liquid_at(int32_t wx, int32_t wy, int32_t wz) const;
    float get_slipperiness_at(int32_t wx, int32_t wy, int32_t wz) const;
    // The largest contact damage among the cells `aabb` overlaps, in half-hearts
    // per contact tick (block_definitions.json "contact_damage"; 0 = harmless).
    // A body only touching a cell's face does not overlap it, so standing on top
    // of a cactus is safe while pressing into its side is not.
    int contact_damage_for_aabb(const farlands::Aabb& aabb) const;

private:
    int contact_damage_for_aabb_fast(const farlands::Aabb& aabb) const;
    ChunkMap* chunk_map_;
};

} // namespace VoxelEngine
#endif
