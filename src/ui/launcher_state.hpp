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
// `src/client/ui/vk_launcher.cpp`; this file has no colour and no pixel.
//
// Two facts decide the shape:
//
//   * There is ONE save. The engine keeps a world at `user://chunks`, so the world
//     list is a screen with one row plus BACK, and an empty folder says so rather
//     than drawing nothing (docs/main-menu.md, "The world list page"). New World
//     and Delete are deliberately absent: a wipe races the exit flush, so the owner
//     decides what those mean (see the report).
//   * Settings are the game's own screen (`src/godot_bindings/settings_menu.cpp` in
//     the game, `src/client/ui/vk_menu.cpp` here), so pressing SETTINGS reports that it
//     was asked for and this file does not draw a second settings list.
//
// The rows are the five docs/main-menu.md allows, in its order: the primary action
// (CONTINUE, or PLAY on a first run), SINGLEPLAYER, MULTIPLAYER, SETTINGS, QUIT. No
// sixth row: the doc's ceiling is a sign the menu is carrying somebody's feature
// request.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#include "ui/widgets.hpp"

namespace farlands {
namespace ui {
namespace launcher {

// The number of rows in the title column. Fixed: the doc's geometry table allows at
// most five, and the column is exactly these.
inline constexpr int32_t kTitleRows = 5;

// The game's title-screen geometry (`title_screen_internal.hpp`, `title_screen_layout.cpp`),
// in GUI units: at 2x a 40-unit row is 80 px, which is the game's own row.
inline constexpr float kMargin = 40.0f;          // title_ui::kMargin, capped by 8% of the height
inline constexpr float kColumnWidth = 200.0f;    // title_ui::kColumn
inline constexpr float kRowHeight = 40.0f;       // title_ui::kRowH
inline constexpr float kRowGap = 5.0f;           // title_ui::kRowGap
inline constexpr float kLabelUnits = 8.0f;       // title_ui::kLabelUnits
inline constexpr float kRowLabelInset = 6.0f;    // the button's content margin, left and right
// The wordmark's top (10% of the height, capped at 54) and the two airs the list is placed
// by: the rule sits 14 units under the letters' baseline, and the first row 22 under the
// rule.
inline constexpr float kWordmarkTop = 54.0f;
inline constexpr float kWordmarkRuleAir = 14.0f;  // title_ui::kWordmarkRuleAir
inline constexpr float kWordmarkAir = 22.0f;      // title_ui::kWordmarkAir
// The first row's cap: the rule usually decides where the list starts, and this only holds
// it up on a tall window.
inline constexpr float kFirstRowUnits = 120.0f;   // title_ui::kFirstRow
// The footer's line and how far it is lifted: the game's `kFooterUnits * 1.7` above the
// window's own margin.
inline constexpr float kFooterUnits = 7.0f;
inline constexpr float kFooterLift = 1.7f;
// `FARLANDS` fitted to the column's width, which is how the game sizes the wordmark. The
// atlas's advances for the eight letters are 53 texels at its 14.322-px em, so the size that
// makes the word 200 units wide is 200 * 14.322 / 53 = 54.04.
inline constexpr float kWordmarkUnits = 54.04f;
// munro's ascent over its em (hhea 1854 / 2048): where the rule goes under the wordmark.
inline constexpr float kAscentOfEm = 0.9053f;
// V1's own floor, not the game's: a window too short for 40-unit rows draws shorter ones
// rather than let QUIT land on the footer.
inline constexpr float kMinRowHeight = 24.0f;
// The ambient backdrop: docs/main-menu.md asks for 0.3-0.8 deg/s of drift, and the
// game's own title screen drifts at 0.035 rad/s (`MenuLayer::kDriftRadPerSec`).
inline constexpr float kOrbitRadPerSecond = 0.035f;

// What the screen is showing. `kSettings` is a state this file records but does not
// draw: the settings screen is the game's own, so the driver opens it and comes back.
enum class Screen : uint8_t {
    kTitle,
    kWorlds,
    kSettings,
};

// The title column's rows, in drawing order.
enum class Item : uint8_t {
    kPrimary,      // CONTINUE, or PLAY on a first run
    kWorlds,       // SINGLEPLAYER
    kMultiplayer,  // MULTIPLAYER (answers instead of lying; see update())
    kSettings,
    kQuit,
    kCount,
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

// A row's hover colour, as the game's `title_screen_internal.hpp` tints give it: the
// target the button's grey fill is multiplied into while the row is the current one.
// Linear 0..1 rgb; the drawing encodes it against the art's own fill.
struct RowTint {
    float r;
    float g;
    float b;
};

// The five tints, the game's own values (`tint_play`..`tint_quit`).
[[nodiscard]] inline RowTint tint_play() { return {0.407843F, 0.580392F, 0.305882F}; }
[[nodiscard]] inline RowTint tint_settings() { return {0.356863F, 0.450980F, 0.568627F}; }
[[nodiscard]] inline RowTint tint_quit() { return {0.576471F, 0.301961F, 0.278431F}; }
[[nodiscard]] inline RowTint tint_single() { return {0.329412F, 0.564706F, 0.478431F}; }
[[nodiscard]] inline RowTint tint_multi() { return {0.435294F, 0.415686F, 0.549020F}; }

// The tint of a title row, by its item.
[[nodiscard]] inline RowTint item_tint(Item item) {
    switch (item) {
        case Item::kPrimary: return tint_play();
        case Item::kWorlds: return tint_single();
        case Item::kMultiplayer: return tint_multi();
        case Item::kSettings: return tint_settings();
        case Item::kQuit: return tint_quit();
        case Item::kCount: break;
    }
    return tint_play();
}

// The tint of a world-list row: the save (or the empty page's own row) takes play's green,
// an empty page's "NO WORLDS YET" takes multi's violet like the game's `build_page`, and
// BACK takes settings' blue.
[[nodiscard]] inline RowTint worlds_row_tint(int32_t row, bool world_exists) {
    if (row == 1) return tint_settings();
    return world_exists ? tint_play() : tint_multi();
}

// The save behind the title, as the screen needs it: whether there is one, what it is
// and when it was last played. Filled by the driver from `user://chunks/world.meta`;
// the screen never reads a file.
struct World {
    bool exists = false;
    long long seed = 0;
    std::string name = "MY WORLD";
    // The focused world row's detail, as the footer prints it: "2 h ago". The game
    // formats this from the file's mtime; coarse units on purpose.
    std::string when;
};

// The footer over the title page: the version, and the seed when there is a world.
[[nodiscard]] inline std::string title_footer(std::string_view version, const World& world) {
    std::string text(version);
    if (world.exists) {
        text += " \xc2\xb7 seed ";
        text += std::to_string(world.seed);
    }
    return text;
}

// The footer over the world list: the focused save's seed and last play.
[[nodiscard]] inline std::string world_footer(const World& world) {
    if (!world.exists) return std::string("NO WORLDS YET");
    std::string text = "seed " + std::to_string(world.seed);
    if (!world.when.empty()) {
        text += " \xc2\xb7 ";
        text += world.when;
    }
    return text;
}

// Where a page's rows sit, in UI pixels. `rows` is filled for `count` entries and the
// rest are empty rectangles.
struct Layout {
    Rect scrim{};
    Rect wordmark{};
    Rect rows[kTitleRows]{};
    int32_t count = 0;
    Rect footer{};
    // The margin this window got (the game's 40, or 8% of the height when that is smaller),
    // and the wordmark's rule under the letters' baseline.
    float margin = 0.0f;
    float rule_y = 0.0f;
};

// The layout for a window of `width` x `height`, in GUI units. The game's two rules for a
// short window are here: the margin is at most 8% of the height, and the wordmark's top at
// most 10%. The list starts under the wordmark's rule; on a window too short for full rows,
// they shrink to `kMinRowHeight` before anything is allowed onto the footer.
[[nodiscard]] inline Layout compute_layout(float width, float height, int32_t rows) {
    Layout out;
    const int32_t count = std::clamp(rows, 0, kTitleRows);
    out.count = count;
    out.scrim = Rect{0.0f, 0.0f, width, height};
    if (width <= 0.0f || height <= 0.0f) return out;

    out.margin = std::min(kMargin, height * 0.08f);
    const float column = std::min(kColumnWidth, std::max(60.0f, width - out.margin * 2.0f));
    const float wordmark_y = std::min(kWordmarkTop, height * 0.10f);
    out.rule_y = wordmark_y + kWordmarkUnits * kAscentOfEm + kWordmarkRuleAir;
    out.wordmark = Rect{out.margin, wordmark_y, column, kWordmarkUnits};
    out.footer = Rect{out.margin, height - out.margin - kFooterUnits * kFooterLift, column,
                      kFooterUnits};

    const float first = std::ceil(std::max(std::min(kFirstRowUnits, height * 0.34f),
                                           out.rule_y + kWordmarkAir));
    float row_height = kRowHeight;
    if (count > 0) {
        const float available = out.footer.y - first;
        const float gaps = static_cast<float>(count - 1) * kRowGap;
        const float need = static_cast<float>(count) * row_height + gaps;
        if (need > available) {
            row_height = std::max(kMinRowHeight, (available - gaps) / static_cast<float>(count));
        }
    }
    for (int32_t i = 0; i < count; ++i) {
        out.rows[i] = Rect{out.margin, first + static_cast<float>(i) * (row_height + kRowGap),
                           column, row_height};
    }
    return out;
}

// The title screen. One instance, driven once a frame.
class State {
public:
    // The world behind the title. Called at open, and again if the save changes.
    void set_world(const World& world) {
        world_ = world;
        clamp_focus();
    }
    [[nodiscard]] const World& world() const { return world_; }

    void set_version(std::string version) { version_ = std::move(version); }
    [[nodiscard]] const std::string& version() const { return version_; }

    [[nodiscard]] Screen screen() const { return screen_; }
    [[nodiscard]] int32_t focus() const { return focus_; }
    [[nodiscard]] bool quit_confirm() const { return quit_confirm_; }
    [[nodiscard]] const std::string& notice() const { return notice_; }

    // How many rows the current screen has: the five on the title, one per save plus
    // BACK on the list, and nothing while the settings screen is somebody else's.
    [[nodiscard]] int32_t row_count() const {
        switch (screen_) {
            case Screen::kTitle:
                return kTitleRows;
            case Screen::kWorlds:
                // The save's row (or the empty page's own), then BACK -- the game's
                // `build_page` adds "NO WORLDS YET" when the list is empty, so the page
                // is two rows either way.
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
                // The game's own second press (`title_screen.cpp`, `arm_quit`).
                return quit_confirm_ && focus_ == row ? "QUIT?  PRESS AGAIN" : "QUIT";
            case Item::kCount: break;
        }
        return "";
    }

    // The label of a world-list row: the save's name, "NO WORLDS YET" on an empty page
    // (the game's own `build_page` row, which answers BACK), or BACK on the last row.
    [[nodiscard]] std::string world_label(int32_t row) const {
        if (row != 0) return row == 1 ? "BACK" : std::string();
        return world_.exists ? world_.name : "NO WORLDS YET";
    }

    [[nodiscard]] std::string footer() const {
        if (!notice_.empty()) return notice_;
        if (screen_ == Screen::kWorlds) return world_footer(world_);
        return title_footer(version_, world_);
    }

    // A card control's answer, the same footer line the MULTIPLAYER row uses: the game's
    // card buttons do not open anything either, they note why in the footer.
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
