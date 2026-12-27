// Baked-model emission: the geometry data/block_models.json carries for blocks
// the shape vocabulary cannot spell (the campfire is the first). Sibling-box and
// neighbour culling reuse the shape path's rectangle machinery verbatim -- a
// model box is an AABB like any shape box -- but the UVs are the model's own:
// each face corner carries its texcoord into the model texture array, and a
// face a sibling splits is re-interpolated bilinearly rather than re-scaled
// like an AABB's would be.
//
// Model vertices mark themselves through Vertex::normal_pad, which the stream
// packer turns into the material byte's high bit: the fragment shader then
// samples the 64px model array instead of the 16px block one.

#include "mesh/mesh_builder.hpp"
#include "mesh/mesh_builder_solid_internal.hpp"
#include "mesh/smooth_lighting.hpp"

#include "core/block_model.hpp"

#include <cmath>

namespace VoxelEngine {

namespace {

// The tangent fractions of the four canonical face corners, per direction, in
// the same order compute_aabb_face_corners emits them: corner i sits at
// (fu[i], fv[i]) of the box's own face rectangle. The bake tool stored UVs
// against this order, so interpolating needs the same map back.
struct FaceCornerMap {
    float fu[4];
    float fv[4];
};

[[nodiscard]] FaceCornerMap face_corner_map(FaceDirection dir, const FaceAxes& ax,
                                            const BlockAABB& box) {
    FaceCornerMap map{};
    // Recompute the canonical corner positions the way compute_aabb_face_corners
    // does, then read each corner's fraction along the two tangent axes.
    float corners[4][3];
    switch (dir) {
        case FaceDirection::Top:
            corners[0][0] = box.min[0]; corners[0][1] = box.max[1]; corners[0][2] = box.min[2];
            corners[1][0] = box.max[0]; corners[1][1] = box.max[1]; corners[1][2] = box.min[2];
            corners[2][0] = box.max[0]; corners[2][1] = box.max[1]; corners[2][2] = box.max[2];
            corners[3][0] = box.min[0]; corners[3][1] = box.max[1]; corners[3][2] = box.max[2];
            break;
        case FaceDirection::Bottom:
            corners[0][0] = box.min[0]; corners[0][1] = box.min[1]; corners[0][2] = box.max[2];
            corners[1][0] = box.max[0]; corners[1][1] = box.min[1]; corners[1][2] = box.max[2];
            corners[2][0] = box.max[0]; corners[2][1] = box.min[1]; corners[2][2] = box.min[2];
            corners[3][0] = box.min[0]; corners[3][1] = box.min[1]; corners[3][2] = box.min[2];
            break;
        case FaceDirection::Right:
            corners[0][0] = box.max[0]; corners[0][1] = box.min[1]; corners[0][2] = box.min[2];
            corners[1][0] = box.max[0]; corners[1][1] = box.min[1]; corners[1][2] = box.max[2];
            corners[2][0] = box.max[0]; corners[2][1] = box.max[1]; corners[2][2] = box.max[2];
            corners[3][0] = box.max[0]; corners[3][1] = box.max[1]; corners[3][2] = box.min[2];
            break;
        case FaceDirection::Left:
            corners[0][0] = box.min[0]; corners[0][1] = box.min[1]; corners[0][2] = box.max[2];
            corners[1][0] = box.min[0]; corners[1][1] = box.min[1]; corners[1][2] = box.min[2];
            corners[2][0] = box.min[0]; corners[2][1] = box.max[1]; corners[2][2] = box.min[2];
            corners[3][0] = box.min[0]; corners[3][1] = box.max[1]; corners[3][2] = box.max[2];
            break;
        case FaceDirection::Front:
            corners[0][0] = box.max[0]; corners[0][1] = box.min[1]; corners[0][2] = box.max[2];
            corners[1][0] = box.min[0]; corners[1][1] = box.min[1]; corners[1][2] = box.max[2];
            corners[2][0] = box.min[0]; corners[2][1] = box.max[1]; corners[2][2] = box.max[2];
            corners[3][0] = box.max[0]; corners[3][1] = box.max[1]; corners[3][2] = box.max[2];
            break;
        case FaceDirection::Back:
            corners[0][0] = box.min[0]; corners[0][1] = box.min[1]; corners[0][2] = box.min[2];
            corners[1][0] = box.max[0]; corners[1][1] = box.min[1]; corners[1][2] = box.min[2];
            corners[2][0] = box.max[0]; corners[2][1] = box.max[1]; corners[2][2] = box.min[2];
            corners[3][0] = box.min[0]; corners[3][1] = box.max[1]; corners[3][2] = box.min[2];
            break;
    }
    for (int i = 0; i < 4; ++i) {
        const float span_a = box.max[ax.tangent_a] - box.min[ax.tangent_a];
        const float span_b = box.max[ax.tangent_b] - box.min[ax.tangent_b];
        map.fu[i] = span_a > 1e-6f
                        ? (corners[i][ax.tangent_a] - box.min[ax.tangent_a]) / span_a
                        : 0.0f;
        map.fv[i] = span_b > 1e-6f
                        ? (corners[i][ax.tangent_b] - box.min[ax.tangent_b]) / span_b
                        : 0.0f;
    }
    return map;
}

void model_face_uv(const BlockModelBox& box, FaceDirection dir, const FaceCornerMap& map,
                   float fu, float fv, float out_uv[2]) {
    // uv00/uv10/uv01/uv11 by corner fraction.
    float c00[2] = {0, 0}, c10[2] = {0, 0}, c01[2] = {0, 0}, c11[2] = {0, 0};
    const int face = static_cast<int>(dir);
    for (int i = 0; i < 4; ++i) {
        const bool ua = map.fu[i] > 0.5f;
        const bool vb = map.fv[i] > 0.5f;
        float* dst = ua ? (vb ? c11 : c10) : (vb ? c01 : c00);
        dst[0] = box.uv[face][i][0];
        dst[1] = box.uv[face][i][1];
    }
    out_uv[0] = (1.0f - fu) * (1.0f - fv) * c00[0] + fu * (1.0f - fv) * c10[0] +
                fu * fv * c11[0] + (1.0f - fu) * fv * c01[0];
    out_uv[1] = (1.0f - fu) * (1.0f - fv) * c00[1] + fu * (1.0f - fv) * c10[1] +
                fu * fv * c11[1] + (1.0f - fu) * fv * c01[1];
}

// A sibling box directly beneath this one, spanning its footprint: the same
// buried-underside rule the shape emitter applies (mesh_builder_solid_emit.cpp's
// skip_bottom_face), kept local because that one is file-private.
[[nodiscard]] bool model_box_underside_covered(const ShapeBoxes& boxes, const BlockAABB& box) {
    for (const BlockAABB& other : boxes) {
        if (&other == &box) continue;
        const float dy = other.max[1] - box.min[1];
        if (dy < -0.0005f || dy > 0.0005f) continue;
        if (other.min[0] <= box.min[0] && other.max[0] >= box.max[0] &&
            other.min[2] <= box.min[2] && other.max[2] >= box.max[2]) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool model_skip_bottom(const ShapeBoxes& boxes, const BlockAABB& box) {
    return box.min[1] <= 0.0f || model_box_underside_covered(boxes, box);
}

// The four corners of a (possibly sub-) rectangle of a model box's face, in the
// canonical order, with world position, the interpolated UV and the packed light
// bytes the vertex needs. `rect` is in the face's tangent axes.
struct ModelFaceVertex {
    float pos[3];
    float uv[2];
};

void model_face_corners(const BlockModelBox& box, FaceDirection dir, int32_t x, int32_t y,
                        int32_t z, const FaceRect& rect, const FaceCornerMap& map,
                        const FaceAxes& ax, ModelFaceVertex out[4]) {
    const float span_a = box.max[ax.tangent_a] - box.min[ax.tangent_a];
    const float span_b = box.max[ax.tangent_b] - box.min[ax.tangent_b];
    // Canonical corner i's tangent sides: which end of the FULL box face it sat
    // on. The rect corner takes the rect's near/far end on the same side.
    for (int i = 0; i < 4; ++i) {
        const float side_a = map.fu[i] > 0.5f ? rect.a1 : rect.a0;
        const float side_b = map.fv[i] > 0.5f ? rect.b1 : rect.b0;
        const float fu = span_a > 1e-6f ? (side_a - box.min[ax.tangent_a]) / span_a : 0.0f;
        const float fv = span_b > 1e-6f ? (side_b - box.min[ax.tangent_b]) / span_b : 0.0f;
        float pos[3];
        pos[ax.normal] = ax.sign > 0 ? box.max[ax.normal] : box.min[ax.normal];
        pos[ax.tangent_a] = side_a;
        pos[ax.tangent_b] = side_b;
        out[i].pos[0] = static_cast<float>(x) + pos[0];
        out[i].pos[1] = static_cast<float>(y) + pos[1];
        out[i].pos[2] = static_cast<float>(z) + pos[2];
        model_face_uv(box, dir, map, fu, fv, out[i].uv);
    }
}

// Push one emitted quad (four corners, six indices, canonical winding) into the
// solid buffers and the quad cache. `light_keys` are the four packed light
// values in corner order; `face_ao` the four occlusion floats.
void emit_model_quad(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices,
                     std::vector<CachedQuad>& quads, bool record_quads, int32_t x,
                     int32_t y, int32_t z, FaceDirection dir, uint16_t texture_index,
                     const ModelFaceVertex corners[4], const uint16_t light_keys[4],
                     const float face_ao[4], int8_t nx, int8_t ny, int8_t nz) {
    const uint32_t vertex_count = static_cast<uint32_t>(vertices.size());
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.x = static_cast<uint16_t>(std::lroundf(corners[i].pos[0] * 256.0f));
        v.y = static_cast<uint16_t>(std::lroundf(corners[i].pos[1] * 256.0f));
        v.z = static_cast<uint16_t>(std::lroundf(corners[i].pos[2] * 256.0f));
        v.nx = nx;
        v.ny = ny;
        v.nz = nz;
        v.u = corners[i].uv[0];
        v.v = corners[i].uv[1];
        v.texture_index = texture_index;
        v.normal_pad = 1;  // the material byte's high bit: sample the model array
        v.ao = AmbientOcclusion::pack_vertex_ao(face_ao[i], dir);
        v.emissive_index = 0;
        const uint16_t light = light_keys[i];
        v.light_r = static_cast<uint8_t>(kBlockBrightness[unpack_r(light)] * 255.0f);
        v.light_g = static_cast<uint8_t>(kBlockBrightness[unpack_g(light)] * 255.0f);
        v.light_b = static_cast<uint8_t>(kBlockBrightness[unpack_b(light)] * 255.0f);
        v.sky_light = static_cast<uint8_t>(kBlockBrightness[unpack_sky(light)] * 255.0f);
        vertices.push_back(v);
    }
    // The AO diagonal, the same choice add_aabb_face makes: which way the quad is
    // split decides which corners the occlusion gradient runs between.
    const bool flip = (face_ao[0] + face_ao[2]) < (face_ao[1] + face_ao[3]);
    if (!flip) {
        indices.push_back(vertex_count + 0);
        indices.push_back(vertex_count + 1);
        indices.push_back(vertex_count + 2);
        indices.push_back(vertex_count + 0);
        indices.push_back(vertex_count + 2);
        indices.push_back(vertex_count + 3);
    } else {
        indices.push_back(vertex_count + 1);
        indices.push_back(vertex_count + 2);
        indices.push_back(vertex_count + 3);
        indices.push_back(vertex_count + 1);
        indices.push_back(vertex_count + 3);
        indices.push_back(vertex_count + 0);
    }

    if (record_quads) {
        CachedQuad q;
        q.x = x;
        q.y = y;
        q.z = z;
        q.direction = dir;
        q.water = false;
        q.ex = 1;
        q.ey = 1;
        q.ez = 1;
        for (int i = 0; i < 4; ++i) q.verts[i] = vertices[vertex_count + i];
        q.idx = flip ? std::array<uint32_t, 6>{1, 2, 3, 1, 3, 0}
                     : std::array<uint32_t, 6>{0, 1, 2, 0, 2, 3};
        quads.push_back(q);
    }
}

} // namespace

void MeshBuilder::add_model_geometry(const ChunkNeighborAccessor& neighbors,
                                     int32_t x, int32_t y, int32_t z, BlockID block_id,
                                     const BlockRegistry& registry) {
    const BlockType& block_type = registry.get_block(block_id);
    const BlockModel* model = block_type.model;
    if (model == nullptr) return;

    // The sibling set the coverage tests run against: the model's boxes as plain
    // AABBs, capped at the shape table's own capacity.
    ShapeBoxes boxes;
    const size_t box_count = model->boxes.size() < ShapeBoxes::kCapacity
                                 ? model->boxes.size()
                                 : ShapeBoxes::kCapacity;
    for (size_t i = 0; i < box_count; ++i) {
        const BlockModelBox& mb = model->boxes[i];
        BlockAABB& out = boxes.resolved[boxes.resolved_count++];
        for (int a = 0; a < 3; ++a) {
            out.min[a] = mb.min[a];
            out.max[a] = mb.max[a];
        }
    }
    boxes.borrowed = nullptr;
    boxes.borrowed_count = 0;
    boxes.overflowed = box_count < model->boxes.size();

    // Lazily resolved neighbour geometry, one slot per direction -- the same
    // cache the shape emitter keeps (NeighborFaces in mesh_builder_solid_emit.cpp).
    ShapeBoxes neighbor_boxes[6];
    uint8_t neighbor_state[6] = {0, 0, 0, 0, 0, 0};

    const uint16_t texture_index = static_cast<uint16_t>(model->texture_index < 0
                                                             ? 0
                                                             : model->texture_index);

    for (uint8_t bi = 0; bi < boxes.count(); ++bi) {
        const BlockAABB& box = boxes[bi];
        const BlockModelBox& model_box = model->boxes[bi];
        const bool skip_bottom = model_skip_bottom(boxes, box);
        for (int i = 0; i < 6; ++i) {
            const FaceDirection dir = kAllDirections[static_cast<size_t>(i)];
            if (dir == FaceDirection::Bottom && skip_bottom) continue;
            const int32_t dir_idx = static_cast<int32_t>(dir);
            const int32_t nx = x + kDirectionOffsets[dir_idx][0] * stride_xz_;
            const int32_t ny = y + kDirectionOffsets[dir_idx][1];
            const int32_t nz = z + kDirectionOffsets[dir_idx][2] * stride_xz_;
            const BlockID neighbor = neighbors.get_block(nx, ny, nz);

            const ShapeBoxes* covering = nullptr;
            bool face_hidden = false;
            if (neighbor != BlockIDs::AIR) {
                const BlockType& neighbor_type = registry.get_block(neighbor);
                if (neighbor_type.parts.empty() ||
                    HasProperty(neighbor_type.properties, BlockProperty::Transparent)) {
                    face_hidden = should_cull_aabb_face(box.min, box.max, dir, neighbor_type);
                } else {
                    if (neighbor_state[dir_idx] == 0) {
                        resolve_neighbor_shape(neighbors, registry, neighbor_type, nx, ny, nz,
                                               neighbor_boxes[dir_idx]);
                        neighbor_state[dir_idx] = 1;
                    }
                    face_hidden = neighbor_boxes_cover(neighbor_boxes[dir_idx], box.min, box.max,
                                                       dir);
                    if (!face_hidden) covering = &neighbor_boxes[dir_idx];
                }
            }
            if (face_hidden) continue;

            FaceRect rects[kFacePieceCap];
            int rect_count = visible_face_rects(boxes, box, dir, bi, rects);
            if (covering != nullptr) {
                rect_count = drop_neighbor_coverage(dir, *covering, box, rects, rect_count);
            }
            if (rect_count <= 0) continue;

            // Light and AO, the same answers add_aabb_face computes: the face's
            // four canonical corners keep their indices through the rect split.
            float face_ao[4];
            if (!HasProperty(block_type.properties, BlockProperty::Liquid)) {
                const bool touches_floor = (box.min[1] <= 0.0f);
                const bool touches_ceiling = (box.max[1] >= 1.0f);
                ao.compute_face(neighbors, registry, x, y, z, dir, face_ao, stride_xz_,
                                touches_floor, touches_ceiling);
            } else {
                face_ao[0] = face_ao[1] = face_ao[2] = face_ao[3] = 1.0f;
            }
            uint16_t light_key;
            const int32_t ndx = kDirectionOffsets[dir_idx][0] * stride_xz_;
            const int32_t ndy = kDirectionOffsets[dir_idx][1];
            const int32_t ndz = kDirectionOffsets[dir_idx][2] * stride_xz_;
            light_key = neighbors.get_light_packed(x + ndx, y + ndy, z + ndz);
            uint16_t light_keys[4];
            if (smooth_lighting_enabled) {
                compute_smooth_light(neighbors, registry, x, y, z, dir, light_keys, stride_xz_);
            } else {
                light_keys[0] = light_keys[1] = light_keys[2] = light_keys[3] = light_key;
            }

            const FaceAxes ax = face_axes(dir);
            const FaceCornerMap map = face_corner_map(dir, ax, box);
            for (int r = 0; r < rect_count; ++r) {
                FaceRect rect = rects[r];
                // FaceRect stores (a0,a1,b0,b1); emit wants them named.
                ModelFaceVertex corners[4];
                model_face_corners(model_box, dir, x, y, z, rect, map, ax, corners);
                emit_model_quad(vertices, indices, quads, record_quads_, x, y, z, dir,
                                texture_index, corners, light_keys, face_ao,
                                static_cast<int8_t>(kFaceNormals[dir_idx][0] * 127.0f),
                                static_cast<int8_t>(kFaceNormals[dir_idx][1] * 127.0f),
                                static_cast<int8_t>(kFaceNormals[dir_idx][2] * 127.0f));
            }
        }
    }

    // The free quads (flames): arbitrary corners, their own UVs, emitted on both
    // windings because the terrain material culls back faces. Light is the cell's
    // own packed light -- a lit campfire's glow is block light like any other.
    const uint16_t quad_light = neighbors.get_light_packed(x, y, z);
    uint16_t quad_lights[4] = {quad_light, quad_light, quad_light, quad_light};
    float quad_ao[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    for (const BlockModelQuad& quad : model->quads) {
        // Face normal from Newell's method, so a slightly non-planar quad still
        // shades by its dominant axis.
        float nx = 0.0f, ny = 0.0f, nz = 0.0f;
        for (int c = 0; c < 4; ++c) {
            const int n = (c + 1) & 3;
            nx += (quad.pos[c][1] - quad.pos[n][1]) * (quad.pos[c][2] + quad.pos[n][2]);
            ny += (quad.pos[c][2] - quad.pos[n][2]) * (quad.pos[c][0] + quad.pos[n][0]);
            nz += (quad.pos[c][0] - quad.pos[n][0]) * (quad.pos[c][1] + quad.pos[n][1]);
        }
        const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        int8_t qnx = 0, qny = 1, qnz = 0;
        FaceDirection qdir = FaceDirection::Top;
        if (len > 1e-6f) {
            nx /= len;
            ny /= len;
            nz /= len;
            qnx = static_cast<int8_t>(nx * 127.0f);
            qny = static_cast<int8_t>(ny * 127.0f);
            qnz = static_cast<int8_t>(nz * 127.0f);
            const float ax_f = std::fabs(nx), ay_f = std::fabs(ny), az_f = std::fabs(nz);
            if (ay_f >= ax_f && ay_f >= az_f) {
                qdir = ny >= 0.0f ? FaceDirection::Top : FaceDirection::Bottom;
            } else if (ax_f >= az_f) {
                qdir = nx >= 0.0f ? FaceDirection::Right : FaceDirection::Left;
            } else {
                qdir = nz >= 0.0f ? FaceDirection::Front : FaceDirection::Back;
            }
        }
        ModelFaceVertex corners[4];
        for (int c = 0; c < 4; ++c) {
            corners[c].pos[0] = static_cast<float>(x) + quad.pos[c][0];
            corners[c].pos[1] = static_cast<float>(y) + quad.pos[c][1];
            corners[c].pos[2] = static_cast<float>(z) + quad.pos[c][2];
            corners[c].uv[0] = quad.uv[c][0];
            corners[c].uv[1] = quad.uv[c][1];
        }
        // Both windings: emit_model_quad always writes the same corner order, so
        // the reverse pass swaps corners 1 and 3 to flip the face. The shading
        // normal stays the same on both — the two quads are coplanar, and under
        // LESS_OR_EQUAL depth two different shades would z-fight all the way to
        // the pixel. (The cross emitter does the same: one normal, two windings.)
        emit_model_quad(vertices, indices, quads, record_quads_, x, y, z, qdir,
                        texture_index, corners, quad_lights, quad_ao, qnx, qny, qnz);
        ModelFaceVertex flipped[4] = {corners[0], corners[3], corners[2], corners[1]};
        emit_model_quad(vertices, indices, quads, record_quads_, x, y, z, qdir,
                        texture_index, flipped, quad_lights, quad_ao, qnx, qny, qnz);
    }
}

} // namespace VoxelEngine
