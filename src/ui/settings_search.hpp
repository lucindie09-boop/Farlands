#ifndef FARLANDS_UI_SETTINGS_SEARCH_HPP
#define FARLANDS_UI_SETTINGS_SEARCH_HPP

// -----------------------------------------------------------------------------
// The settings page's filter, without a screen.
//
// The game's half is `SettingsMenu::apply_search` (`src/godot_bindings/settings_menu_frame_search.cpp`):
// a field between the title and the pane, and every keystroke one walk of the pane that hides the
// rows whose own name does not hold the text. There is no ranking and no fuzzy match in the game --
// `const bool hit = needle.is_empty() || text.contains(needle);` is the whole rule -- so this port
// has none either. The text is the row's LABEL, lowercased, not its key and not its value: a value
// is what the player is looking at once the row is found.
//
// Two things the rule adds on top of a substring test, both of which the game also does:
//   * the needle is trimmed and lowercased before it is compared (`text.strip_edges().to_lower()`);
//   * a heading lives and dies with the rows under it. The game hides a heading once nothing below
//     it is left, and shows a "no matches" plate when the whole pane is empty. Both are answers
//     about the same walk, so they are computed here rather than by the caller.
//
// What V1 does not have: the search field's own widget, the deferred re-sort of the pane and the
// re-fit of the section plates. Those are the adapter's, and `src/client/ui/vk_menu_search.cpp` keeps
// them.
// -----------------------------------------------------------------------------

#include "ui/settings_schema.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace farlands::ui::search {

// Lowercased copy, ASCII only. The game's `to_lower()` folds the whole string; a settings label is
// English and ASCII, and a non-ASCII byte is passed through unchanged rather than mangled.
[[nodiscard]] inline std::string lower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char raw : text) {
        if (raw >= 'A' && raw <= 'Z') {
            out.push_back(static_cast<char>(raw - 'A' + 'a'));
        } else {
            out.push_back(raw);
        }
    }
    return out;
}

// `strip_edges()`: leading and trailing whitespace comes off, and the inside is left alone.
[[nodiscard]] inline std::string_view trim(std::string_view text) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    size_t first = 0;
    size_t last = text.size();
    while (first < last && space(text[first])) ++first;
    while (last > first && space(text[last - 1])) --last;
    return text.substr(first, last - first);
}

// Ready for comparison: trimmed, then lowercased. Both the needle and every label go through it,
// so a search for " Fog " and a row called "Fog Mode" meet.
[[nodiscard]] inline std::string needle_of(std::string_view text) { return lower(trim(text)); }

// The game's own test, whole: an empty needle matches, and anything else has to appear anywhere in
// the label. `label_lower` is the row's label already through `needle_of`.
[[nodiscard]] inline bool matches(std::string_view label_lower, std::string_view needle) {
    if (needle.empty()) return true;
    return label_lower.find(needle) != std::string_view::npos;
}

// One page's answer: a flag a row, and how many are shown. `visible` is `uint8_t` rather than
// `bool` so it is a byte a row rather than a bit-packed type with surprises in a vector.
struct Result {
    std::vector<uint8_t> visible;
    int32_t shown = 0;
    int32_t rows = 0;

    // The game's "no matches" plate: the pane has nothing in it at all. An empty page is not an
    // empty result -- a page with no rows has nothing to filter, and a plate over it would be an
    // answer to a question nobody asked.
    [[nodiscard]] bool nothing_matched() const { return rows > 0 && shown == 0; }
};

// The page's rows, filtered. Row order is kept, because the page's order is the game's own.
[[nodiscard]] inline Result apply(const farlands::ui::Row* rows, size_t count,
                                  std::string_view needle) {
    Result result;
    result.visible.assign(count, 0);
    result.rows = static_cast<int32_t>(count);
    const std::string wanted = needle_of(needle);
    for (size_t i = 0; i < count; ++i) {
        const bool hit = matches(needle_of(rows[i].label), wanted);
        result.visible[i] = hit ? 1 : 0;
        if (hit) ++result.shown;
    }
    return result;
}

// A section's heading is shown when any row under it is, which is the game's grouping walk with the
// nodes taken out: a heading owns the rows that follow it until the next heading.
[[nodiscard]] inline bool section_shown(const uint8_t* visible, size_t first, size_t count) {
    if (visible == nullptr) return false;
    for (size_t i = 0; i < count; ++i) {
        if (visible[first + i] != 0) return true;
    }
    return false;
}

}  // namespace farlands::ui::search

#endif  // FARLANDS_UI_SETTINGS_SEARCH_HPP
