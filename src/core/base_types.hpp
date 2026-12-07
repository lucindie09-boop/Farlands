#pragma once

// The types the core needs from the engine, written down once and without it.
//
// The direction of travel is godot::Vector3 -> farlands::Vec3 in `src/core`,
// `src/mesh`, `src/lod`, `src/world` and the rest of the coupled set, so that a
// piece of the engine can be built, tested and read without a Godot header. They
// are deliberately the smallest shapes that carry the same meaning:
//
//   Vec3       float x, y, z            godot::Vector3
//   Quat       float x, y, z, w         godot::Quaternion (same order, same maths)
//   Transform  origin, rotation, scale  godot::Transform3D, minus the reflection
//   Color      float r, g, b, a         godot::Color, linear, no sRGB conversion
//
// Two rules that keep the swap mechanical: the fields are PUBLIC and named as the
// engine names them (so `v.x` reads the same on both sides), and every operation
// here is the one the engine's does, including the sign conventions -- a dot
// product, a cross product and a quaternion rotation must not be re-derived by
// whoever does the next file.
//
// Nothing here includes a Godot header, and nothing here allocates beyond the
// strings. It compiles into the test binary, the fuzz harnesses and Godot alike.

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace farlands {

// ---------------------------------------------------------------------------
// Vectors and transforms
// ---------------------------------------------------------------------------

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float px, float py, float pz) : x(px), y(py), z(pz) {}

    [[nodiscard]] float dot(Vec3 other) const { return x * other.x + y * other.y + z * other.z; }

    [[nodiscard]] Vec3 cross(Vec3 other) const {
        return Vec3{y * other.z - z * other.y, z * other.x - x * other.z,
                    x * other.y - y * other.x};
    }

    [[nodiscard]] float length_squared() const { return dot(*this); }
    [[nodiscard]] float length() const { return std::sqrt(length_squared()); }

    // Zero-length input returns the vector unchanged rather than a NaN: a
    // normalize of a degenerate basis is a bug to see, not to hide in a NaN that
    // propagates into a transform and a frame later.
    [[nodiscard]] Vec3 normalized() const {
        const float len = length();
        return len > 0.0f ? Vec3{x / len, y / len, z / len} : *this;
    }
};

[[nodiscard]] inline Vec3 operator+(Vec3 a, Vec3 b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] inline Vec3 operator-(Vec3 a, Vec3 b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] inline Vec3 operator-(Vec3 a) { return Vec3{-a.x, -a.y, -a.z}; }
[[nodiscard]] inline Vec3 operator*(Vec3 a, float s) { return Vec3{a.x * s, a.y * s, a.z * s}; }
[[nodiscard]] inline Vec3 operator*(float s, Vec3 a) { return a * s; }
inline Vec3& operator+=(Vec3& a, Vec3 b) {
    a = a + b;
    return a;
}
[[nodiscard]] inline bool operator==(Vec3 a, Vec3 b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

// Same field order and the same 21-operation convention as godot::Quaternion:
// (x, y, z) is the axis times sin(angle/2), w is cos(angle/2).
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float px, float py) : x(px), y(py) {}

    [[nodiscard]] float dot(Vec2 other) const { return x * other.x + y * other.y; }
    [[nodiscard]] float length_squared() const { return dot(*this); }

    [[nodiscard]] Vec2 operator-(Vec2 other) const { return Vec2{x - other.x, y - other.y}; }
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    [[nodiscard]] static Quat from_axis_angle(Vec3 axis, float radians) {
        const Vec3 unit = axis.normalized();
        const float half = radians * 0.5f;
        const float s = std::sin(half);
        return Quat{unit.x * s, unit.y * s, unit.z * s, std::cos(half)};
    }

    [[nodiscard]] Quat inverse() const {
        const float norm = x * x + y * y + z * z + w * w;
        if (norm <= 0.0f) return Quat{};
        const float inv = 1.0f / norm;
        return Quat{-x * inv, -y * inv, -z * inv, w * inv};
    }

    // Rotates a vector: v' = q * v * q^-1, written out so it costs no temporaries
    // and agrees with the engine's `xform` to the last bit of a float.
    [[nodiscard]] Vec3 rotate(Vec3 v) const {
        const Vec3 qv{x, y, z};
        const Vec3 t = qv.cross(v) * 2.0f;
        return v + t * w + qv.cross(t);
    }
};

struct Transform {
    Vec3 origin;
    Quat rotation;
    Vec3 scale{1.0f, 1.0f, 1.0f};

    // scale, then rotate, then translate -- godot::Transform3D::xform's order.
    [[nodiscard]] Vec3 xform(Vec3 v) const {
        return origin + rotation.rotate(Vec3{v.x * scale.x, v.y * scale.y, v.z * scale.z});
    }
};

// ---------------------------------------------------------------------------
// Colour
// ---------------------------------------------------------------------------

// Linear, 0..1 per channel, no colour-space conversion. The engine's Color has a
// heap-free POD representation too, which is why this one is copyable and trivial.
struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;

    [[nodiscard]] static constexpr Color rgb8(uint32_t packed, float alpha = 1.0f) {
        return Color{float((packed >> 16) & 0xFF) / 255.0f, float((packed >> 8) & 0xFF) / 255.0f,
                     float(packed & 0xFF) / 255.0f, alpha};
    }
};

// A plane and an axis-aligned box: what frustum culling needs, in the engine's own
// field names (a plane's distance is `d`, as godot::Plane has it). The constructors
// exist so a caller converting from the engine writes `Plane(normal, d)` in place
// of `godot::Plane(normal, d)` and nothing else moves.
struct Plane {
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float d = 0.0f;

    constexpr Plane() = default;
    constexpr Plane(Vec3 n, float distance) : normal(n), d(distance) {}

    [[nodiscard]] float distance_to(Vec3 point) const { return normal.dot(point) - d; }

    // godot::Plane's unary minus negates both halves, which is what turns an
    // outward-facing camera plane into the inward one this tree tests against.
    [[nodiscard]] Plane operator-() const { return Plane{-normal, -d}; }
};

struct Aabb {
    Vec3 position;
    Vec3 size;

    constexpr Aabb() = default;
    constexpr Aabb(Vec3 origin, Vec3 extent) : position(origin), size(extent) {}

    [[nodiscard]] Vec3 get_center() const { return position + size * 0.5f; }
};

// ---------------------------------------------------------------------------
// Strings and formatting
// ---------------------------------------------------------------------------

// The core keeps std::string: the engine's String is 32-bit code points and a
// conversion at every boundary is the coupling this header exists to remove.
using String = std::string;
using StringView = std::string_view;

// printf-shaped, because every format string in the tree already is one and
// std::format is not in the compiler set this builds with.
[[nodiscard]] inline String format(const char* fmt, ...) {
    char stack[256];
    va_list args;
    va_start(args, fmt);
    const int needed = std::vsnprintf(stack, sizeof(stack), fmt, args);
    va_end(args);
    if (needed < 0) return String();
    if (needed < static_cast<int>(sizeof(stack))) return String(stack, static_cast<size_t>(needed));

    String out(static_cast<size_t>(needed), '\0');
    va_start(args, fmt);
    std::vsnprintf(out.data(), out.size() + 1, fmt, args);
    va_end(args);
    return out;
}

// ---------------------------------------------------------------------------
// Random numbers
// ---------------------------------------------------------------------------

// xorshift64*: one state word, no godot::RandomNumberGenerator, and the same
// sequence for the same seed on every platform -- which is what makes a probe's
// hash reproducible. Seeded 0 is remapped, because a zero state is a fixed point.
struct Rng {
    uint64_t state = 0x9E3779B97F4A7C15ull;

    void seed(uint64_t value) { state = value == 0 ? 0x9E3779B97F4A7C15ull : value; }

    [[nodiscard]] uint64_t next_u64() {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        return state * 0x2545F4914F6CDD1Dull;
    }

    [[nodiscard]] uint32_t next_u32() { return static_cast<uint32_t>(next_u64() >> 32); }

    // [0, 1)
    [[nodiscard]] float next_float() { return float(next_u32() >> 8) / float(1u << 24); }

    // [0, bound) for a positive bound; 0 for a bound of 0 or less.
    [[nodiscard]] uint32_t range(uint32_t bound) {
        return bound == 0 ? 0u : static_cast<uint32_t>((uint64_t(next_u32()) * bound) >> 32);
    }
};

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------

// The core says what happened; the host decides where it goes. Two hooks, because
// the tree has exactly two needs: a level-prefixed line for the log, and a place
// for a subsystem to speak once about a bad data file.
enum class LogLevel : uint8_t { kDebug, kInfo, kWarning, kError };

class LogSink {
public:
    virtual ~LogSink() = default;
    virtual void write(LogLevel level, StringView line) = 0;
};

class NullLogSink final : public LogSink {
public:
    void write(LogLevel, StringView) override {}
};

// Never null: a default sink drops its input until a host installs one, so core
// code may log without knowing whether anything is listening. The static holds a
// POINTER, not a godot-cpp type, which is the rule that keeps a DLL-load crash out
// of this file.
inline LogSink* null_sink_ptr() {
    static NullLogSink dropper;
    return &dropper;
}

inline LogSink*& log_sink() {
    static LogSink* sink = nullptr;
    if (sink == nullptr) sink = null_sink_ptr();
    return sink;
}

inline void install_log_sink(LogSink* sink) {
    log_sink() = sink != nullptr ? sink : null_sink_ptr();
}

[[nodiscard]] inline LogSink* active_log_sink() { return log_sink(); }

} // namespace farlands
