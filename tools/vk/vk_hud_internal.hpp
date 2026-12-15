#ifndef FARLANDS_VK_HUD_INTERNAL_HPP
#define FARLANDS_VK_HUD_INTERNAL_HPP

// What the HUD's files share: the colours of the text it draws and the atlas numbers the
// inventory panel needs. The hotbar's own geometry stays in vk_hud.cpp, because nothing
// else draws it.
//
// `inline constexpr` rather than a `const` in an anonymous namespace, because three files
// now read these and an internal-linkage copy in each is the thing this tree avoids.

#include "tools/vk/vk_ui.hpp"

#include <cstdint>

namespace VoxelEngine {
struct BlockType;
}

namespace vk1::detail {

// A block's icon as the game renders it (vk_hud_icon.cpp), filling a `size` square at x, y and
// turned `angle` radians about its middle.
void add_iso_icon(UiRenderer& ui, float x, float y, float size, const VoxelEngine::BlockType& type,
                  uint8_t alpha = 255, float angle = 0.0f);

} // namespace vk1::detail

namespace vk1::detail::hud_detail {

// The name's colour, the white of a frame, and a soft black.
inline constexpr UiColour kNameColour{255, 255, 255, 235};
inline constexpr UiColour kFrameColour{255, 255, 255, 220};
inline constexpr UiColour kShadowColour{0, 0, 0, 120};
inline constexpr UiColour kCountColour{255, 255, 255, 255};
// The screens' scrim: the game's 35% black, which both the pack (`inventory_internal.hpp`
// kDimAlpha) and the settings page (`kPanelDimAlpha`) open over the world.
inline constexpr UiColour kDimColour{0, 0, 0, 89};
// The game's text shadow under a name or a count, `Color(0.09, 0.09, 0.09)`.
inline constexpr UiColour kDropShadowColour{23, 23, 23, 255};

// The inventory panel's own size in its atlas (`assets/textures/gui/inventory.png`).
inline constexpr float kPanelUnitsW = 218.0f;
inline constexpr float kPanelUnitsH = 207.0f;

// The game sizes text in units: a label's `font_size` is its units times the screen's scale, in
// pixels of the em. V1's font atlas is rasterised at 36 px of line height, which is 32.2 px of
// em for munro.ttf, so a draw scale of 1.0 is a 32.2-pixel em. `font_scale(10)` is the draw
// scale of a 10-unit label (the hotbar's name, the compass); multiply it by the screen scale.
inline constexpr float kFontEmPixels = 32.22f;
inline constexpr float font_scale(float units) { return units / kFontEmPixels; }
// The game's own sizes: `hotbar_internal.hpp` kNameFontUnits, `compass_hud.hpp` kFontUnits and
// `fps_counter.cpp` kFontUnits.
inline constexpr float kNameFontUnits = 10.0f;
inline constexpr float kCompassFontUnits = 10.0f;
inline constexpr float kFpsFontUnits = 15.0f;
// The name shows for this long after the selection changes, fading over the last part of it
// (`hotbar_internal.hpp` kNameHold, kNameFade).
inline constexpr double kNameHoldSeconds = 2.5;
inline constexpr double kNameFadeSeconds = 0.5;
// Where the held item's name goes: the game's `HotbarDetail::kNameAboveUnits`, the distance
// from the bar's top edge to the label's baseline.
inline constexpr float kNameAboveUnits = 30.0f;
// The pop a slot's icon plays when something ARRIVES in it (`hotbar_internal.hpp`
// kPopTime, kPopGrow): the icon swells about its centre by `1 + kPopGrow * pop^2` and settles
// back over kPopTime seconds. `slot_pop` is the fraction still to run, 1 at the arrival.
inline constexpr double kPopTimeSeconds = 0.18;
inline constexpr double kPopGrow = 0.22;
// The settings, pause and death screens' buttons and labels (`settings_menu.hpp` kUnitFont), a
// tooltip line (`ui_art.cpp`), the hotbar's stack count (`hotbar_draw.cpp`) and the title's
// own status line (`title_screen_internal.hpp` kFooterUnits).
inline constexpr float kMenuFontUnits = 8.0f;
inline constexpr float kFooterFontUnits = 7.0f;
// The F3 panel's own text size, the game's `debug_screen_internal.hpp` kFontUnits.
inline constexpr float kDebugFontUnits = 8.0f;

// One stack's limit, the number the game's screens pass to the same click rules.
inline constexpr int32_t kMaxStack = 64;

// The chat's own four voices, the node's `chat_detail::color_*` values as bytes, and the
// box its input line sits in (black at 55%).
inline constexpr UiColour kChatSystemColour{255, 217, 102, 255};
inline constexpr UiColour kChatPlayerColour{255, 255, 255, 255};
inline constexpr UiColour kChatErrorColour{255, 115, 115, 255};
inline constexpr UiColour kChatSuccessColour{153, 242, 153, 255};
inline constexpr UiColour kChatBoxColour{0, 0, 0, 140};

} // namespace vk1::detail::hud_detail

#endif // FARLANDS_VK_HUD_INTERNAL_HPP
