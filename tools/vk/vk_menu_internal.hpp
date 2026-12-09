#ifndef FARLANDS_VK_MENU_INTERNAL_HPP
#define FARLANDS_VK_MENU_INTERNAL_HPP

// What the menu's three files share: the panel's numbers in atlas units, its two
// colours, and the one conversion from a row's `Value` to the number a knob takes.
//
// `inline` because more than one translation unit reads them; a `const` in an anonymous
// namespace would be a second copy in each file, which is the thing this tree avoids.

#include "tools/vk/vk_hud_internal.hpp"

#include "ui/settings_schema.hpp"

#include <limits>

namespace vk1 {
namespace detail {

// The panel is the inventory's: the same 218 x 207 atlas, three quarters of the window's
// height, centred. Two screens that belong to the same game should not be two sizes.
inline constexpr float kPanelUnitsW = hud_detail::kPanelUnitsW;
inline constexpr float kPanelUnitsH = hud_detail::kPanelUnitsH;

// The list's own numbers, in atlas units: a heading, then per section a title and a line
// a row.
inline constexpr float kHeadingY = 8.0f;
inline constexpr float kFirstSectionY = 34.0f;
inline constexpr float kRowAdvance = 17.0f;
inline constexpr float kRowInset = 6.0f;
inline constexpr float kTextInset = 12.0f;

// The footer's grey: readable on the panel without shouting.
inline constexpr UiColour kHintColour{190, 190, 190, 255};
// The slab the panel is drawn on: near-black with a little transparency, so the world
// behind it is still felt but a white line reads at every size.
inline constexpr UiColour kPanelColour{28, 28, 32, 232};

// The row's value as the one number the parent's knobs take: a toggle reads 0 or 1, a
// slider its number, a choice its index. One body for both readers -- the public `value`
// and the change list a menu hands its parent -- because a row that read one way to the
// screen and another to the knob would apply something nobody saw.
inline double number_of(const farlands::ui::Row& row, const farlands::ui::Value& value) {
    switch (row.kind) {
        case farlands::ui::RowKind::kToggle: return value.flag ? 1.0 : 0.0;
        case farlands::ui::RowKind::kSlider: return value.number;
        case farlands::ui::RowKind::kChoice: return static_cast<double>(value.choice);
        case farlands::ui::RowKind::kColour:
            // The red channel stands for the colour here; a caller that wants all four
            // reads the schema row itself.
            return static_cast<double>(value.colour.r);
        case farlands::ui::RowKind::kAction: break;
    }
    return std::numeric_limits<double>::quiet_NaN();
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_INTERNAL_HPP
