#ifndef FARLANDS_UI_LAUNCHER_STATE_HPP
#define FARLANDS_UI_LAUNCHER_STATE_HPP

// -----------------------------------------------------------------------------
// The title screen's state, without a window: which screen is up, which row is
// focused, and the one rule docs/main-menu.md is emphatic about -- what the
// primary action says, and that it is never a greyed-out Continue.
//
// Engine-free by construction: the input is `farlands::ui::Input` from
// `widgets.hpp`, the same struct the pause menu and the settings rows take, so a
// test, `--launcher-demo` and the frame loop drive one code path. Drawing lives in
// `src/client/ui/vk_launcher_title.cpp`; this file has no colour and no pixel.
// The geometry, tints, world row, footers and layout live in
// `launcher_state_layout.hpp`, which this includes.
//
// Two facts decide the shape:
//
//   * There is ONE save. The engine keeps a world at `user://chunks`, so the world
//     list is a screen with one row plus BACK, and an empty folder says so rather
//     than drawing nothing (docs/main-menu.md, "The world list page"). New World
//     and Delete are deliberately absent: a wipe races the exit flush, so the owner
//     decides what those mean (see the report).
//   * Settings are the client's own screen (`src/client/ui/vk_menu.cpp`), so
//     pressing SETTINGS reports that it was asked for and this file does not draw
//     a second settings list.
//
// The rows are the five docs/main-menu.md allows, in its order: the primary action
// (CONTINUE, or PLAY on a first run), SINGLEPLAYER, MULTIPLAYER, SETTINGS, QUIT. No
// sixth row: the doc's ceiling is a sign the menu is carrying somebody's feature
// request.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>

#include "ui/launcher_state_layout.hpp"

namespace farlands {
namespace ui {
namespace launcher {

// What the screen is showing. `kSettings` is a state this file records but does not
// draw: the settings screen is the client's own, so the driver opens it and comes back.
enum class Screen : uint8_t {
    kTitle,
    kWorlds,
    kSettings,
};

// What the frame loop has to do about this frame's input. kNone is the common case.
enum class Action : uint8_t {
    kNone,
    kStart,         // enter the world behind the title (a save, or a first run's PLAY)
    kOpenWorlds,    // SINGLEPLAYER: the world list is up
    kCloseWorlds,   // BACK or Escape returned to the title
    kOpenSettings,
    kCloseSettings,
    kQuit,
    kNotice,        // a footer message was set (MULTIPLAYER, NO WORLDS YET)
};

// The title screen. One instance, driven once a frame.
class State {
public:
    // The world behind the title. Called at open, and again if the save changes.
    void set_world(const World& world) {
        world_ = world;
        clamp_focus();
    }
    [[nodiscard]] const World& world() const { return world_; }

    void set_version(const std::string& version) { version_ = version; }
    [[nodiscard]] const std::string& version() const { return version_; }

    [[nodiscard]] Screen screen() const { return screen_; }
    [[nodiscard]] int32_t focus() const { return focus_; }
    [[nodiscard]] bool quit_confirm() const { return quit_confirm_; }
    [[nodiscard]] const std::string& notice() const { return notice_; }

    // How many rows the current screen has: the five on the title, two on the list
    // (the save's row -- or the empty page's own -- then BACK), and nothing while
    // the settings screen is somebody else's.
    [[nodiscard]] int32_t row_count() const {
        switch (screen_) {
            case Screen::kTitle:
                return kTitleRows;
            case Screen::kWorlds:
                return 2;
            case Screen::kSettings:
                return 0;
        }
        return 0;
    }

    // The title item at a row. Always the five, in the doc's order.
    [[nodiscard]] static Item item_at(int32_t row) {
        switch (row) {
            case 0: return Item::kPrimary;
            case 1: return Item::kWorlds;
            case 2: return Item::kMultiplayer;
            case 3: return Item::kSettings;
            default: return Item::kQuit;
        }
    }

    // The primary row's label: CONTINUE only when there is a save to continue. A first
    // run says PLAY -- never a greyed-out Continue on a new game.
    [[nodiscard]] bool primary_is_continue() const { return world_.exists; }
    [[nodiscard]] const char* primary_label() const {
        return primary_is_continue() ? "CONTINUE" : "PLAY";
    }

    // The label of a title row.
    [[nodiscard]] const char* label(int32_t row) const {
        switch (item_at(row)) {
            case Item::kPrimary: return primary_label();
            case Item::kWorlds: return "SINGLEPLAYER";
            case Item::kMultiplayer: return "MULTIPLAYER";
            case Item::kSettings: return "SETTINGS";
            case Item::kQuit:
                // Two presses to quit: the first arms it while QUIT is focused.
                return quit_confirm_ && focus_ == row ? "QUIT?  PRESS AGAIN" : "QUIT";
            case Item::kCount: break;
        }
        return "";
    }

    // The label of a world-list row: the save's name, "NO WORLDS YET" on an empty page,
    // or BACK on the last row.
    [[nodiscard]] std::string world_label(int32_t row) const {
        if (row != 0) return row == 1 ? "BACK" : std::string();
        return world_.exists ? world_.name : "NO WORLDS YET";
    }

    [[nodiscard]] std::string footer() const {
        if (!notice_.empty()) return notice_;
        if (screen_ == Screen::kWorlds) return world_footer(world_);
        return title_footer(version_, world_);
    }

    // A card control's answer, the same footer line the MULTIPLAYER row uses: the card
    // buttons do not open anything either, they note why in the footer.
    void flash(const std::string& notice) { notice_ = notice; }

    // The settings screen was opened or closed by the driver: the state records it and
    // goes back to the title with focus on the primary action, as the doc asks.
    void open_settings() {
        screen_ = Screen::kSettings;
        notice_.clear();
    }
    void close_settings() {
        if (screen_ != Screen::kSettings) return;
        screen_ = Screen::kTitle;
        focus_ = 0;
        quit_confirm_ = false;
    }

    // One frame of input. `back` is Escape (or a pad's B): it closes the list, cancels
    // the quit confirmation, and on the title it does nothing at all -- Escape on the
    // title screen must not quit.
    Action update(const Input& input, bool back) {
        Action action = Action::kNone;
        if (screen_ == Screen::kSettings) {
            if (back) {
                close_settings();
                return Action::kCloseSettings;
            }
            return Action::kNone;  // the settings screen owns the input while it is up
        }
        if (back) {
            if (screen_ == Screen::kWorlds) {
                screen_ = Screen::kTitle;
                focus_ = 0;
                notice_.clear();
                return Action::kCloseWorlds;
            }
            if (quit_confirm_) {
                quit_confirm_ = false;
                return Action::kNone;
            }
            return Action::kNone;
        }

        // The pointer's row: a hover moves the focus, and a click that starts and ends in
        // the same row is the press. The rects are the last frame's, which is where the
        // pointer saw them.
        const Layout layout = compute_layout(extent_width_, extent_height_, row_count());
        int32_t hover = -1;
        for (int32_t i = 0; i < layout.count; ++i) {
            if (layout.rows[i].contains(input.x, input.y)) {
                hover = i;
                break;
            }
        }
        if (input.pressed) {
            // A press outside every row drops the confirmation: a menu that keeps asking
            // after the pointer has gone elsewhere reads as stuck.
            if (hover < 0) quit_confirm_ = false;
            armed_ = hover;
        }
        if (hover >= 0 && hover != focus_) {
            focus_ = hover;
            quit_confirm_ = false;
            notice_.clear();
        }
        if (input.wheel > 0.0f) {
            move_focus(-1);
        } else if (input.wheel < 0.0f) {
            move_focus(1);
        }
        if (input.focus_next) move_focus(1);

        bool click = false;
        if (input.released) {
            click = armed_ >= 0 && armed_ == hover;
            armed_ = -1;
        }
        if (input.activate && !input.pressed) click = true;
        if (!click) return action;
        if (hover >= 0) focus_ = hover;
        return activate_focused();
    }

    // Where this frame's rows are. The driver calls it with the framebuffer size before
    // `update`, so the hit test and the drawing share one answer; a test can call it too.
    void set_extent(float width, float height) {
        extent_width_ = width;
        extent_height_ = height;
    }
    [[nodiscard]] Layout layout() const {
        return compute_layout(extent_width_, extent_height_, row_count());
    }

    // A row from its rectangle, for the drawing: the same rect the hit test took.
    [[nodiscard]] bool hovered(const Input& input) const {
        const Layout current = layout();
        for (int32_t i = 0; i < current.count; ++i) {
            if (current.rows[i].contains(input.x, input.y)) return i == focus_;
        }
        return false;
    }

private:
    void clamp_focus() {
        const int32_t rows = row_count();
        if (rows <= 0) {
            focus_ = 0;
            return;
        }
        if (focus_ >= rows) focus_ = rows - 1;
        if (focus_ < 0) focus_ = 0;
    }

    void move_focus(int32_t direction) {
        const int32_t rows = row_count();
        if (rows <= 0) return;
        focus_ = (focus_ + direction + rows) % rows;
        quit_confirm_ = false;
        notice_.clear();
    }

    Action activate_focused() {
        if (screen_ == Screen::kWorlds) {
            // The save's row enters the world -- the same signal the primary action
            // emits, because the world behind the title is already running.
            if (world_.exists && focus_ == 0) {
                screen_ = Screen::kTitle;
                focus_ = 0;
                return Action::kStart;
            }
            screen_ = Screen::kTitle;
            focus_ = 0;
            return Action::kCloseWorlds;
        }
        switch (item_at(focus_)) {
            case Item::kPrimary:
                return Action::kStart;
            case Item::kWorlds:
                screen_ = Screen::kWorlds;
                focus_ = 0;
                quit_confirm_ = false;
                notice_.clear();
                return Action::kOpenWorlds;
            case Item::kMultiplayer:
                // No netcode: the row answers in the footer instead of pretending.
                notice_ = "MULTIPLAYER IS NOT IN THIS BUILD YET";
                return Action::kNotice;
            case Item::kSettings:
                open_settings();
                return Action::kOpenSettings;
            case Item::kQuit:
                if (!quit_confirm_) {
                    quit_confirm_ = true;
                    return Action::kNone;
                }
                quit_confirm_ = false;
                return Action::kQuit;
            case Item::kCount:
                break;
        }
        return Action::kNone;
    }

    World world_{};
    std::string version_ = "v0.1";
    std::string notice_{};
    Screen screen_ = Screen::kTitle;
    int32_t focus_ = 0;
    int32_t armed_ = -1;
    bool quit_confirm_ = false;
    float extent_width_ = 1152.0f;
    float extent_height_ = 648.0f;
};

} // namespace launcher
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_LAUNCHER_STATE_HPP
