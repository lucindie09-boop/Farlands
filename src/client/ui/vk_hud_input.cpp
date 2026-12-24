// The HUD's keyboard and pointer, as one input path: the keys that drive the screens and the
// clicks that pick a slot.
//
// Split from `vk_hud.cpp` at the line cap, along its responsibility -- that file owns the
// hotbar and the HUD's frame, this one owns what a key press does to it. The order of the
// checks is the behaviour: the title and the chat box own the keyboard while they are up, and
// Escape's press edge is read before either can return. The blocks themselves live in
// `vk_hud_keys.cpp`; `handle_keys` is the sequence, and each block keeps the early return it
// had.

#include "src/client/ui/vk_hud.hpp"

#include "src/client/player/vk_actions.hpp"
#include "src/client/makers/vk_block_maker.hpp"
#include "src/client/ui/vk_hud_internal.hpp"

#include "ui/inventory_layout.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

using hud_detail::kMaxStack;

void Hud::handle_keys(Window* window, VoxelEngine::Inventory& inventory, int& held_block) {
    if (window == nullptr) {
        return;
    }
    attach_window(window);
    now_ = window->now();
    // The F12 pose adjuster reads its own keys here, before anything can return: the keys are
    // edges, and an early return in between would turn a tap into a held key.
    handle_pose_keys(window);

    // Escape's press edge, read EVERY frame and before anything can return: a tracker that
    // a return skips does not measure an edge, it measures how long the key was held by the
    // time it next runs. That is the Escape bug (ui/screen_stack.hpp), and the chat's early
    // return below is exactly where it happened. The title is the other early return: a key
    // held while the title closes is measured here, so it cannot read as a new press after.
    const bool escape_down = window->key_down(Key::kEscape);
    const bool escape_press = escape_edges_.pressed(kEscapeSlot, escape_down);

    // Every press edge, read EVERY frame like Escape's: the curtain's skip is the game's
    // "any press" rule, and a tracker a title or death early-return skips would measure a
    // held key as a fresh press when the cover comes up.
    const bool any_press = window->any_press_edge();

    if (handle_dead_and_title(window)) {
        return;
    }

    handle_curtain_skip(window, any_press);

    // The wheel is drained every frame, even while no screen takes it, so a notch scrolled
    // in the world is not saved up and spent the next time the menu opens.
    const double wheel_notches = window->take_wheel();

    // A binding row that is armed takes the next key or button, whatever it is: Escape cancels,
    // and nothing else reads the keyboard until it is answered.
    if (rebind_target_ != Action::kCount) {
        update_rebind(window);
        return;
    }

    handle_escape_stack(escape_press);
    if (handle_maker_input(window, wheel_notches)) {
        return;
    }
    if (handle_chat_keys(window, inventory)) {
        return;
    }
    handle_world_keys(window, inventory, held_block, wheel_notches);
    handle_menu_keys(window);
    handle_menu_buttons(window);
    handle_inventory_toggle();
    handle_pointer(window, inventory, held_block, wheel_notches);
}

Hud::DropRequest Hud::take_drop_request() {
    const DropRequest request = requests_.drop;
    requests_.drop = DropRequest{};
    return request;
}

bool Hud::take_third_person_toggle() {
    const bool taken = requests_.third_person;
    requests_.third_person = false;
    return taken;
}

} // namespace detail
} // namespace vk1
