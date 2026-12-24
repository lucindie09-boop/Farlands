#ifndef FARLANDS_UI_MENU_SCREEN_HPP
#define FARLANDS_UI_MENU_SCREEN_HPP

// The menu screen's own state machine, with no window and no rows: which screen is up
// (the settings pages or the pause column), whether a page remembers it came from the
// pause column, and the one action a pause entry hands back to the driver.
//
// This is the part of V1's `Menu` (`src/client/ui/vk_menu*.cpp`) that decides rather than
// draws. The rows, the layout and the values stay with the client; what lives here is
// the rule every client would answer the same way:
//
//   * The pause column is five entries in the game's order (`build_pause_page`), and
//     each names a `PauseAction` the driver performs -- the menu itself only opens the
//     page the action asks for, and only Resume and Done close the screen.
//   * A settings page opened while the pause column is up sets `pause_back`, so
//     Escape and Back return to the column instead of closing onto the world.
//   * The footer's focus walks none -> Back -> Done -> none, Back and Done being the
//     only buttons a page has.
//   * An open menu never runs slower than `kMenuMinFps`, whatever cap the world set.
//
// `src/client`'s `Menu` keeps a `ScreenFlow` for the first four and asks the free
// functions for the rest; `tests/test_menu_screen.cpp` covers all of it without a
// Vulkan device.

#include "ui/settings_schema.hpp"

#include <cstdint>
#include <string_view>

namespace farlands {
namespace ui {
namespace menu_screen {

// Which screen the menu is showing: the settings pages, or the pause column that
// stands before them.
enum class ScreenMode : uint8_t { kSettings = 0, kPause = 1 };

// What a pause-column entry asks the driver for. The menu performs only the page
// changes itself (Settings, Controls, Shaders); Resume closes the screen and Tools,
// Quit and None are the driver's own.
enum class PauseAction : uint8_t {
    kNone = 0,
    kResume,
    kSettings,
    kShaders,
    kControls,
    kTools,
    kQuit,
};

// The page footer's two buttons and the "neither" state the rows start in.
enum class Footer : uint8_t { kNone = 0, kBack, kDone };

// The pause column: the game's own five entries, in its order, and no sixth. V1 used
// to add a Quit here; the way out is the Quit row on the `Vulkan` settings category,
// so the column is the game's. Each entry is a button whose key names its action.
inline constexpr Row kPauseRows[] = {
    {"pause_resume", "Resume", RowKind::kAction},
    {"pause_settings", "Settings", RowKind::kAction},
    {"pause_shaders", "Shaders", RowKind::kAction},
    {"pause_controls", "Controls", RowKind::kAction},
    {"pause_tools", "Tools", RowKind::kAction},
};

inline constexpr int32_t kPauseRowCount =
    static_cast<int32_t>(sizeof(kPauseRows) / sizeof(kPauseRows[0]));

// The action a pause row's key names, or kNone for a key that is not one.
[[nodiscard]] inline PauseAction pause_action_of(std::string_view key) {
    if (key == "pause_resume") return PauseAction::kResume;
    if (key == "pause_settings") return PauseAction::kSettings;
    if (key == "pause_shaders") return PauseAction::kShaders;
    if (key == "pause_controls") return PauseAction::kControls;
    if (key == "pause_tools") return PauseAction::kTools;
    if (key == "pause_quit") return PauseAction::kQuit;
    return PauseAction::kNone;
}

// Which screen is up and where it came from. The page index itself is the client's --
// the flow only says settings mode or pause mode, and the pause-back flag that decides
// whether leaving a page returns to the column or closes onto the world.
class ScreenFlow {
public:
    // The settings screen from the top: not from pause, whatever was up before.
    void open() {
        open_ = true;
        mode_ = ScreenMode::kSettings;
        pause_back_ = false;
    }

    // The pause column from the top.
    void open_pause() {
        open_ = true;
        mode_ = ScreenMode::kPause;
        pause_back_ = false;
    }

    // A settings page. Opened while the pause column is up it remembers that, so Back
    // and Escape return to the column; the page index is the caller's to set.
    void enter_settings() {
        pause_back_ = open_ && mode_ == ScreenMode::kPause;
        open_ = true;
        mode_ = ScreenMode::kSettings;
    }

    // Back to the column from a page that remembered it.
    void back_to_pause() {
        mode_ = ScreenMode::kPause;
        pause_back_ = false;
    }

    // Closed onto the world: the mode resets so the next open starts on settings.
    void close() {
        open_ = false;
        mode_ = ScreenMode::kSettings;
        pause_back_ = false;
    }

    // The pause entry the driver has not read yet. `run_pause_action` reports the press
    // before it moves the screen, so a Tools or Quit press is seen even though the menu
    // itself stays put.
    void report_pause_action(PauseAction action) { pending_ = action; }
    [[nodiscard]] PauseAction take_pause_action() {
        const PauseAction action = pending_;
        pending_ = PauseAction::kNone;
        return action;
    }

    [[nodiscard]] bool is_open() const { return open_; }
    [[nodiscard]] ScreenMode mode() const { return mode_; }
    [[nodiscard]] bool pause_back() const { return pause_back_; }

private:
    bool open_ = false;
    ScreenMode mode_ = ScreenMode::kSettings;
    bool pause_back_ = false;
    PauseAction pending_ = PauseAction::kNone;
};

// One key's press edge, the same rule `screen_stack.hpp`'s `KeyEdges` applies to a
// slot: true only on the frame the key went down, so a held key is one press. The
// menu keeps two of these for Tab and Space, the keys that move and press the footer.
class PressEdge {
public:
    [[nodiscard]] bool pressed(bool down) {
        const bool edge = down && !down_;
        down_ = down;
        return edge;
    }

    void release() { down_ = false; }
    [[nodiscard]] bool down() const { return down_; }

private:
    bool down_ = false;
};

// The footer's focus order: none -> Back -> Done -> none, and back again on -1. The
// pause column has no footer, which the caller checks before asking.
[[nodiscard]] inline Footer cycle_footer(Footer current, int32_t direction) {
    const int32_t step = direction >= 0 ? 1 : -1;
    return static_cast<Footer>((static_cast<int32_t>(current) + step + 3) % 3);
}

// The frame cap the loop should pace to. A menu draws no world, so the cap the world's
// `fps_cap` row sets must not make the screens unusable: with a menu open the cap is
// raised to a floor of 60, and a cap of zero stays uncapped. The game has no such floor
// -- `Engine::set_max_fps` slows its menus with the world -- so this is V1's own rule.
inline constexpr int32_t kMenuMinFps = 60;
[[nodiscard]] inline int32_t menu_frame_cap(bool open, int32_t fps_cap) {
    if (!open || fps_cap <= 0) return fps_cap;
    return fps_cap < kMenuMinFps ? kMenuMinFps : fps_cap;
}

// `[` and `]`: the page the walk lands on, clamped at both ends. The caller decides
// what a same-page answer means (nothing moves) and resets the selection itself.
[[nodiscard]] constexpr int32_t clamp_page_turn(int32_t page, int32_t direction,
                                                int32_t count) {
    if (direction == 0 || count <= 0) return page;
    int32_t next = page + (direction > 0 ? 1 : -1);
    if (next < 0) next = 0;
    if (next > count - 1) next = count - 1;
    return next;
}

} // namespace menu_screen
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_MENU_SCREEN_HPP
