// How a dropped pile is drawn: see `vk_items.hpp`.
//
// A pile in the world is a box of the block's own atlas layer, turned by the body's
// quaternion, shaded by which way each face now points and by the cell it lies in, with a
// short pop when two piles merge. It goes through the
// engine's textured pass, which writes depth, so a wall in front of a pile hides it -- the
// HUD's batch could only ever draw over everything.
//
// A pile on its way to the chest is drawn here too: the game keeps the item's own mesh
// node and arcs it to the chest (`DroppedItems::advance_collect`), so the flight is the
// same `draw_pile` body at the flight's position and shrinking scale, not a HUD icon.
//
// Split out of `vk_items.cpp` at the line cap: the body's physics and life are there, the
// picture of it here.

#include "engine/item_drops.hpp"

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "core/item_drop_life.hpp"
#include "core/item_registry.hpp"
#include "core/light_packing.hpp"

#include "src/client/base/vk_item_art.hpp"
#include "src/client/mobs/vk_mobs_shade.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/makers/vk_skin_pass.hpp"
#include "src/client/ui/vk_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>

namespace VoxelEngine {
namespace {

// A block's top face, or an item's sprite: a pile can hold either, and an item id is not a
// block index (`BlockRegistry::get_block` must not see one).
uint8_t atlas_layer(int32_t block_id) {
    const int32_t layer = vk1::item_art::layer_for_id(block_id);
    return static_cast<uint8_t>(layer > 0 ? layer : 0);
}

} // namespace

int32_t ItemDrops::draw(vk1::detail::UiRenderer& ui, VkExtent2D extent, const float view_projection[16],
                        const VoxelEngine::ChunkMap* world) const {
    // Nothing is drawn here any more: resting piles and the collect flights are both
    // `draw_world`'s, through the depth-tested pass, the way the game keeps one mesh node
    // per item for both. The signature stays for the frame's call site.
    (void)ui;
    (void)extent;
    (void)view_projection;
    (void)world;
    return 0;
}

namespace {

// One box face, as indices into its eight corners in this order: bit 0 the high x, bit 1
// the high y, bit 2 the high z. The orders are `build_box_mesh`'s own face tables mapped
// onto those bits -- every entry is planar and wound the way the game's mesh is.
constexpr int32_t kFaces[6][4] = {
    {5, 7, 3, 1}, {0, 2, 6, 4}, {2, 3, 7, 6}, {4, 5, 1, 0}, {4, 6, 7, 5}, {1, 3, 2, 0},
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

void ItemDrops::draw_world(vk1::Overlay& overlay, vk1::SkinPass& skins, const VoxelEngine::ChunkMap* world,
                           const farlands::Vec3& eye) const {
    (void)overlay;
    (void)eye;
    (void)world;
    // Between the last two substeps, by the accumulator's own fraction -- the same
    // blend the player body and the mobs draw with, so a pile glides at any fps.
    const float alpha = render_fraction();
    for (const ItemDrop& drop : drops_) {
        // The cell light is the textured pass's own now (`skin.frag` reads the packed word of
        // the cell each quad's middle is in), so a pile in a dark room is dark and one at
        // noon is not -- with the sky term and the torch falloff the game gives it.
        // Its own age is its brightness: a pile in its last eight seconds dims out.
        const float fade = std::clamp(VoxelEngine::item_body::fade_of(drop.age), 0.0f, 1.0f);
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
        const farlands::Vec3 drawn = drop.drawn_position(alpha);
        const farlands::Vec3 origin{drawn.x, drawn.y, drawn.z};
        // The pile's own eased cell light, the game's `item_light`: every primitive of the
        // drop reads it, so a merged pile cannot half-change brightness across a cell edge.
        const float drop_light[4] = {drop.light.x, drop.light.y, drop.light.z, drop.light.w};

        draw_pile(skins, drop.block_id, drop.shape, origin, q, grow, fade, drop_light);
    }

    // The collect flights: the game keeps each item's own mesh node and arcs it to the
    // chest (`DroppedItems::advance_collect`), shrinking toward `kCollectShrink` -- the
    // same `draw_pile` body at the flight's position, unrotated, at the flight's scale.
    for (size_t i = 0; i < flights_.size(); ++i) {
        const VoxelEngine::item_body::Flight& flight = flights_[i];
        const int32_t shape = flight_shapes_[static_cast<size_t>(i)];
        if (shape < 0 || shape >= static_cast<int32_t>(row_scale_.size())) continue;
        const float drawn = VoxelEngine::item_body::flight_scale(flight, flight.t);
        const farlands::Vec4& lit = flight_lights_[static_cast<size_t>(i)];
        const float light[4] = {lit.x, lit.y, lit.z, lit.w};
        draw_pile(skins, flight_blocks_[static_cast<size_t>(i)], shape,
                  VoxelEngine::item_body::flight_position(flight, flight.t),
                  farlands::Vec4{0.0f, 0.0f, 0.0f, 1.0f},
                  drawn / row_scale_.at(static_cast<std::size_t>(shape)), 1.0f, light);
    }
}

void ItemDrops::draw_pile(vk1::SkinPass& skins, int32_t block_id, int32_t shape,
                          const farlands::Vec3& origin, const farlands::Vec4& q, float grow,
                          float fade, const float light[4]) const {
    if (shape < 0 || shape >= static_cast<int32_t>(box_start_.size())) return;
    const int32_t first = box_start_[static_cast<size_t>(shape)];
    const int32_t count = box_count_[static_cast<size_t>(shape)];
    if (count <= 0) return;
    const uint8_t layer = atlas_layer(block_id);
    // An item drops as its sprite, not as a box: the game's `mesh_of` hands an item
    // `build_item_mesh`'s voxelised picture -- front, back and silhouette rims -- where
    // a block gets its shape's boxes. V1's body for an item is the flat plate the
    // sprite's bounds solve as, so the two agree on size and only the picture differed.
    if (VoxelEngine::ItemRegistry::get_instance().is_item(
            static_cast<VoxelEngine::BlockID>(block_id))) {
        const VoxelEngine::MeshGeometry* mesh = vk1::item_art::sprite_mesh(block_id);
        if (mesh != nullptr) {
            // The mesh is unit size; the draw scale is the shape row's own (`kBaseScale *
            // merge_scale`, the same `body_scale` the plate was built with) times `grow`,
            // exactly the node's `draw_scale`.
            const float scale = row_scale_.at(static_cast<std::size_t>(shape)) * grow;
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
                farlands::Vec3 n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z,
                                 e1.x * e2.y - e1.y * e2.x};
                const float nl = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                if (nl > 1.0e-6f) {
                    n = farlands::Vec3{n.x / nl, n.y / nl, n.z / nl};
                }
                const float shade = vk1::detail::mob_shade::face_shade(n) * fade;
                const float colour[3] = {shade, shade, shade};
                skins.add_triangle(w[0], w[1], w[2], uv, colour, layer, 1, light);
            }
        }
        return;
    }

    // A block drops as its shape's boxes, each face sampling the cell-space slice of
    // the block's one drop texture the way `build_box_mesh` writes it -- the top face
    // alone on every side was why a dropped block read wrong.
    const VoxelEngine::BlockType& drop_type =
        VoxelEngine::BlockRegistry::get_instance().get_block(
            static_cast<VoxelEngine::BlockID>(block_id));
    // The game's drop mesh has ONE texture (`DroppedItems::mesh_of` asks
    // `BlockTextures::get_texture`, which is `texture_names[0]`, the side face): every
    // side of a dropped grass block reads grass_side, top included. Per-face layers
    // would be a picture the game never draws.
    const int32_t side_layer = drop_type.texture_indices[0];
    {
        static std::set<int32_t> reported;
        if (reported.insert(block_id).second) {
            const farlands::Vec3& lo = box_lo_[static_cast<size_t>(first)];
            const farlands::Vec3& hi = box_hi_[static_cast<size_t>(first)];
            std::printf("[v1] dropdiag: block %d layer %d side %d count %d box0 %.3f,%.3f,%.3f..%.3f,%.3f,%.3f light %.2f,%.2f,%.2f,%.2f\n",
                        block_id, static_cast<int>(layer), side_layer, count,
                        lo.x, lo.y, lo.z, hi.x, hi.y, hi.z,
                        light[0], light[1], light[2], light[3]);
            std::fflush(stdout);
        }
    }
    // The drawn shape sits about the body's own centre: the game's node scales the boxes
    // about the middle of their bounds and moves the mesh so that centre is on the node
    // origin. A slab is drawn where it is solved, not half a cell beside it.
    // `ws` is world units per cell unit -- the shape row's scale times `grow`.
    const float ws = row_scale_.at(static_cast<std::size_t>(shape)) * grow;
    float mid[3] = {0.0f, 0.0f, 0.0f};
    {
        const float lo[3] = {box_lo_[static_cast<size_t>(first)].x,
                             box_lo_[static_cast<size_t>(first)].y,
                             box_lo_[static_cast<size_t>(first)].z};
        float hi[3] = {box_hi_[static_cast<size_t>(first)].x,
                       box_hi_[static_cast<size_t>(first)].y,
                       box_hi_[static_cast<size_t>(first)].z};
        float low[3] = {lo[0], lo[1], lo[2]};
        for (int32_t box = 1; box < count; ++box) {
            const size_t at = static_cast<size_t>(first) + static_cast<size_t>(box);
            low[0] = std::min(low[0], box_lo_[at].x);
            low[1] = std::min(low[1], box_lo_[at].y);
            low[2] = std::min(low[2], box_lo_[at].z);
            hi[0] = std::max(hi[0], box_hi_[at].x);
            hi[1] = std::max(hi[1], box_hi_[at].y);
            hi[2] = std::max(hi[2], box_hi_[at].z);
        }
        for (int32_t k = 0; k < 3; ++k) {
            mid[k] = (low[k] + hi[k]) * 0.5f;
        }
    }
    for (int32_t box = 0; box < count; ++box) {
        const size_t at = static_cast<size_t>(first) + static_cast<size_t>(box);
        const farlands::Vec3& blo = box_lo_[at];
        const farlands::Vec3& bhi = box_hi_[at];
        // The box's own reach in the cell's 0..1 space, for the texture slice: the game's
        // `bz0`/`bz1`/`bx0`/`bx1`, measured on the unscaled box itself.
        const float lo[3] = {blo.x, blo.y, blo.z};
        const float hi[3] = {bhi.x, bhi.y, bhi.z};
        farlands::Vec3 corner[8];
        float cell_pos[8][3];
        for (int32_t i = 0; i < 8; ++i) {
            const float cx = ((i & 1) != 0 ? bhi.x : blo.x);
            const float cy = ((i & 2) != 0 ? bhi.y : blo.y);
            const float cz = ((i & 4) != 0 ? bhi.z : blo.z);
            cell_pos[i][0] = cx;
            cell_pos[i][1] = cy;
            cell_pos[i][2] = cz;
            const farlands::Vec3 scaled{(cx - mid[0]) * ws, (cy - mid[1]) * ws,
                                        (cz - mid[2]) * ws};
            const farlands::Vec3 turned = turn(q, scaled);
            corner[i] = farlands::Vec3{origin.x + turned.x, origin.y + turned.y,
                                       origin.z + turned.z};
        }
        for (int32_t face = 0; face < 6; ++face) {
            const farlands::Vec3 normal = turn(
                q, farlands::Vec3{kFaceNormals[face][0], kFaceNormals[face][1],
                                  kFaceNormals[face][2]});
            // The game's own face shade, a continuous function of the turned normal --
            // the same weights `item_lighting.gdshaderinc` gives a tumbling body.
            const float shade = vk1::detail::mob_shade::face_shade(normal) * fade;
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
                            colour, side_layer > 0 ? side_layer : layer, 1, light);
        }
    }
}

} // namespace VoxelEngine
