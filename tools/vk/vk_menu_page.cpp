// The settings page's geometry and its chrome: the body's line grid, the two columns, the
// reset arrow's column, the rail of category buttons, the search field and Back / Done.
//
// Split from `vk_menu.cpp` and `vk_menu_pointer.cpp` at the line cap along one responsibility:
// this file answers WHERE everything is and draws the parts that are not a row. The rows and
// the keys stay in `vk_menu.cpp`, the pointer's decisions in `vk_menu_pointer.cpp`, the filter
// in `vk_menu_search.cpp`.
//
// The numbers are the game's (`settings_menu_frame.cpp`): a heading a category, rows two to a
// line, the reset column paid for by every row, the rail outside the page on the right and the
// two buttons in the footer band.

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_widgets.hpp"

#include "ui/settings_jumps.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace categories = farlands::ui::categories;

// The plate's halo above a section, in atlas units: the game's `kUnitSectionShadowBlur`. A jump
// stops this much short of the heading so the plate stays whole.
constexpr float kSectionHaloUnits = 4.0f;

} // namespace

float Menu::panel_scale() const { return scale_ > 0.0f ? scale_ : 1.0f; }

farlands::ui::Rect Menu::body_rect() const {
    const float s = panel_scale();
    const float top = panel_y_ + kBodyTopUnits * s;
    const float bottom = panel_y_ + kBodyBottomUnits * s;
    return farlands::ui::Rect{panel_x_, top, panel_w_ * s, std::max(0.0f, bottom - top)};
}

int32_t Menu::line_of(int32_t index) const {
    if (index < 0) return 0;
    if (page_ != kSettingsPage || mode_ == ScreenMode::kPause) return index;
    return categories::place_of(kSettingsCategories, kSettingsCategoryCount, index).line;
}

int32_t Menu::line_count() const {
    if (mode_ == ScreenMode::kPause) return 0;
    if (page_ == kSettingsPage) {
        return categories::line_count(kSettingsCategories, kSettingsCategoryCount);
    }
    return row_count();
}

float Menu::max_scroll() const {
    const float s = panel_scale();
    const float content = static_cast<float>(line_count()) * kRowAdvance * s;
    return std::max(0.0f, content - body_rect().h);
}

float Menu::clamped_scroll() const {
    const float s = panel_scale();
    const farlands::ui::Rect body = body_rect();
    const float limit = max_scroll();
    float scroll = std::clamp(scroll_, 0.0f, limit);
    // The window always shows the selection: Up/Down must never land on a row that is not on
    // screen. The shift is not stored, so the wheel keeps its own place when the selection
    // moves back into it.
    if (row_count() > 0) {
        const float top = panel_y_ + (kFirstSectionY + static_cast<float>(line_of(selected_)) *
                                                       kRowAdvance) * s - scroll;
        const float bottom = top + kRowAdvance * s;
        if (top < body.y) {
            scroll = std::max(0.0f, scroll - (body.y - top));
        } else if (bottom > body.y + body.h) {
            scroll = std::min(limit, scroll + (bottom - (body.y + body.h)));
        }
    }
    return scroll;
}

farlands::ui::Rect Menu::row_rect(int32_t index) const {
    if (index < 0 || index >= row_count()) return farlands::ui::Rect{};
    const float s = panel_scale();
    const farlands::ui::Rect body = body_rect();
    const float scroll = clamped_scroll();
    const float line = panel_y_ + (kFirstSectionY + static_cast<float>(line_of(index)) *
                                                    kRowAdvance) * s - scroll;
    const float inset = kRowInset * s;
    // The Settings page is two cells a line, the game's `columns = 2`; a page of sections is
    // one cell, which is what the Controls and Shaders pages are.
    const bool two_columns = page_ == kSettingsPage && mode_ != ScreenMode::kPause;
    const float full = panel_w_ * s - 2.0f * inset;
    const float gap = kColumnGap * s;
    const float width = two_columns ? (full - gap) * 0.5f : full;
    const int32_t column = two_columns
                               ? categories::place_of(kSettingsCategories, kSettingsCategoryCount,
                                                      index).column
                               : 0;
    const farlands::ui::Rect rect{panel_x_ + inset + static_cast<float>(column) * (width + gap),
                                  line - (kRowAdvance - 14.0f) * 0.5f * s, width,
                                  kRowAdvance * s};
    // Clipped by the body, not drawn over it: a row outside the frame is no row at all, for the
    // painter and for the click alike.
    if (rect.y < body.y - 0.5f || rect.y + rect.h > body.y + body.h + 0.5f) {
        return farlands::ui::Rect{};
    }
    return rect;
}

farlands::ui::Rect Menu::reset_rect(int32_t index) const {
    const farlands::ui::Rect rect = row_rect(index);
    if (rect.w <= 0.0f) return farlands::ui::Rect{};
    const float s = panel_scale();
    const float w = kResetWUnits * s;
    return farlands::ui::Rect{rect.right() - w - 2.0f * s, rect.y + s, w, rect.h - 2.0f * s};
}

farlands::ui::Rect Menu::search_rect() const {
    const float s = panel_scale();
    const float width = (panel_w_ - 2.5f * kTextInset) * s;
    return farlands::ui::Rect{panel_x_ + kTextInset * s, panel_y_ + kSearchTopUnits * s, width,
                              kSearchHeightUnits * s};
}

farlands::ui::Rect Menu::footer_rect(Footer button) const {
    const float s = panel_scale();
    const float total = 2.0f * kFooterButtonWUnits + kFooterGapUnits;
    const float first = panel_x_ + (panel_w_ - total) * 0.5f * s;
    const float y = panel_y_ + (kPanelUnitsH - 18.0f) * s;
    if (button == Footer::kBack) {
        return farlands::ui::Rect{first, y, kFooterButtonWUnits * s, kFooterButtonHUnits * s};
    }
    return farlands::ui::Rect{first + (kFooterButtonWUnits + kFooterGapUnits) * s, y,
                              kFooterButtonWUnits * s, kFooterButtonHUnits * s};
}

farlands::ui::Rect Menu::rail_rect(int32_t index) const {
    if (index < 0 || index >= section_count()) return farlands::ui::Rect{};
    const float s = panel_scale();
    const float x = panel_x_ + (panel_w_ + kRailGapUnits) * s;
    const float y = panel_y_ + (kBodyTopUnits + static_cast<float>(index) * kRailAdvanceUnits) * s;
    return farlands::ui::Rect{x, y, kRailWidthUnits * s, kRailHeightUnits * s};
}

int32_t Menu::rail_at_point(float x, float y) const {
    for (int32_t i = 0; i < section_count(); ++i) {
        if (rail_rect(i).contains(x, y)) return i;
    }
    return -1;
}

Menu::Footer Menu::footer_at_point(float x, float y) const {
    if (mode_ == ScreenMode::kPause) return Footer::kNone;
    if (footer_rect(Footer::kBack).contains(x, y)) return Footer::kBack;
    if (footer_rect(Footer::kDone).contains(x, y)) return Footer::kDone;
    return Footer::kNone;
}

void Menu::press_footer(Footer button) {
    if (button == Footer::kNone) return;
    pending_footer_ = button;
    if (button == Footer::kBack) {
        // The game's Back: to the pause column. This screen may have been opened straight from
        // the world (Escape with nothing up), and the pause column is still where Back goes.
        back_to_pause();
    } else {
        close();
    }
}

Menu::Footer Menu::take_footer() {
    const Footer footer = pending_footer_;
    pending_footer_ = Footer::kNone;
    return footer;
}

void Menu::draw_headings(UiRenderer& ui, float scale) const {
    if (page_ != kSettingsPage || mode_ == ScreenMode::kPause) return;
    const farlands::ui::Rect body = body_rect();
    const float scroll = clamped_scroll();
    for (int32_t i = 0; i < kSettingsCategoryCount; ++i) {
        const farlands::ui::categories::Category& category = kSettingsCategories[i];
        // A heading lives and dies with the rows under it, which is the search's rule.
        bool any = search_.empty();
        if (!any) {
            const int32_t first = categories::first_row(kSettingsCategories, kSettingsCategoryCount,
                                                        static_cast<size_t>(i));
            for (int32_t r = 0; r < categories::rows_of(category); ++r) {
                if (row_visible(first + r)) {
                    any = true;
                    break;
                }
            }
        }
        if (!any) continue;
        const float line =
            panel_y_ + (kFirstSectionY + static_cast<float>(categories::heading_line(
                                             kSettingsCategories, kSettingsCategoryCount,
                                             static_cast<size_t>(i))) * kRowAdvance) * scale - scroll;
        const float height = (kRowAdvance - 2.0f) * scale;
        if (line + height < body.y || line > body.y + body.h) continue;
        const farlands::ui::Rect band{panel_x_ + kRowInset * scale, line,
                                      panel_w_ * scale - 2.0f * kRowInset * scale, height};
        // The game's heading is its label and three icon buttons at the band's right end, with no
        // plate behind either (`settings_menu_frame.cpp`): reset, then export, then import. The
        // label is the category's near-white; the teal belongs to the page's own title.
        const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
        const float text_h = static_cast<float>(ui.font().line_height) * text_scale;
        draw_line(ui, band.x + 2.0f * scale, band.y + (band.h - text_h) * 0.5f,
                  std::string(category.title), kCategoryColour, text_scale);
        const float icon = 10.0f * scale;
        const float gap = 2.0f * scale;
        const float icon_y = band.y + (band.h - icon) * 0.5f;
        const float first = band.right() - 3.0f * icon - 2.0f * gap;
        // Reset is live; export and import have no codec on this driver yet and are drawn dim,
        // which is the one place these three buttons differ from the game's page.
        draw_icon_button(ui, farlands::ui::Rect{first, icon_y, icon, icon}, ui.art_undo(), false,
                         false, 255);
        draw_icon_button(ui, farlands::ui::Rect{first + icon + gap, icon_y, icon, icon},
                         ui.art_export(), false, false, 110);
        draw_icon_button(ui, farlands::ui::Rect{first + 2.0f * (icon + gap), icon_y, icon, icon},
                         ui.art_import(), false, false, 110);
    }
}

void Menu::draw_search(UiRenderer& ui, float scale) const {
    if (page_ != kSettingsPage || mode_ == ScreenMode::kPause) return;
    farlands::ui::TextField field;
    field.rect = search_rect();
    field.text = search_;
    field.focused = search_focused_;
    const WidgetColours colours;
    draw_text_field(ui, field.rect, scale, field, colours);
    // The placeholder, when nothing is typed: the game's own words for the field.
    if (search_.empty()) {
        const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
        const float text_h = static_cast<float>(ui.font().line_height) * text_scale;
        draw_line(ui, field.rect.x + 4.0f * scale, field.rect.y + (field.rect.h - text_h) * 0.5f,
                  "Search settings", kHintColour, text_scale);
    }
}

void Menu::draw_footer(UiRenderer& ui, float scale) const {
    if (mode_ == ScreenMode::kPause) return;
    const WidgetColours colours;
    draw_button(ui, footer_rect(Footer::kBack), scale, "Back", hover_footer_ == 0, colours);
    draw_button(ui, footer_rect(Footer::kDone), scale, "Done", hover_footer_ == 1, colours);
}

void Menu::draw_rail(UiRenderer& ui, VkExtent2D extent, float hud_scale) const {
    (void)extent;
    const int32_t count = section_count();
    // The rail is worth drawing when the page is longer than its pane, which is the game's own
    // reason for building it -- one category is not an index.
    if (count <= 1) return;
    const float s = scale_ > 0.0f ? scale_ : hud_scale;
    if (s <= 0.0f) return;
    const int32_t lit = active_section();
    for (int32_t i = 0; i < count; ++i) {
        const farlands::ui::Rect rect = rail_rect(i);
        const bool on = i == lit;
        // The game's rail is the same button as everything else: the lit entry is that button in
        // its pressed state with teal text, the rest are plain with white text. One art, so an
        // entry cannot look like a different kind of thing from the row it jumps to.
        draw_widget_button(ui, rect, s * 0.9f, section_title(i), i == hover_rail_, on,
                           on ? kHeadingColour : hud_detail::kNameColour);
    }
}

} // namespace detail
} // namespace vk1
