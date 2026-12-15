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
#include "core/light_packing.hpp"

#include "tools/vk/vk_item_art.hpp"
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
// The face's uv corners, in the same order as `kFaces`.
constexpr float kFaceUVs[4][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};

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

// The face's own shade, in the game's order: a top face full, a bottom half, the sides
// between. A body that has tumbled is shaded by where the face now points, not by where
// the box was authored, so a rolling pile flashes its faces like the game's does.
float face_shade(const farlands::Vec3& normal) {
    if (normal.y > 0.5f) return 1.0f;
    if (normal.y < -0.5f) return 0.5f;
    if (std::fabs(normal.x) > std::fabs(normal.z)) return 0.7f;
    return 0.85f;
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
        // The cell it lies in, through the packed word the mesher reads: a pile in a dark
        // room is dark, and one at noon is not.
        float lit = 1.0f;
        if (world != nullptr) {
            const uint16_t word = world->get_light_world(
                static_cast<int32_t>(std::floor(drop.position.x)),
                static_cast<int32_t>(std::floor(drop.position.y)),
                static_cast<int32_t>(std::floor(drop.position.z)));
            const int32_t block_level = std::max({VoxelEngine::unpack_r(word),
                                                  VoxelEngine::unpack_g(word),
                                                  VoxelEngine::unpack_b(word)});
            const int32_t level = std::max(
                block_level, static_cast<int32_t>(VoxelEngine::unpack_sky(word)));
            lit = std::max(0.2f, static_cast<float>(level) / 15.0f);
        }
        // Its own age is its brightness: a pile in its last eight seconds dims out.
        const float fade = std::clamp(VoxelEngine::item_body::fade_of(drop.age), 0.0f, 1.0f);
        const uint8_t layer = atlas_layer(drop.block_id);
        // The merge's pop: the body is drawn a little bigger and a little higher while the
        // join is fresh, so a merge reads as an event and not as a pile that changed size.
        const float bump = kMergePopSeconds > 0.0
                               ? static_cast<float>(std::max(0.0, drop.pop) / kMergePopSeconds)
                               : 0.0f;
        const float grow = 1.0f + 0.15f * bump;
        const float lift = 0.06f * bump;
        // The quaternion is kept unit by the solver; a zero one is no turn at all.
        farlands::Vec4 q = drop.rotation;
        const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (length < 1.0e-4f) {
            q = farlands::Vec4{0.0f, 0.0f, 0.0f, 1.0f};
        } else {
            q = farlands::Vec4{q.x / length, q.y / length, q.z / length, q.w / length};
        }
        const farlands::Vec3 origin{drop.position.x, drop.position.y + lift, drop.position.z};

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
                const float shadow = 0.22f * lit;
                const float shadow_colour[3] = {shadow, shadow, shadow * 1.05f};
                const float uv[4][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};
                skins.add_quad(
                    farlands::Vec3{origin.x - half_x, at, origin.z - half_z},
                    farlands::Vec3{origin.x - half_x, at, origin.z + half_z},
                    farlands::Vec3{origin.x + half_x, at, origin.z + half_z},
                    farlands::Vec3{origin.x + half_x, at, origin.z - half_z}, uv,
                    shadow_colour, layer, 1);
                break;
            }
        }

        for (int32_t box = 0; box < count; ++box) {
            const farlands::Vec3& offset = box_offsets_[static_cast<size_t>(first + box)];
            const farlands::Vec3& half = box_halves_[static_cast<size_t>(first + box)];
            farlands::Vec3 corner[8];
            for (int32_t i = 0; i < 8; ++i) {
                const farlands::Vec3 local{offset.x + ((i & 1) != 0 ? half.x : -half.x),
                                           offset.y + ((i & 2) != 0 ? half.y : -half.y),
                                           offset.z + ((i & 4) != 0 ? half.z : -half.z)};
                const farlands::Vec3 scaled{local.x * grow, local.y * grow, local.z * grow};
                const farlands::Vec3 turned = turn(q, scaled);
                corner[i] = farlands::Vec3{origin.x + turned.x, origin.y + turned.y,
                                           origin.z + turned.z};
            }
            for (int32_t face = 0; face < 6; ++face) {
                const farlands::Vec3 normal = turn(
                    q, farlands::Vec3{kFaceNormals[face][0], kFaceNormals[face][1],
                                      kFaceNormals[face][2]});
                const float shade = face_shade(normal) * lit * fade;
                const float colour[3] = {shade, shade, shade};
                skins.add_quad(corner[kFaces[face][0]], corner[kFaces[face][1]],
                                corner[kFaces[face][2]], corner[kFaces[face][3]], kFaceUVs,
                                colour, layer, 1);
            }
        }
    }
}

} // namespace detail
} // namespace vk1
