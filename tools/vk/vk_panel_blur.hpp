#ifndef FARLANDS_VK_PANEL_BLUR_HPP
#define FARLANDS_VK_PANEL_BLUR_HPP

// The blur behind an open menu, through the post chain the run already has.
//
// The game's `SettingsMenu::blur_begin` raises the player's own blur while a screen is up and
// `blur_end` puts the player's values back; V1 has no player blur to borrow, so the panel's blur
// is the chain's `blur` effect added to the run's own list. The frame loop calls this once a
// frame; it reads the chain's state itself and does nothing until a screen opens or closes,
// because `PostChain::set_effects` rebuilds the pass list and reads `data/shaders.json`.

#include <string>
#include <vector>

namespace vk1 {
namespace detail {

class PostChain;

// True once the chain reflects `open`: the run's effects, plus `blur` while a screen is open.
// Defined in vk_panel_blur.cpp; split from vk_scene.cpp at the line cap.
void sync_panel_blur(PostChain& post, const std::vector<std::string>& base, bool open);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PANEL_BLUR_HPP
