// The hand's light and its finishing: the two setters the frame calls, and the one line a run
// prints to say what the fragment stage is doing with them. Split out of `vk_viewmodel.cpp`,
// which was at the size cap when the finishing field arrived; the text is the same.
//
// The model is the game's `assets/shaders/item_lighting.gdshaderinc`, which both the item and
// the viewmodel shader include: the cell's light, the smooth face shade, the darkness floor,
// then saturation and contrast. That include has no rim and no emission term -- a held torch is
// lit by its own light level, which the caller folds into `Push::light` (`glow_` in
// `vk_viewmodel.cpp`) -- so V1 adds neither.

#include "src/client/player/vk_viewmodel.hpp"

#include "core/light_packing.hpp"
#include "mesh/mesh_builder_types.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

void Viewmodel::set_eye_light(uint16_t word) {
    // The game's `get_light_at`: each channel through the mesher's brightness curve, so
    // the hand is lit by exactly the light the cell it stands in carries.
    eye_light_target_[0] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_r(word)];
    eye_light_target_[1] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_g(word)];
    eye_light_target_[2] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_b(word)];
    eye_light_target_[3] = VoxelEngine::kBlockBrightness[VoxelEngine::unpack_sky(word)];
    // Said once: which model the hand is drawn with.
    if (!grade_reported_) {
        grade_reported_ = true;
        std::printf("[v1] item lighting: the cell's light at the eye through "
                    "kBlockBrightness, the smooth face shade, the player glow and the "
                    "entity lights, saturation %.2f, contrast %.2f, darkness %.2f\n",
                    static_cast<double>(grade_[0]), static_cast<double>(grade_[1]),
                    static_cast<double>(grade_[2]));
        std::fflush(stdout);
    }
}

void Viewmodel::set_grade(float saturation, float contrast, float darkness) {
    grade_[0] = saturation;
    grade_[1] = contrast;
    grade_[2] = darkness;
}

} // namespace detail
} // namespace vk1
