// Path B's far field, engine-free half: the column sampler and the box-field
// mesher declared in lod_column_field.hpp. The mesher emits the same deindexed
// TileMesh the heightfield builder produces, so nothing downstream changes.

#include "lod/lod_column_field.hpp"

#include "core/chunk_coords.hpp"
#include "lod/lod_march.hpp"
#include "worldgen/blend_lattice.hpp"
#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace VoxelEngine {
namespace lod {

namespace {

// The march's stride: the same 2 the heightfield builder uses — at this cost
// model the stride is chosen for exactness, not speed (see
// lod_grid_build.cpp's own note and tools/lod_sample_bench.cpp).
constexpr int32_t kColumnMarchStep = 2;

void emit_vertex(TileMesh& mesh, float x, float y, float z, float u, float v,
                 float layer, float water, float shade) {
    LodVertex vert;
    vert.x = x;
    vert.y = y;
    vert.z = z;
    vert.u = u;
    vert.v = v;
    vert.layer = layer;
    vert.layer2 = layer;
    vert.water = water;
    vert.shade = shade;
    mesh.vertices.push_back(vert);
}

// One quad as two triangles in the engine's winding: corner order
// (u0,v0), (u1,v0), (u1,v1), (u0,v1) — the same order the heightfield builder
// uses for a top face, whose right-hand normal points INTO the surface, which
// is what the CLOCKWISE-front pipelines expect.
void emit_quad(TileMesh& mesh, const float p[4][3], const float uv[4][2],
               float layer, float water, float shade) {
    static constexpr int32_t kTris[2][3] = {{0, 1, 2}, {0, 2, 3}};
    for (const auto& tri : kTris) {
        for (const int32_t i : tri) {
            emit_vertex(mesh, p[i][0], p[i][1], p[i][2],
                        uv[i][0], uv[i][1], layer, water, shade);
        }
    }
}

} // namespace

FarColumn sample_far_column(const ChunkGenerator& gen, int32_t x, int32_t z,
                            const BlendLattice* blend) {
    FarColumn out;
    const ChunkGenerator::ShapedColumn shaped =
        blend ? gen.sample_shaped_column(x, z, *blend)
              : gen.sample_shaped_column(x, z);
    const ChunkGenerator::ColumnSample& column = shaped.sample;

    const int32_t top = static_cast<int32_t>(
        std::ceil(column.height + shaped.band_outer));
    const int32_t bottom = static_cast<int32_t>(
        std::floor(column.height - shaped.band_outer));
    const MarchResult march = march_surface(top, bottom, kColumnMarchStep,
        [&](int32_t y) {
            return gen.sample_shaped_density(x, y, z, shaped) > 0.0f;
        });
    // find_surface_y's fallback, kept: a band that marched to nothing reports
    // the macro height rather than a hole.
    const int32_t surface = march.found
        ? march.y : static_cast<int32_t>(column.height);
    if (surface <= 0 || surface >= WORLD_HEIGHT_Y) {
        // Outside the world's vertical extent: a hole, never invented terrain.
        return out;
    }

    out.valid = true;
    out.surface_y = surface;
    const bool flooded = column.water_level > 0.0f;
    out.water_y = flooded ? column.water_level : kNoWater;
    out.top_block = gen.get_surface_block(column.biome,
                                          static_cast<int32_t>(column.height),
                                          flooded, column.near_water);
    // A flooded column's sides are the underwater surface block (sand), which
    // is what get_surface_block already answers for it; dry land shows the
    // biome's subsurface.
    out.side_block = flooded ? out.top_block
                             : gen.get_subsurface_block(column.biome, column.near_water);
    return out;
}

TileMesh build_column_field_mesh(int32_t origin_x, int32_t origin_z,
                                 int32_t cells_x, int32_t cells_z, int32_t spacing,
                                 const ColumnSampler& sample, uint8_t water_layer,
                                 const BlockLayerFn& block_layer) {
    TileMesh mesh;
    if (cells_x <= 0 || cells_z <= 0 || spacing <= 0) return mesh;

    const int32_t gw = cells_x + 2;
    const int32_t gh = cells_z + 2;
    // Sample index (a, b) is cell (a-1, b-1); meshed cells are a in
    // [1, cells_x], b in [1, cells_z]. Column positions are cell centres, so
    // the apron reaches half a cell past the field on every side.
    std::vector<FarColumn> columns(static_cast<size_t>(gw) * gh);
    for (int32_t b = 0; b < gh; ++b) {
        for (int32_t a = 0; a < gw; ++a) {
            columns[static_cast<size_t>(b) * gw + a] = sample(
                origin_x + (a - 1) * spacing + spacing / 2,
                origin_z + (b - 1) * spacing + spacing / 2);
        }
    }
    auto column_at = [&](int32_t a, int32_t b) -> const FarColumn& {
        return columns[static_cast<size_t>(b) * gw + a];
    };
    auto layer_of = [&](BlockID block, uint8_t face) -> float {
        return block_layer ? static_cast<float>(block_layer(block, face)) : 0.0f;
    };

    float min_y = 1.0e30f;
    float max_y = -1.0e30f;
    bool any = false;
    // Bounds cover every valid sampled column, apron included: a skirt's bottom
    // is a neighbour's surface, and an apron column can stand lower than every
    // meshed one.
    for (const FarColumn& c : columns) {
        if (!c.valid) continue;
        any = true;
        const float y = static_cast<float>(c.surface_y);
        min_y = std::min(min_y, y);
        max_y = std::max(max_y, c.water_y > y ? c.water_y : y);
    }
    if (!any) {
        mesh.min_y = mesh.max_y = 0.0f;
        return mesh;
    }

    mesh.vertices.reserve(static_cast<size_t>(cells_x) * cells_z * 12 +
                          static_cast<size_t>(gw) * gh * 2);

    // Tops and water, one per meshed cell.
    for (int32_t b = 1; b <= cells_z; ++b) {
        for (int32_t a = 1; a <= cells_x; ++a) {
            const FarColumn& c = column_at(a, b);
            if (!c.valid) continue;
            const float x0 = static_cast<float>(origin_x + (a - 1) * spacing);
            const float x1 = static_cast<float>(origin_x + a * spacing);
            const float z0 = static_cast<float>(origin_z + (b - 1) * spacing);
            const float z1 = static_cast<float>(origin_z + b * spacing);
            const float y = static_cast<float>(c.surface_y);

            if (c.water_y > y) {
                // The sheet over the whole cell at the water level; the ground
                // under it is not drawn, the heightfield cells' own rule.
                const float p[4][3] = {
                    {x0, c.water_y, z0}, {x1, c.water_y, z0},
                    {x1, c.water_y, z1}, {x0, c.water_y, z1}};
                const float uv[4][2] = {
                    {x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}};
                emit_quad(mesh, p, uv, static_cast<float>(water_layer), 1.0f,
                          kShadeTop);
                ++mesh.water_quads;
                continue;
            }

            // Occlusion from the four neighbouring columns — the apron supplies
            // the real ones past the field edge; an invalid neighbour counts as
            // level, the heightfield builder's own rule.
            auto h_or = [&](int32_t na, int32_t nb) {
                const FarColumn& n = column_at(na, nb);
                return n.valid ? static_cast<float>(n.surface_y) : y;
            };
            const float ao = concavity_shade(y, h_or(a, b - 1), h_or(a, b + 1),
                                             h_or(a - 1, b), h_or(a + 1, b), spacing);
            const float p[4][3] = {
                {x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}};
            const float uv[4][2] = {
                {x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}};
            emit_quad(mesh, p, uv, layer_of(c.top_block, 2), 0.0f, ao);
            ++mesh.terrain_quads;
        }
    }

    // One skirt per grid edge whose two columns stand at different heights,
    // emitted from the HIGHER column's side — its exposed face. `x_plane` picks
    // the edge's orientation; `plane` is the shared edge coordinate; `a0..a1`
    // the edge's extent along it; `faces_pos` which way the wall looks.
    auto emit_skirt = [&](bool x_plane, float plane, float a0, float a1,
                          float y_lo, float y_hi, bool faces_pos, BlockID side) {
        const uint8_t face = x_plane ? (faces_pos ? 0 : 1)
                                     : (faces_pos ? 4 : 5);
        const float layer = layer_of(side, face);
        const float shade = x_plane ? kShadeEastWest : kShadeNorthSouth;
        float p[4][3];
        float uv[4][2];
        // The winding rule verified in the header's comment: u along the edge
        // ascending for (+x, -z) faces and descending for (-x, +z).
        const bool u_ascends = (x_plane == faces_pos);
        const float u0 = u_ascends ? a0 : a1;
        const float u1 = u_ascends ? a1 : a0;
        if (x_plane) {
            p[0][0] = plane; p[0][1] = y_lo; p[0][2] = u0;
            p[1][0] = plane; p[1][1] = y_lo; p[1][2] = u1;
            p[2][0] = plane; p[2][1] = y_hi; p[2][2] = u1;
            p[3][0] = plane; p[3][1] = y_hi; p[3][2] = u0;
        } else {
            p[0][0] = u0; p[0][1] = y_lo; p[0][2] = plane;
            p[1][0] = u1; p[1][1] = y_lo; p[1][2] = plane;
            p[2][0] = u1; p[2][1] = y_hi; p[2][2] = plane;
            p[3][0] = u0; p[3][1] = y_hi; p[3][2] = plane;
        }
        for (int32_t k = 0; k < 4; ++k) {
            uv[k][0] = x_plane ? p[k][2] : p[k][0];
            uv[k][1] = p[k][1];
        }
        emit_quad(mesh, p, uv, layer, 0.0f, shade);
    };

    // Vertical edges: cells (cx, cz) and (cx+1, cz) for cx in [-1, cells_x)
    // and cz in [0, cells_z). Sample indices are cell + 1; the edge plane is
    // x = origin + (cx+1)*spacing.
    for (int32_t cz = 0; cz < cells_z; ++cz) {
        for (int32_t cx = -1; cx < cells_x; ++cx) {
            const FarColumn& c0 = column_at(cx + 1, cz + 1);
            const FarColumn& c1 = column_at(cx + 2, cz + 1);
            if (!c0.valid || !c1.valid || c0.surface_y == c1.surface_y) continue;
            const float plane = static_cast<float>(origin_x + (cx + 1) * spacing);
            const float a0 = static_cast<float>(origin_z + cz * spacing);
            const float a1 = static_cast<float>(origin_z + (cz + 1) * spacing);
            if (c0.surface_y > c1.surface_y) {
                emit_skirt(true, plane, a0, a1,
                           static_cast<float>(c1.surface_y),
                           static_cast<float>(c0.surface_y), true, c0.side_block);
            } else {
                emit_skirt(true, plane, a0, a1,
                           static_cast<float>(c0.surface_y),
                           static_cast<float>(c1.surface_y), false, c1.side_block);
            }
        }
    }
    // Horizontal edges: cells (cx, cz) and (cx, cz+1) for cx in [0, cells_x)
    // and cz in [-1, cells_z). Plane z = origin + (cz+1)*spacing.
    for (int32_t cx = 0; cx < cells_x; ++cx) {
        for (int32_t cz = -1; cz < cells_z; ++cz) {
            const FarColumn& c0 = column_at(cx + 1, cz + 1);
            const FarColumn& c1 = column_at(cx + 1, cz + 2);
            if (!c0.valid || !c1.valid || c0.surface_y == c1.surface_y) continue;
            const float plane = static_cast<float>(origin_z + (cz + 1) * spacing);
            const float a0 = static_cast<float>(origin_x + cx * spacing);
            const float a1 = static_cast<float>(origin_x + (cx + 1) * spacing);
            if (c0.surface_y > c1.surface_y) {
                emit_skirt(false, plane, a0, a1,
                           static_cast<float>(c1.surface_y),
                           static_cast<float>(c0.surface_y), true, c0.side_block);
            } else {
                emit_skirt(false, plane, a0, a1,
                           static_cast<float>(c0.surface_y),
                           static_cast<float>(c1.surface_y), false, c1.side_block);
            }
        }
    }

    mesh.min_x = static_cast<float>(origin_x);
    mesh.max_x = static_cast<float>(origin_x + cells_x * spacing);
    mesh.min_z = static_cast<float>(origin_z);
    mesh.max_z = static_cast<float>(origin_z + cells_z * spacing);
    mesh.min_y = min_y;
    mesh.max_y = max_y;
    return mesh;
}

} // namespace lod
} // namespace VoxelEngine
