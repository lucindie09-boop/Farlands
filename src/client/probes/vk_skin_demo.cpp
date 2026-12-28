// `--skin-demo`: the skin this install would wear, printed -- the file, its size and the
// four colours its body takes -- with no window, no GPU and no world. The boxes and the
// projection the face count goes through are the draw's own (`vk_skin_body_internal.hpp`).

#include "src/client/probes/probes.hpp"

#include "src/client/makers/vk_skin.hpp"
#include "src/client/makers/vk_skin_body_internal.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

using namespace skin_body;

int run_skin_demo(const std::string& preferred) {
    std::string error;
    const BodySkin skin = load_body_skin(preferred, &error);
    if (!error.empty()) std::printf("[v1] skin-demo: %s\n", error.c_str());
    print_skin_line(skin);
    std::printf("[v1] skin-demo: layout %s, face %s\n",
                farlands::skin::layout_supported(skin.image) ? "64x64" : "not 64x64",
                skin.loaded ? "decoded" : "built-in");
    // The preview's figure, as the boxes it is drawn from: the preview camera sees this many of
    // their faces at yaw -35 and pitch 14.
    View view;
    view.cos_yaw = std::cos(-35.0f * kDegrees);
    view.sin_yaw = std::sin(-35.0f * kDegrees);
    view.cos_pitch = std::cos(14.0f * kDegrees);
    view.sin_pitch = std::sin(14.0f * kDegrees);
    int32_t seen = 0;
    for (const BodyBox& box : kBodyBoxes) {
        for (int32_t f = 0; f < 6; ++f) {
            if (turned_to_camera(view, box, f, 0.0f, 0.0f)) ++seen;
        }
    }
    std::printf("[v1] skin-demo: preview body %d boxes, 32 units tall, %d faces seen\n",
                static_cast<int>(sizeof(kBodyBoxes) / sizeof(kBodyBoxes[0])),
                static_cast<int>(seen));
    return 0;
}

} // namespace detail
} // namespace vk1
