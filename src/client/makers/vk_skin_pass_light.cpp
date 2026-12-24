// The textured body pass's cell light: see vk_skin_pass.hpp. Split from vk_skin_pass.cpp
// at the line cap -- the pass's own geometry and pipeline are there, the light a primitive
// is read by is here.

#include "src/client/makers/vk_skin_pass.hpp"

#include "core/chunk_map.hpp"
#include "core/light_packing.hpp"
#include "mesh/mesh_builder_types.hpp"

#include <cmath>
#include <cstdint>

namespace vk1 {

void SkinPass::set_light_map(const VoxelEngine::ChunkMap* map) {
    light_map_ = map;
    light_cell_[0] = light_cell_[1] = light_cell_[2] = 0x7FFFFFFF;
}

void SkinPass::light_at(const farlands::Vec3& at, float out[4]) {
    // The word the mesher and the mob shade read (`ChunkMap::get_light_world`), so a body,
    // a pile and the ground under them cannot disagree. A missing map or an unlit cell is
    // open sky, the word the pass used to assume for everything.
    const int32_t cx = static_cast<int32_t>(std::floor(at.x));
    const int32_t cy = static_cast<int32_t>(std::floor(at.y));
    const int32_t cz = static_cast<int32_t>(std::floor(at.z));
    uint16_t word = light_word_;
    if (light_map_ == nullptr) {
        word = VoxelEngine::pack_light(15, 0, 0, 0);
    } else if (cx != light_cell_[0] || cy != light_cell_[1] || cz != light_cell_[2]) {
        word = light_map_->get_light_world(cx, cy, cz);
        light_cell_[0] = cx;
        light_cell_[1] = cy;
        light_cell_[2] = cz;
        light_word_ = word;
    }
    out[0] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_r(word)];
    out[1] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_g(word)];
    out[2] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_b(word)];
    out[3] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_sky(word)];
}

} // namespace vk1
