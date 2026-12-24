#ifndef FARLANDS_VK_ICON_ART_HPP
#define FARLANDS_VK_ICON_ART_HPP

// -----------------------------------------------------------------------------
// A slot icon's own pixels, for the spent-stack shatter.
//
// The game hands `UIShatter::burst` the icon's rendered art -- `BlockIconArt::pixels`:
// a 16x16 mask of the texels that draw anything and their colours, row-major. V1 cannot
// read the GPU batch back, so the same picture is rebuilt here on the CPU: an item is its
// sprite layer whole, a block is `block_icon::icon_faces` rasterized -- the very faces
// `add_block_icon` would draw, with the lit colour `ui.frag`'s kLit mode computes.
//
// The layer pixels come from the same `load_block_textures` walk the GPU array used, kept
// in a second CPU copy: the upload path discards its `BlockTextures` once the image exists.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {
namespace detail {
namespace icon_art {

struct IconArt {
    static constexpr int32_t kSide = 16;
    static constexpr int32_t kTexels = kSide * kSide;
    // 1 per texel that draws anything, then RGBA per texel, both row-major.
    uint8_t mask[kTexels] = {};
    uint8_t colours[kTexels * 4] = {};
    bool ok = false;
};

// Decodes the block/item layer pixels once. Called from `Hud::create` so the first spent
// stack does not pay for it mid-frame.
void ensure_loaded();

// `id`'s icon art, or nullptr when the id has none (air, an unknown id, an item with no
// sprite). Results are cached per id.
const IconArt* pixels(int32_t id);

} // namespace icon_art
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_ICON_ART_HPP
