// The blur a screen borrows, and the player's own Screen Blur switch.
// Split from vk_scene.cpp at the line cap; see vk_panel_blur.hpp.

#include "src/client/ui/vk_panel_blur.hpp"

#include "src/client/ui/vk_hud.hpp"
#include "src/client/render/vk_post.hpp"
#include "src/client/platform/vk_window.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The game's numbers for a screen's own blur: `inventory_internal.hpp` kBlurStrength/kBlurOffset
// and `settings_menu.hpp` kPanelBlurStrength/kPanelBlurOffset are both these two, so the pack and
// the pause menu blur the world the same way.
constexpr float kPanelStrength = 0.6f;
constexpr float kPanelOffset = 1.4f;

// What this file has done to the chain. `panel_added` is the one thing it must remember: it is
// the pass a screen put there, and the pass this takes back out. Everything else is the chain's
// own list, so a switch on the Shaders page is not undone by a screen closing.
struct BlurState {
    bool key_down = false;
    bool panel_added = false;
    bool holding = false;
    // The player's own pair while a screen holds the pass, so closing it hands back what the
    // player had rather than the panel's.
    float held_amount = 0.2f;
    float held_radius = 1.8f;
};

BlurState state;

bool listed(const std::vector<std::string>& ids) {
    return std::find(ids.begin(), ids.end(), "blur") != ids.end();
}

// The chain's list with `blur` in it or out of it: a copy, because `set_effects` replaces the
// list the caller reads.
std::vector<std::string> list_with(const std::vector<std::string>& ids, bool blur) {
    std::vector<std::string> effects = ids;
    if (blur) {
        effects.emplace_back("blur");
    } else {
        effects.erase(std::remove(effects.begin(), effects.end(), "blur"), effects.end());
    }
    return effects;
}

} // namespace

bool blur_screen_open(Hud& hud) {
    // The game's blur belongs to the menu, and the Tools page and the two makers that are its
    // pages blur the world with it (`SettingsMenu::blur_begin`). The liquid lab is the exception:
    // it is its own overlay with a heavier scrim, not a menu page, so it borrows no blur.
    return hud.menu().is_open() || hud.inventory_open() || tools_screen().is_open() ||
           block_maker().is_open() || skin_maker().is_open();
}

void sync_panel_blur(PostChain& post, bool open, Window* window) {
    // The game's Screen Blur switch: N, and only while no screen is up, because with a screen up
    // the keyboard belongs to the screen (`ShaderOverlay::handle_input` asks the mouse mode). It
    // edits the chain's own list, which is the one list the picture follows.
    const bool down = window != nullptr && !open && window->key_down(Key::kN);
    if (down && !state.key_down) {
        const bool on = !listed(post.effect_ids());
        post.set_effects(list_with(post.effect_ids(), on));
        std::printf("[v1] blur: Screen Blur %s, N pressed\n", on ? "on" : "off");
        std::fflush(stdout);
    }
    state.key_down = down;

    if (open) {
        // A screen's pass: added when the list does not already hold it, which is also what
        // puts it back if a menu row drops it while the screen is up. The screen still wants
        // its blur, so the panel's numbers go with it.
        if (!listed(post.effect_ids())) {
            post.set_effects(list_with(post.effect_ids(), true));
            state.panel_added = true;
        }
        if (!state.holding) {
            state.holding = true;
            state.held_amount = post.blur_amount();
            state.held_radius = post.blur_radius();
            post.set_blur(kPanelStrength, kPanelOffset);
        }
        return;
    }

    // The screen is gone: this takes back only the pass it put there. A blur the player asked
    // for -- the run's `--effect blur`, the Shaders page's switch, the N key -- stays.
    if (state.panel_added) {
        state.panel_added = false;
        post.set_effects(list_with(post.effect_ids(), false));
    }
    if (state.holding) {
        state.holding = false;
        post.set_blur(state.held_amount, state.held_radius);
    }
}

} // namespace detail
} // namespace vk1
