// The blur a screen borrows, and the player's own Screen Blur switch.
// Split from vk_scene.cpp at the line cap; see vk_panel_blur.hpp.

#include "tools/vk/vk_panel_blur.hpp"

#include "tools/vk/vk_hud.hpp"
#include "tools/vk/vk_post.hpp"
#include "tools/vk/vk_window.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

namespace {

// The game's numbers for a screen's own blur: `inventory_internal.hpp` kBlurStrength/kBlurOffset
// and `settings_menu.hpp` kPanelBlurStrength/kPanelBlurOffset are both these two, so the pack and
// the pause menu blur the world the same way.
constexpr float kPanelStrength = 0.6f;
constexpr float kPanelOffset = 1.4f;

// What the chain was last told, so one call a frame is a read and not a rebuild. `player_switch`
// is the game's `BlurChain::player_switch_`: -1 the player has not touched Screen Blur, 0 they
// turned it off, 1 on, and their choice outlives a screen that borrowed the pass.
struct BlurState {
    bool started = false;
    bool shown = false;
    bool key_down = false;
    int32_t player_switch = -1;
    // The player's own pair while a screen holds the pass, so closing it hands back what the
    // player had rather than the panel's.
    bool holding = false;
    float held_amount = 0.0f;
    float held_radius = 0.0f;
};

BlurState state;

bool listed(const std::vector<std::string>& ids) {
    return std::find(ids.begin(), ids.end(), "blur") != ids.end();
}

} // namespace

bool blur_screen_open(Hud& hud) {
    return hud.menu().is_open() || hud.inventory_open();
}

void sync_panel_blur(PostChain& post, const std::vector<std::string>& base, bool open,
                     Window* window) {
    // The game's Screen Blur switch: N, and only while no screen is up, because with a screen up
    // the keyboard belongs to the screen (`ShaderOverlay::handle_input` asks the mouse mode).
    const bool down = window != nullptr && !open && window->key_down(Key::kN);
    if (down && !state.key_down) {
        state.player_switch = state.player_switch == 1 ? 0 : 1;
        std::printf("[v1] blur: Screen Blur %s, N pressed\n",
                    state.player_switch == 1 ? "on" : "off");
        std::fflush(stdout);
    }
    state.key_down = down;

    // The run's own list may already hold the entry (`--effect blur`), in which case the
    // player's switch is what turns it off. A run without it gets the chain only when the player
    // or a screen asks for it, which is the game's registry switch being off by default.
    const bool from_run = listed(base);
    if (!state.started) {
        // The chain was built with the run's list a moment ago, so the first frame adds nothing.
        state.started = true;
        state.shown = from_run;
    }
    const bool wanted = open || (state.player_switch >= 0 ? state.player_switch == 1 : from_run);
    if (wanted != state.shown) {
        state.shown = wanted;
        std::vector<std::string> effects = base;
        if (wanted && !from_run) {
            effects.emplace_back("blur");
        } else if (!wanted && from_run) {
            effects.erase(std::remove(effects.begin(), effects.end(), "blur"), effects.end());
        }
        post.set_effects(effects);
    }
    // The numbers: the panel's while it holds the pass, the player's own otherwise. The game sets
    // them before the switch, so the first frame a screen is up is already its own blur.
    if (open && !state.holding) {
        state.holding = true;
        state.held_amount = post.blur_amount();
        state.held_radius = post.blur_radius();
        post.set_blur(kPanelStrength, kPanelOffset);
    } else if (!open && state.holding) {
        state.holding = false;
        post.set_blur(state.held_amount, state.held_radius);
    }
}

} // namespace detail
} // namespace vk1
