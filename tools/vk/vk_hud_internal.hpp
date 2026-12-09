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

namespace vk1::detail::hud_detail {

// The name's colour, and the frame around the selected slot: the game's own white on
// a soft black, which reads on grass and on sky.
inline constexpr UiColour kNameColour{255, 255, 255, 235};
inline constexpr UiColour kFrameColour{255, 255, 255, 220};
inline constexpr UiColour kShadowColour{0, 0, 0, 120};
inline constexpr UiColour kCountColour{255, 255, 255, 255};
inline constexpr UiColour kDimColour{0, 0, 0, 140};
inline constexpr UiColour kHoverColour{255, 255, 255, 60};

// The inventory panel's own size in its atlas (`assets/textures/gui/inventory.png`).
inline constexpr float kPanelUnitsW = 218.0f;
inline constexpr float kPanelUnitsH = 207.0f;

// One stack's limit, the number the game's screens pass to the same click rules.
inline constexpr int32_t kMaxStack = 64;

// The chat's own four voices, the node's `chat_detail::color_*` values as bytes, and the
// box its input line sits in.
inline constexpr UiColour kChatSystemColour{255, 217, 102, 255};
inline constexpr UiColour kChatPlayerColour{255, 255, 255, 255};
inline constexpr UiColour kChatErrorColour{255, 115, 115, 255};
inline constexpr UiColour kChatSuccessColour{153, 242, 153, 255};
inline constexpr UiColour kChatBoxColour{0, 0, 0, 150};
inline constexpr UiColour kChatInputColour{235, 235, 235, 255};

} // namespace vk1::detail::hud_detail

#endif // FARLANDS_VK_HUD_INTERNAL_HPP
