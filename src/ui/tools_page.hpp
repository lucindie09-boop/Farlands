#ifndef FARLANDS_UI_TOOLS_PAGE_HPP
#define FARLANDS_UI_TOOLS_PAGE_HPP

// -----------------------------------------------------------------------------
// The Tools page as data: the buttons that open a maker, and the one that spawns a mob.
//
// The game's half is `SettingsMenu::build_tools_page` (`settings_menu_pages.cpp`): four buttons,
// each one a maker's screen or the spawn. V1 has one of the four makers -- the block tools -- so
// the page keeps all four rows and says which ones this build answers. A row that is not there
// is refused with a sentence rather than dropped, which is the same rule the chat's commands
// follow: nothing is silently missing.
//
// The rows are data, so a test can pin them without a window, and the menu draws them through
// the same row widgets every other page uses.
// -----------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>

namespace farlands::ui::tools_page {

// One button. `available` is whether this build can open it; `answer` is what a click says, and
// it is the same sentence the page shows when the row is refused.
struct Entry {
    const char* key;
    const char* label;
    bool available;
    const char* answer;
};

// The page's rows, in the game's order: the three makers, then the spawn.
inline constexpr Entry kEntries[] = {
    {"tool_block_maker", "Block Maker", true, "Opening the block tools"},
    {"tool_skin_maker", "Skin Maker", false, "The skin maker is not in this build"},
    {"tool_liquid_lab", "Liquid Lab", false, "The liquid lab is not in this build"},
    {"tool_spawn_mob", "Spawn a Goblin", true, "Summoned 1 goblin"},
};

inline constexpr int32_t kEntryCount = static_cast<int32_t>(sizeof(kEntries) / sizeof(kEntries[0]));

// How many of the page's rows this build answers: the page's own count, and the number a run
// prints so a reader can see the two makers that are missing without opening the screen.
[[nodiscard]] inline int32_t available_count() {
    int32_t count = 0;
    for (int32_t i = 0; i < kEntryCount; ++i) {
        if (kEntries[i].available) ++count;
    }
    return count;
}

// The row a key names, or null when the page has no such row.
[[nodiscard]] inline const Entry* find(const char* key) {
    if (key == nullptr) return nullptr;
    for (int32_t i = 0; i < kEntryCount; ++i) {
        const char* a = kEntries[i].key;
        const char* b = key;
        while (*a != '\0' && *a == *b) {
            ++a;
            ++b;
        }
        if (*a == '\0' && *b == '\0') return &kEntries[i];
    }
    return nullptr;
}

}  // namespace farlands::ui::tools_page

#endif  // FARLANDS_UI_TOOLS_PAGE_HPP
