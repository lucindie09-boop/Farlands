// The heart masks: see vk_hud_shatter.hpp for why the art is decoded rather than read back.
//
// The files are the game's own (`assets/textures/gui/heart_*.png`), the same three the gui atlas
// blits into the HUD's image, decoded here a second time because a mask needs the pixels and the
// draw path only ever has a rectangle of them.

#include "src/client/ui/vk_hud_shatter.hpp"

#include "src/client/render/vk_texture_sources.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

// `Healthbar::is_red`, in the bytes the decoder hands back: the art is drawn in 8-bit channels,
// so the game's 0.5 comparisons are the byte against 127.5.
[[nodiscard]] bool is_red(const std::vector<uint8_t>& pixels, size_t at) {
    return pixels[at + 3] > 127 && pixels[at] > 127 && pixels[at + 1] < 128 &&
           pixels[at + 2] < 128;
}

} // namespace

bool load_heart_masks(HeartMasks& out) {
    // Empty, half, full: `farlands::ui::vitals::Heart`'s order.
    const char* const paths[HeartMasks::kStates] = {
        "assets/textures/gui/heart_empty.png",
        "assets/textures/gui/heart_half.png",
        "assets/textures/gui/heart_full.png",
    };
    for (int32_t state = 0; state < HeartMasks::kStates; ++state) {
        int width = 0;
        int height = 0;
        std::vector<uint8_t> pixels;
        if (!decode_image_rgba8(paths[state], width, height, pixels)) {
            std::fprintf(stderr, "hurt: %s did not decode; a hit throws no shards\n",
                         paths[state]);
            return false;
        }
        // The row's own grid (`ui/vitals_bar.hpp`): a 9-texel sprite. A file of another size
        // would put its texels at the wrong places under the hearts.
        if (width != HeartMasks::kSide || height != HeartMasks::kSide) {
            std::fprintf(stderr, "hurt: %s is %dx%d, not the row's %dx%d\n", paths[state], width,
                         height, static_cast<int>(HeartMasks::kSide),
                         static_cast<int>(HeartMasks::kSide));
            return false;
        }
        // Row-major, y down, which is the order `shatter::drop_shard` counts texels in and the
        // order the image decodes in, so a shard starts where its texel was drawn.
        for (int32_t texel = 0; texel < HeartMasks::kTexels; ++texel) {
            out.red[state][texel] =
                is_red(pixels, static_cast<size_t>(texel) * 4u) ? 1u : 0u;
        }
    }
    out.loaded = true;
    return true;
}

bool load_hotbar_floor(HotbarFloor& out) {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
    if (!decode_image_rgba8("assets/textures/gui/hotbar.png", width, height, pixels)) {
        std::fprintf(stderr, "hurt: hotbar.png did not decode; shards land on a flat line\n");
        return false;
    }
    if (width <= 0 || height <= 0 ||
        pixels.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 4u) {
        std::fprintf(stderr, "hurt: hotbar.png decoded to %dx%d with no pixels\n", width,
                     height);
        return false;
    }
    out.columns = width < farlands::ui::shatter::kMaxFloorColumns
                      ? width
                      : farlands::ui::shatter::kMaxFloorColumns;
    if (width > farlands::ui::shatter::kMaxFloorColumns) {
        std::fprintf(stderr, "hurt: hotbar.png is %d columns wide, the floor table holds %d\n",
                     width, farlands::ui::shatter::kMaxFloorColumns);
    }
    for (int32_t x = 0; x < out.columns; ++x) {
        out.top[x] = -1;
        for (int32_t y = 0; y < height; ++y) {
            // The game's scan asks alpha > 0.0; in bytes that is any nonzero alpha.
            if (pixels[(static_cast<size_t>(y) * static_cast<size_t>(width) +
                        static_cast<size_t>(x)) * 4u + 3u] != 0) {
                out.top[x] = y;
                break;
            }
        }
    }
    return true;
}

} // namespace detail
} // namespace vk1
