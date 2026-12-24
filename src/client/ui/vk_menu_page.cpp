// The settings page's geometry and its chrome: the body's line grid, the two columns, the
// reset arrow's column, the rail of category buttons, the search field and Back / Done.
//
// Split from `vk_menu.cpp` and `vk_menu_pointer.cpp` at the line cap: this file answers WHERE
// everything is and draws the parts that are not a row. The numbers are the game's
// (`settings_menu_frame.cpp`): a heading a category, rows two to a line, the reset column paid
// for by every row, the rail outside the page on the right and the two buttons in the footer.

#include "src/client/ui/vk_menu.hpp"

#include "src/client/player/vk_actions.hpp"

#include "src/client/ui/vk_menu_codes.hpp"
#include "src/client/ui/vk_menu_internal.hpp"
#include "src/client/ui/vk_menu_widgets.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include "ui/settings_jumps.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace categories = farlands::ui::categories;

// The share codec reads the crosshair's `cross_`/`dot_` rows and the outline's `outline_` ones
// (`vk_menu_codes.cpp`), so only those two headings carry the game's export and import icons.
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

// The plate's halo above a section, in atlas units: the game's `kUnitSectionShadowBlur`.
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
    // Every settings page is the game's two columns of cells; only the pause column is one
    // wide button.
    return page_ == kSettingsPage || page_ == kControlsPage ||
           (page_ == kShadersPage && has_shaders_page_);
}

farlands::ui::Rect Menu::body_rect() const {
    const float s = panel_scale();
    const float top = panel_y_ + kBodyTopUnits * s;
    const float bottom = panel_y_ + body_bottom_units() * s;
    return farlands::ui::Rect{panel_x_, top, panel_w_ * s, std::max(0.0f, bottom - top)};
}

int32_t Menu::line_of(int32_t index) const {
    if (index < 0) return 0;
    if (flow_.mode() == ScreenMode::kPause) return index;
    if (page_ == kSettingsPage) {
        return categories::place_of(kSettingsCategories, kSettingsCategoryCount, index).line;
    }
    if (!grid_page()) return index;
    const farlands::ui::table::Page* page = current_page();
    return page != nullptr ? page_place_of(*page, index).line : index;
}

int32_t Menu::line_count() const {
    if (flow_.mode() == ScreenMode::kPause) return 0;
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
    if (flow_.mode() != ScreenMode::kPause) {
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
    // screen. The shift is not stored, so the wheel keeps its place when the selection moves.
    if (row_count() > 0) {
        int32_t category = 0;
        if (flow_.mode() != ScreenMode::kPause) {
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
    // A page's cell is its widest row's -- the usual 172, a binding's 192, a shader bool's 202 --
    // and the column step is that cell, so both columns start on one edge.
    const bool two_columns = grid_page() && flow_.mode() != ScreenMode::kPause;
    const bool bind_cells = page_ == kControlsPage;
    const bool shader_page = shader_open_ >= 0;
    const farlands::ui::Row* here = shader_page ? row_at(index) : nullptr;
    const bool wide_toggle = here != nullptr && here->kind == farlands::ui::RowKind::kToggle;
    const float cell = (bind_cells ? kBindCellWidthUnits
                                   : (shader_page ? kShaderCellWidthUnits : kCellWidthUnits)) *
                       s;
    const float gap = kColumnGap * s;
    float width = (shader_page && !wide_toggle) ? kCellWidthUnits * s : cell;
    // The grid is centred in the page: this page's two cells and their gap (352 units on
    // Settings, 392 on Controls, 412 on a shader's page), not always the usual 172.
    const float grid_w = bind_cells
                             ? kBindGridWidthUnits
                             : (shader_page ? kShaderGridWidthUnits
                                            : (two_columns ? kGridWidthUnits : kCellWidthUnits));
    float left = panel_x_ + std::max(kGridInsetUnits, (panel_w_ - grid_w) * 0.5f) * s;
    if (flow_.mode() == ScreenMode::kPause) {
        // The column is centred in the window, not the pane: measuring the pane read the
        // inventory's 207 units and put it 129 too high.
        width = kPauseButtonWUnits * s;
        left = panel_x_ + (panel_w_ - kPauseButtonWUnits) * 0.5f * s;
        const float window_h = window_px_h() > 0.0f ? window_px_h()
                                                    : 2.0f * panel_y_ + panel_units_h() * s;
        const float rows = static_cast<float>(row_count());
        const float column_h =
            (rows * kRowHeightUnits + (rows - 1.0f) * farlands::ui::geometry::kGap) * s;
        const float top = (window_h - column_h) * 0.5f;
        return farlands::ui::Rect{left, top + static_cast<float>(index) * kRowAdvance * s, width,
                                  kRowHeightUnits * s};
    }
    // A row sits 24 units lower for every heading above it, which is what `line_units` adds.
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
    // A row that stands across the pane's edge is still drawn, faded by the pane over the last 12
    // units; only a row wholly outside the frame is no row.
    if (rect.y + rect.h <= body.y || rect.y >= body.y + body.h) {
        return farlands::ui::Rect{};
    }
    return rect;
}

int32_t Menu::section_of_row(int32_t index) const {
    if (flow_.mode() == ScreenMode::kPause) return 0;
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

bool Menu::row_has_reset(int32_t index) const {
    const farlands::ui::Row* row = row_at(index);
    if (row == nullptr || flow_.mode() == ScreenMode::kPause) return false;
    // A binding row is a button with a value, so the game's undo stands beside it as it does
    // beside every other value. Reset All and Quit carry no value and get none.
    if (row->key == "reset_all") return true;
    if (row->kind != farlands::ui::RowKind::kAction) return true;
    return action_from_row_key(row->key) != Action::kCount;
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
    // The game's field is 172.5 units wide and centred over the pane, not as wide as the page.
    const float width = std::min(kSearchWidthUnits, panel_w_ - 2.0f * kTextInset) * s;
    const float x = panel_x_ + ((panel_w_ - width / s) * 0.5f) * s;
    return farlands::ui::Rect{x, panel_y_ + kSearchTopUnits * s, width, kSearchHeightUnits * s};
}

farlands::ui::Rect Menu::footer_rect(Footer button) const {
    const float s = panel_scale();
    // The game's action row: two 200-unit buttons and their 8-unit gap, centred on the page.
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
    // The game's bar stands the box's pad and its own width in from the box's right edge.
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
    // The bar stands where the stored offset is, not where `clamped_scroll` put the list.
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
    if (flow_.mode() == ScreenMode::kPause) return Footer::kNone;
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
        const bool bind_cells = page_ == kControlsPage;
        const float inset = bind_cells ? kBindGridInsetUnits : kGridInsetUnits;
        const float grid_w = bind_cells ? kBindGridWidthUnits : kGridWidthUnits;
        const farlands::ui::Rect band{panel_x_ + inset * scale, line, grid_w * scale, height};
        // The game heads the bindings with its area's name, `Controls`, not the table's title.
        draw_heading_label(ui, band, scale,
                           bind_cells ? page_title() : page->sections[i].title);
    }
}

void Menu::draw_headings(UiRenderer& ui, float scale) const {
    if (flow_.mode() == ScreenMode::kPause) return;
    // A table page draws its own sections' titles: the Shaders list, and the game's Controls page,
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
        // The game's heading is its label and its icon buttons, no plate behind either: export,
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
    if (flow_.mode() == ScreenMode::kPause) return;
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
        // The game's rail is the same button as everything else on a plate: the lit entry is its
        // pressed state with teal text, the rest plain with white, all in the game's 8-unit font.
        draw_widget_button(ui, rect, s, section_title(i), i == hover_rail_, on,
                           on ? kHeadingColour : hud_detail::kNameColour);
    }
}

} // namespace detail
} // namespace vk1
