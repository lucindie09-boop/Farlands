// A mob's body turn and head look. See vk_mobs_head.hpp for the rule and where its numbers came
// from; this file is the arithmetic.

#include "tools/vk/vk_mobs_head.hpp"

#include <cmath>

namespace vk1 {
namespace detail {
namespace mob_head {
namespace {

constexpr double kPi = 3.14159265358979323846;

} // namespace

double yaw_to(const farlands::Vec3& from, const farlands::Vec3& look) noexcept {
    const double dx = static_cast<double>(look.x) - static_cast<double>(from.x);
    const double dz = static_cast<double>(look.z) - static_cast<double>(from.z);
    if (std::fabs(dx) < 1.0e-6 && std::fabs(dz) < 1.0e-6) return 0.0;
    // The model's front is -Z, and this is the SAME convention the body's sim is given
    // (`vk_mobs_drive.cpp`: `input.yaw = atan2(wish.x, -wish.z)`), so a part and the movement can
    // never disagree about which way the body faces. A target straight ahead is 0 and one to the
    // model's right (its +X) is +pi/2, which `turn_yaw` maps the front onto.
    return std::atan2(dx, -dz);
}

double pitch_to(const farlands::Vec3& from, const farlands::Vec3& look) noexcept {
    const double dx = static_cast<double>(look.x) - static_cast<double>(from.x);
    const double dy = static_cast<double>(look.y) - static_cast<double>(from.y);
    const double dz = static_cast<double>(look.z) - static_cast<double>(from.z);
    const double flat = std::hypot(dx, dz);
    if (flat < 1.0e-6 && std::fabs(dy) < 1.0e-6) return 0.0;
    return std::atan2(dy, flat);
}

double shortest_arc(double from, double to) noexcept {
    double delta = std::fmod(to - from + kPi, 2.0 * kPi);
    if (delta < 0.0) delta += 2.0 * kPi;
    return delta - kPi;
}

double step_toward(double current, double want, double per_tick) noexcept {
    const double delta = shortest_arc(current, want);
    if (std::fabs(delta) <= per_tick) return want;
    return current + (delta > 0.0 ? per_tick : -per_tick);
}

bool is_head_part(const std::string& name) noexcept {
    // The goblin's file names the head and then its four features separately (`Goblin.obj`:
    // head, ear, ear, chin, nose, nose). A part that is not one of those turns with the body only.
    return name == "head" || name == "ear" || name == "chin" || name == "nose" ||
           name == "hat" || name == "jaw";
}

farlands::Vec3 turn_yaw(const farlands::Vec3& point, double yaw) noexcept {
    if (yaw == 0.0) return point;
    // A positive yaw turns the model's front (-Z) toward its own +X, which is the sim's own yaw.
    const double c = std::cos(yaw);
    const double s = std::sin(yaw);
    return farlands::Vec3{static_cast<float>(static_cast<double>(point.x) * c -
                                             static_cast<double>(point.z) * s),
                          point.y,
                          static_cast<float>(static_cast<double>(point.x) * s +
                                             static_cast<double>(point.z) * c)};
}

farlands::Vec3 turn_yaw_about(const farlands::Vec3& point, double yaw,
                              const farlands::Vec3& joint) noexcept {
    if (yaw == 0.0) return point;
    const farlands::Vec3 offset{point.x - joint.x, point.y - joint.y, point.z - joint.z};
    const farlands::Vec3 turned = turn_yaw(offset, yaw);
    return farlands::Vec3{joint.x + turned.x, joint.y + turned.y, joint.z + turned.z};
}

farlands::Vec3 turn_pitch_about(const farlands::Vec3& point, double pitch,
                                const farlands::Vec3& joint) noexcept {
    if (pitch == 0.0) return point;
    // About the model's right (X): a positive pitch lifts the front, which is -Z, so it moves -Z
    // toward -Y... the sign is the limb swing's own (`mob_rig::turn_about_x`), and a head looking
    // UP has to end up above the neck, so the front goes up: y = y cos - z sin, z = y sin + z cos
    // with the model's front at -Z gives an upward front for a positive angle.
    const double c = std::cos(pitch);
    const double s = std::sin(pitch);
    const double y = static_cast<double>(point.y) - static_cast<double>(joint.y);
    const double z = static_cast<double>(point.z) - static_cast<double>(joint.z);
    return farlands::Vec3{point.x,
                          static_cast<float>(static_cast<double>(joint.y) + y * c - z * s),
                          static_cast<float>(static_cast<double>(joint.z) + y * s + z * c)};
}

} // namespace mob_head
} // namespace detail
} // namespace vk1
