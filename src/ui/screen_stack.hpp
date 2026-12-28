#ifndef FARLANDS_SCREEN_STACK_HPP
#define FARLANDS_SCREEN_STACK_HPP

// -----------------------------------------------------------------------------
// Which screen Escape closes, and what a held key counts as.
//
// Two small rules, both engine-free:
//
//   * The screens that stand over the world are a STACK. Opening one puts it on top;
//     Escape closes the top one and nothing else; with the stack empty it opens the
//     pause menu. One press does one thing.
//   * A key's press edge is tracked every frame, by `KeyEdges`, whether or not the
//     screen that reads it is open.
//
// The second rule is the fix for a real bug in V1's HUD: the HUD returned early while
// the chat was open, so it never updated its `escape_down_`, and the frame after
// Escape closed the chat it saw Escape still held with a stale `false` -- a fresh press
// -- and opened the pause menu on top. A tracker that is skipped for one frame does
// not measure an edge; it measures how long the key was held the next time it runs.
//
// The stack is the same rule the game's own Escape follows (the table, then the pack,
// then the menu), written once so no screen can get the order wrong.
// -----------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>

namespace farlands {
namespace ui {

// The screens that take the cursor, in the order they can stand. `kNone` is "no
// screen", not a member of the stack.
enum class Screen : uint8_t {
    kNone = 0,
    kMenu = 1,       // the pause menu, the outermost
    kInventory = 2,  // the pack
    kTable = 3,      // the crafting table
    kChat = 4,       // the chat box
    kWand = 5,       // the wand's build menu
    kCampfire = 6,   // the campfire's cook menu, the innermost
};

// At most six screens: the six above. A fixed array keeps it free of allocation,
// which is what lets a test and a frame loop share it.
class ScreenStack {
public:
    static constexpr int32_t kCapacity = 6;

    // Opens a screen on top. One that is already open moves to the top -- opening it
    // again is what the player sees -- and a full stack drops its bottom screen, which
    // cannot happen with four screens and four slots.
    void open(Screen screen) {
        if (screen == Screen::kNone) return;
        close(screen);
        if (depth_ == kCapacity) {
            for (int32_t i = 1; i < depth_; ++i) stack_[static_cast<size_t>(i - 1)] = stack_[static_cast<size_t>(i)];
            --depth_;
        }
        stack_[static_cast<size_t>(depth_)] = screen;
        ++depth_;
    }

    // Closes a named screen wherever it is in the stack. True when it was open.
    bool close(Screen screen) {
        for (int32_t i = depth_ - 1; i >= 0; --i) {
            if (stack_[static_cast<size_t>(i)] != screen) continue;
            for (int32_t j = i; j + 1 < depth_; ++j) {
                stack_[static_cast<size_t>(j)] = stack_[static_cast<size_t>(j) + 1u];
            }
            --depth_;
            stack_[static_cast<size_t>(depth_)] = Screen::kNone;
            return true;
        }
        return false;
    }

    // Closes the top screen. False with nothing open, which is the caller's cue to open
    // the pause menu.
    bool close_top() {
        if (depth_ == 0) return false;
        --depth_;
        stack_[static_cast<size_t>(depth_)] = Screen::kNone;
        return true;
    }

    // The one rule the HUD's Escape runs: close the top screen, and say whether there
    // was one. `false` means "nothing was open", not "nothing happened".
    bool escape() { return close_top(); }

    // Makes the stack agree with a screen's own flag, for the callers that keep one: a
    // screen opened or closed anywhere still has its place. Opening pushes; a screen
    // that is already open keeps the place it had, so a frame that reconciles in a fixed
    // order does not reshuffle the stack every frame.
    void sync(Screen screen, bool is_open) {
        if (screen == Screen::kNone) return;
        if (is_open) {
            if (!contains(screen)) open(screen);
        } else {
            close(screen);
        }
    }

    [[nodiscard]] bool contains(Screen screen) const {
        for (int32_t i = 0; i < depth_; ++i) {
            if (stack_[static_cast<size_t>(i)] == screen) return true;
        }
        return false;
    }

    [[nodiscard]] Screen top() const {
        return depth_ > 0 ? stack_[static_cast<size_t>(depth_ - 1)] : Screen::kNone;
    }

    [[nodiscard]] int32_t depth() const { return depth_; }

    void clear() {
        stack_.fill(Screen::kNone);
        depth_ = 0;
    }

private:
    std::array<Screen, kCapacity> stack_{};
    int32_t depth_ = 0;
};

// One key's press edge, asked once per frame. `pressed` is the whole protocol: it
// records this frame's state and answers whether the key went down on it, so a caller
// that asks every frame cannot see a held key as a new press. Keeping the update on the
// asking call is deliberate -- a tracker with a separate "update" that a return can
// skip is the bug this class exists to remove.
class KeyEdges {
public:
    // The slots a caller can use; V1's HUD needs nine (the chat's keys, Escape, the
    // menu's) and sixteen leaves room.
    static constexpr int32_t kCapacity = 16;

    // True on the frame the key went from up to down. An index outside the capacity is
    // not tracked and answers the raw state, which is the honest fallback: a key nobody
    // reserved a slot for has no edge to give.
    bool pressed(int32_t key, bool down) {
        if (key < 0 || key >= kCapacity) return down;
        const bool was_down = down_[static_cast<size_t>(key)];
        down_[static_cast<size_t>(key)] = down;
        return down && !was_down;
    }

    // The same, for a caller that wants the state recorded without acting on it.
    void update(int32_t key, bool down) { pressed(key, down); }

    [[nodiscard]] bool down(int32_t key) const {
        if (key < 0 || key >= kCapacity) return false;
        return down_[static_cast<size_t>(key)];
    }

    // Forget every key: a lost window focus must not make the next frame a press.
    void release_all() { down_.fill(false); }

private:
    std::array<bool, kCapacity> down_{};
};

} // namespace ui
} // namespace farlands

#endif // FARLANDS_SCREEN_STACK_HPP
