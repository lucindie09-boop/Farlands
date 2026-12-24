// Which screen the menu is showing: the settings pages, the pause column, and the links
// between them.
//
// Split from `vk_menu.cpp` at the line cap. The screen's state machine is
// `ui/menu_screen.hpp`'s `ScreenFlow` -- engine-free, and the same answers a test gives
// it; this file is the adapter that keeps the row-side resets (selection, hover, drag)
// the flow cannot see. One rule is worth naming because it is the reason the pause column
// is a mode rather than a page: a settings page opened from pause returns to pause, and the
// world only comes back when Resume is pressed.

#include "src/client/ui/vk_menu.hpp"

#include "src/client/ui/vk_menu_internal.hpp"

namespace vk1 {
namespace detail {

void Menu::open() {
    flow_.open();
    if (selected_ < 0 || selected_ >= row_count()) {
        selected_ = 0;
    }
    // A pointer state from the last time it was up says nothing about this time.
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

void Menu::open_pause() {
    flow_.open_pause();
    selected_ = 0;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

void Menu::open_settings() {
    // A page from the pause column remembers where it came from, so Escape returns there.
    flow_.enter_settings();
    page_ = kSettingsPage;
    selected_ = 0;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

void Menu::open_controls() {
    flow_.enter_settings();
    page_ = kControlsPage;
    selected_ = 0;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

void Menu::back_to_pause() {
    flow_.back_to_pause();
    selected_ = 0;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

Menu::PauseAction Menu::take_pause_action() { return flow_.take_pause_action(); }

void Menu::close() {
    flow_.close();
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

} // namespace detail
} // namespace vk1
