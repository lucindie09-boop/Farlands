#ifndef FARLANDS_VK_PANEL_BLUR_HPP
#define FARLANDS_VK_PANEL_BLUR_HPP

// The blur behind an open screen, and the player's own Screen Blur switch.
//
// The game's `Inventory::blur_begin` and `SettingsMenu::blur_begin` raise the player's own blur
// while a screen is up -- at the panel's numbers, 0.6 strength and 1.4 offset, which both screens
// share -- and `blur_end` puts the player's values back. The game's `ShaderOverlay::handle_input`
// turns the same registry entry on and off with N while the mouse is captured. V1 has one blur
// and no per-screen copies of it, so both cases are the chain's `blur` effect added to the
// chain's own list, at the numbers the case calls for. The frame loop calls this once a frame; it reads
// the chain's state itself and does nothing until a screen opens or closes or N is pressed,
// because `PostChain::set_effects` rebuilds the pass list and reads `data/shaders.json`.

#include <string>
#include <vector>

namespace vk1 {

class Window;

namespace detail {

class Hud;
class PostChain;

// True while a screen that blurs the world in the game is up: the pack, the pause menu and the
// settings page, which are the game's two `blur_begin` callers. The title, the chat and the
// death sheet do not blur, because the game's own rules do not.
[[nodiscard]] bool blur_screen_open(Hud& hud);

// Brings the chain in line with `open` (a screen holds the pass) and with the N key when
// `window` is not null. It edits the chain's own list and keeps no copy of it, so a switch set
// on the Shaders page is still on when a screen closes. Defined in vk_panel_blur.cpp; split
// from vk_scene.cpp at the line cap.
void sync_panel_blur(PostChain& post, bool open, Window* window);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_PANEL_BLUR_HPP
