// The mob shading rule: see vk_mobs_shade.hpp for what it is and why it is not in vk_mobs.cpp.

#include "src/client/mobs/vk_mobs_shade.hpp"

#include "mesh/mesh_builder_types.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {
namespace detail {
namespace mob_shade {

uint16_t light_word_at(const VoxelEngine::ChunkMap& map, const farlands::Vec3& at) {
    return map.get_light_world(static_cast<int32_t>(std::floor(at.x)),
                               static_cast<int32_t>(std::floor(at.y)),
                               static_cast<int32_t>(std::floor(at.z)));
}

void cell_light(uint16_t word, float sky_intensity, const float sky_tint[3], float out_rgb[3]) {
    const float block[3] = {VoxelEngine::kBlockBrightness[VoxelEngine::unpack_r(word)],
                            VoxelEngine::kBlockBrightness[VoxelEngine::unpack_g(word)],
                            VoxelEngine::kBlockBrightness[VoxelEngine::unpack_b(word)]};
    const float sky = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_sky(word)] * sky_intensity;
    for (int channel = 0; channel < 3; ++channel) {
        out_rgb[channel] = std::max(block[channel], sky * sky_tint[channel]);
    }
}

void cell_light_word(uint16_t word, float out_light[4]) {
    out_light[0] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_r(word)];
    out_light[1] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_g(word)];
    out_light[2] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_b(word)];
    out_light[3] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_sky(word)];
}

float face_shade(const farlands::Vec3& unit) {
    return 0.60f * unit.x * unit.x + 0.80f * unit.z * unit.z +
           (0.75f + 0.25f * unit.y) * unit.y * unit.y;
}

void hit_tint(float rgb[3], float flash) {
    if (flash <= 0.0f) return;
    const float f = flash > 1.0f ? 1.0f : flash;
    const float peak = rgb[0] > rgb[1] ? (rgb[0] > rgb[2] ? rgb[0] : rgb[2])
                                    : (rgb[1] > rgb[2] ? rgb[1] : rgb[2]);
    rgb[0] += (peak - rgb[0]) * f;
    rgb[1] *= 1.0f - f;
    rgb[2] *= 1.0f - f;
}

} // namespace mob_shade
} // namespace detail
} // namespace vk1
