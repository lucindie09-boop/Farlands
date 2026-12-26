#ifndef FARLANDS_UI_SETTINGS_JUMPS_HPP
#define FARLANDS_UI_SETTINGS_JUMPS_HPP

// -----------------------------------------------------------------------------
// The settings page's section rail, without a screen.
//
// The game's half is `src/godot_bindings/settings_menu_frame_jumps.cpp`: a column of buttons down
// the page's left side, one a section, and three answers that have to agree with each other --
//   * which section is LIT: the last section whose first node has passed the pane's top edge, so a
//     scroll and a press leave the rail saying the same thing;
//   * where a press SCROLLS to: the section's first node put at the pane's top, less the plate's
//     own halo (`kUnitSectionShadowBlur`), and the page's top when that would land inside the halo;
//   * when the rail is SHOWN: the game draws it for a page longer than its pane, and not otherwise.
//
// The arithmetic is the same; the nodes are rows. A section's first node is its heading, and its
// rows follow one after another at the page's own pitch, so a section knows its first row and how
// many rows it owns.
//
// What V1 does not have: the buttons themselves, the shadow plate behind each section and the
// per-pixel coalescing of scroll events. Those are the adapter's; this is the answer they share.
// -----------------------------------------------------------------------------

#include "ui/settings_schema.hpp"
#include "ui/settings_table.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace farlands::ui::jumps {

// A section as the rail walks it: its title, the index of its first row in the page's flattened
// order, and how many rows it owns.
struct Section {
    std::string_view title;
    int32_t first_row = 0;
    int32_t row_count = 0;
};

// The page's sections, in the page's order. False when the page has more sections than the caller
// can hold -- the caller's array is a bound, and a page that outgrew it is a caller mistake, not a
// section to drop silently.
[[nodiscard]] inline bool sections_of(const farlands::ui::table::Page& page, Section* out,
                                      int32_t capacity, int32_t& count) {
    count = 0;
    if (out == nullptr || capacity <= 0) return page.section_count == 0;
    if (page.section_count > static_cast<size_t>(capacity)) return false;
    int32_t first = 0;
    for (size_t i = 0; i < page.section_count; ++i) {
        const farlands::ui::Section& section = page.sections[i];
        out[count].title = section.title;
        out[count].first_row = first;
        out[count].row_count = static_cast<int32_t>(section.row_count);
        first += static_cast<int32_t>(section.row_count);
        ++count;
    }
    return true;
}

// The lit section: the last one whose first row sits at or above the pane's top edge. A page
// scrolled above its first section lights the first one, which is what the game's `active = 0`
// starts as.
[[nodiscard]] inline int32_t active(const Section* sections, int32_t count, int32_t first_visible) {
    if (sections == nullptr || count <= 0) return -1;
    int32_t lit = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (sections[i].first_row <= first_visible) lit = i;
    }
    return lit;
}

// Where a press puts the pane: the section's first row at the top, less the plate's halo. A target
// inside the halo is the page's top -- the first section already stands inside the rows' margin, so
// a jump of less than the halo would move nothing a player can see.
[[nodiscard]] inline float jump_offset(const Section& section, float row_pitch, float halo) {
    const float offset = static_cast<float>(section.first_row) * row_pitch - halo;
    return offset < halo ? 0.0f : offset;
}

// The rail is worth drawing when the page is longer than the pane, which is the game's own reason
// for building it.
[[nodiscard]] inline bool shown(int32_t row_count, int32_t visible_rows) {
    return row_count > visible_rows && visible_rows > 0;
}

}  // namespace farlands::ui::jumps

#endif  // FARLANDS_UI_SETTINGS_JUMPS_HPP
