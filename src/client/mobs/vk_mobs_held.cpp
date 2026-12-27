// The held item's seat, built once a (model, arm, item): see vk_mobs_held.hpp.

#include "src/client/mobs/vk_mobs_held.hpp"

#include "core/block_types.hpp"
#include "core/item_pose_table.hpp"
#include "core/viewmodel_meshes.hpp"
#include "render/player_grip.hpp"
#include "src/client/base/vk_item_art.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The item pose names, from the same file the body and the viewmodel read. A run without it still
// seats every item as ITEM, which is the common case.
const VoxelEngine::ItemPoseTable& item_poses() {
    static VoxelEngine::ItemPoseTable table;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        std::ifstream poses("data/items.json");
        if (poses) {
            std::ostringstream text;
            text << poses.rdbuf();
            std::string error;
            (void)table.load_from_json(text.str(), &error);
        }
    }
    return table;
}

// The mesh a held id draws: an item is its sprite's own voxel columns, a block its selection boxes
// through `build_box_mesh` (the game's `held_mesh_of`). `owned` holds a block's mesh; an item's
// sprite lives in the item art, so the pointer stays valid after this returns.
const VoxelEngine::MeshGeometry* held_mesh_of(int32_t item_id, bool is_item,
                                              VoxelEngine::MeshGeometry& owned,
                                              int32_t& hand_layer) {
    if (is_item) return item_art::sprite_mesh(item_id);
    const VoxelEngine::BlockType& type = VoxelEngine::BlockRegistry::get_instance().get_block(
        static_cast<VoxelEngine::BlockID>(item_id));
    std::vector<float> box;
    if (type.selection_boxes.empty()) {
        box = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    } else {
        for (const VoxelEngine::BlockAABB& selection : type.selection_boxes) {
            box.insert(box.end(), {selection.min[0], selection.min[1], selection.min[2],
                                   selection.max[0], selection.max[1], selection.max[2]});
        }
    }
    owned = VoxelEngine::build_box_mesh(box);
    hand_layer = type.texture_indices[0] > 0 ? type.texture_indices[0] : 0;
    return &owned;
}

} // namespace

HeldSeat build_held_seat(const VoxelEngine::obj::Part& arm_part, size_t model_index,
                         int32_t arm_ordinal, int32_t item_id) {
    HeldSeat seat;
    seat.model_index = model_index;
    seat.arm_ordinal = arm_ordinal;
    seat.item_id = item_id;
    const int32_t sprite = item_art::layer_for_item_id(item_id);
    const bool is_item = sprite >= 0;
    seat.hand_layer = sprite;
    // A block's own pose name decides whether it is held like a tool (`ITEM2`) or a cube.
    const bool item2 =
        is_item && std::string(VoxelEngine::pose_name(item_poses().pose_for_id(
                     static_cast<VoxelEngine::BlockID>(item_id)))) == "ITEM2";
    VoxelEngine::MeshGeometry owned;
    const VoxelEngine::MeshGeometry* mesh = held_mesh_of(item_id, is_item, owned, seat.hand_layer);
    if (mesh == nullptr || mesh->verts.size() < 3 || mesh->indices.size() < 3) return seat;

    // The shoulder pivot and the arm box in the arm's own frame: the top INNER edge.
    const float pz = 0.5f * (arm_part.min.z + arm_part.max.z);
    const farlands::Vec3 pivot = arm_ordinal == 0
                                     ? farlands::Vec3{arm_part.max.x, arm_part.max.y, pz}
                                     : farlands::Vec3{arm_part.min.x, arm_part.max.y, pz};
    const double arm_min[3] = {static_cast<double>(arm_part.min.x) - pivot.x,
                               static_cast<double>(arm_part.min.y) - pivot.y,
                               static_cast<double>(arm_part.min.z) - pivot.z};
    const double arm_max[3] = {static_cast<double>(arm_part.max.x) - pivot.x,
                               static_cast<double>(arm_part.max.y) - pivot.y,
                               static_cast<double>(arm_part.max.z) - pivot.z};
    VoxelEngine::player_grip::MeshBox mesh_box{{1e9, 1e9, 1e9}, {-1e9, -1e9, -1e9}};
    for (size_t v = 0; v + 2 < mesh->verts.size(); v += 3) {
        for (int axis = 0; axis < 3; ++axis) {
            const double c = mesh->verts[v + axis];
            mesh_box.min[axis] = std::min(mesh_box.min[axis], c);
            mesh_box.max[axis] = std::max(mesh_box.max[axis], c);
        }
    }
    const double seat_pivot[3] = {0.0, 0.0, 0.0};
    const VoxelEngine::player_grip::Grip grip = VoxelEngine::player_grip::seat_of(
        seat_pivot, arm_min, arm_max, mesh_box, is_item, item2, true);
    const std::size_t triangles = mesh->indices.size() / 3;
    seat.triangles.reserve(triangles);
    for (std::size_t t = 0; t < triangles; ++t) {
        HeldTriangle triangle;
        for (int32_t corner = 0; corner < 3; ++corner) {
            const std::size_t vi =
                static_cast<std::size_t>(mesh->indices[t * 3 + static_cast<std::size_t>(corner)]);
            const double sx = mesh->verts[vi * 3] * grip.size;
            const double sy = mesh->verts[vi * 3 + 1] * grip.size;
            const double sz = mesh->verts[vi * 3 + 2] * grip.size;
            const VoxelEngine::player_grip::Vec3 turned =
                VoxelEngine::player_grip::turn_point(sx, sy, sz, grip.turn);
            const farlands::Vec3 local{static_cast<float>(pivot.x + grip.grip[0] + turned.x),
                                       static_cast<float>(pivot.y + grip.grip[1] + turned.y),
                                       static_cast<float>(pivot.z + grip.grip[2] + turned.z)};
            switch (corner) {
                case 0: triangle.a = local; break;
                case 1: triangle.b = local; break;
                default: triangle.c = local; break;
            }
            triangle.uv[corner][0] = mesh->uvs.size() >= vi * 2 + 2 ? mesh->uvs[vi * 2] : 0.0f;
            triangle.uv[corner][1] = mesh->uvs.size() >= vi * 2 + 2 ? mesh->uvs[vi * 2 + 1] : 0.0f;
        }
        const farlands::Vec3 ab{triangle.b.x - triangle.a.x, triangle.b.y - triangle.a.y,
                                triangle.b.z - triangle.a.z};
        const farlands::Vec3 ac{triangle.c.x - triangle.a.x, triangle.c.y - triangle.a.y,
                                triangle.c.z - triangle.a.z};
        const farlands::Vec3 n{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z,
                               ab.x * ac.y - ab.y * ac.x};
        const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        // A face with no area keeps a zero normal, which the pose reads as "no shade to turn":
        // the old path shaded it 1.0 for the same reason.
        triangle.normal = length > 1.0e-6f
                              ? farlands::Vec3{n.x / length, n.y / length, n.z / length}
                              : farlands::Vec3{0.0f, 0.0f, 0.0f};
        seat.triangles.push_back(triangle);
    }
    // One line a run: the seat the game's grip rule chose, so a wrongly gripped item is visible
    // rather than merely odd-looking.
    std::printf("[v1] mobs: held %d on arm %d, grip %.3f,%.3f,%.3f size %.3f reach %.3f "
                "tris %zu\n",
                item_id, arm_ordinal, grip.grip[0], grip.grip[1], grip.grip[2], grip.size,
                grip.reach, triangles);
    std::fflush(stdout);
    return seat;
}

} // namespace detail
} // namespace vk1
