#include "doctest.h"

#include "mesh_builder_test_support.hpp"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "mesh/mesh_builder.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

using namespace VoxelEngine;
using namespace mesh_builder_test;

namespace {

// A plant as data/block_definitions.json describes one: a cross shape (10/16 high)
// whose boxes are only what a raycast and the outline use.
BlockID register_cross_block() {
    BlockRegistry& reg = BlockRegistry::get_instance();
    reg.initialize_default_blocks();
    BlockType cross{};
    cross.name = "test_short_grass";
    cross.properties = BlockProperty::Transparent | BlockProperty::NoOcclusion;
    cross.visible_faces = {true, true, true, true, true, true};
    cross.cross_height = 10.0f / 16.0f;
    cross.texture_indices = {1, 1, 1, 1, 1, 1};
    BlockAABB box{};
    box.min[0] = 0.125f;
    box.min[1] = 0.0f;
    box.min[2] = 0.125f;
    box.max[0] = 0.875f;
    box.max[1] = 0.625f;
    box.max[2] = 0.875f;
    cross.selection_boxes.push_back(box);
    return reg.register_block(cross);
}

} // namespace

TEST_CASE("a cross block draws two crossed planes at its own height, from both sides") {
    const BlockID id = register_cross_block();
    CHECK(id != BlockIDs::AIR);
    if (id == BlockIDs::AIR) return;

    ChunkData chunk;
    chunk.fill_blocks(BlockIDs::AIR);
    chunk.set_block(4, 4, 4, id);
    chunk.compute_section_flags();
    chunk.compute_fully_solid();

    MeshBuilder mb;
    mb.build_mesh(chunk);

    // Four quads: two planes, each emitted twice, because the terrain material culls
    // back faces and a plane has to be visible from both sides. No box face at all:
    // the selection box is not what a plant is drawn with.
    CHECK(mb.get_vertex_count() == 16);
    CHECK(mb.get_triangle_count() == 8);
    CHECK(mb.get_water_vertices().empty());

    // Nothing reaches the cell top: the planes stop at 10/16, which is the whole
    // difference between a plant and a block.
    float highest = 0.0f;
    for (const Vertex& v : mb.get_vertices()) {
        highest = std::max(highest, static_cast<float>(v.y) / 256.0f);
    }
    CHECK(highest == doctest::Approx(4.0f + 10.0f / 16.0f));

    // Both diagonals, two floor corners each: the two planes cross rather than
    // forming one flat sheet or a box.
    int corner_44 = 0, corner_55 = 0, corner_54 = 0, corner_45 = 0;
    for (const Vertex& v : mb.get_vertices()) {
        if (std::fabs(static_cast<float>(v.y) / 256.0f - 4.0f) > 0.001f) continue;
        const int x = static_cast<int>(v.x / 256.0f);
        const int z = static_cast<int>(v.z / 256.0f);
        if (x == 4 && z == 4) ++corner_44;
        else if (x == 5 && z == 5) ++corner_55;
        else if (x == 5 && z == 4) ++corner_54;
        else if (x == 4 && z == 5) ++corner_45;
    }
    CHECK(corner_44 == 2);
    CHECK(corner_55 == 2);
    CHECK(corner_54 == 2);
    CHECK(corner_45 == 2);

    // Every vertex samples the one texture, flat-lit by the cell itself, and the
    // texture is read texel for texel: the plane's floor is the texture's bottom
    // edge and its top is 10/16 up the texture, which is where the art ends. A
    // full-texture mapping here would squash a 10-row plant into a 10/16 sheet.
    for (const Vertex& v : mb.get_vertices()) {
        CHECK(v.texture_index == 1);
        CHECK(v.nx == 0);
        CHECK(v.ny == 127);
        CHECK(v.nz == 0);
        const bool at_top = std::fabs(static_cast<float>(v.y) / 256.0f -
                                      (4.0f + 10.0f / 16.0f)) < 0.001f;
        CHECK(v.v == doctest::Approx(at_top ? 1.0f - 10.0f / 16.0f : 1.0f));
    }
}

TEST_CASE("a partial rebuild carries the cross quads it did not re-emit") {
    const BlockID id = register_cross_block();
    CHECK(id != BlockIDs::AIR);
    if (id == BlockIDs::AIR) return;

    ChunkData chunk;
    chunk.fill_blocks(BlockIDs::AIR);
    chunk.set_block(4, 4, 4, id);
    chunk.compute_section_flags();
    chunk.compute_fully_solid();

    MeshBuilder before;
    before.build_mesh(chunk);
    CHECK(before.get_quads().size() == 4);
    if (before.get_quads().size() != 4) return;

    // A distant edit, so the plant's cell is outside the re-emit region and only the
    // carried quads can keep it in the mesh.
    chunk.set_block(20, 20, 20, BlockIDs::STONE);
    chunk.compute_section_flags();

    MeshBuilder incremental;
    incremental.build_mesh_incremental(chunk, before.get_quads(), before.get_light_checksums(),
                                       block_bbox_for(20, 20, 20));

    MeshBuilder full;
    full.build_mesh(chunk);

    CHECK(meshes_identical(incremental, full));
    CHECK(incremental.get_vertex_count() == full.get_vertex_count());
}
