// `--block-painter-demo`: one stroke on a block's 16x16, one save, and the file read back
// through the same image reader a gallery card uses -- the Block Maker's round trip with no
// window and no GPU. The painter rules are `vk_skin_paint.cpp`'s; the two image helpers are
// `vk_block_maker.cpp`'s own anonymous-namespace pair, duplicated below because that file
// still needs them for `BlockMakerScreen::open()` and an anonymous namespace cannot be
// shared across translation units.

#include "src/client/makers/vk_block_maker.hpp"

#include "src/client/makers/vk_png_write.hpp"
#include "src/client/makers/vk_skin_maker_internal.hpp"
#include "src/client/render/vk_texture_sources.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace page_paint = VoxelEngine::skin_paint;

// Duplicated from vk_block_maker.cpp's anonymous namespace (same names, same bodies): the
// game file's `load_block_image` and `block_start_image` stay for `open()`, and this probe
// reads the same two files through the same NEAREST resize.

// BlockManager's own atlas: every face maps the same 16x16 picture.
constexpr int32_t kAtlas = 16;

// A PNG on disk as a 16x16 atlas image: BlockManager::resized_to_atlas's NEAREST resize,
// or an empty image when the file will not decode.
farlands::skin::Image load_block_image(const std::string& path) {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    if (!decode_image_rgba8(path, width, height, pixels) || width <= 0 || height <= 0) {
        return {};
    }
    farlands::skin::Image image;
    image.width = static_cast<int32_t>(width);
    image.height = static_cast<int32_t>(height);
    image.pixels = std::move(pixels);
    if (image.width != kAtlas || image.height != kAtlas) {
        // NEAREST onto the atlas, the game's resize: these are pixels, and a filtered
        // resize would invent colours the painter never chose.
        farlands::skin::Image resized;
        resized.width = kAtlas;
        resized.height = kAtlas;
        resized.pixels.resize(static_cast<std::size_t>(kAtlas) * kAtlas * 4u);
        for (int32_t y = 0; y < kAtlas; ++y) {
            for (int32_t x = 0; x < kAtlas; ++x) {
                const int32_t sx = x * image.width / kAtlas;
                const int32_t sy = y * image.height / kAtlas;
                const std::size_t from =
                    (static_cast<std::size_t>(sy) * image.width + sx) * 4u;
                const std::size_t to =
                    (static_cast<std::size_t>(y) * kAtlas + x) * 4u;
                for (int c = 0; c < 4; ++c) resized.pixels[to + c] = image.pixels[from + c];
            }
        }
        return resized;
    }
    return image;
}

// The stone texture, then a white atlas so the painter always has texels. BlockManager's
// own order also tries `userdata/current_block.png` first, but that file is untracked local
// state: a golden made on a machine that has one cannot match a clean checkout, so the
// probe starts from the shipped texture instead.
farlands::skin::Image block_start_image() {
    farlands::skin::Image image = load_block_image("assets/textures/blocks/stone.png");
    if (!image.empty()) return image;
    image.width = kAtlas;
    image.height = kAtlas;
    image.pixels.assign(static_cast<std::size_t>(kAtlas) * kAtlas * 4u, 255);
    return image;
}

}  // namespace

int run_block_maker_demo() {
    // A headless round trip: one stroke, one save, and the file read back through the same
    // image reader a gallery card uses. No window and no GPU, which is the check a machine
    // without a display can run.
    const farlands::skin::Image image = block_start_image();
    if (image.empty()) {
        std::printf("[v1] block maker demo: no block to paint\n");
        std::fflush(stdout);
        return 1;
    }
    SkinPainter painter = make_skin_painter(image, {255, 255, 255, 255});
    painter.face = whole_skin_atlas(image);
    const int32_t pressed = skin_press(painter, 4, 4);
    skin_drag(painter, 7, 4);
    skin_release(painter, 7, 4);
    std::printf("[v1] block maker demo: painted %d texel(s), %d stroke(s), tool '%s'\n",
                pressed, painter.history.depth(),
                page_paint::tool_name(painter.tool));
    const char* path = "userdata/blocks/v1_maker_demo.png";
    std::string error;
    if (!write_png_rgba(path, painter.image.pixels.data(), painter.image.width,
                        painter.image.height, &error)) {
        std::printf("[v1] block maker demo: save failed: %s\n", error.c_str());
        std::fflush(stdout);
        return 1;
    }
    const farlands::skin::Image back = load_block_image(path);
    const std::array<std::uint8_t, 4> before = painter.image.at(4, 4);
    const std::array<std::uint8_t, 4> after = back.at(4, 4);
    std::printf("[v1] block maker demo: wrote %s, read back %dx%d, texel 4,4 %u,%u,%u,%u "
                "against %u,%u,%u,%u\n",
                path, back.width, back.height, before[0], before[1], before[2], before[3],
                after[0], after[1], after[2], after[3]);
    std::fflush(stdout);
    return !back.empty() && before == after ? 0 : 1;
}

}  // namespace detail
}  // namespace vk1
