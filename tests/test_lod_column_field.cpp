// The far field's column-box mesher (src/lod/lod_column_field.cpp), Path B
// stage 2. What would show up as broken terrain at distance: the skirt rule
// (a height step must close with exactly one wall, from the higher column's
// side, spanning the difference), the winding (a backwards quad is invisible
// under cull_back), the water rule (a flooded column draws its sheet and no
// ground, but its cliff sides still draw), and the failure mode (an unsampled
// column is a hole and emits no skirt). The real-world sampler
// (sample_far_column) is exercised through the same code path as the
// heightfield builder's, pinned by the bench's mismatch check.
#include "doctest.h"
#include "lod/lod_column_field.hpp"

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

using VoxelEngine::lod::build_column_field_mesh;
using VoxelEngine::lod::FarColumn;
using VoxelEngine::lod::kNoWater;
using VoxelEngine::lod::kShadeEastWest;
using VoxelEngine::lod::TileMesh;

namespace {

struct FieldSpec {
    // height_at(x, z) in blocks; the sampler answers one column per call.
    std::function<int32_t(int32_t, int32_t)> height;
    std::function<float(int32_t, int32_t)> water;
    std::function<bool(int32_t, int32_t)> valid;
    std::function<uint16_t(int32_t, int32_t)> block;
    int calls = 0;
};

VoxelEngine::lod::ColumnSampler make_sampler(FieldSpec& spec) {
    return [&spec](int32_t x, int32_t z) {
        ++spec.calls;
        FarColumn c;
        c.valid = !spec.valid || spec.valid(x, z);
        if (!c.valid) return c;
        c.surface_y = spec.height ? spec.height(x, z) : 64;
        c.water_y = spec.water ? spec.water(x, z) : kNoWater;
        c.top_block = spec.block ? spec.block(x, z) : 7;
        c.side_block = 3;
        return c;
    };
}

// Counts quads by GEOMETRY, not shade: a top is flat in y, a skirt is flat in
// the plane coordinate (x-flat is a wall facing +-x, z-flat faces +-z), and a
// water quad carries the water flag. Shade constants could coincide with an
// occlusion value, so they cannot classify.
struct QuadKind {
    int tops = 0;
    int skirts_x = 0;
    int skirts_z = 0;
    int water = 0;
};

QuadKind classify(const TileMesh& mesh) {
    QuadKind kinds;
    for (size_t i = 0; i + 5 < mesh.vertices.size(); i += 6) {
        const auto& v0 = mesh.vertices[i];
        if (v0.water > 0.5f) {
            ++kinds.water;
            continue;
        }
        bool y_flat = true, x_flat = true, z_flat = true;
        for (size_t j = 1; j < 6; ++j) {
            const auto& w = mesh.vertices[i + j];
            y_flat = y_flat && w.y == v0.y;
            x_flat = x_flat && w.x == v0.x;
            z_flat = z_flat && w.z == v0.z;
        }
        if (y_flat) ++kinds.tops;
        else if (x_flat) ++kinds.skirts_x;
        else if (z_flat) ++kinds.skirts_z;
    }
    return kinds;
}

} // namespace

TEST_CASE("a flat field is one top quad per cell and no skirts") {
    FieldSpec spec;
    spec.height = [](int32_t, int32_t) { return 64; };
    const TileMesh mesh = build_column_field_mesh(0, 0, 4, 3, 16,
                                                  make_sampler(spec), 9);
    CHECK(mesh.terrain_quads == 12);
    CHECK(mesh.water_quads == 0);
    CHECK(mesh.vertices.size() == 12 * 6);
    const QuadKind kinds = classify(mesh);
    CHECK(kinds.tops == 12);
    CHECK(kinds.skirts_x == 0);
    CHECK(kinds.skirts_z == 0);
    CHECK(kinds.water == 0);
    for (const auto& v : mesh.vertices) {
        CHECK(v.y == doctest::Approx(64.0f));
        CHECK(v.water == doctest::Approx(0.0f));
    }
    CHECK(mesh.min_y == doctest::Approx(64.0f));
    CHECK(mesh.max_y == doctest::Approx(64.0f));
    // The apron is sampled too: (4+2) x (3+2) columns.
    CHECK(spec.calls == 6 * 5);
}

TEST_CASE("a height step closes with one skirt from the higher side") {
    // Left half at 64, right half at 60: the shared edge at x=32 gets one wall
    // facing +x, spanning y in [60, 64], textured by the higher column's side.
    FieldSpec spec;
    spec.height = [](int32_t x, int32_t) { return x < 32 ? 64 : 60; };
    const TileMesh mesh = build_column_field_mesh(0, 0, 2, 1, 32,
                                                  make_sampler(spec), 9);
    const QuadKind kinds = classify(mesh);
    CHECK(kinds.tops == 2);
    CHECK(kinds.skirts_x == 1);
    CHECK(kinds.skirts_z == 0);
    // The skirt's vertices span the height difference on the shared plane.
    bool saw_lo = false, saw_hi = false;
    for (const auto& v : mesh.vertices) {
        if (v.x != doctest::Approx(32.0f)) continue;
        saw_lo = saw_lo || v.y == doctest::Approx(60.0f);
        saw_hi = saw_hi || v.y == doctest::Approx(64.0f);
    }
    CHECK(saw_lo);
    CHECK(saw_hi);
}

TEST_CASE("skirt winding matches the engine's into-solid convention") {
    // Same step; the wall's first triangle must have its geometric normal on
    // -x: INTO the higher column, the same way a top face's normal points down
    // into the ground. Visibility comes from the winding order, not the
    // normal's sign -- tops prove that.
    FieldSpec spec;
    spec.height = [](int32_t x, int32_t) { return x < 32 ? 64 : 60; };
    const TileMesh mesh = build_column_field_mesh(0, 0, 2, 1, 32,
                                                  make_sampler(spec), 9);
    // The skirt quad is the one whose x is flat at the shared edge.
    size_t skirt0 = mesh.vertices.size();
    for (size_t i = 0; i + 5 < mesh.vertices.size(); i += 6) {
        bool x_flat = true, y_flat = true;
        for (size_t j = 1; j < 6; ++j) {
            x_flat = x_flat && mesh.vertices[i + j].x == mesh.vertices[i].x;
            y_flat = y_flat && mesh.vertices[i + j].y == mesh.vertices[i].y;
        }
        if (x_flat && !y_flat) { skirt0 = i; break; }
    }
    CHECK(skirt0 < mesh.vertices.size());
    const auto& a = mesh.vertices[skirt0];
    const auto& b = mesh.vertices[skirt0 + 1];
    const auto& c = mesh.vertices[skirt0 + 2];
    const float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
    const float vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
    const float nx = uy * vz - uz * vy;
    const float ny = uz * vx - ux * vz;
    const float nz = ux * vy - uy * vx;
    CHECK(nx < 0.0f);   // -x: into the higher column, like a top's -y
    CHECK(ny == doctest::Approx(0.0f));
    CHECK(nz == doctest::Approx(0.0f));
}

TEST_CASE("a z-direction step emits a north-south skirt") {
    FieldSpec spec;
    spec.height = [](int32_t, int32_t z) { return z < 32 ? 70 : 62; };
    const TileMesh mesh = build_column_field_mesh(0, 0, 1, 2, 32,
                                                  make_sampler(spec), 9);
    const QuadKind kinds = classify(mesh);
    CHECK(kinds.tops == 2);
    CHECK(kinds.skirts_z == 1);
    CHECK(kinds.skirts_x == 0);
}

TEST_CASE("a flooded column draws its sheet and no ground, sides still draw") {
    // Cell (1,0) is submerged (water 66 over surface 60) beside a dry 70
    // cliff: the sea draws its sheet, the cliff's top draws, and the shared
    // edge's skirt still spans the full 10-block difference.
    FieldSpec spec;
    spec.height = [](int32_t x, int32_t) { return x < 16 ? 70 : 60; };
    spec.water = [](int32_t x, int32_t) {
        return x >= 16 ? 66.0f : kNoWater;
    };
    const TileMesh mesh = build_column_field_mesh(0, 0, 2, 1, 16,
                                                  make_sampler(spec), 9);
    const QuadKind kinds = classify(mesh);
    CHECK(kinds.water == 1);
    CHECK(kinds.tops == 1);        // only the dry cliff top
    CHECK(kinds.skirts_x == 1);    // the cliff face under the sea
}

TEST_CASE("an invalid column is a hole and seals no skirt") {
    FieldSpec spec;
    spec.height = [](int32_t, int32_t) { return 64; };
    spec.valid = [](int32_t x, int32_t) { return x >= 32; };
    const TileMesh mesh = build_column_field_mesh(0, 0, 4, 1, 16,
                                                  make_sampler(spec), 9);
    const QuadKind kinds = classify(mesh);
    CHECK(kinds.tops == 2);        // only the two valid cells
    CHECK(kinds.skirts_x == 0);    // no edge joins two valid columns
    CHECK(kinds.skirts_z == 0);
}

TEST_CASE("degenerate specifications are refused") {
    FieldSpec spec;
    auto sampler = make_sampler(spec);
    CHECK(build_column_field_mesh(0, 0, 0, 4, 16, sampler, 9).vertices.empty());
    CHECK(build_column_field_mesh(0, 0, 4, 4, 0, sampler, 9).vertices.empty());
    CHECK(build_column_field_mesh(0, 0, -1, 4, 16, sampler, 9).vertices.empty());
}

TEST_CASE("a coarser neighbour's wall is stepped per edge segment, paired to its grid") {
    // Fine tile: 4x2 cells of 16 (x in [0,64], z in [0,32]); a 32-spacing
    // neighbour across -x. The coarse column sits at x=-16 (coarse/2 past the
    // edge) at height 55; the fine apron column at x=-8 is 45 — a different
    // position the wall must NOT use. Mine is 60, so each of the two edge
    // segments gets one skirt spanning [55, 60] on x=0.
    FieldSpec spec;
    spec.height = [](int32_t x, int32_t) {
        if (x == -16) return 55;
        if (x < 0) return 45;
        return 60;
    };
    const TileMesh mesh = build_column_field_mesh(
        0, 0, 4, 2, 16, make_sampler(spec), 9,
        VoxelEngine::lod::BlockLayerFn{}, {32, 0, 0, 0});
    const QuadKind kinds = classify(mesh);
    CHECK(kinds.tops == 8);
    CHECK(kinds.skirts_x == 2);   // one per z segment of the -x edge
    CHECK(kinds.skirts_z == 0);
    bool saw_55 = false, saw_60 = false, saw_45 = false;
    for (const auto& v : mesh.vertices) {
        if (v.x != doctest::Approx(0.0f)) continue;
        saw_55 = saw_55 || v.y == doctest::Approx(55.0f);
        saw_60 = saw_60 || v.y == doctest::Approx(60.0f);
        saw_45 = saw_45 || v.y == doctest::Approx(45.0f);
    }
    CHECK(saw_55);
    CHECK(saw_60);
    CHECK_FALSE(saw_45);   // the apron position's height never enters the wall
}

TEST_CASE("a finer neighbour owns the boundary wall, so this edge emits none") {
    // Same field, but the -x neighbour samples at 8: it emits the stepped wall
    // against this tile's edge columns, so this tile must not double it.
    FieldSpec spec;
    spec.height = [](int32_t x, int32_t) { return x < 0 ? 50 : 60; };
    const TileMesh mesh = build_column_field_mesh(
        0, 0, 4, 2, 16, make_sampler(spec), 9,
        VoxelEngine::lod::BlockLayerFn{}, {8, 0, 0, 0});
    const QuadKind kinds = classify(mesh);
    CHECK(kinds.tops == 8);
    CHECK(kinds.skirts_x == 0);
    CHECK(kinds.skirts_z == 0);
}

TEST_CASE("a skirt in a dip takes the higher column's occlusion") {
    // The step's high column (x=16, z=16, height 60) sits in a pocket: its
    // west/north/south neighbours stand at 80 while the low east column is
    // 50, so its concavity term saturates and the wall at x=32 shades
    // kShadeEastWest * (1 - kAoStrength) instead of the flat axis constant.
    FieldSpec spec;
    spec.height = [](int32_t x, int32_t z) {
        if (x == 48 && z == 16) return 50;
        if (x == -16 && z == 16) return 80;
        if (x == 16 && (z == -16 || z == 48)) return 80;
        return 60;
    };
    const TileMesh mesh = build_column_field_mesh(0, 0, 2, 1, 32,
                                                  make_sampler(spec), 9);
    // Find the wall quad geometrically: x-flat, y-varying, on the x=32 plane.
    // Top quads also touch x=32 along an edge, so a bare vertex.x check would
    // catch them too.
    int skirt_quads = 0;
    for (size_t i = 0; i + 5 < mesh.vertices.size(); i += 6) {
        bool x_flat = true, y_flat = true;
        for (size_t j = 1; j < 6; ++j) {
            x_flat = x_flat && mesh.vertices[i + j].x == mesh.vertices[i].x;
            y_flat = y_flat && mesh.vertices[i + j].y == mesh.vertices[i].y;
        }
        if (!x_flat || y_flat ||
            mesh.vertices[i].x != doctest::Approx(32.0f)) {
            continue;
        }
        ++skirt_quads;
        for (size_t j = 0; j < 6; ++j) {
            CHECK(mesh.vertices[i + j].shade ==
                  doctest::Approx(kShadeEastWest * 0.65f));
        }
    }
    CHECK(skirt_quads == 1);
}

TEST_CASE("a biome boundary blends each top toward the neighbour's layer") {
    // Flat 64 field, two cells. Only the east cell's column (x=48, z=16)
    // wears block 8; everything else wears 7. With layers 70+face / 80+face
    // the +Y layers are 72 and 82. The west cell's ring holds one 82, so its
    // top blends 1/5 toward it; the east cell's whole ring is 72, so it
    // blends 4/5 back — a lone column reads as the boundary, not the field.
    FieldSpec spec;
    spec.height = [](int32_t, int32_t) { return 64; };
    spec.block = [](int32_t x, int32_t z) {
        return (x == 48 && z == 16) ? uint16_t{8} : uint16_t{7};
    };
    const auto layers = [](uint16_t block, uint8_t face) -> uint8_t {
        return static_cast<uint8_t>((block == 8 ? 80 : 70) + face);
    };
    const TileMesh mesh = build_column_field_mesh(
        0, 0, 2, 1, 32, make_sampler(spec), 9,
        VoxelEngine::lod::BlockLayerFn(layers));
    const QuadKind kinds = classify(mesh);
    CHECK(kinds.tops == 2);
    // Tops are emitted before skirts; the west cell's quad comes first and
    // spans x in [0, 32].
    const auto& west = mesh.vertices[0];
    CHECK(west.x == doctest::Approx(0.0f));
    CHECK(west.layer == doctest::Approx(72.0f));
    CHECK(west.layer2 == doctest::Approx(82.0f));
    CHECK(west.mix == doctest::Approx(0.2f));
    const auto& east = mesh.vertices[6];
    CHECK(east.x == doctest::Approx(32.0f));
    CHECK(east.layer == doctest::Approx(82.0f));
    CHECK(east.layer2 == doctest::Approx(72.0f));
    CHECK(east.mix == doctest::Approx(0.8f));
    // The skirt between them stays single-layer: a wall has no biome ramp.
    for (size_t i = 0; i + 5 < mesh.vertices.size(); i += 6) {
        if (mesh.vertices[i].mix != doctest::Approx(0.0f)) continue;
        CHECK(mesh.vertices[i].layer2 == doctest::Approx(mesh.vertices[i].layer));
    }
}

TEST_CASE("block layers come from the face-aware resolver") {
    // top_block=7 -> +Y face 2 -> layer 72; side_block=3 -> +X face 0 -> 30.
    FieldSpec spec;
    spec.height = [](int32_t x, int32_t) { return x < 32 ? 64 : 60; };
    const auto layers = [](uint16_t block, uint8_t face) -> uint8_t {
        if (block == 7) return static_cast<uint8_t>(70 + face);
        return static_cast<uint8_t>(30 + face);
    };
    const TileMesh mesh = build_column_field_mesh(
        0, 0, 2, 1, 32, make_sampler(spec), 9,
        VoxelEngine::lod::BlockLayerFn(layers));
    bool saw_top = false, saw_skirt = false;
    for (const auto& v : mesh.vertices) {
        if (v.shade == doctest::Approx(kShadeEastWest)) {
            saw_skirt = true;
            CHECK(v.layer == doctest::Approx(30.0f));
        } else {
            saw_top = true;
            CHECK(v.layer == doctest::Approx(72.0f));
        }
    }
    CHECK(saw_top);
    CHECK(saw_skirt);
}
