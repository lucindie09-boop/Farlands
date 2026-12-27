// The settings page's geometry: the body's line grid, the two columns, the reset arrow's
// column, the rail of category buttons, the search field and Back / Done.
//
// Split from `vk_menu.cpp` and `vk_menu_pointer.cpp` at the line cap: this file answers WHERE
// everything is. `vk_menu_page_draw.cpp` draws the parts that are not a row. The numbers are
// the page layout contract: a heading a category, rows two to a line, the reset column paid
// for by every row, the rail outside the page on the right and the two buttons in the footer.

#include "src/client/ui/vk_menu.hpp"

#include "src/client/base/vk_actions.hpp"

#include "src/client/ui/vk_menu_internal.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace categories = farlands::ui::categories;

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
    // Every settings page uses the two-column grid; only the pause column is one wide button.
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
        // The column is centred in the window, not the pane.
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
    // A shader row is a pair: the switch gives the settings square its 20 units and the
    // 2-unit gap beside it up, so the square is the option's last 20 units.
    const float option_w =
        std::max(0.0f, rect.w - (kResetWUnits + farlands::ui::geometry::kOptionGap) * s);
    const float icon = kResetWUnits * s;
    return farlands::ui::Rect{rect.x + option_w - icon, rect.y, icon, rect.h};
}

bool Menu::row_has_reset(int32_t index) const {
    const farlands::ui::Row* row = row_at(index);
    if (row == nullptr || flow_.mode() == ScreenMode::kPause) return false;
    // A binding row is a button with a value, so the undo stands beside it as it does
    // beside every other value. Reset All and Quit carry no value and get none.
    if (row->key == "reset_all") return true;
    if (row->kind != farlands::ui::RowKind::kAction) return true;
    return action_from_row_key(row->key) != Action::kCount;
}

farlands::ui::Rect Menu::reset_rect(int32_t index) const {
    const farlands::ui::Rect rect = row_rect(index);
    if (rect.w <= 0.0f) return farlands::ui::Rect{};
    const float s = panel_scale();
    // The reset is a 20-unit button as tall as the row it belongs to, and its right edge is
    // the cell's: the cell is the option, the 2-unit gap and the reset together, so the gap
    // stands between the two and nothing is left over.
    const float w = kResetWUnits * s;
    return farlands::ui::Rect{rect.right() - w, rect.y, w, rect.h};
}

farlands::ui::Rect Menu::search_rect() const {
    const float s = panel_scale();
    // The field is 172.5 units wide and centred over the pane, not as wide as the page.
    const float width = std::min(kSearchWidthUnits, panel_w_ - 2.0f * kTextInset) * s;
    const float x = panel_x_ + ((panel_w_ - width / s) * 0.5f) * s;
    return farlands::ui::Rect{x, panel_y_ + kSearchTopUnits * s, width, kSearchHeightUnits * s};
}

farlands::ui::Rect Menu::footer_rect(Footer button) const {
    const float s = panel_scale();
    // The action row: two 200-unit buttons and their 8-unit gap, centred on the page.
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
    // The bar stands the box's pad and its own width in from the box's right edge.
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
        // Back returns a shader's own page to the Shaders list, and the list to the pause
        // column. This screen may have been opened straight from the world (Escape with
        // nothing up), and the pause column is still where Back goes.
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

} // namespace detail
} // namespace vk1
