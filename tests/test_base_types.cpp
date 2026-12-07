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

TEST_CASE("base types: rgb8 unpacks channels in r,g,b order") {
    const Color c = Color::rgb8(0x336699);
    CHECK(close(c.r, 0.2f));
    CHECK(close(c.g, 0.4f));
    CHECK(close(c.b, 0.6f));
    CHECK(close(c.a, 1.0f));
}
