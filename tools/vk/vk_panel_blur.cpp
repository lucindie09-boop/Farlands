// The panel's blur: the run's post effects, plus the chain's `blur` while a screen is open.
// Split from vk_scene.cpp at the line cap; see vk_panel_blur.hpp.

#include "tools/vk/vk_panel_blur.hpp"

#include "tools/vk/vk_post.hpp"

namespace vk1 {
namespace detail {

void sync_panel_blur(PostChain& post, const std::vector<std::string>& base, bool open) {
    // One chain and one screen state: the loop calls this every frame, and the chain is only
    // rebuilt when the answer changes.
    static bool shown = false;
    if (open == shown) {
        return;
    }
    shown = open;
    std::vector<std::string> wanted = base;
    if (open) {
        // The registry's own entry: six passes, the game's BlurChain.
        wanted.emplace_back("blur");
    }
    post.set_effects(wanted);
}

} // namespace detail
} // namespace vk1
