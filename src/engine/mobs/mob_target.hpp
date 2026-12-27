#ifndef FARLANDS_MOB_TARGET_HPP
#define FARLANDS_MOB_TARGET_HPP

// -----------------------------------------------------------------------------
// The body a mob can notice, chase and hurt.
//
// `MobSim` asks this interface and never knows which side of the wire answered:
// the client's `PlayerBody` is the implementation today, and a remote body is the
// same shape of answer later. Everything the sim needs is here -- where the body
// stands, whether it is alive, what a blow costs it, and the push the crowd solve
// hands back -- and nothing a renderer owns.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

namespace VoxelEngine {

class MobTarget {
public:
    virtual ~MobTarget() = default;

    // The body's feet in world blocks.
    [[nodiscard]] virtual farlands::Vec3 position() const = 0;
    // Whether the body has been put down in the world at all.
    [[nodiscard]] virtual bool spawned() const = 0;
    // Health in the body's own units is the implementation's business; `dead` is
    // the only answer the sim branches on.
    [[nodiscard]] virtual bool dead() const = 0;
    // Half-hearts left, for the trace's line.
    [[nodiscard]] virtual int32_t health() const = 0;
    // One mob blow landed: `half_hearts` through the target's own hurt window and
    // armor. Returns what the health actually lost -- 0 for a refused hit.
    virtual int32_t mob_hit(float half_hearts, const farlands::Vec3& attacker) = 0;
    // A body pressed against this one adds velocity: the target's half of the
    // mutual push-apart (`engine/entity_push.hpp`).
    virtual void push(const farlands::Vec3& velocity) = 0;
};

} // namespace VoxelEngine

#endif // FARLANDS_MOB_TARGET_HPP
