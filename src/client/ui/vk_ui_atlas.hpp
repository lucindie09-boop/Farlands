#ifndef FARLANDS_VK_UI_ATLAS_HPP
#define FARLANDS_VK_UI_ATLAS_HPP

// -----------------------------------------------------------------------------
// The HUD's own art, in one image.
//
// The UI pass samples ONE gui texture, which was the hotbar strip and nothing else. The game's bars
// are four more files -- `heart_full.png`, `heart_half.png`, `heart_empty.png` and `bubble.png`, 9x9
// each -- so this loads them beside the strip and blits all five into one canvas, with a one-texel
// gap between them so a nearest-sample at an edge cannot pick up its neighbour. The title's three
// cards (`Playercard.png`, `Friendscard.png`, `Patchcard.png`) follow: they are drawn at one art
// pixel per pixel, so their place in the atlas is also their size on screen. The settings page's
// panel (`effect_background.png`) and the square button (`button_square.png`) are the last two,
// with the cap a nine-slice stretch keeps beside them.
//
// The art is the game's, untouched: this is layout, not drawing. Every sprite's place comes back as
// atlas units, which is what `UiRenderer::add_gui` takes.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_ui_image.hpp"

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
    // The screens' own art: the settings page's plate (`effect_background.png`) and a square
    // button (`button_square.png`), each with the cap its corners keep.
    GuiSlice panel;
    GuiSlice button;
    // The game's widgets, from the same gui folder: the settings row's button
    // (`button.png`, 200 x 20, cap 4), the slider's track (`slider_button.png`, 200 x 20),
    // its handle (`slider.png`, 8 x 20), and the three 20 x 20 icons a row's reset and a
    // heading's buttons use.
    GuiSlice row_button;
    // The title rows' own art: `test_menu_button.png`, 200 x 40, which the game stretches to
    // the row rather than nine-slicing (`title_ui::button_texture`).
    GuiSprite title_button;
    GuiSlice slider_track;
    GuiSprite slider_handle;
    GuiSprite undo;
    GuiSprite export_icon;
    GuiSprite import_icon;
    // `settings_button.png`: the square a shader's row carries to open that shader's own page
    // (`make_icon_button(settings_menu_detail::settings_texture())`).
    GuiSprite settings_icon;
    // The crafting table's own panel (`crafting_table.png`, 218 x 205).
    GuiSprite table;
    // The tooltip's frame (`tooltip.png`), with the two-texel cap its corners keep.
    GuiSlice tooltip;
    // The game's selection and hover textures: a crop of the slot's own art with only its fill
    // recoloured (`hotbar.cpp` build_fill_highlight_texture, `inventory_slots.cpp`
    // build_hover_texture), made here the same way.
    GuiSprite slot_selected;
    GuiSprite slot_hover;
    GuiSprite craft_hover;
    GuiSprite out_hover;
    // The wand menu's own art: the large square its cards wear (`button_square_large.png`,
    // stretched with no 9-slice, as the game's `make_tile` does) and its close button
    // (`close_button.png`, the tab row's last widget).
    GuiSprite card_button;
    GuiSprite close_button;
    // The player's own skin (`assets/textures/skin.png`), for the profile card's portrait:
    // the game draws its 8x8 head region, so the sprite handed out is that sub-rect.
    GuiSprite skin_head;
    // The campfire menu's own art (`campfire_menu.png`, 218 x 235) and the two
    // overlays it composites per frame: the flame's remaining height
    // (`campfire_flame.png`, 16 x 19, drawn bottom-up) and the arrow's progress
    // (`campfire_arrow.png`, 23 x 15, drawn left-right).
    GuiSprite campfire_menu;
    GuiSprite campfire_flame;
    GuiSprite campfire_arrow;
    // The stations' hover: a crop of the menu's own station fill recoloured the
    // same way (`campfire_menu.png`'s `(51,35,26)` box), so the dark interior --
    // the slot's shadow -- lights up under the icon like a pack slot's does.
    GuiSprite campfire_station_hover;
};

// Loads the game's files and lays them out side by side. False, with the file named, when one
// does not decode: a HUD with no hearts is worse than a run that says why.
[[nodiscard]] bool build_gui_atlas(GuiAtlas& out);

// One of the title's three cards as atlas units: 0 profile, 1 friends, 2 patch. The sprite is
// produced by the same layout `build_gui_atlas` makes, so the title can draw a card into the
// renderer's one gui image without a second copy of the packing arithmetic. The atlas is built
// once on the first call; an atlas that cannot be built returns an empty sprite.
[[nodiscard]] GuiSprite card_sprite(int32_t index);

// The profile card's portrait: the 8x8 head region of `assets/textures/skin.png`
// (`title_screen_draw.cpp`, `draw_profile`'s `Rect2(8, 8, 8, 8)`), as atlas units. Same
// once-built atlas as `card_sprite`; an atlas that cannot be built returns an empty sprite.
[[nodiscard]] GuiSprite skin_head_sprite();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_UI_ATLAS_HPP
