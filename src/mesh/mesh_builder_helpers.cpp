#include "mesh/mesh_builder.hpp"

namespace VoxelEngine {

// The small static helpers declared in mesh_builder.hpp, split out for the
// 500-line cap. They were inline in the class; the bodies are unchanged.

bool MeshBuilder::is_side_face(FaceDirection direction) {
    return direction == FaceDirection::Right ||
           direction == FaceDirection::Left ||
           direction == FaceDirection::Front ||
           direction == FaceDirection::Back;
}

bool MeshBuilder::is_fluid_drawn(BlockID id, const BlockRegistry& registry) noexcept {
    return mesh_fluid::family_of(id, registry.get_block_fast(id)) != FluidKind::None;
}

int MeshBuilder::compute_face_rotation(int32_t x, int32_t y, int32_t z, FaceDirection dir) {
    int32_t wx = x + static_cast<int32_t>(dir) * 7;
    int32_t wz = z + y * 3;
    return ((wx * 13 + wz * 17) & 3);
}

void MeshBuilder::apply_uv_rotation(float& u, float& v, int rotation) {
    if (rotation == 0) return;
    float uc = u - 0.5f;
    float vc = v - 0.5f;
    switch (rotation) {
        case 1: u = 0.5f - vc; v = 0.5f + uc; break; //  90°
        case 2: u = 0.5f - uc; v = 0.5f - vc; break; // 180°
        case 3: u = 0.5f + vc; v = 0.5f - uc; break; // 270°
        default: break;
    }
}

bool MeshBuilder::block_face_rotates(BlockID id, int tex_idx) noexcept {
    switch (id) {
        case BlockIDs::AIR:
        case BlockIDs::SURFACE_WATER:
        case BlockIDs::SURFACE_LAVA:
        case BlockIDs::SURFACE_ACID:
        case BlockIDs::WATER:
        case BlockIDs::LEAVES:
        case BlockIDs::LIGHT_BLOCK:
        case BlockIDs::LIGHT_RED:
        case BlockIDs::LIGHT_GREEN:
        case BlockIDs::LIGHT_BLUE:
            return false;
        case BlockIDs::GRASS:
            return tex_idx == 2 || tex_idx == 3;
        default:
            return true;
    }
}

int MeshBuilder::get_face_rotation(BlockID block_id, int32_t x, int32_t y, int32_t z,
                                   FaceDirection dir, int dir_index) {
    if (is_side_face(dir)) return 0;
    if (!block_face_rotates(block_id, kDirToTexIdx[dir_index])) return 0;
    return compute_face_rotation(x, y, z, dir);
}

} // namespace VoxelEngine
