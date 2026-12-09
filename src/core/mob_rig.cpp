// The walk cycle: see mob_rig.hpp for where every number comes from.

#include "core/mob_rig.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine {
namespace mob_rig {
namespace {

constexpr double kPi = 3.14159265358979323846;

// The clip's phase: one pass a cycle, at the speed the amount gives it.
double phase(const Swing& swing) noexcept {
    const double cycle = kCycleSeconds * kTickRate;
    return 2.0 * kPi * (swing.run_time * kTickRate) / cycle;
}

double degrees_to_radians(double degrees) noexcept { return degrees * kPi / 180.0; }

} // namespace

double amount_for_speed(double blocks_per_second) noexcept {
    if (!(blocks_per_second > 0.0)) return 0.0;
    return std::clamp(blocks_per_second / kFullSwingSpeed, 0.0, 1.0);
}

double ease(double amount, double target, double delta) noexcept {
    if (delta <= 0.0) return amount;
    const double ticks = delta * kTickRate;
    const double next = amount + (target - amount) * (1.0 - std::pow(1.0 - kSwingEase, ticks));
    // The game's own floor: under two thousandths the walk is off, so a body at rest is exactly at
    // rest rather than creeping toward it forever.
    return next < 0.002 ? 0.0 : next;
}

void advance(Swing& swing, double target, double delta) noexcept {
    swing.amount = ease(swing.amount, std::clamp(target, 0.0, 1.0), delta);
    // The clock runs with the amount: the game's clip is played at `amount` times its own rate, so
    // a half walk takes twice as long for the same stride.
    swing.run_time += delta * swing.amount;
}

double leg_angle(const Swing& swing) noexcept {
    return degrees_to_radians(kLegSwingDegrees) * swing.amount * std::cos(phase(swing));
}

double arm_angle(const Swing& swing) noexcept {
    return degrees_to_radians(kArmSwingDegrees) * swing.amount * std::cos(phase(swing));
}

TurnedYZ turn_about_x(float y, float z, float joint_y, float joint_z, double angle) noexcept {
    const double s = std::sin(angle);
    const double c = std::cos(angle);
    const double dy = static_cast<double>(y) - joint_y;
    const double dz = static_cast<double>(z) - joint_z;
    TurnedYZ turned;
    turned.y = static_cast<float>(static_cast<double>(joint_y) + dy * c - dz * s);
    turned.z = static_cast<float>(static_cast<double>(joint_z) + dy * s + dz * c);
    return turned;
}

} // namespace mob_rig
} // namespace VoxelEngine
