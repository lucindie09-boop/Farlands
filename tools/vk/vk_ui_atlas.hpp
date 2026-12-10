#ifndef FARLANDS_VK_UI_ATLAS_HPP
#define FARLANDS_VK_UI_ATLAS_HPP

// -----------------------------------------------------------------------------
// The HUD's own art, in one image.
//
// The UI pass samples ONE gui texture, which was the hotbar strip and nothing else. The game's bars
// are four more files -- `heart_full.png`, `heart_half.png`, `heart_empty.png` and `bubble.png`, 9x9
// each -- so this loads them beside the strip and blits all five into one canvas, with a one-texel
// gap between them so a nearest-sample at an edge cannot pick up its neighbour. The title's three
// cards (`Playercard.png`, `Friendscard.png`, `Patchcard.png`) are the last three pieces: they are
// drawn at one art pixel per pixel, so their place in the atlas is also their size on screen.
//
// The art is the game's, untouched: this is layout, not drawing. Every sprite's place comes back as
// atlas units, which is what `UiRenderer::add_gui` takes.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_ui_image.hpp"

#include <array>

namespace vk1 {
namespace detail {

struct GuiAtlas {
    UiImage image;
    GuiSprite hotbar;
    // The three heart states, in the order `farlands::ui::vitals::Heart` counts them:
    // empty, half, full.
    std::array<GuiSprite, 3> heart{};
    GuiSprite bubble;
    // The title's right-hand rail, in the order the screen stacks it.
    GuiSprite profile_card;
    GuiSprite friends_card;
    GuiSprite patch_card;
};

// Loads the eight files and lays them out side by side. False, with the file named, when one does
// not decode: a HUD with no hearts is worse than a run that says why.
[[nodiscard]] bool build_gui_atlas(GuiAtlas& out);

// One of the title's three cards as atlas units: 0 profile, 1 friends, 2 patch. The sprite is
// produced by the same layout `build_gui_atlas` makes, so the title can draw a card into the
// renderer's one gui image without a second copy of the packing arithmetic. The atlas is built
// once on the first call; an atlas that cannot be built returns an empty sprite.
[[nodiscard]] GuiSprite card_sprite(int32_t index);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_UI_ATLAS_HPP
