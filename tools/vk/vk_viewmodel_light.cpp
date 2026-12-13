// The hand's light and its finishing: the two setters the frame calls, and the one line a run
// prints to say what the fragment stage is doing with them. Split out of `vk_viewmodel.cpp`,
// which was at the size cap when the finishing field arrived; the text is the same.
//
// The model is the game's `assets/shaders/item_lighting.gdshaderinc`, which both the item and
// the viewmodel shader include: the cell's light, the smooth face shade, the darkness floor,
// then saturation and contrast. That include has no rim and no emission term -- a held torch is
// lit by its own light level, which the caller folds into `Push::light` (`glow_` in
// `vk_viewmodel.cpp`) -- so V1 adds neither.

#include "tools/vk/vk_viewmodel.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

void Viewmodel::set_eye_light(float r, float g, float b) {
    eye_light_[0] = r;
    eye_light_[1] = g;
    eye_light_[2] = b;
    // Said once: which model the hand is drawn with, and whether the finishing does anything.
    if (!grade_reported_) {
        grade_reported_ = true;
        std::printf("[v1] item lighting: the cell's light at the eye, the smooth face shade "
                    "(0.60 x, 0.80 z, 1.00 top, 0.50 bottom), saturation %.2f, contrast %.2f, "
                    "darkness %.2f\n",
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
