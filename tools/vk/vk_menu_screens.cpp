// Which screen the menu is showing: the settings pages, the pause column, and the links
// between them.
//
// Split from `vk_menu.cpp` at the line cap. The screen's state machine lives here; that file
// owns what the rows mean. One rule is worth naming because it is the reason the pause column
// is a mode rather than a page: a settings page opened from pause returns to pause, and the
// world only comes back when Resume is pressed.

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"

namespace vk1 {
namespace detail {

void Menu::open() {
    open_ = true;
    mode_ = ScreenMode::kSettings;
    pause_back_ = false;
    if (selected_ < 0 || selected_ >= row_count()) {
        selected_ = 0;
    }
    // A pointer state from the last time it was up says nothing about this time.
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

void Menu::open_pause() {
    open_ = true;
    mode_ = ScreenMode::kPause;
    pause_back_ = false;
    selected_ = 0;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

void Menu::open_settings() {
    // A page from the pause column remembers where it came from, so Escape returns there.
    pause_back_ = open_ && mode_ == ScreenMode::kPause;
    open_ = true;
    mode_ = ScreenMode::kSettings;
    page_ = kSettingsPage;
    selected_ = 0;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

void Menu::open_controls() {
    pause_back_ = open_ && mode_ == ScreenMode::kPause;
    open_ = true;
    mode_ = ScreenMode::kSettings;
    page_ = kControlsPage;
    selected_ = 0;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

void Menu::back_to_pause() {
    mode_ = ScreenMode::kPause;
    pause_back_ = false;
    selected_ = 0;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

Menu::PauseAction Menu::take_pause_action() {
    const PauseAction action = pending_pause_action_;
    pending_pause_action_ = PauseAction::kNone;
    return action;
}

void Menu::close() {
    open_ = false;
    mode_ = ScreenMode::kSettings;
    pause_back_ = false;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_scroll_ = false;
}

} // namespace detail
} // namespace vk1
