#include "doctest.h"

// The Escape bug, and the two rules that fix it: a stack of screens, and a press edge
// that is tracked every frame.
//
// The bug (V1's HUD): while the chat was open the HUD returned early, after the chat's
// own keys and before the block that updated `escape_down_`. Escape closed the chat, and
// the NEXT frame saw Escape still held with a stale `false` -- a fresh press -- and
// opened the pause menu. One press did two things.
//
// The first test below simulates that shape, frame by frame, with the old logic written
// out; it asserts the menu OPENS, because that is what the old code does. The second runs
// the same frames through `ScreenStack` and `KeyEdges` and asserts it stays closed. Put
// the old logic in place of the new one in the second test and it fails -- which is how
// the fix was shown to be the fix and not a coincidence.

#include "ui/screen_stack.hpp"

#include <cstdint>

using farlands::ui::KeyEdges;
using farlands::ui::Screen;
using farlands::ui::ScreenStack;

namespace {

// One frame of the OLD HUD, reduced to what matters: `chat_open` is the early return,
// `escape_down_` the flag written only at the end of the function, `menu_open` the pause
// menu. `escape_held` is the key's state this frame.
struct OldHud {
    bool chat_open = false;
    bool escape_down = false;  // the stale flag
    bool menu_open = false;

    void frame(bool escape_held) {
        if (chat_open) {
            // The chat's own keys: Escape closes the box.
            if (escape_held && !escape_down) chat_open = false;
            return;  // ← the early return: `escape_down` is never updated
        }
        if (escape_held && !escape_down) {
            if (menu_open) {
                menu_open = false;
            } else {
                menu_open = true;
            }
        }
        escape_down = escape_held;
    }
};

// One frame of the NEW HUD: the edge is tracked first, every frame; the stack decides
// what Escape closes; the menu opens only when the stack was empty.
struct NewHud {
    ScreenStack screens;
    KeyEdges edges;
    static constexpr int32_t kEscape = 0;

    void frame(bool escape_held) {
        const bool press = edges.pressed(kEscape, escape_held);
        screens.sync(Screen::kChat, chat_open);
        screens.sync(Screen::kMenu, menu_open);
        if (press) {
            if (!screens.escape()) {
                menu_open = true;
            } else {
                chat_open = screens.contains(Screen::kChat);
                menu_open = screens.contains(Screen::kMenu);
            }
        }
    }

    bool chat_open = false;
    bool menu_open = false;
};

} // namespace

TEST_CASE("Escape bug: the old logic opens the menu after closing the chat") {
    OldHud hud;
    hud.chat_open = true;

    hud.frame(true);   // the press: the chat closes
    CHECK_FALSE(hud.chat_open);
    hud.frame(true);   // still held: the old logic reads this as a fresh press
    CHECK(hud.menu_open);  // ← the bug, reproduced
}

TEST_CASE("Escape fix: one press closes the chat and the menu stays closed") {
    NewHud hud;
    hud.chat_open = true;

    hud.frame(true);   // the press: the chat closes
    CHECK_FALSE(hud.chat_open);
    CHECK_FALSE(hud.menu_open);
    hud.frame(true);   // still held
    CHECK_FALSE(hud.menu_open);
    hud.frame(true);
    CHECK_FALSE(hud.menu_open);
    CHECK(hud.screens.depth() == 0);

    // Released and pressed again: that IS a press, and with nothing open it opens the
    // pause menu -- the second thing the key does, one press each.
    hud.frame(false);
    hud.frame(true);
    CHECK(hud.menu_open);
}

TEST_CASE("Escape: a press closes the top screen only, in the stack's order") {
    ScreenStack stack;
    stack.open(Screen::kMenu);
    stack.open(Screen::kTable);
    CHECK(stack.top() == Screen::kTable);
    CHECK(stack.escape());
    CHECK_FALSE(stack.contains(Screen::kTable));
    CHECK(stack.contains(Screen::kMenu));
    CHECK(stack.escape());
    CHECK(stack.depth() == 0);
    // Nothing open: escape() answers "there was nothing to close", and the caller opens
    // the menu -- which is the only way the menu is opened by the key.
    CHECK_FALSE(stack.escape());
}

TEST_CASE("Escape: opening a screen again moves it to the top") {
    ScreenStack stack;
    stack.open(Screen::kMenu);
    stack.open(Screen::kInventory);
    stack.open(Screen::kMenu);
    CHECK(stack.depth() == 2);
    CHECK(stack.top() == Screen::kMenu);
    CHECK(stack.escape());
    CHECK(stack.top() == Screen::kInventory);
}

TEST_CASE("Escape: the chat stands above the other three") {
    // The HUD reconciles in this order, so the stack comes out in the game's own
    // Escape order: the table first, then the pack, then the menu.
    ScreenStack stack;
    for (int32_t frame = 0; frame < 3; ++frame) {
        stack.sync(Screen::kMenu, true);
        stack.sync(Screen::kInventory, true);
        stack.sync(Screen::kTable, true);
        stack.sync(Screen::kChat, true);
    }
    CHECK(stack.depth() == 4);
    CHECK(stack.top() == Screen::kChat);
    stack.escape();
    CHECK(stack.top() == Screen::kTable);
    stack.escape();
    CHECK(stack.top() == Screen::kInventory);
    stack.escape();
    CHECK(stack.top() == Screen::kMenu);
}

TEST_CASE("KeyEdges: a held key is one press, and a release makes the next one") {
    KeyEdges edges;
    CHECK(edges.pressed(3, true));
    CHECK_FALSE(edges.pressed(3, true));
    CHECK_FALSE(edges.pressed(3, true));
    CHECK_FALSE(edges.pressed(3, false));
    CHECK(edges.pressed(3, true));
    // Slots are independent.
    CHECK(edges.pressed(4, true));
    CHECK_FALSE(edges.down(3) == false);
    edges.release_all();
    CHECK_FALSE(edges.down(3));
    CHECK(edges.pressed(3, true));
    // An index outside the capacity is not tracked and answers the raw state.
    CHECK(edges.pressed(KeyEdges::kCapacity, true));
    CHECK(edges.pressed(KeyEdges::kCapacity, true));
}

TEST_CASE("ScreenStack: sync keeps a flag and the stack in step") {
    ScreenStack stack;
    stack.sync(Screen::kMenu, true);
    CHECK(stack.depth() == 1);
    stack.sync(Screen::kMenu, true);  // no duplicate
    CHECK(stack.depth() == 1);
    stack.sync(Screen::kMenu, false);
    CHECK(stack.depth() == 0);
    stack.sync(Screen::kNone, true);  // kNone is not a screen
    CHECK(stack.depth() == 0);
}

TEST_CASE("ScreenStack: close() removes a screen from the middle") {
    ScreenStack stack;
    stack.open(Screen::kMenu);
    stack.open(Screen::kInventory);
    stack.open(Screen::kTable);
    CHECK(stack.close(Screen::kInventory));
    CHECK_FALSE(stack.contains(Screen::kInventory));
    CHECK(stack.top() == Screen::kTable);
    CHECK_FALSE(stack.close(Screen::kInventory));
}
