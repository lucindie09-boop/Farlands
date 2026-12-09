// The dropped item's life after it lands: see core/item_drop_life.hpp. The arithmetic is the
// game's own, moved from `godot_bindings/dropped_items_merge.cpp` and `dropped_items.cpp`
// with no change of order, floor or constant, so that a pile merges, flies and fades the same
// way in either renderer.

#include "core/item_drop_life.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine {
namespace item_body {
namespace {

float dmax(float a, float b) { return a > b ? a : b; }

} // namespace

bool can_merge(const Pile& a, const Pile& b) {
    if (a.block_id != b.block_id) {
        return false;
    }
    if (a.count + b.count > kMaxStack) {
        return false;
    }
    // The slack beyond the two boxes' own halves, per axis: two heaps meet where they nearly
    // touch, not where their centres do.
    const float gap_x = dmax(std::fabs(a.position.x - b.position.x) - a.half.x - b.half.x, 0.0f);
    const float gap_z = dmax(std::fabs(a.position.z - b.position.z) - a.half.z - b.half.z, 0.0f);
    if (std::sqrt(gap_x * gap_x + gap_z * gap_z) > kMergeGap) {
        return false;
    }
    const float gap_y = dmax(std::fabs(a.position.y - b.position.y) - a.half.y - b.half.y, 0.0f);
    return gap_y <= kMergeDropGap;
}

bool is_more(const Pile& a, const Pile& b) {
    if (a.count != b.count) {
        return a.count > b.count;
    }
    return a.age > b.age;
}

Motion merge_motion(const Pile& survivor, const Pile& joining) {
    Motion motion;
    motion.velocity = survivor.velocity;
    motion.spin = survivor.spin;
    const float speed_a = static_cast<float>(std::sqrt(survivor.velocity.x * survivor.velocity.x +
                                                       survivor.velocity.y * survivor.velocity.y +
                                                       survivor.velocity.z * survivor.velocity.z));
    const float speed_b = static_cast<float>(std::sqrt(joining.velocity.x * joining.velocity.x +
                                                       joining.velocity.y * joining.velocity.y +
                                                       joining.velocity.z * joining.velocity.z));
    const bool a_moving = speed_a > kMergeStillSpeed;
    const bool b_moving = speed_b > kMergeStillSpeed;
    if (a_moving && b_moving) {
        const float weight_a = static_cast<float>(survivor.count);
        const float weight_b = static_cast<float>(joining.count);
        const float total = weight_a + weight_b;
        motion.velocity = farlands::Vec3{(survivor.velocity.x * weight_a + joining.velocity.x * weight_b) / total,
                                         (survivor.velocity.y * weight_a + joining.velocity.y * weight_b) / total,
                                         (survivor.velocity.z * weight_a + joining.velocity.z * weight_b) / total};
        motion.spin = farlands::Vec3{(survivor.spin.x * weight_a + joining.spin.x * weight_b) / total,
                                     (survivor.spin.y * weight_a + joining.spin.y * weight_b) / total,
                                     (survivor.spin.z * weight_a + joining.spin.z * weight_b) / total};
    } else if (b_moving) {
        motion.velocity = joining.velocity;
        motion.spin = joining.spin;
    }
    return motion;
}

double merged_age(const Pile& a, const Pile& b) { return a.age < b.age ? a.age : b.age; }

float flight_progress(const Flight& flight, float delta) {
    const float step = delta / (kCollectTime > 0.001f ? kCollectTime : 0.001f);
    return std::min(flight.t + step, 1.0f);
}

farlands::Vec3 collect_target(const farlands::Vec3& feet) {
    return farlands::Vec3{feet.x, feet.y + kCollectHeight, feet.z};
}

farlands::Vec3 flight_position(const Flight& flight, float t) {
    const float e = 1.0f - std::pow(1.0f - t, 3.0f);
    const farlands::Vec3 control{(flight.from.x + flight.to.x) * 0.5f,
                                 (flight.from.y + flight.to.y) * 0.5f + kCollectLift,
                                 (flight.from.z + flight.to.z) * 0.5f};
    // from -> control -> to, twice lerped by the same eased clock: one quadratic, no matrix.
    const farlands::Vec3 a{flight.from.x + (control.x - flight.from.x) * e,
                           flight.from.y + (control.y - flight.from.y) * e,
                           flight.from.z + (control.z - flight.from.z) * e};
    const farlands::Vec3 b{control.x + (flight.to.x - control.x) * e,
                           control.y + (flight.to.y - control.y) * e,
                           control.z + (flight.to.z - control.z) * e};
    return farlands::Vec3{a.x + (b.x - a.x) * e, a.y + (b.y - a.y) * e, a.z + (b.z - a.z) * e};
}

float flight_scale(const Flight& flight, float t) {
    const float e = 1.0f - std::pow(1.0f - t, 3.0f);
    return flight.scale * (1.0f + (kCollectShrink - 1.0f) * e);
}

float fade_of(double age) {
    const double left = kLifetime - age;
    if (left >= kFadeTime) {
        return 1.0f;
    }
    if (left <= 0.0) {
        return 0.0f;
    }
    return static_cast<float>(left / kFadeTime);
}

bool expired(double age) { return age >= kLifetime; }

} // namespace item_body
} // namespace VoxelEngine
