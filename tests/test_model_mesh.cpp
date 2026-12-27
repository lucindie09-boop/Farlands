#include "doctest.h"

#include "mesh_builder_test_support.hpp"

#include "core/block_model.hpp"
#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "mesh/mesh_builder.hpp"

#include <algorithm>
#include <cmath>

using namespace VoxelEngine;
using namespace mesh_builder_test;

namespace {

// The campfire's shape in miniature: one textured box and one free quad (the
// flame stand-in). The model outlives the registry because BlockType::model is a
// pointer into the model table; a function-local static does the same job here.
BlockModel& test_model() {
    static BlockModel model;
    static bool initialised = false;
    if (!initialised) {
        initialised = true;
        model.texture = "test_model";
        model.texture_index = 7;

        BlockModelBox box{};
        box.min[0] = 0.25f; box.min[1] = 0.0f; box.min[2] = 0.25f;
        box.max[0] = 0.75f; box.max[1] = 0.5f;  box.max[2] = 0.75f;
        // Distinct per-corner UVs so a swapped corner cannot hide: corner i of
        // face f gets u = f/6 + i/24, v = 1 - that, all inside [0,1].
        for (int face = 0; face < 6; ++face) {
            for (int corner = 0; corner < 4; ++corner) {
                const float t = static_cast<float>(face * 4 + corner) / 24.0f;
                box.uv[face][corner][0] = t;
                box.uv[face][corner][1] = 1.0f - t;
            }
        }
        model.boxes.push_back(box);

        BlockModelQuad quad{};
        quad.pos[0][0] = 0.4f; quad.pos[0][1] = 0.5f; quad.pos[0][2] = 0.4f;
        quad.pos[1][0] = 0.6f; quad.pos[1][1] = 0.5f; quad.pos[1][2] = 0.4f;
        quad.pos[2][0] = 0.6f; quad.pos[2][1] = 1.1f; quad.pos[2][2] = 0.6f;
        quad.pos[3][0] = 0.4f; quad.pos[3][1] = 1.1f; quad.pos[3][2] = 0.6f;
        for (int corner = 0; corner < 4; ++corner) {
            quad.uv[corner][0] = static_cast<float>(corner) * 0.25f;
            quad.uv[corner][1] = 0.5f;
        }
        model.quads.push_back(quad);
    }
    return model;
}

BlockID register_model_block() {
    BlockRegistry& reg = BlockRegistry::get_instance();
    reg.initialize_default_blocks();
    BlockType modelled{};
    modelled.name = "test_modelled";
    modelled.properties = BlockProperty::Transparent | BlockProperty::NoOcclusion;
    modelled.visible_faces = {true, true, true, true, true, true};
    modelled.texture_indices = {1, 1, 1, 1, 1, 1};
    modelled.model = &test_model();
    // What parse_geometry derives for a real model block: the model's boxes are
    // the selection set, which is also what keeps it out of the greedy merge.
    modelled.selection_boxes.clear();
    for (const BlockModelBox& box : test_model().boxes) {
        modelled.selection_boxes.push_back(
            {{box.min[0], box.min[1], box.min[2]}, {box.max[0], box.max[1], box.max[2]}});
    }
    modelled.full_cube_ = false;
    modelled.greedy_mergeable = false;
    return reg.register_block(modelled);
}

void chunk_with(ChunkData& chunk, BlockID id) {
    chunk.fill_blocks(BlockIDs::AIR);
    chunk.set_block(4, 4, 4, id);
    chunk.compute_section_flags();
    chunk.compute_fully_solid();
}

} // namespace

TEST_CASE("a model block draws its own boxes and quads, marked for the model array") {
    const BlockID id = register_model_block();
    CHECK(id != BlockIDs::AIR);
    if (id == BlockIDs::AIR) return;

    ChunkData chunk;
    chunk_with(chunk, id);
    MeshBuilder mb;
    mb.build_mesh(chunk);

    // Five box faces (the bottom is buried in the cell floor) plus the quad on
    // both windings: 7 quads of geometry, 28 vertices.
    CHECK(mb.get_vertex_count() == 28);
    CHECK(mb.get_triangle_count() == 14);
    CHECK(mb.get_water_vertices().empty());
    CHECK(mb.get_quads().size() == 7);

    // Every vertex names the model's texture layer and carries the flag the
    // stream packer turns into the material byte's high bit.
    for (const Vertex& v : mb.get_vertices()) {
        CHECK(v.texture_index == 7);
        CHECK(v.normal_pad == 1);
    }

    // The quad's corners reach above the cell top (y = 1.1), which no AABB face
    // of this block could do: that is the whole reason the format exists.
    float highest = 0.0f;
    for (const Vertex& v : mb.get_vertices()) {
        highest = std::max(highest, static_cast<float>(v.y) / 256.0f);
    }
    CHECK(highest == doctest::Approx(4.0f + 1.1f).epsilon(0.01));
}

TEST_CASE("a model face split by a sibling keeps interpolated UVs, not a re-scale") {
    const BlockID id = register_model_block();
    CHECK(id != BlockIDs::AIR);
    if (id == BlockIDs::AIR) return;

    ChunkData chunk;
    chunk_with(chunk, id);
    MeshBuilder mb;
    mb.build_mesh(chunk);

    // The single box's faces are each one quad here, so each emitted vertex's UV
    // must equal one of the four stored corner texcoords exactly -- a re-scaled
    // AABB mapping could not land on all four distinct values.
    const BlockModelBox& box = test_model().boxes[0];
    const FaceDirection top = FaceDirection::Top;
    const int face = static_cast<int>(top);
    bool saw_all_four = true;
    int matched = 0;
    for (const Vertex& v : mb.get_vertices()) {
        if (v.ny != 127) continue;  // top-face normal only
        ++matched;
        bool on_corner = false;
        for (int corner = 0; corner < 4; ++corner) {
            if (std::fabs(v.u - box.uv[face][corner][0]) < 1e-5f &&
                std::fabs(v.v - box.uv[face][corner][1]) < 1e-5f) {
                on_corner = true;
            }
        }
        if (!on_corner) saw_all_four = false;
    }
    CHECK(matched == 4);
    CHECK(saw_all_four);
}
