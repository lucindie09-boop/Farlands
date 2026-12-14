#ifndef FARLANDS_VK_HUD_SHATTER_HPP
#define FARLANDS_VK_HUD_SHATTER_HPP

// -----------------------------------------------------------------------------
// The hearts' own art, as the shatter's masks.
//
// The game keeps one mask per heart state (`Healthbar::build_red_masks`): a texel belongs to the
// mask when the art there is RED -- `Healthbar::is_red`, a texel is red when it is more than half
// opaque, more than half red, and less than half green and blue. A hit then bursts the texels
// that were red before it and are not red after it, so a half heart throws only the half it lost,
// an empty heart throws nothing, and the heart's dark outline never leaves: the mask DIFFERENCE
// is the damage, drawn.
//
// V1's batch cannot read the atlas back into pixels at draw time, so the three 9x9 files are
// decoded once here with the same PNG reader the block art uses, and the masks are kept beside
// the burst they feed. The motion those shards then follow is `ui/shatter_motion.hpp`'s.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {
namespace detail {

struct HeartMasks {
    // One mask per heart state, in `farlands::ui::vitals::Heart`'s order (empty, half, full),
    // which is also the order the gui atlas packs them in.
    static constexpr int32_t kStates = 3;
    static constexpr int32_t kSide = 9;
    static constexpr int32_t kTexels = kSide * kSide;
    uint8_t red[kStates][kTexels] = {};
    bool loaded = false;
};

// Decodes `heart_empty.png`, `heart_half.png` and `heart_full.png` and builds the three masks.
// False, with a printed line naming the file, when one does not decode or is not the row's 9x9:
// a hit then throws nothing rather than a square that is not a heart.
bool load_heart_masks(HeartMasks& out);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_SHATTER_HPP
