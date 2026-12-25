// The cross emitter: what a plant is drawn as, and the only geometry in the mesher
// that is not a box face. Two diagonal planes through the cell (an X, in plan), each
// emitted twice because the terrain material culls back faces, rising to the shape's
// own height (10/16 for short grass) instead of the cell top.

#include "mesh/mesh_builder.hpp"

#include <cmath>

namespace VoxelEngine {

namespace {

// The two planes, each as the floor edge it spans: (ax,az) -> (bx,bz) at y = 0,
// rising to cross_height. The first runs one diagonal, the second the other, which
// is the X a plant is read as from above.
struct CrossPlane {
    float ax, az, bx, bz;
};

constexpr CrossPlane kCrossPlanes[2] = {
    {0.0f, 0.0f, 1.0f, 1.0f},
    {1.0f, 0.0f, 0.0f, 1.0f},
};

// The four corners of one plane, bottom-left first and clockwise: BL, BR, TR, TL,
// with the texture coordinate each one takes. v = 1 is the bottom of the texture, so
// the picture stands on the ground.
constexpr float kCornerU[4] = {0.0f, 1.0f, 1.0f, 0.0f};
constexpr float kCornerV[4] = {1.0f, 1.0f, 0.0f, 0.0f};

} // namespace

void MeshBuilder::add_cross_quads(const ChunkNeighborAccessor& neighbors, int32_t x, int32_t y,
                                  int32_t z, BlockID block_id, const BlockRegistry& registry) {
    const BlockType& block_type = registry.get_block(block_id);
    const float height = block_type.cross_height;
    if (height <= 0.0f) return;

    // Plants take the cell's own light and no AO: a plane two texels wide has no
    // corner occlusion to read, and flat is the look. The normal is the cell's top,
    // which is both the one flat-shaded direction and the only kind the terrain
    // shader can express -- its normal attribute is an index into the six faces, not
    // a direction, so a plane's true diagonal normal is not available.
    const uint16_t light_key = neighbors.get_light_packed(x, y, z);
    const int texture_idx = block_type.texture_indices[0];
    const int emissive_idx = block_type.emissive_texture_indices[0];
    const uint8_t ao_value = AmbientOcclusion::pack_vertex_ao(1.0f, FaceDirection::Top);
    const uint8_t light_r = static_cast<uint8_t>(kBlockBrightness[unpack_r(light_key)] * 255.0f);
    const uint8_t light_g = static_cast<uint8_t>(kBlockBrightness[unpack_g(light_key)] * 255.0f);
    const uint8_t light_b = static_cast<uint8_t>(kBlockBrightness[unpack_b(light_key)] * 255.0f);
    const uint8_t sky = static_cast<uint8_t>(kBlockBrightness[unpack_sky(light_key)] * 255.0f);

    for (const CrossPlane& plane : kCrossPlanes) {
        const float xs[4] = {plane.ax, plane.bx, plane.bx, plane.ax};
        const float zs[4] = {plane.az, plane.bz, plane.bz, plane.az};
        const float ys[4] = {0.0f, 0.0f, height, height};

        // Two quads per plane: the second walks the same corners the other way, so
        // its winding faces the other side while every corner keeps its own texel.
        for (int side = 0; side < 2; ++side) {
            const bool reversed = side == 1;
            const uint32_t base = static_cast<uint32_t>(vertices.size());
            for (int i = 0; i < 4; ++i) {
                const int corner = reversed ? (3 - i) : i;
                Vertex v;
                v.x = static_cast<uint16_t>(std::lroundf((x + xs[corner]) * 256.0f));
                v.y = static_cast<uint16_t>(std::lroundf((y + ys[corner]) * 256.0f));
                v.z = static_cast<uint16_t>(std::lroundf((z + zs[corner]) * 256.0f));
                v.nx = static_cast<int8_t>(kFaceNormals[0][0] * 127.0f);
                v.ny = static_cast<int8_t>(kFaceNormals[0][1] * 127.0f);
                v.nz = static_cast<int8_t>(kFaceNormals[0][2] * 127.0f);
                v.u = kCornerU[corner];
                // The planes are `height` tall and the texture is a full-block sprite
                // with the plant drawn on its floor (short_grass's art is its bottom
                // 10 of 16 rows). Sampling the bottom `height` of the texture keeps a
                // texel a texel -- 1/16 of a block -- so a 10/16 plant stands 10/16
                // tall, instead of a 10/16-tall sprite squashed onto a 10/16 sheet.
                v.v = 1.0f - height + kCornerV[corner] * height;
                v.texture_index = static_cast<uint16_t>(texture_idx);
                v.ao = ao_value;
                v.emissive_index = static_cast<uint8_t>(emissive_idx);
                v.light_r = light_r;
                v.light_g = light_g;
                v.light_b = light_b;
                v.sky_light = sky;
                vertices.push_back(v);
            }
            indices.push_back(base + 0);
            indices.push_back(base + 1);
            indices.push_back(base + 2);
            indices.push_back(base + 0);
            indices.push_back(base + 2);
            indices.push_back(base + 3);

            // Recorded like any other quad: a partial rebuild carries forward every
            // quad outside its dirty region, and a plant that fell out of the cache
            // would blink out of every chunk that rebuilt around it.
            if (record_quads_) {
                CachedQuad q;
                q.x = x;
                q.y = y;
                q.z = z;
                q.direction = FaceDirection::Top;
                q.water = false;
                q.verts = { vertices[base + 0], vertices[base + 1], vertices[base + 2],
                            vertices[base + 3] };
                q.idx = {0, 1, 2, 0, 2, 3};
                quads.push_back(q);
            }
        }
    }
}

} // namespace VoxelEngine
