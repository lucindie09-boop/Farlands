#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_INTERNAL_HPP

// Small shared helpers for the goblin port: the arithmetic GDScript's global functions gave the
// script, in the same order and the same widths. The port is a transliteration, so `wrapf`,
// `floori` and the "no target" vector have to behave exactly as they did.
//
// Nothing here holds a godot-cpp object at namespace scope: `Vector3` is returned by value and the
// constants are plain doubles.

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cmath>
#include <limits>

#include "godot_bindings/goblin_config.hpp"

namespace goblin {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTau = 6.28318530717958647692;

// `Vector3.INF`: the "there is no target" point the script compares with `==`. It is a real
// infinity in every component, not a large number -- the property getter hands it back to probes
// that compare against GDScript's own `Vector3.INF`.
inline godot::Vector3 inf() {
    constexpr godot::real_t kNone = std::numeric_limits<godot::real_t>::infinity();
    return godot::Vector3(kNone, kNone, kNone);
}

inline bool is_inf(const godot::Vector3& v) {
    return std::isinf(static_cast<double>(v.x));
}

// `Math::wrapf(value, min, max)`: the value brought back into [min, max) by a floor, not a loop.
inline double wrapf(double value, double min, double max) {
    const double range = max - min;
    return value - (range * std::floor((value - min) / range));
}

// `floori(x)`: int(floor(x)), as the script's cell arithmetic uses it.
inline int32_t floori(double v) {
    return static_cast<int32_t>(std::floor(v));
}

// The yaw that maps the model's -Z onto `dir`, the expression the script writes everywhere.
inline double yaw_of(const godot::Vector3& dir) {
    return std::atan2(static_cast<double>(-dir.x), static_cast<double>(-dir.z));
}

inline double flat_length(const godot::Vector3& a, const godot::Vector3& b) {
    const double dx = static_cast<double>(a.x) - static_cast<double>(b.x);
    const double dz = static_cast<double>(a.z) - static_cast<double>(b.z);
    return std::sqrt(dx * dx + dz * dz);
}

inline double now_usec() {
    return static_cast<double>(godot::Time::get_singleton()->get_ticks_usec());
}

inline int64_t physics_frames() {
    return static_cast<int64_t>(godot::Engine::get_singleton()->get_physics_frames());
}

} // namespace goblin

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_INTERNAL_HPP
