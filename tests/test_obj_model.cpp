// The OBJ reader: parts, fans, the index forms the exporter writes, and the shipped goblin.

#include "doctest.h"

#include "core/obj_model.hpp"

#include <cmath>
#include <fstream>
#include <sstream>

using VoxelEngine::obj::Model;
using VoxelEngine::obj::parse;

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 1e-5; }

} // namespace

TEST_CASE("an OBJ document becomes named parts with triangles and a box") {
    const char* kDoc = R"(# a comment
mtllib skin.mtl
o body
v 0 0 0
v 1 0 0
v 1 2 0
v 0 2 0
usemtl skin
f 1/1/1 2/2/1 3/3/1 4/4/1
o head
v 0 2 0
v 1 2 0
v 1 3 0
f 5 6 7
)";
    Model model;
    CHECK(parse(kDoc, model));
    CHECK(model.parts.size() == 2u);
    CHECK(model.parts[0].name == "body");
    CHECK(model.parts[1].name == "head");
    // A four-corner face is a fan: two triangles, six points.
    CHECK(model.parts[0].triangle_count() == 2u);
    CHECK(model.parts[0].triangle_count() * 3 == model.parts[0].triangles.size());
    CHECK(model.parts[1].triangle_count() == 1u);
    CHECK(model.triangle_count() == 3u);

    // The box of the whole model: two blocks tall, one wide.
    CHECK(near(model.min.x, 0.0));
    CHECK(near(model.min.y, 0.0));
    CHECK(near(model.max.y, 3.0));
    CHECK(near(model.height(), 3.0));

    // The first part's own box starts at the first vertex and ends at the tallest corner.
    CHECK(near(model.parts[0].min.y, 0.0));
    CHECK(near(model.parts[0].max.y, 2.0));
    CHECK(near(model.parts[0].max.x, 1.0));
}

TEST_CASE("a negative index counts back from the newest vertex, and a bad one is refused") {
    const char* kDoc = R"(o tri
v 0 0 0
v 1 0 0
v 0 1 0
f -3 -2 -1
)";
    Model model;
    CHECK(parse(kDoc, model));
    CHECK(model.parts.size() == 1u);
    CHECK(model.parts[0].triangle_count() == 1u);
    CHECK(near(model.parts[0].triangles[1].x, 1.0));
    CHECK(near(model.parts[0].triangles[2].y, 1.0));

    // Past the last vertex is a broken file, and the reader says which line.
    std::string error;
    Model bad;
    CHECK_FALSE(parse("v 0 0 0\nf 1 2 3\n", bad, &error));
    CHECK(error.find("line 2") != std::string::npos);
    CHECK(bad.parts.empty());

    // A file of vertices and no face is a body with no geometry: not a model.
    CHECK_FALSE(parse("v 0 0 0\nv 1 1 1\n", bad, &error));
}

TEST_CASE("the goblin the game draws reads as eleven parts, one body tall") {
    std::ifstream file("assets/models/Goblin.obj", std::ios::binary);
    CHECK(file.good());
    if (!file) return;
    std::ostringstream bytes;
    bytes << file.rdbuf();
    Model model;
    std::string error;
    CHECK_MESSAGE(parse(bytes.str(), model, &error), error);
    // Eleven `o` groups: leg, leg, torso, arm, arm, head, ear, ear, chin, nose, nose.
    CHECK(model.parts.size() == 11u);
    // 90 faces, every one of them a quad: 180 triangles after the fan.
    CHECK(model.triangle_count() == 180u);
    // Its own height is the mob's `height` in data/mobs.json, 1.4375 blocks (23 sixteenths).
    CHECK(near(model.height(), 1.4375));
    // Every part is inside the model's box, by construction of the box.
    for (const auto& part : model.parts) {
        CHECK(part.min.y >= model.min.y - 1e-5f);
        CHECK(part.max.y <= model.max.y + 1e-5f);
        CHECK(part.triangle_count() > 0u);
    }
}
