#include "core/base_types.hpp"

#include "doctest.h"

#include <cmath>

using farlands::Color;
using farlands::format;
using farlands::LogLevel;
using farlands::LogSink;
using farlands::Quat;
using farlands::Rng;
using farlands::String;
using farlands::Transform;
using farlands::Vec3;

namespace {

bool close(float a, float b) { return std::fabs(a - b) < 1e-5f; }

struct RecordingSink final : LogSink {
    int lines = 0;
    LogLevel last = LogLevel::kDebug;
    String last_line;

    void write(LogLevel level, farlands::StringView line) override {
        ++lines;
        last = level;
        last_line = String(line);
    }
};

} // namespace

TEST_CASE("base types: vector maths matches the engine's") {
    const Vec3 a{1.0f, 2.0f, 3.0f};
    const Vec3 b{4.0f, 5.0f, 6.0f};

    CHECK(close(a.dot(b), 32.0f));
    const Vec3 c = a.cross(b);
    CHECK(close(c.x, -3.0f));
    CHECK(close(c.y, 6.0f));
    CHECK(close(c.z, -3.0f));
    CHECK(close(a.length(), std::sqrt(14.0f)));

    // A degenerate normalize returns its input rather than a NaN.
    const Vec3 zero{0.0f, 0.0f, 0.0f};
    CHECK(zero.normalized() == zero);
    const Vec3 unit = Vec3{3.0f, 0.0f, 0.0f}.normalized();
    CHECK(close(unit.x, 1.0f));
    CHECK(close(unit.length(), 1.0f));
}

TEST_CASE("base types: a quaternion rotates the way the engine's does") {
    // 90 degrees about +Z takes +X to +Y.
    const Quat quarter = Quat::from_axis_angle(Vec3{0.0f, 0.0f, 1.0f}, 1.5707963f);
    const Vec3 turned = quarter.rotate(Vec3{1.0f, 0.0f, 0.0f});
    CHECK(close(turned.x, 0.0f));
    CHECK(close(turned.y, 1.0f));
    CHECK(close(turned.z, 0.0f));

    // Inverse undoes it, and (x, y, z, w) is the axis-angle convention.
    const Vec3 back = quarter.inverse().rotate(turned);
    CHECK(close(back.x, 1.0f));
    CHECK(close(quarter.w, std::cos(0.78539815f)));

    // A rotation leaves length alone.
    const Vec3 v{1.0f, 2.0f, 3.0f};
    CHECK(close(quarter.rotate(v).length(), v.length()));
}

TEST_CASE("base types: a transform scales, then rotates, then translates") {
    Transform t;
    t.origin = Vec3{10.0f, 0.0f, 0.0f};
    t.rotation = Quat::from_axis_angle(Vec3{0.0f, 0.0f, 1.0f}, 1.5707963f);
    t.scale = Vec3{2.0f, 2.0f, 2.0f};

    // (1,0,0) -> scaled to (2,0,0) -> rotated to (0,2,0) -> translated to (10,2,0).
    const Vec3 out = t.xform(Vec3{1.0f, 0.0f, 0.0f});
    CHECK(close(out.x, 10.0f));
    CHECK(close(out.y, 2.0f));
    CHECK(close(out.z, 0.0f));
}

TEST_CASE("base types: the rng is reproducible and never a fixed point") {
    Rng a;
    Rng b;
    a.seed(12345);
    b.seed(12345);

    bool same = true;
    for (int i = 0; i < 32; ++i) {
        if (a.next_u64() != b.next_u64()) same = false;
    }
    CHECK(same);

    // Different seeds give different sequences.
    Rng c;
    c.seed(12346);
    Rng d;
    d.seed(12345);
    CHECK(c.next_u64() != d.next_u64());

    // Seed 0 is remapped, so the sequence is not all zeroes.
    Rng zero_seeded;
    zero_seeded.seed(0);
    bool all_zero = true;
    for (int i = 0; i < 8; ++i) {
        if (zero_seeded.next_u64() != 0) all_zero = false;
    }
    CHECK_FALSE(all_zero);

    // range() stays inside its bound, including the degenerate one.
    Rng r;
    r.seed(7);
    bool in_bounds = true;
    for (int i = 0; i < 4096; ++i) {
        if (r.range(10) >= 10) in_bounds = false;
        if (r.next_float() < 0.0f || r.next_float() >= 1.0f) in_bounds = false;
    }
    CHECK(in_bounds);
    CHECK(r.range(0) == 0);
}

TEST_CASE("base types: format handles short and long lines") {
    CHECK(format("%s=%d", "chunk", 7) == "chunk=7");
    const String long_value(400, 'x');
    const String made = format("%s", long_value.c_str());
    CHECK(made.size() == 400);
    CHECK(made == long_value);
    CHECK(format("%d", -1) == "-1");
}

TEST_CASE("base types: the log sink is never null and can be replaced") {
    CHECK(farlands::active_log_sink() != nullptr);

    RecordingSink sink;
    farlands::install_log_sink(&sink);
    farlands::active_log_sink()->write(LogLevel::kWarning, "bad file");
    CHECK(sink.lines == 1);
    CHECK(sink.last == LogLevel::kWarning);
    CHECK(sink.last_line == "bad file");

    // Uninstalling falls back to the sink that drops, not to a null pointer.
    farlands::install_log_sink(nullptr);
    CHECK(farlands::active_log_sink() != nullptr);
    CHECK(farlands::active_log_sink() != &sink);
}

TEST_CASE("base types: vec2 carries the two-component maths the cull needs") {
    const farlands::Vec2 a{3.0f, 4.0f};
    const farlands::Vec2 b{1.0f, 2.0f};

    CHECK(close(a.dot(b), 11.0f));
    CHECK(close(a.length_squared(), 25.0f));

    // The cull's own use: a growth is `grown.size - local.size`, componentwise.
    const farlands::Vec2 growth = a - b;
    CHECK(close(growth.x, 2.0f));
    CHECK(close(growth.y, 2.0f));
}

TEST_CASE("base types: mat3 is a basis with the same columns and the same rotation") {
    const farlands::Mat3 identity;
    const Vec3 v{2.0f, 3.0f, 4.0f};
    CHECK(identity.xform(v) == v);

    // A 90 degree turn about +Z is the basis from that quaternion, and it must
    // agree with Quat::rotate to within a float -- they are the same rotation
    // expressed two ways, and a mismatch would mean the conversion is lying.
    const Quat quarter = Quat::from_axis_angle(Vec3{0.0f, 0.0f, 1.0f}, 1.5707963f);
    const farlands::Mat3 m = farlands::Mat3::from_quat(quarter);
    const Vec3 by_quat = quarter.rotate(Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 by_matrix = m.xform(Vec3{1.0f, 0.0f, 0.0f});
    CHECK(close(by_matrix.x, by_quat.x));
    CHECK(close(by_matrix.y, by_quat.y));
    CHECK(close(by_matrix.z, by_quat.z));

    // Columns transpose into rows.
    const farlands::Mat3 t = m.transposed();
    CHECK(close(t.x.y, m.y.x));
    CHECK(close(t.y.z, m.z.y));
    CHECK(close(t.z.x, m.x.z));
}

TEST_CASE("base types: integer and four-component vectors") {
    const farlands::Vec3i a{1, 2, 3};
    const farlands::Vec3i b{1, 2, 3};
    const farlands::Vec3i c{1, 2, 4};
    CHECK(a == b);
    CHECK(a != c);

    const farlands::Vec4 v{1.0f, 2.0f, 3.0f, 4.0f};
    CHECK(close(v.w, 4.0f));
    CHECK(close(farlands::Vec4{}.x, 0.0f));
}

TEST_CASE("base types: aabb merges, grows, tests and transforms") {
    const farlands::Aabb a{Vec3{0.0f, 0.0f, 0.0f}, Vec3{2.0f, 2.0f, 2.0f}};
    const farlands::Aabb b{Vec3{1.0f, 1.0f, 1.0f}, Vec3{4.0f, 4.0f, 4.0f}};

    // Merging keeps every corner of both: the union spans 0..5 on each axis.
    const farlands::Aabb merged = a.merge(b);
    CHECK(close(merged.position.x, 0.0f));
    CHECK(close(merged.size.x, 5.0f));
    CHECK(close(merged.get_end().y, 5.0f));

    // Growing is symmetric and leaves the centre alone.
    const farlands::Aabb grown = a.grow(1.0f);
    CHECK(close(grown.position.x, -1.0f));
    CHECK(close(grown.size.x, 4.0f));
    CHECK(close(grown.get_center().x, a.get_center().x));

    CHECK(a.intersects(b));
    CHECK_FALSE(a.intersects(farlands::Aabb{Vec3{3.0f, 3.0f, 3.0f}, Vec3{1.0f, 1.0f, 1.0f}}));
    CHECK(a.contains(Vec3{1.0f, 1.0f, 1.0f}));
    CHECK_FALSE(a.contains(Vec3{2.5f, 1.0f, 1.0f}));

    // A rotated box is the box around its corners, so it can only grow.
    farlands::Transform turn;
    turn.rotation = Quat::from_axis_angle(Vec3{0.0f, 1.0f, 0.0f}, 0.7853982f);
    const farlands::Aabb turned = a.xform(turn);
    CHECK(turned.size.x >= a.size.x - 1e-4f);
    CHECK(turned.size.z >= a.size.z - 1e-4f);
    CHECK(turned.contains(Vec3{0.0f, 0.0f, 0.0f}));
}

TEST_CASE("base types: a plane normalises both halves and knows its side") {
    // Normal (0,0,2), d=4 is the plane z=2 written longhand.
    const farlands::Plane p{Vec3{0.0f, 0.0f, 2.0f}, 4.0f};
    CHECK(close(p.distance_to(Vec3{0.0f, 0.0f, 3.0f}), 2.0f));
    CHECK(p.is_point_over(Vec3{0.0f, 0.0f, 3.0f}));
    CHECK_FALSE(p.is_point_over(Vec3{0.0f, 0.0f, 1.0f}));

    // Normalised, the same plane measures world units.
    const farlands::Plane n = p.normalized();
    CHECK(close(n.normal.z, 1.0f));
    CHECK(close(n.d, 2.0f));
    CHECK(close(n.distance_to(Vec3{0.0f, 0.0f, 3.0f}), 1.0f));

    // The frustum's convention: unary minus flips normal and d together, so a
    // point in front stays in front.
    const farlands::Plane flipped = -n;
    CHECK(close(flipped.distance_to(Vec3{0.0f, 0.0f, 1.0f}), 1.0f));
    CHECK_FALSE(flipped.is_point_over(Vec3{0.0f, 0.0f, 3.0f}));
}

TEST_CASE("base types: rgb8 unpacks channels in r,g,b order") {
    const Color c = Color::rgb8(0x336699);
    CHECK(close(c.r, 0.2f));
    CHECK(close(c.g, 0.4f));
    CHECK(close(c.b, 0.6f));
    CHECK(close(c.a, 1.0f));
}
