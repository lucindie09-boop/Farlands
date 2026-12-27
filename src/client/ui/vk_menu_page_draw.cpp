// The settings page's painted chrome: section headings and their share/reset icons,
// the search field, Back / Done and the section rail. Split from `vk_menu_page.cpp`,
// which keeps the geometry those controls are measured from.

#include "src/client/ui/vk_menu.hpp"

#include "src/client/ui/vk_menu_internal.hpp"
#include "src/client/ui/vk_menu_widgets.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace categories = farlands::ui::categories;

// The share codec reads the crosshair's `cross_`/`dot_` rows and the outline's `outline_` ones
// (`vk_menu_codes.cpp`), so only those two headings carry the export and import icons.
bool category_has_codec(const categories::Category& category) {
    for (size_t p = 0; p < category.part_count; ++p) {
        const farlands::ui::Section& part = *category.parts[p];
        for (size_t r = 0; r < part.row_count; ++r) {
            const std::string_view key = part.rows[r].key;
            if (key.rfind("cross_", 0) == 0 || key.rfind("dot_", 0) == 0) return true;
            if (key.rfind("outline_", 0) == 0) return true;
        }
    }
    return false;
}

// The two icons a heading without the codec leaves out, in atlas units: export and import, each
// 10 units with a 2-unit gap (`vk_menu_widgets.cpp`'s `kHeadingIconW` and `kHeadingIconGap`).
constexpr float kHeadingIconPairUnits = 24.0f;

} // namespace

// A table page's headings: the section's title on its own line, and nothing beside it. The
// shader headings have no codec icons on this page, so the heading is its label.
void Menu::draw_table_headings(UiRenderer& ui, float scale) const {
    const farlands::ui::table::Page* page = current_page();
    if (page == nullptr) return;
    const farlands::ui::Rect body = body_rect();
    const float scroll = clamped_scroll();
    for (int32_t i = 0; i < static_cast<int32_t>(page->section_count); ++i) {
        // A section with no title has no heading: a shader's own page starts on its first row.
        if (page->sections[i].title.empty()) continue;
        // A heading lives and dies with the rows under it, which is the search's rule.
        bool any = search_.empty();
        if (!any) {
            const int32_t first = page_first_row(*page, i);
            for (int32_t r = 0; r < static_cast<int32_t>(page->sections[i].row_count); ++r) {
                if (row_visible(first + r)) {
                    any = true;
                    break;
                }
            }
        }
        if (!any) continue;
        const float line =
            panel_y_ + line_units(page_heading_line(*page, i), i) * scale - scroll;
        const float height = farlands::ui::geometry::kHeadingH * scale;
        if (line + height < body.y || line > body.y + body.h) continue;
        const bool bind_cells = page_ == kControlsPage;
        const float inset = bind_cells ? kBindGridInsetUnits : kGridInsetUnits;
        const float grid_w = bind_cells ? kBindGridWidthUnits : kGridWidthUnits;
        const farlands::ui::Rect band{panel_x_ + inset * scale, line, grid_w * scale, height};
        // Controls heads its sections with the area's name, `Controls`, not the table's title.
        draw_heading_label(ui, band, scale,
                           bind_cells ? page_title() : page->sections[i].title);
    }
}

void Menu::draw_headings(UiRenderer& ui, float scale) const {
    if (flow_.mode() == ScreenMode::kPause) return;
    // A table page draws its own sections' titles: the Shaders list, and the Controls page,
    // whose first section is titled `Key Binds`.
    if ((page_ == kShadersPage && has_shaders_page_) || page_ == kControlsPage) {
        draw_table_headings(ui, scale);
        return;
    }
    if (page_ != kSettingsPage) return;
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
        const float line = panel_y_ +
                           line_units(categories::heading_line(kSettingsCategories,
                                                               kSettingsCategoryCount,
                                                               static_cast<size_t>(i)),
                                      i) *
                               scale -
                           scroll;
        const float height = farlands::ui::geometry::kHeadingH * scale;
        if (line + height < body.y || line > body.y + body.h) continue;
        // The heading's band is the rows' grid, not the pane: its label starts on the same edge
        // as the row plates and its icons end on the same edge as the reset column.
        const farlands::ui::Rect band{panel_x_ + kGridInsetUnits * scale, line,
                                      kGridWidthUnits * scale, height};
        // The heading is its label and its icon buttons, no plate behind either: export,
        // import, reset, each 10 units. Only the crosshair and the outline own a codec.
        const bool codec = category_has_codec(category);
        float title_w = heading_title_width(ui, scale, category.title);
        if (codec) {
            draw_heading_icons(ui, band, scale, category.title);
            share_icons_[i][1] = heading_icon_rect(band, scale, title_w, 1);
            share_icons_[i][2] = heading_icon_rect(band, scale, title_w, 2);
        } else {
            // No codec: the heading is its label and the reset, which follows the text rather
            // than standing two icons further right.
            draw_heading_label(ui, band, scale, category.title);
            share_icons_[i][1] = farlands::ui::Rect{};
            share_icons_[i][2] = farlands::ui::Rect{};
            title_w -= kHeadingIconPairUnits * scale;
            draw_icon_button(ui, heading_icon_rect(band, scale, title_w, 0), ui.art_undo(), false,
                             false, 255);
        }
        share_icons_[i][0] = heading_icon_rect(band, scale, title_w, 0);
    }
}

farlands::ui::Rect Menu::share_icon_rect(int32_t category, int32_t which) const {
    if (page_ != kSettingsPage || flow_.mode() == ScreenMode::kPause) return farlands::ui::Rect{};
    if (category < 0 || category >= kSettingsCategoryCount || which < 0 || which > 2) {
        return farlands::ui::Rect{};
    }
    // The rects `draw_headings` measured this frame, in press order; a hidden one is empty.
    return share_icons_[category][which];
}

void Menu::draw_search(UiRenderer& ui, float scale) const {
    if (page_ != kSettingsPage || flow_.mode() == ScreenMode::kPause) return;
    farlands::ui::TextField field;
    field.rect = search_rect();
    field.text = search_;
    field.focused = search_focused_;
    const WidgetColours colours;
    draw_text_field(ui, field.rect, scale, field, colours);
    // The placeholder, when nothing is typed.
    if (search_.empty()) {
        const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
        const float text_h = static_cast<float>(ui.font().line_height) * text_scale;
        // Centred in the field: the words are the field's, not a label's.
        const float width =
            static_cast<float>(text_width(ui.font(), "Search settings")) * text_scale;
        draw_line(ui, field.rect.x + (field.rect.w - width) * 0.5f,
                  field.rect.y + (field.rect.h - text_h) * 0.5f, "Search settings", kHintColour,
                  text_scale);
    }
}

void Menu::draw_footer(UiRenderer& ui, float scale) const {
    if (flow_.mode() == ScreenMode::kPause) return;
    const WidgetColours colours;
    draw_button(ui, footer_rect(Footer::kBack), scale, "Back", hover_footer_ == 0, colours);
    draw_button(ui, footer_rect(Footer::kDone), scale, "Done", hover_footer_ == 1, colours);
}

void Menu::draw_rail(UiRenderer& ui, VkExtent2D extent, float hud_scale) const {
    (void)extent;
    const int32_t count = section_count();
    // The rail is worth drawing when the page is longer than its pane: one category is not
    // an index.
    if (count <= 1) return;
    const float s = scale_ > 0.0f ? scale_ : hud_scale;
    if (s <= 0.0f) return;
    draw_rail_shadow(ui, extent, s);
    const int32_t lit = active_section();
    for (int32_t i = 0; i < count; ++i) {
        const farlands::ui::Rect rect = rail_rect(i);
        const bool on = i == lit;
        // The rail is the same button as everything else on a plate: the lit entry is its
        // pressed state with teal text, the rest plain with white, all in the 8-unit font.
        draw_widget_button(ui, rect, s, section_title(i), i == hover_rail_, on,
                           on ? kHeadingColour : hud_detail::kNameColour);
    }
}

} // namespace detail
} // namespace vk1
