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

#include "tools/vk/vk_menu_codes.hpp"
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

// The body's content height in interface units: the last row's bottom less the body's top. It is
// the same grid `line_units` walks (`vk_menu_internal.hpp`), so the scrollbar cannot disagree
// with the rows.
float content_units(int32_t lines, int32_t categories) {
    if (lines <= 0) return 0.0f;
    return line_units(lines - 1, categories > 0 ? categories - 1 : 0) + kRowAdvance -
           kBodyTopUnits;
}

} // namespace

float Menu::panel_scale() const { return scale_ > 0.0f ? scale_ : 1.0f; }

bool Menu::grid_page() const {
    return page_ == kSettingsPage || (page_ == kShadersPage && has_shaders_page_);
}

farlands::ui::Rect Menu::body_rect() const {
    const float s = panel_scale();
    const float top = panel_y_ + kBodyTopUnits * s;
    const float bottom = panel_y_ + body_bottom_units() * s;
    return farlands::ui::Rect{panel_x_, top, panel_w_ * s, std::max(0.0f, bottom - top)};
}

int32_t Menu::line_of(int32_t index) const {
    if (index < 0) return 0;
    if (mode_ == ScreenMode::kPause) return index;
    if (page_ == kSettingsPage) {
        return categories::place_of(kSettingsCategories, kSettingsCategoryCount, index).line;
    }
    if (!grid_page()) return index;
    const farlands::ui::table::Page* page = current_page();
    return page != nullptr ? page_place_of(*page, index).line : index;
}

int32_t Menu::line_count() const {
    if (mode_ == ScreenMode::kPause) return 0;
    if (page_ == kSettingsPage) {
        return categories::line_count(kSettingsCategories, kSettingsCategoryCount);
    }
    if (!grid_page()) return row_count();
    const farlands::ui::table::Page* page = current_page();
    return page != nullptr ? page_line_count(*page) : row_count();
}

float Menu::max_scroll() const {
    const float s = panel_scale();
    int32_t sections = 1;
    if (mode_ != ScreenMode::kPause) {
        if (page_ == kSettingsPage) {
            sections = kSettingsCategoryCount;
        } else if (grid_page() && current_page() != nullptr) {
            sections = static_cast<int32_t>(current_page()->section_count);
        }
    }
    const float content = content_units(line_count(), sections) * s;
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
        int32_t category = 0;
        if (mode_ != ScreenMode::kPause) {
            if (page_ == kSettingsPage) {
                category = categories::category_of(kSettingsCategories, kSettingsCategoryCount,
                                                   selected_);
            } else if (grid_page() && current_page() != nullptr) {
                category = page_section_of(*current_page(), selected_);
            }
        }
        const float top = panel_y_ +
                          line_units(line_of(selected_), std::max(0, category)) * s - scroll;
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
    // The Settings page is the game's two-column grid: 172-unit cells, 8 units apart, standing
    // 24 units in from the box's edges, which is what centres the 352-unit grid in the 400-unit
    // box. The pause column is the game's one 200-unit button, centred (`build_pause_page`); a
    // page of sections is one cell, centred in the same box.
    const bool two_columns = grid_page() && mode_ != ScreenMode::kPause;
    const float cell = kCellWidthUnits * s;
    const float gap = kColumnGap * s;
    float width = cell;
    float left = panel_x_ + (panel_w_ - kCellWidthUnits) * 0.5f * s;
    if (mode_ == ScreenMode::kPause) {
        width = kPauseButtonWUnits * s;
        left = panel_x_ + (panel_w_ - kPauseButtonWUnits) * 0.5f * s;
    } else if (two_columns) {
        left = panel_x_ + kGridInsetUnits * s;
    }
    if (mode_ == ScreenMode::kPause) {
        // The game centres the column on the page: its buttons and their 4-unit gaps, `col_h`
        // tall, anchored to the middle (`build_pause_page`). The page is the whole viewport, so
        // the column is centred in the window and not in the pane: measuring the window as
        // `2 * panel_y_ + kPanelUnitsH * s` read the inventory's 207 units as the pane's height
        // and put the column 129 units too high.
        const float window_h = window_px_h() > 0.0f ? window_px_h()
                                                    : 2.0f * panel_y_ + panel_units_h() * s;
        const float rows = static_cast<float>(row_count());
        const float column_h =
            (rows * kRowHeightUnits + (rows - 1.0f) * farlands::ui::geometry::kGap) * s;
        const float top = (window_h - column_h) * 0.5f;
        return farlands::ui::Rect{left, top + static_cast<float>(index) * kRowAdvance * s, width,
                                  kRowHeightUnits * s};
    }
    // The section's own gap: a row sits 24 units lower for every heading above it, which is what
    // `line_units` adds and what the headings below use, so a plate and its rows cannot drift.
    int32_t column = 0;
    int32_t category = 0;
    if (two_columns) {
        if (page_ == kSettingsPage) {
            column = categories::place_of(kSettingsCategories, kSettingsCategoryCount, index).column;
            category = std::max(0, categories::category_of(kSettingsCategories,
                                                           kSettingsCategoryCount, index));
        } else if (const farlands::ui::table::Page* page = current_page(); page != nullptr) {
            column = page_place_of(*page, index).column;
            category = std::max(0, page_section_of(*page, index));
        }
    }
    const float line = panel_y_ +
                       (line_units(line_of(index), category) -
                        (kRowAdvance - kRowHeightUnits) * 0.5f + kHeadingGapUnits) * s - scroll;
    const farlands::ui::Rect rect{left + static_cast<float>(column) * (cell + gap), line, width,
                                  kRowHeightUnits * s};
    // A row may stand across the pane's edge, and then it is drawn: the pane's fade thins it out
    // over the last 12 units, which is the game's edge. Dropping a half-out row here left the
    // painter no row at all, so a button vanished at the line instead of fading under it. Only a
    // row wholly outside the frame is no row.
    if (rect.y + rect.h <= body.y || rect.y >= body.y + body.h) {
        return farlands::ui::Rect{};
    }
    return rect;
}

int32_t Menu::section_of_row(int32_t index) const {
    if (mode_ == ScreenMode::kPause) return 0;
    if (page_ == kSettingsPage) {
        return std::max(0, categories::category_of(kSettingsCategories, kSettingsCategoryCount,
                                                   index));
    }
    if (!grid_page()) return 0;
    const farlands::ui::table::Page* page = current_page();
    return page != nullptr ? std::max(0, page_section_of(*page, index)) : 0;
}

farlands::ui::Rect Menu::shader_icon_rect(int32_t index) const {
    const farlands::ui::Rect rect = row_rect(index);
    if (rect.w <= 0.0f) return farlands::ui::Rect{};
    const float s = panel_scale();
    // The game's shader row is a pair: the switch gives the settings square its 20 units and the
    // 2-unit gap beside it up (`build_shader_rows`), so the square is the option's last 20 units.
    const float option_w =
        std::max(0.0f, rect.w - (kResetWUnits + farlands::ui::geometry::kOptionGap) * s);
    const float icon = kResetWUnits * s;
    return farlands::ui::Rect{rect.x + option_w - icon, rect.y, icon, rect.h};
}

farlands::ui::Rect Menu::reset_rect(int32_t index) const {
    const farlands::ui::Rect rect = row_rect(index);
    if (rect.w <= 0.0f) return farlands::ui::Rect{};
    const float s = panel_scale();
    // The game's reset is a 20-unit button as tall as the row it belongs to (`kUnitUndoW`), and its
    // right edge is the cell's: the cell is the option, the 2-unit gap and the reset, 172 units
    // together (`make_row_cell`), so the gap stands between the two and nothing is left over.
    const float w = kResetWUnits * s;
    return farlands::ui::Rect{rect.right() - w, rect.y, w, rect.h};
}

farlands::ui::Rect Menu::search_rect() const {
    const float s = panel_scale();
    // The game's field is 172.5 units wide and centred over the pane, not the pane's full width:
    // a search box as wide as the page would read as another section.
    const float width = std::min(kSearchWidthUnits, panel_w_ - 2.0f * kTextInset) * s;
    const float x = panel_x_ + ((panel_w_ - width / s) * 0.5f) * s;
    return farlands::ui::Rect{x, panel_y_ + kSearchTopUnits * s, width, kSearchHeightUnits * s};
}

farlands::ui::Rect Menu::footer_rect(Footer button) const {
    const float s = panel_scale();
    // The game's action row is two 200-unit buttons with one 8-unit gap between them, centred on
    // the page (`build_scrolling_page`). Together they are 408 units, so they stand 4 units past
    // the 400-unit pane on each side rather than shrinking to fit it.
    const float w = farlands::ui::geometry::kButtonW;
    const float total = 2.0f * w + kFooterGapUnits;
    const float first = panel_x_ + (panel_w_ - total) * 0.5f * s;
    const float y = panel_y_ + footer_top_units() * s;
    if (button == Footer::kBack) {
        return farlands::ui::Rect{first, y, w * s, kFooterButtonHUnits * s};
    }
    return farlands::ui::Rect{first + (w + kFooterGapUnits) * s, y, w * s,
                              kFooterButtonHUnits * s};
}

farlands::ui::Rect Menu::scrollbar_rect() const {
    const float s = panel_scale();
    const farlands::ui::Rect body = body_rect();
    // The game's bar is inside the scroll's right edge, and that edge is the box's pad and the
    // bar's width in from the box's own right edge (`settings_menu_frame.cpp`'s `set_offset`:
    // `-(kUnitBoxPad + kUnitScrollbarW)`). On a 400-unit box the track runs 384..390: its right
    // edge 10 units in from the box's, its left edge 8 clear of the 352-unit row column that ends
    // on 376.
    const float right = panel_x_ + (panel_w_ - farlands::ui::geometry::kBoxPad -
                                    farlands::ui::geometry::kScrollbarW) *
                                      s;
    const float x = right - farlands::ui::geometry::kScrollbarW * s;
    return farlands::ui::Rect{x, body.y, farlands::ui::geometry::kScrollbarW * s, body.h};
}

farlands::ui::Rect Menu::scroll_grabber_rect() const {
    const farlands::ui::Rect track = scrollbar_rect();
    const float limit = max_scroll();
    if (track.h <= 0.0f || limit <= 0.0f) return farlands::ui::Rect{};
    // The grabber is the part of the bar the body is of the list, and never shorter than 10
    // units: a shorter one is a press nobody can catch.
    const float s = panel_scale();
    const float knob = std::max(10.0f * s, track.h * (track.h / (track.h + limit)));
    // The bar's place is the stored offset, not `clamped_scroll`: the bar stands where the list
    // is, and a shift that only keeps the selection on screen is not a scroll of the list.
    const float t = std::clamp(scroll_ / limit, 0.0f, 1.0f);
    return farlands::ui::Rect{track.x, track.y + (track.h - knob) * t, track.w, knob};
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
        // The game's Back: a shader's own page returns to the Shaders list (`build_shader_page`
        // binds Back to `show_page_shaders`), and the list to the pause column. This screen may
        // have been opened straight from the world (Escape with nothing up), and the pause column
        // is still where Back goes.
        if (shader_open_ >= 0) {
            close_shader_page();
        } else {
            back_to_pause();
        }
    } else {
        close();
    }
}

Menu::Footer Menu::take_footer() {
    const Footer footer = pending_footer_;
    pending_footer_ = Footer::kNone;
    return footer;
}

// A table page's headings: the section's title on its own line, and nothing beside it. The
// game's shader headings carry the codec's export and import icons on the first one
// (`build_shaders_page`); V1 has no shader codec, so the heading is its label.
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
        const farlands::ui::Rect band{panel_x_ + kGridInsetUnits * scale, line,
                                      kGridWidthUnits * scale, height};
        draw_heading_label(ui, band, scale, page->sections[i].title);
    }
}

void Menu::draw_headings(UiRenderer& ui, float scale) const {
    if (mode_ == ScreenMode::kPause) return;
    if (page_ == kShadersPage && has_shaders_page_) {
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
        // The game's heading is its label and its three icon buttons beside it, no plate behind
        // either (`settings_menu_frame.cpp`): export, import, reset, each 10 units. All three are
        // live, because V1 has the codec (`vk_menu_codes.cpp`).
        draw_heading_icons(ui, band, scale, category.title);
        // The same three places, cached for the pointer: it has no renderer, so the title's width
        // can only come from here. The cache is in press order -- reset, export, import.
        const float title_w = heading_title_width(ui, scale, category.title);
        share_icons_[i][0] = heading_icon_rect(band, scale, title_w, 0);
        share_icons_[i][1] = heading_icon_rect(band, scale, title_w, 1);
        share_icons_[i][2] = heading_icon_rect(band, scale, title_w, 2);
    }
}

farlands::ui::Rect Menu::share_icon_rect(int32_t category, int32_t which) const {
    if (page_ != kSettingsPage || mode_ == ScreenMode::kPause) return farlands::ui::Rect{};
    if (category < 0 || category >= kSettingsCategoryCount || which < 0 || which > 2) {
        return farlands::ui::Rect{};
    }
    // The rects `draw_headings` measured this frame, beside the title, in press order. A heading
    // outside the pane cached nothing, so its icons are no button in either place.
    return share_icons_[category][which];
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
        // Centred, as the game's field is: the words are the field's, not a label's.
        const float width =
            static_cast<float>(text_width(ui.font(), "Search settings")) * text_scale;
        draw_line(ui, field.rect.x + (field.rect.w - width) * 0.5f,
                  field.rect.y + (field.rect.h - text_h) * 0.5f, "Search settings", kHintColour,
                  text_scale);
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
    draw_rail_shadow(ui, extent, s);
    const int32_t lit = active_section();
    for (int32_t i = 0; i < count; ++i) {
        const farlands::ui::Rect rect = rail_rect(i);
        const bool on = i == lit;
        // No per-button drop shadow: the game's rail buttons are plain buttons standing on the
        // column's own section plate, and a second shadow under each was a black square the
        // plate does not have.
        // The game's rail is the same button as everything else: the lit entry is that button in
        // its pressed state with teal text, the rest are plain with white text. One art, so an
        // entry cannot look like a different kind of thing from the row it jumps to.
        // The rail's label is the game's `kUnitFont`, the same 8 units a row's label uses: a
        // smaller label made a narrower column that no longer matched the game's.
        draw_widget_button(ui, rect, s, section_title(i), i == hover_rail_, on,
                           on ? kHeadingColour : hud_detail::kNameColour);
    }
}

} // namespace detail
} // namespace vk1
