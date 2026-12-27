#ifndef FARLANDS_BLOCK_MODEL_HPP
#define FARLANDS_BLOCK_MODEL_HPP

// -----------------------------------------------------------------------------
// A block's baked model: the geometry data/block_models.json carries for blocks
// too complex for the box vocabulary of block_shapes.json (the campfire is the
// first). Where a shape is boxes a resolver decides between, a model is a fixed
// list of textured boxes plus free quads, each face carrying its own UVs into
// the model texture array -- the mesher interpolates them when a sibling box
// splits a face, which is why they are stored per face-corner rather than as a
// single rectangle.
//
// The file is generated: tools/bake_block_model.py reads the Blockbench OBJ and
// writes this layout, so hand-editing it is editing the tool's output. Loaded by
// BlockRegistry::load_models_from_json, which block_table.cpp calls between the
// shapes and the definitions, exactly where "shape" keys resolve.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>
#include <vector>

#include "core/block_shape_types.hpp"

namespace VoxelEngine {

// One box of the model. `uv` is [face][corner][2]: face indexes FaceDirection
// (Top, Bottom, Right, Left, Front, Back -- the mesher's own order), corner
// indexes the four positions compute_aabb_face_corners emits (kFaceUVs order),
// and the pair is the texcoord that corner samples in the model texture.
struct BlockModelBox {
    float min[3];
    float max[3];
    float uv[6][4][2];
};

// A free quad -- the campfire's crossed flame sheets. Not a box face: arbitrary
// corners, its own UVs, emitted twice (the terrain material culls back faces).
struct BlockModelQuad {
    float pos[4][3];
    float uv[4][2];
};

struct BlockModel {
    // The texture-array layer name (assets/textures/models/<name>.png), resolved
    // to `texture_index` when the model array is built.
    std::string texture;
    int texture_index = -1;
    std::vector<BlockModelBox> boxes;
    std::vector<BlockModelQuad> quads;
};

} // namespace VoxelEngine

#endif // FARLANDS_BLOCK_MODEL_HPP
