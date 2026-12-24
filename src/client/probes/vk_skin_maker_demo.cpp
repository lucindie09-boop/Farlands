// `--skin-maker-demo`: a headless round trip through the Skin Maker's paint pass -- one
// stroke, one save to `userdata/skins/`, and the file read back through the reader a run
// wears. No window and no GPU, which is the check a machine without a display can run.
// The screen's own half stays in vk_skin_maker.cpp.

#include "src/client/probes/probes.hpp"

#include "src/client/makers/vk_png_write.hpp"
#include "src/client/makers/vk_skin.hpp"
#include "src/client/makers/vk_skin_maker_internal.hpp"
#include "src/client/makers/vk_skin_paint.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

namespace page_paint = VoxelEngine::skin_paint;

int run_skin_maker_demo() {
    // A headless round trip: one stroke, one save, and the file read back through the reader a
    // run wears. No window and no GPU, which is the check a machine without a display can run.
    const BodySkin skin = load_body_skin("skin");
    if (skin.image.empty()) {
        std::printf("[v1] skin maker demo: no skin to paint\n");
        std::fflush(stdout);
        return 1;
    }
    SkinPainter painter = make_skin_painter(skin.image, {255, 255, 255, 255});
    painter.face = whole_skin_atlas(skin.image);
    const int32_t pressed = skin_press(painter, 9, 9);
    skin_drag(painter, 12, 9);
    skin_release(painter, 12, 9);
    std::printf("[v1] skin maker demo: painted %d texel(s), %d stroke(s), tool '%s'\n",

                pressed, painter.history.depth(),
                page_paint::tool_name(painter.tool));
    const char* path = "userdata/skins/v1_maker_demo.png";
    std::string error;
    if (!write_png_rgba(path, painter.image.pixels.data(), painter.image.width,
                        painter.image.height, &error)) {
        std::printf("[v1] skin maker demo: save failed: %s\n", error.c_str());

        std::fflush(stdout);
        return 1;
    }
    const BodySkin back = load_body_skin("v1_maker_demo");
    const std::array<std::uint8_t, 4> before = painter.image.at(9, 9);
    const std::array<std::uint8_t, 4> after = back.image.at(9, 9);
    std::printf("[v1] skin maker demo: wrote %s, read back %dx%d, texel 9,9 %u,%u,%u,%u "
                "against %u,%u,%u,%u\n",

                path, back.image.width, back.image.height, before[0], before[1], before[2],
                before[3], after[0], after[1], after[2], after[3]);
    std::fflush(stdout);
    return back.loaded && before == after ? 0 : 1;
}

}  // namespace detail
}  // namespace vk1
