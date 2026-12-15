// How a dropped pile is drawn: see `vk_items.hpp`.
//
// A pile in the world is a box of the block's own atlas layer, turned by the body's
// quaternion, shaded by which way each face now points and by the cell it lies in, with a
// shadow on the ground under it and a short pop when two piles merge. It goes through the
// engine's textured pass, which writes depth, so a wall in front of a pile hides it -- the
// HUD's batch could only ever draw over everything.
//
// Only a pile already flying to the chest is drawn in the HUD (`draw`), because by then it
// is in front of the eye and a depth test would only hide it behind the player's own hand.
//
// Split out of `vk_items.cpp` at the line cap: the body's physics and life are there, the
// picture of it here.

#include "tools/vk/vk_items.hpp"

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "core/item_drop_life.hpp"
#include "core/item_registry.hpp"
#include "core/light_packing.hpp"

#include "tools/vk/vk_item_art.hpp"
#include "tools/vk/vk_mobs_shade.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_skin_pass.hpp"
#include "tools/vk/vk_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vk1 {
namespace detail {
namespace {

// The projection's own scale for a 70-degree vertical field of view (the frame's,
// `kFieldOfViewDegrees`): a body's size in blocks becomes pixels through it.
constexpr float kProjectionTangent = 0.7002f;

bool project(const float m[16], const farlands::Vec3& at, float width, float height, float& x,
             float& y, float& depth) {
    const float cx = m[0] * at.x + m[4] * at.y + m[8] * at.z + m[12];
    const float cy = m[1] * at.x + m[5] * at.y + m[9] * at.z + m[13];
    const float cw = m[3] * at.x + m[7] * at.y + m[11] * at.z + m[15];
    if (cw <= 0.001f) {
        return false;
    }
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    if (ndc_x < -1.2f || ndc_x > 1.2f || ndc_y < -1.2f || ndc_y > 1.2f) {
        return false;
    }
    x = (ndc_x * 0.5f + 0.5f) * width;
    y = (0.5f - ndc_y * 0.5f) * height;
    depth = cw;
    return true;
}

// A block's top face, or an item's sprite: a pile can hold either, and an item id is not a
// block index (`BlockRegistry::get_block` must not see one).
uint8_t atlas_layer(int32_t block_id) {
    const int32_t layer = item_art::layer_for_id(block_id);
    return static_cast<uint8_t>(layer > 0 ? layer : 0);
}

} // namespace

int32_t ItemDrops::draw(UiRenderer& ui, VkExtent2D extent, const float view_projection[16],
                        const VoxelEngine::ChunkMap* world) const {
    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    int32_t drawn = 0;
    // A pile on its way to the chest is drawn where the flight has it, shrinking as it goes.
    for (size_t i = 0; i < flights_.size(); ++i) {
        const VoxelEngine::item_body::Flight& flight = flights_[i];
        float x = 0.0f;
        float y = 0.0f;
        float depth = 0.0f;
        const farlands::Vec3 at = VoxelEngine::item_body::flight_position(flight, flight.t);
        if (!project(view_projection, at, width, height, x, y, depth)) {
            continue;
        }
        const float scale = 0.5f * height / (depth * kProjectionTangent);
        const float size = std::max(
            4.0f, VoxelEngine::item_body::flight_scale(flight, flight.t) * scale);
        ui.add_block_icon(x - size * 0.5f, y - size * 0.5f, size, atlas_layer(flight_blocks_[i]),
                          UiColour{});
        ++drawn;
    }
    // The piles in the world are `draw_world`'s: a HUD quad is drawn over everything, so a
    // pile behind a wall showed through it.
    (void)world;
    return drawn;
}

namespace {

// One box face, as indices into its eight corners in this order: bit 0 the high x, bit 1
// the high y, bit 2 the high z. The normal is the face's outward direction, before the
// body's turn.
constexpr int32_t kFaces[6][4] = {
    {1, 5, 6, 2}, {3, 7, 4, 0}, {4, 7, 6, 5}, {0, 1, 2, 3}, {2, 6, 7, 3}, {1, 0, 4, 5},
};
constexpr float kFaceNormals[6][3] = {
    {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
    {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f},  {0.0f, 0.0f, -1.0f},
};
// A vector turned by a unit quaternion (x, y, z, w).
farlands::Vec3 turn(const farlands::Vec4& q, const farlands::Vec3& v) {
    const farlands::Vec3 axis{q.x, q.y, q.z};
    const farlands::Vec3 t{2.0f * (axis.y * v.z - axis.z * v.y),
                           2.0f * (axis.z * v.x - axis.x * v.z),
                           2.0f * (axis.x * v.y - axis.y * v.x)};
    const farlands::Vec3 cross{axis.y * t.z - axis.z * t.y, axis.z * t.x - axis.x * t.z,
                               axis.x * t.y - axis.y * t.x};
    return farlands::Vec3{v.x + q.w * t.x + cross.x, v.y + q.w * t.y + cross.y,
                          v.z + q.w * t.z + cross.z};
}

} // namespace

void ItemDrops::draw_world(Overlay& overlay, SkinPass& skins, const VoxelEngine::ChunkMap* world,
                           const farlands::Vec3& eye) const {
    (void)overlay;
    (void)eye;
    for (const ItemDrop& drop : drops_) {
        if (drop.shape < 0 || drop.shape >= static_cast<int32_t>(box_start_.size())) continue;
        const int32_t first = box_start_[static_cast<size_t>(drop.shape)];
        const int32_t count = box_count_[static_cast<size_t>(drop.shape)];
        if (count <= 0) continue;
        // The cell light is the textured pass's own now (`skin.frag` reads the packed word of
        // the cell each quad's middle is in), so a pile in a dark room is dark and one at
        // noon is not -- with the sky term and the torch falloff the game gives it.
        // Its own age is its brightness: a pile in its last eight seconds dims out.
        const float fade = std::clamp(VoxelEngine::item_body::fade_of(drop.age), 0.0f, 1.0f);
        const uint8_t layer = atlas_layer(drop.block_id);
        // The merge's pop, the game's own curve (`dropped_items_body.cpp:266-270`): the
        // drawn size grows by `pop_growth`'s half-sine over `kPopTime` and nothing lifts --
        // the old linear bump and its hover were V1's own.
        const float pop_left = static_cast<float>(std::max(0.0, drop.pop));
        float pop_factor = 1.0f;
        if (pop_left > 0.0f) {
            const float merge = VoxelEngine::item_body::merge_scale(drop.count);
            const float growth = merge >= VoxelEngine::item_body::kMergeScaleMax - 0.001f
                                     ? 0.11f
                                     : 0.22f;
            pop_factor = 1.0f + growth * std::sin(3.14159265f *
                                                  (1.0f - pop_left /
                                                                   static_cast<float>(
                                                                       VoxelEngine::item_body::kPopTime)));
        }
        const float grow = pop_factor;
        // The quaternion is kept unit by the solver; a zero one is no turn at all.
        farlands::Vec4 q = drop.rotation;
        const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (length < 1.0e-4f) {
            q = farlands::Vec4{0.0f, 0.0f, 0.0f, 1.0f};
        } else {
            q = farlands::Vec4{q.x / length, q.y / length, q.z / length, q.w / length};
        }
        const farlands::Vec3 origin{drop.position.x, drop.position.y, drop.position.z};

        // The shadow first: a dark copy of the top face on the ground it hovers over, drawn
        // where a body's shadow falls rather than where the body is.
        if (world != nullptr) {
            const int32_t cell_x = static_cast<int32_t>(std::floor(origin.x));
            const int32_t cell_z = static_cast<int32_t>(std::floor(origin.z));
            const int32_t top = static_cast<int32_t>(std::floor(origin.y));
            for (int32_t y = top; y >= top - 5 && y > 0; --y) {
                if (static_cast<VoxelEngine::BlockID>(
                        world->get_block_world(cell_x, y, cell_z)) ==
                    VoxelEngine::BlockIDs::AIR) {
                    continue;
                }
                const float at = static_cast<float>(y + 1) + 0.01f;
                if (at > origin.y) break;
                const float half_x = std::max(0.12f, box_halves_[static_cast<size_t>(first)].x) *
                                     1.1f;
                const float half_z = std::max(0.12f, box_halves_[static_cast<size_t>(first)].z) *
                                     1.1f;
                const float shadow = 0.22f;
                const float shadow_colour[3] = {shadow, shadow, shadow * 1.05f};
                const float uv[4][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};
                // A decal, not a surface: the world's light must not reach it, or the
                // shadow would brighten with the cell it lies in.
                skins.add_quad_unlit(
                    farlands::Vec3{origin.x - half_x, at, origin.z - half_z},
                    farlands::Vec3{origin.x - half_x, at, origin.z + half_z},
                    farlands::Vec3{origin.x + half_x, at, origin.z + half_z},
                    farlands::Vec3{origin.x + half_x, at, origin.z - half_z}, uv,
                    shadow_colour, layer, 1);
                break;
            }
        }

        // An item drops as its sprite, not as a box: the game's `mesh_of` hands an item
        // `build_item_mesh`'s voxelised picture -- front, back and silhouette rims -- where
        // a block gets its shape's boxes. V1's body for an item is the flat plate the
        // sprite's bounds solve as, so the two agree on size and only the picture differed.
        if (VoxelEngine::ItemRegistry::get_instance().is_item(
                static_cast<VoxelEngine::BlockID>(drop.block_id))) {
            const VoxelEngine::MeshGeometry* mesh = item_art::sprite_mesh(drop.block_id);
            if (mesh != nullptr) {
                // The mesh is unit size; the draw scale is the body's own (`kBaseScale *
                // merge_scale`, the same `body_scale` the plate was built with) times the
                // merge pop, exactly the node's `draw_scale`.
                const float scale = VoxelEngine::item_body::body_scale(drop.count) * grow;
                const std::size_t triangles = mesh->indices.size() / 3;
                for (std::size_t t = 0; t < triangles; ++t) {
                    farlands::Vec3 w[3];
                    float uv[3][2];
                    for (int32_t k = 0; k < 3; ++k) {
                        const int32_t vi = mesh->indices[t * 3 + k];
                        const farlands::Vec3 local{
                            mesh->verts[static_cast<std::size_t>(vi) * 3] * scale,
                            mesh->verts[static_cast<std::size_t>(vi) * 3 + 1] * scale,
                            mesh->verts[static_cast<std::size_t>(vi) * 3 + 2] * scale};
                        const farlands::Vec3 turned = turn(q, local);
                        w[k] = farlands::Vec3{origin.x + turned.x, origin.y + turned.y,
                                              origin.z + turned.z};
                        uv[k][0] = mesh->uvs[static_cast<std::size_t>(vi) * 2];
                        uv[k][1] = mesh->uvs[static_cast<std::size_t>(vi) * 2 + 1];
                    }
                    const farlands::Vec3 e1{w[1].x - w[0].x, w[1].y - w[0].y,
                                            w[1].z - w[0].z};
                    const farlands::Vec3 e2{w[2].x - w[0].x, w[2].y - w[0].y,
                                            w[2].z - w[0].z};
                    farlands::Vec3 n{e1.y * e2.z - e1.z * e2.y,
                                     e1.z * e2.x - e1.x * e2.z,
                                     e1.x * e2.y - e1.y * e2.x};
                    const float nl = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                    if (nl > 1.0e-6f) {
                        n = farlands::Vec3{n.x / nl, n.y / nl, n.z / nl};
                    }
                    const float shade = mob_shade::face_shade(n) * fade;
                    const float colour[3] = {shade, shade, shade};
                    skins.add_triangle(w[0], w[1], w[2], uv, colour, layer, 1);
                }
            }
            continue;
        }

        // A block drops as its shape's boxes, each face sampling the cell-space slice of
        // the block's one drop texture the way `build_box_mesh` writes it -- the top face
        // alone on every side was why a dropped block read wrong.
        const VoxelEngine::BlockType& drop_type =
            VoxelEngine::BlockRegistry::get_instance().get_block(
                static_cast<VoxelEngine::BlockID>(drop.block_id));
        // The game's drop mesh has ONE texture (`DroppedItems::mesh_of` asks
        // `BlockTextures::get_texture`, which is `texture_names[0]`, the side face): every
        // side of a dropped grass block reads grass_side, top included. Per-face layers
        // would be a picture the game never draws.
        const int32_t side_layer = drop_type.texture_indices[0];
        const float row_scale = row_scale_.at(static_cast<std::size_t>(drop.shape));
        const farlands::Vec3& row_center =
            row_center_.at(static_cast<std::size_t>(drop.shape));
        for (int32_t box = 0; box < count; ++box) {
            const farlands::Vec3& offset = box_offsets_[static_cast<size_t>(first + box)];
            const farlands::Vec3& half = box_halves_[static_cast<size_t>(first + box)];
            // The box's own reach in the cell's 0..1 space, for the texture slice: the
            // stored offsets are the cell shrunk about `row_center` by `row_scale`, so
            // the inverse puts a corner back where the block's art expects it.
            const float lo[3] = {row_center.x + (offset.x - half.x) / row_scale,
                                 row_center.y + (offset.y - half.y) / row_scale,
                                 row_center.z + (offset.z - half.z) / row_scale};
            const float hi[3] = {row_center.x + (offset.x + half.x) / row_scale,
                                 row_center.y + (offset.y + half.y) / row_scale,
                                 row_center.z + (offset.z + half.z) / row_scale};
            farlands::Vec3 corner[8];
            float cell_pos[8][3];
            for (int32_t i = 0; i < 8; ++i) {
                const float sx = ((i & 1) != 0 ? 1.0f : -1.0f);
                const float sy = ((i & 2) != 0 ? 1.0f : -1.0f);
                const float sz = ((i & 4) != 0 ? 1.0f : -1.0f);
                const farlands::Vec3 local{offset.x + sx * half.x,
                                           offset.y + sy * half.y,
                                           offset.z + sz * half.z};
                const farlands::Vec3 scaled{local.x * grow, local.y * grow, local.z * grow};
                const farlands::Vec3 turned = turn(q, scaled);
                corner[i] = farlands::Vec3{origin.x + turned.x, origin.y + turned.y,
                                           origin.z + turned.z};
                cell_pos[i][0] = row_center.x + local.x / row_scale;
                cell_pos[i][1] = row_center.y + local.y / row_scale;
                cell_pos[i][2] = row_center.z + local.z / row_scale;
            }
            for (int32_t face = 0; face < 6; ++face) {
                const farlands::Vec3 normal = turn(
                    q, farlands::Vec3{kFaceNormals[face][0], kFaceNormals[face][1],
                                      kFaceNormals[face][2]});
                // The game's own face shade, a continuous function of the turned normal --
                // the same weights `item_lighting.gdshaderinc` gives a tumbling body.
                const float shade = mob_shade::face_shade(normal) * fade;
                const float colour[3] = {shade, shade, shade};
                // The texture slice the box covers on this face, the partial-block UV
                // walk `build_box_mesh` writes position-wise (u along the face's
                // horizontal axis, v down from the block top, the far-side flips kept).
                float uv[4][2];
                for (int32_t k = 0; k < 4; ++k) {
                    const int32_t ci = kFaces[face][k];
                    const float x = cell_pos[ci][0];
                    const float y = cell_pos[ci][1];
                    const float z = cell_pos[ci][2];
                    switch (face) {
                        case 0: uv[k][0] = z; uv[k][1] = 1.0f - y; break;
                        case 1: uv[k][0] = z + (1.0f - lo[2] - hi[2]); uv[k][1] = 1.0f - y; break;
                        case 2: uv[k][0] = x; uv[k][1] = lo[2] + hi[2] - z; break;
                        case 3: uv[k][0] = x; uv[k][1] = 1.0f - z; break;
                        case 4: uv[k][0] = lo[0] + hi[0] - x; uv[k][1] = 1.0f - y; break;
                        default: uv[k][0] = x; uv[k][1] = 1.0f - y; break;
                    }
                }
                skins.add_quad(corner[kFaces[face][0]], corner[kFaces[face][1]],
                                corner[kFaces[face][2]], corner[kFaces[face][3]], uv,
                                colour, side_layer > 0 ? side_layer : layer, 1);
            }
        }
    }
}

} // namespace detail
} // namespace vk1
