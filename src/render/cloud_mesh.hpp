#ifndef FARLANDS_RENDER_CLOUD_MESH_HPP
#define FARLANDS_RENDER_CLOUD_MESH_HPP

// -----------------------------------------------------------------------------
// The cloud volume's geometry, without the engine: the greedy top and bottom and the
// four side walls, as plain vertices and indices.
//
// This is `CloudLayerDetail::build_cloud_mesh`'s arithmetic from
// `src/godot_bindings/cloud_layer_mesh.cpp`, moved somewhere a renderer with no
// Godot in the link can call it. The game's version writes `godot::Vector3` and
// `godot::Color`; the layout here is the same corners, the same greedy cover and the
// same wall rule (a cell edge that meets empty space, with the tile's outer edge
// counting as empty so the volume closes), with the two colour channels the game's
// shader reads as `wall` and `shade`.
//
// `wall` is 1 for a side face and 0 for the top or bottom: the game's shader uses it
// to force the mask opaque on the shell's rim. `shade` is the game's own number per
// face -- 1.0 top, 0.5 bottom, 0.6 and 0.8 for the walls -- multiplied into the colour.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <vector>

namespace farlands {
namespace render {
namespace clouds {

// One vertex: position in the volume's own space (x/z centred on the tile, y from 0 to
// the thickness), the face normal, and the game's two colour channels.
struct Vertex {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 0.0f;
    float shade = 1.0f;
    float wall = 0.0f;
};

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    int32_t quads = 0;
    int32_t walls = 0;
};

// `mask` is `side * side` bytes, 1 where a cloud texel is. A mask of any other size is
// an empty mesh rather than a guess. `cell_size` is the block size of one texel and
// `thickness` the volume's height.
[[nodiscard]] Mesh build_mesh(const std::vector<uint8_t>& mask, int32_t side, float cell_size,
                              float thickness);

} // namespace clouds
} // namespace render
} // namespace farlands

#endif // FARLANDS_RENDER_CLOUD_MESH_HPP
