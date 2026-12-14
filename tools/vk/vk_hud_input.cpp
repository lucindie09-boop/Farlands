// The HUD's keyboard and pointer, as one input path: the keys that drive the screens and the
// clicks that pick a slot.
//
// Split from `vk_hud.cpp` at the line cap, along its responsibility -- that file owns the
// hotbar and the HUD's frame, this one owns what a key press does to it. The order of the
// checks is the behaviour: the title and the chat box own the keyboard while they are up, and
// Escape's press edge is read before either can return.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_actions.hpp"
#include "tools/vk/vk_block_gallery.hpp"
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

    // Death owns the input: the world is not driven, the cursor is free, and the one thing
    // read is Respawn. The Escape edge above still runs, so it cannot read as a press later.
    if (dead_) {
        handle_death_input(window);
        return;
    }

    // The title owns the input while it is up, UNLESS the settings screen it opened is up:
    // that screen has its own keys, which is the one settings screen the doc asks for.
    if (launcher_.active() && !menu_.is_open()) {
        launcher_.drive(*window);
        return;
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
        screens_.sync(ui::Screen::kMenu, menu_.is_open());
        screens_.sync(ui::Screen::kInventory, open_);
        screens_.sync(ui::Screen::kTable, table_open_);
        screens_.sync(ui::Screen::kChat, chat_.is_open());
        if (escape_press) {
            // The Tools page and its three makers are screens of their own over the world: Escape
            // closes one, and a maker goes back to the page that opened it rather than to the
            // world, which is the game's own Back.
            if (tools_screen().is_open()) {
                tools_screen().close();
            } else if (skin_maker().is_open()) {
                skin_maker().close();
                tools_screen().open();
            } else if (liquid_lab_screen().is_open()) {
                liquid_lab_screen().close();
                tools_screen().open();
            } else if (block_gallery().is_open()) {
                block_gallery().close();
                tools_screen().open();
            } else if (screens_.top() == ui::Screen::kMenu && menu_.shader_open()) {
                // The game's `back_page_for` sends every page but the makers back to the pause
                // column, a shader's own page included; its own Back button is what returns to
                // the list (`settings_menu_state.cpp:124-134`).
                menu_.back_to_pause();
            } else if (!screens_.escape()) {
                // With nothing over the world, Escape opens the pause column: the game's own
                // rule, and Resume is what takes it back down.
                menu_.open_pause();
            } else {
                // Whatever the stack closed, the screen's own flag follows it.
                if (!screens_.contains(ui::Screen::kMenu)) {
                    // A settings page opened from the pause column goes back there, not to
                    // the world: one Escape closes the page, a second closes the pause.
                    if (menu_.settings_from_pause()) {
                        menu_.back_to_pause();
                    } else {
                        menu_.close();
                    }
                }
                open_ = screens_.contains(ui::Screen::kInventory);
                table_open_ = screens_.contains(ui::Screen::kTable);
                if (!screens_.contains(ui::Screen::kChat) && chat_.is_open()) chat_.close();
            }
        }
    }

    // The Tools page and its three makers, while one is up: the pointer is the only input they
    // take, and no other screen or key is read until it closes, which is what the game's maker
    // pages do. The pointer is handed in every frame, not only while a button is down, because
    // the screens track the press and the release themselves.
    if (maker_open()) {
        hover_slot_ = -1;
        uint32_t win_w = 0;
        uint32_t win_h = 0;
        window->window_size(win_w, win_h);
        window->cursor_pos(mouse_x_, mouse_y_);
        if (win_w != 0 && win_h != 0) {
            const float px = static_cast<float>(mouse_x_) *
                             static_cast<float>(extent_.width) / static_cast<float>(win_w);
            const float py = static_cast<float>(mouse_y_) *
                             static_cast<float>(extent_.height) / static_cast<float>(win_h);
            pointer_x_ = px;
            pointer_y_ = py;
            pointer_known_ = true;
            if (tools_screen().is_open()) {
                tools_screen().pointer(*window, px, py);
            } else if (skin_maker().is_open()) {
                skin_maker().pointer(*window, px, py);
            } else if (liquid_lab_screen().is_open()) {
                liquid_lab_screen().scroll(wheel_notches);
                liquid_lab_screen().pointer(*window, px, py);
            } else if (block_gallery().is_open()) {
                block_gallery().pointer(*window, px, py);
            }
        }
        return;
    }

    // toggle_chat opens the chat, and a slash opens it with the slash already typed -- the
    // action is the game's, the slash is V1's convenience.
    // A settings page, the pack or the table owns the keyboard while it is up: the game's
    // `Chat::_input` returns before it reads `toggle_chat` (`chat.cpp:193-200`).
    const bool chat_open_down = input_.pressed(Action::kToggleChat);
    const bool slash_down = window->key_down(Key::kSlash);
    if (!chat_.is_open() && !screen_open()) {
        if ((chat_open_down && !chat_open_down_) || (slash_down && !slash_down_)) {
            chat_.open();
            if (slash_down && !slash_down_) {
                chat_.on_char('/');
            }
        }
    }
    chat_open_down_ = chat_open_down;
    slash_down_ = slash_down;

    // While the box is open it takes the keys, and nothing else acts on them: typing a
    // digit must not pick a hotbar slot.
    if (chat_.is_open()) {
        static constexpr Key kChatKeys[6] = {Key::kEscape, Key::kEnter, Key::kBackspace,
                                            Key::kTab, Key::kUp, Key::kDown};
        for (int i = 0; i < 6; ++i) {
            const bool down = window->key_down(kChatKeys[i]);
            if (down && !chat_key_down_[i]) {
                chat_.on_key(kChatKeys[i], true);
            }
            chat_key_down_[i] = down;
        }
        if (chat_.take_submit()) {
            chat_.submit(inventory);
        }
        return;
    }
    // The hotbar's digits are actions as well (hotbar_1..9), so a slot is as bindable as a step:
    // the game reads KEY_1..KEY_9 in code and has no action for them, which is why these nine are
    // V1's own rather than the game's.
    for (int32_t slot = 0; slot < VoxelEngine::Inventory::HOTBAR_SIZE; ++slot) {
        if (input_.pressed(hotbar_action(slot))) {
            inventory.select_slot(slot);
            held_block = static_cast<int>(inventory.get_selected_block());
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
        third_person_toggle_ = true;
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
            if (down && !menu_key_down_[i]) {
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
            menu_key_down_[i] = down;
        }
        // Backspace edits the search field while the Settings page is up. On the press edge like
        // every other key, so a held key deletes one character, not the line.
        const bool backspace_down = window->key_down(Key::kBackspace);
        if (backspace_down && !menu_backspace_down_) {
            menu_.search_backspace();
        }
        menu_backspace_down_ = backspace_down;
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
    if (menu_.is_open() && menu_enter_down && !menu_enter_down_) {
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
    menu_enter_down_ = menu_enter_down;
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
    if (input_.pressed(Action::kToggleInventory) && !menu_.is_open() && !table_open_) {
        open_ = !open_;
        if (open_) {
            menu_.close();
        }
    }
    if (menu_.is_open()) {
        hover_slot_ = -1;
        update_menu_pointer(window, wheel_notches);
        return;
    }
    if (!open_) {
        hover_slot_ = -1;
        return;
    }

    // With the screen open the cursor picks: hovering marks a slot, and a click on a
    // bar slot selects it, so the editor then places that block.
    uint32_t win_w = 0;
    uint32_t win_h = 0;
    window->window_size(win_w, win_h);
    window->cursor_pos(mouse_x_, mouse_y_);
    if (win_w == 0 || win_h == 0) {
        hover_slot_ = -1;
        return;
    }
    // The cursor is in window pixels; the screen is drawn in framebuffer pixels, and
    // the ratio between them is the display scale. The panel geometry is the one the
    // last frame drew, so the mark lands where the cursor is.
    const float px = static_cast<float>(mouse_x_) * static_cast<float>(extent_.width)
                   / static_cast<float>(win_w);
    const float py = static_cast<float>(mouse_y_) * static_cast<float>(extent_.height)
                   / static_cast<float>(win_h);
    // The table is a screen of its own: its nine cells are drawn from `crafting_table_layout`
    // at its own origin, so the press is hit-tested there and the pack's four-cell test never
    // sees a click made over the 3x3. The two down flags are kept current so that the frame
    // after the table closes does not read as a fresh edge.
    if (table_open_) {
        const bool table_select = window->mouse_down(MouseButton::kLeft);
        const bool table_right = window->mouse_down(MouseButton::kRight);
        // The drawn cursor reads the same two numbers the press does.
        cursor_x_ = px;
        cursor_y_ = py;
        if ((table_select && !select_down_) || (table_right && !right_down_)) {
            table_click(px, py, table_right && !right_down_);
        }
        select_down_ = table_select;
        right_down_ = table_right;
        hover_slot_ = -1;
        return;
    }
    float panel_x = 0.0f;
    float panel_y = 0.0f;
    float panel_scale = 1.0f;
    panel_geometry(panel_x, panel_y, panel_scale);
    hover_slot_ = farlands::ui::inventory_layout::slot_at(px, py, panel_x, panel_y, panel_scale);
    cursor_x_ = px;
    cursor_y_ = py;
    // The tooltip's box goes beside the same pointer the hit test reads.
    pointer_x_ = px;
    pointer_y_ = py;
    pointer_known_ = true;

    // Q over a slot drops it: one item, or the whole stack with Ctrl. With no slot under
    // the cursor there is nothing to drop, and the press is spent.
    if (input_.pressed(Action::kDropItem) && hover_slot_ >= 0) {
        request_drop(inventory, hover_slot_, window->key_down(Key::kLeftControl));
    }

    // A click on the press edge: the crafting cells take the game's click rules, the
    // output takes one result, and the 36 slots move their stacks the same way. Shift turns
    // the left press into a transfer instead, and it has the highest priority: the game's
    // `handle_drag_action` reads the modifier before any hold-based action.
    const bool select = window->mouse_down(MouseButton::kLeft);
    const bool right = window->mouse_down(MouseButton::kRight);
    const bool left_edge = select && !select_down_;
    const bool right_edge = right && !right_down_;
    const bool shift = window->key_down(Key::kLeftShift);
    const int32_t craft_cell = farlands::ui::inventory_layout::craft_slot_at(
        px, py, panel_x, panel_y, panel_scale);
    const bool over_craft = craft_cell >= 0 &&
                            craft_cell < farlands::ui::inventory_layout::kCraftCells;
    if (left_edge || right_edge) {
        const bool is_right = right_edge;
        if (over_craft) {
            const auto cell = static_cast<size_t>(craft_cell);
            if (is_right) {
                farlands::ui::craft_cells::right_click(craft_[cell], hand_, kMaxStack);
            } else if (shift) {
                shift_craft_to_pack(inventory, craft_cell);
            } else {
                farlands::ui::craft_cells::left_click(craft_[cell], hand_, kMaxStack);
            }
        } else if (craft_cell == farlands::ui::inventory_layout::kCraftOutput) {
            if (!is_right) {
                // Shift on the output crafts as many results as the grid allows, which is
                // the game's `take_craft_output(craft_all)`.
                if (shift) {
                    shift_craft_all();
                } else {
                    take_output();
                }
            }
        } else if (hover_slot_ >= 0) {
            if (!is_right && shift) {
                shift_move(inventory, hover_slot_, held_block);
            } else {
                click_slot(inventory, hover_slot_, is_right, held_block);
            }
        }
        // With shift, the press also arms the drag: every new target the pointer crosses
        // moves too, so one gesture empties a whole row. `drag_last_slot_` starts at the
        // target this press has already moved.
        drag_moves_ = 0;
        shift_drag_ = left_edge && shift;
        drag_last_slot_ = !shift_drag_     ? -1
                        : over_craft       ? kDragCraftBase + craft_cell
                        : hover_slot_ >= 0 ? hover_slot_
                                           : -1;
    }
    // The drag's own branch, while the button is held.
    if (shift_drag_) {
        const int32_t target = over_craft      ? kDragCraftBase + craft_cell
                             : hover_slot_ >= 0 ? hover_slot_
                                                : -1;
        if (select && target >= 0 && target != drag_last_slot_) {
            drag_last_slot_ = target;
            const bool moved = target >= kDragCraftBase
                                   ? shift_craft_to_pack(inventory, target - kDragCraftBase) > 0
                                   : shift_move(inventory, target, held_block) > 0;
            if (moved) ++drag_moves_;
        }
        if (!select) {
            // The release ends the gesture wherever it lands, as the game's does.
            if (drag_moves_ > 0) {
                std::printf("[v1] shift-drag: %d slot(s)\n", drag_moves_);
                std::fflush(stdout);
            }
            shift_drag_ = false;
            drag_last_slot_ = -1;
            drag_moves_ = 0;
        }
    }
    select_down_ = select;
    right_down_ = right;
}

Hud::DropRequest Hud::take_drop_request() {
    const DropRequest request = drop_request_;
    drop_request_ = DropRequest{};
    return request;
}

bool Hud::take_third_person_toggle() {
    const bool taken = third_person_toggle_;
    third_person_toggle_ = false;
    return taken;
}

} // namespace detail
} // namespace vk1
