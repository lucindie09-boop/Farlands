// The HUD's keyboard and pointer, as one input path: the keys that drive the screens and the
// clicks that pick a slot.
//
// Split from `vk_hud.cpp` at the line cap, along its responsibility -- that file owns the
// hotbar and the HUD's frame, this one owns what a key press does to it. The order of the
// checks is the behaviour: the title and the chat box own the keyboard while they are up, and
// Escape's press edge is read before either can return.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_actions.hpp"
#include "tools/vk/vk_block_maker.hpp"
#include "tools/vk/vk_hud_internal.hpp"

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

    // Death owns the input: the world is not driven, the cursor is free, and the one thing
    // read is Respawn. The Escape edge above still runs, so it cannot read as a press later.
    if (fx_.is_dead()) {
        fx_.handle_death_input(window);
        return;
    }

    // The title owns the input while it is up, UNLESS the settings screen it opened is up:
    // that screen has its own keys, which is the one settings screen the doc asks for.
    if (launcher_.active() && !menu_.is_open()) {
        launcher_.drive(*window);
        return;
    }

    // The curtain's skip: any press while the cover runs throws the lattice away from the
    // pointer, the game's `_unhandled_input` rule. Read before the screens below take their
    // own presses, so the press does both -- which is what the game does too.
    if (any_press) {
        uint32_t win_w = 0;
        uint32_t win_h = 0;
        window->window_size(win_w, win_h);
        double cursor_x = 0.0;
        double cursor_y = 0.0;
        window->cursor_pos(cursor_x, cursor_y);
        const float px = win_w != 0
                             ? static_cast<float>(cursor_x) *
                                   static_cast<float>(extent_.width) /
                                   static_cast<float>(win_w)
                             : 0.0f;
        const float py = win_h != 0
                             ? static_cast<float>(cursor_y) *
                                   static_cast<float>(extent_.height) /
                                   static_cast<float>(win_h)
                             : 0.0f;
        launcher_.curtain_press(px, py);
    }
    // The wheel is drained every frame, even while no screen takes it, so a notch scrolled
    // in the world is not saved up and spent the next time the menu opens.
    const double wheel_notches = window->take_wheel();

    // A binding row that is armed takes the next key or button, whatever it is: Escape cancels,
    // and nothing else reads the keyboard until it is answered.
    if (rebind_target_ != Action::kCount) {
        update_rebind(window);
        return;
    }

    // Which screen the key closes is `ui/screen_stack.hpp`'s rule, not a chain of flags
    // here: the stack is kept level with the four screens, Escape closes the top one, and
    // only an empty stack opens the pause menu. One press, one screen.
    {
        namespace ui = farlands::ui;
        screen_stack_.sync(ui::Screen::kMenu, menu_.is_open());
        screen_stack_.sync(ui::Screen::kInventory, screens_.inventory_open());
        screen_stack_.sync(ui::Screen::kTable, screens_.table_open());
        screen_stack_.sync(ui::Screen::kChat, chat_.is_open());
        screen_stack_.sync(ui::Screen::kWand, wand_.open);
        if (escape_press) {
            // The Tools page and its three makers are screens of their own over the world: Escape
            // closes one, and a maker goes back to the page that opened it rather than to the
            // world, which is the game's own Back.
            if (tools_screen().is_open()) {
                tools_screen().close();
            } else if (skin_maker().is_open()) {
                if (!skin_maker().dismiss_top()) {
                    skin_maker().close();
                    tools_screen().open();
                }
            } else if (liquid_lab_screen().is_open()) {
                liquid_lab_screen().close();
                tools_screen().open();
            } else if (block_maker().is_open()) {
                if (!block_maker().dismiss_top()) {
                    block_maker().close();
                    tools_screen().open();
                }
            } else if (screen_stack_.top() == ui::Screen::kMenu && menu_.shader_open()) {
                // The game's `back_page_for` sends every page but the makers back to the pause
                // column, a shader's own page included; its own Back button is what returns to
                // the list (`settings_menu_state.cpp:124-134`).
                menu_.back_to_pause();
            } else if (!screen_stack_.escape()) {
                // With nothing over the world, Escape opens the pause column: the game's own
                // rule, and Resume is what takes it back down.
                menu_.open_pause();
            } else {
                // Whatever the stack closed, the screen's own flag follows it.
                if (!screen_stack_.contains(ui::Screen::kMenu)) {
                    // A settings page opened from the pause column goes back there, not to
                    // the world: one Escape closes the page, a second closes the pause.
                    if (menu_.settings_from_pause()) {
                        menu_.back_to_pause();
                    } else {
                        menu_.close();
                    }
                }
                screens_.set_inventory_open(screen_stack_.contains(ui::Screen::kInventory));
                screens_.set_table_open(screen_stack_.contains(ui::Screen::kTable));
                wand_.open = screen_stack_.contains(ui::Screen::kWand);
                if (!screen_stack_.contains(ui::Screen::kChat) && chat_.is_open()) chat_.close();
            }
        }
    }

    // The Tools page and its three makers, while one is up: the pointer is the only input they
    // take, and no other screen or key is read until it closes, which is what the game's maker
    // pages do. The pointer is handed in every frame, not only while a button is down, because
    // the screens track the press and the release themselves.
    if (maker_open()) {
        pointer_.hover_slot = -1;
        uint32_t win_w = 0;
        uint32_t win_h = 0;
        window->window_size(win_w, win_h);
        window->cursor_pos(pointer_.cursor_x, pointer_.cursor_y);
        if (win_w != 0 && win_h != 0) {
            const float px = static_cast<float>(pointer_.cursor_x) *
                             static_cast<float>(extent_.width) / static_cast<float>(win_w);
            const float py = static_cast<float>(pointer_.cursor_y) *
                             static_cast<float>(extent_.height) / static_cast<float>(win_h);
            pointer_.x = px;
            pointer_.y = py;
            pointer_.known = true;
            if (tools_screen().is_open()) {
                tools_screen().pointer(*window, px, py);
            } else if (skin_maker().is_open()) {
                skin_maker().pointer(*window, px, py);
            } else if (liquid_lab_screen().is_open()) {
                liquid_lab_screen().scroll(wheel_notches);
                liquid_lab_screen().pointer(*window, px, py);
            } else if (block_maker().is_open()) {
                block_maker().pointer(*window, px, py);
            }
        }
        // The makers' name fields and the lab's seed/name fields take Backspace on the
        // press edge, and the lab's seed submits on Enter -- the same edge rule the
        // menu's search follows. (The menu's own backspace path sits below this early
        // return, so the makers need their own.)
        const bool maker_backspace_down = window->key_down(Key::kBackspace);
        if (maker_backspace_down && !key_edges_.maker_backspace) {
            if (skin_maker().is_open() && skin_maker().name_focused()) {
                skin_maker().name_backspace();
            } else if (block_maker().is_open() && block_maker().name_focused()) {
                block_maker().name_backspace();
            } else if (liquid_lab_screen().is_open() &&
                       liquid_lab_screen().text_focused()) {
                liquid_lab_screen().field_backspace();
            }
        }
        key_edges_.maker_backspace = maker_backspace_down;
        const bool maker_enter_down = window->key_down(Key::kEnter);
        if (maker_enter_down && !key_edges_.maker_enter &&
            liquid_lab_screen().is_open() && liquid_lab_screen().text_focused()) {
            liquid_lab_screen().field_submit();
        }
        key_edges_.maker_enter = maker_enter_down;
        return;
    }

    // toggle_chat opens the chat, and a slash opens it with the slash already typed -- the
    // action is the game's, the slash is V1's convenience.
    // A settings page, the pack or the table owns the keyboard while it is up: the game's
    // `Chat::_input` returns before it reads `toggle_chat` (`chat.cpp:193-200`).
    const bool chat_open_down = input_.pressed(Action::kToggleChat);
    const bool slash_down = window->key_down(Key::kSlash);
    if (!chat_.is_open() && !screen_open()) {
        if ((chat_open_down && !key_edges_.chat_open) || (slash_down && !key_edges_.slash)) {
            chat_.open();
            if (slash_down && !key_edges_.slash) {
                chat_.on_char('/');
            }
        }
    }
    key_edges_.chat_open = chat_open_down;
    key_edges_.slash = slash_down;

    // While the box is open it takes the keys, and nothing else acts on them: typing a
    // digit must not pick a hotbar slot.
    if (chat_.is_open()) {
        static constexpr Key kChatKeys[7] = {Key::kEscape,    Key::kEnter,
                                            Key::kBackspace, Key::kTab,
                                            Key::kUp,        Key::kDown,
                                            Key::kKeypadEnter};
        for (int i = 0; i < 7; ++i) {
            const bool down = window->key_down(kChatKeys[i]);
            if (down && !key_edges_.chat[i]) {
                chat_.on_key(kChatKeys[i], true);
            }
            key_edges_.chat[i] = down;
        }
        if (chat_.take_submit()) {
            chat_.submit(inventory);
        }
        // `chat_draw.cpp::_gui_input`: only the open chat takes the mouse, and a left press
        // on a span the last draw recorded is the click -- a copy line or a teleport spot.
        uint32_t chat_win_w = 0;
        uint32_t chat_win_h = 0;
        window->window_size(chat_win_w, chat_win_h);
        if (chat_win_w != 0 && chat_win_h != 0) {
            window->cursor_pos(pointer_.cursor_x, pointer_.cursor_y);
            const float px = static_cast<float>(pointer_.cursor_x) *
                             static_cast<float>(extent_.width) / static_cast<float>(chat_win_w);
            const float py = static_cast<float>(pointer_.cursor_y) *
                             static_cast<float>(extent_.height) / static_cast<float>(chat_win_h);
            const bool down = window->mouse_down(MouseButton::kLeft);
            chat_panel_.chat_pointer(px, py, down);
        }
        return;
    }
    // The hotbar's digits are actions as well (hotbar_1..9), so a slot is as bindable as a step:
    // the game reads KEY_1..KEY_9 in code and has no action for them, which is why these nine are
    // V1's own rather than the game's. Like the game's `_input` (`player_controller_input.cpp`)
    // and `Hotbar::_input`, a screen up keeps the digits for itself -- typing or browsing must
    // not move the held slot.
    if (!screen_open()) {
        for (int32_t slot = 0; slot < VoxelEngine::Inventory::HOTBAR_SIZE; ++slot) {
            if (input_.pressed(hotbar_action(slot))) {
                inventory.select_slot(slot);
                held_block = static_cast<int>(inventory.get_selected_block());
            }
        }
    }

    // The wheel changes the hotbar slot while the world has the input, which is the game's
    // `Hotbar::_input` (`hotbar.cpp:287-296`): up is the previous slot, down the next, and the
    // nine slots wrap. A screen that is up takes the wheel for its own scroll instead.
    if (!screen_open() && wheel_notches != 0.0) {
        const int32_t slots = VoxelEngine::Inventory::HOTBAR_SIZE;
        const int32_t step = wheel_notches > 0.0 ? slots - 1 : 1;
        inventory.select_slot((inventory.get_selected_slot() + step) % slots);
        held_block = static_cast<int>(inventory.get_selected_block());
    }

    // The two world actions the HUD owns: the third-person toggle and dropping what the
    // bar shows. Both are the game's own actions, so a rebound key does the same thing.
    // The game toggles third person even with a screen up, without mouse capture
    // (`player_controller_input.cpp:178-181`); only a field taking letters keeps it out.
    const bool typing_in_search = menu_.is_open() && menu_.search_focused();
    if (!typing_in_search && input_.pressed(Action::kToggleThirdPerson)) {
        requests_.third_person = true;
    }
    // `screen_open` keeps a screen that is up from spending the drop: the pack's drop below is
    // the pack's own path.
    if (!screen_open()) {
        if (input_.pressed(Action::kDropItem)) {
            request_drop(inventory, inventory.get_selected_slot(),
                         window->key_down(Key::kLeftControl));
        }
    }

    // The menu's four arrows and its two page keys. They act on the press edge like
    // everything else, and they do nothing while the menu is closed.
    if (menu_.is_open()) {
        static constexpr Key kMenuKeys[6] = {Key::kUp,          Key::kDown,
                                            Key::kLeft,        Key::kRight,
                                            Key::kLeftBracket, Key::kRightBracket};
        // Tab reaches the page's Back and Done, as the game's focusable buttons do; a page
        // leaves the focus behind, so a new page starts on its rows.
        if (menu_.take_tab_edge(window->key_down(Key::kTab))) {
            menu_.cycle_footer_focus(1);
        }
        for (int i = 0; i < 6; ++i) {
            const bool down = window->key_down(kMenuKeys[i]);
            if (down && !key_edges_.menu[i]) {
                const bool vertical = i < 2;
                const int32_t direction = (i == 0 || i == 2 || i == 4) ? -1 : 1;
                if (i >= 4) {
                    // `[` and `]`: a page back or forward.
                    menu_.next_page(direction);
                    menu_.set_footer_focus(Menu::Footer::kNone);
                } else if (menu_.footer_focus() != Menu::Footer::kNone) {
                    // The footer holds the keyboard: Left and Right walk Back and Done, and Up or
                    // Down gives the rows their keys back and moves the selection.
                    if (!vertical) {
                        menu_.cycle_footer_focus(direction);
                    } else {
                        menu_.set_footer_focus(Menu::Footer::kNone);
                        menu_.move_selection(direction);
                    }
                } else if (vertical) {
                    menu_.move_selection(direction);
                } else {
                    menu_.adjust(direction);
                }
            }
            key_edges_.menu[i] = down;
        }
        // Backspace edits the search field while the Settings page is up. On the press edge like
        // every other key, so a held key deletes one character, not the line.
        const bool backspace_down = window->key_down(Key::kBackspace);
        if (backspace_down && !key_edges_.menu_backspace) {
            if (skin_maker().is_open() && skin_maker().name_focused()) {
                skin_maker().name_backspace();
            } else if (block_maker().is_open() && block_maker().name_focused()) {
                block_maker().name_backspace();
            } else {
                menu_.search_backspace();
            }
        }
        key_edges_.menu_backspace = backspace_down;
    }

    // Enter presses the selected row when it is a button -- V1's Quit. On the press edge and
    // only with the menu up, so the key the chat box uses for a line is not stolen there.
    // Enter presses the selected row when it is a button (V1's Quit, Reset All) and arms the
    // capture when it is a binding -- the row says which by its key, not by its kind, because
    // both are buttons to look at.
    const bool menu_enter_down = window->key_down(Key::kEnter);
    // Space is the game's second way to press a focused button, so it presses the footer the same
    // way Enter does. A binding row that is armed owns every key, and this path is below that
    // capture, so the two cannot fight.
    const bool menu_space_edge = menu_.take_space_edge(window->key_down(Key::kSpace));
    if (menu_.is_open() && menu_enter_down && !key_edges_.menu_enter) {
        if (menu_.footer_focus() != Menu::Footer::kNone) {
            menu_.press_footer(menu_.footer_focus());
        } else {
            const Action target = action_from_row_key(menu_.row_key(menu_.selected()));
            if (target != Action::kCount) {
                arm_rebind(target, window);
            } else {
                menu_.activate();
            }
        }
    }
    key_edges_.menu_enter = menu_enter_down;
    if (menu_.is_open() && menu_space_edge && menu_.footer_focus() != Menu::Footer::kNone) {
        menu_.press_footer(menu_.footer_focus());
    }

    // A binding row pressed with the pointer: the click asked for the capture, and the HUD is
    // what owns the next key.
    std::string arm_key;
    if (menu_.take_arm_request(arm_key)) {
        const Action target = action_from_row_key(arm_key);
        if (target != Action::kCount) {
            arm_rebind(target, window);
        }
    }

    // The pause column's buttons name their action and the driver performs the two that need
    // the window. Resume and the page switches have already moved the menu itself.
    switch (menu_.take_pause_action()) {
        case Menu::PauseAction::kQuit:
            std::printf("[v1] pause: quit\n");
            std::fflush(stdout);
            window->request_close();
            break;
        case Menu::PauseAction::kTools:
            // The game's pause column opens its Tools page from this entry; V1 opens the same
            // page, whose rows are the three makers and the spawn. The menu goes with the press,
            // so the page is the screen the pointer answers.
            tools_screen().open();
            menu_.close();
            std::printf("[v1] tools: the Tools page\n");
            std::fflush(stdout);
            break;
        default:
            break;
    }

    // E opens the screen and closes it again, on the press edge; Escape closes the top screen,
    // and with everything closed it opens the menu -- which is the game's own Escape, one
    // screen at a time.
    // toggle_inventory: the game's action, so a rebound key opens the pack. The game's
    // `Inventory::_input` returns while the settings page or the table is up, so E is a letter
    // there and not a second screen over the first (`inventory.cpp:62-72`).
    if (input_.pressed(Action::kToggleInventory) && !menu_.is_open() && !screens_.table_open() &&
        !wand_.open) {
        const bool opening = !screens_.inventory_open();
        screens_.set_inventory_open(opening);
        if (opening) {
            menu_.close();
        }
    }
    if (menu_.is_open()) {
        pointer_.hover_slot = -1;
        update_menu_pointer(window, wheel_notches);
        return;
    }
    // The wand's build menu is a pointer screen like the pack and the table: its cards are
    // the only input it takes, and nothing else reads the mouse until it closes.
    if (wand_.open) {
        pointer_.hover_slot = -1;
        uint32_t wand_win_w = 0;
        uint32_t wand_win_h = 0;
        window->window_size(wand_win_w, wand_win_h);
        window->cursor_pos(pointer_.cursor_x, pointer_.cursor_y);
        if (wand_win_w != 0 && wand_win_h != 0) {
            const float px = static_cast<float>(pointer_.cursor_x) *
                             static_cast<float>(extent_.width) / static_cast<float>(wand_win_w);
            const float py = static_cast<float>(pointer_.cursor_y) *
                             static_cast<float>(extent_.height) / static_cast<float>(wand_win_h);
            wand_pointer(window, px, py, wheel_notches);
        }
        return;
    }
    // The pack OR the table: the table's own pointer rules live in `vk_hud_crafting_input.cpp`,
    // reached through the same `inventory_pointer` dispatch. Without the table here its clicks
    // never ran -- `open_table` closes the pack, so the inventory flag alone locked the screen
    // out.
    if (!screens_.inventory_open() && !screens_.table_open()) {
        pointer_.hover_slot = -1;
        return;
    }

    // The screens' own pointer rules: the pack's in `vk_hud_inventory_input.cpp`, the table's
    // in `vk_hud_crafting_input.cpp`.
    screens_.inventory_pointer(window, inventory, held_block, wheel_notches);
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
