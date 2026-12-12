// The pause menu's painting. Split from vk_menu.cpp at the 500-line cap along its own
// responsibility: vk_menu.cpp owns the rows and the keys, vk_menu_page.cpp owns the geometry,
// and this file draws.
//
// The rows go through `tools/vk/vk_widgets.*`: the same widget look every screen that takes a
// pointer will use. Hover, the toggle's switch and the slider's track are one implementation
// rather than a fourth copy in this file, and the Chinese-box text placement is the settings
// screens' own (shadow first, then the line).

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_widgets.hpp"

#include "tools/vk/vk_apply.hpp"

#include "ui/settings_dim.hpp"
#include "ui/settings_schema.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

using farlands::ui::Row;

// The page's art: a band behind the heading, a band above the footer hint, and a thin
// rule under each. A screen of bare text on one slab reads as a list, not as a page.
constexpr UiColour kBandColour{36, 36, 42, 235};
constexpr UiColour kRuleColour{255, 255, 255, 90};

UiColour faded(UiColour colour, float alpha) {
    const float a = static_cast<float>(colour.a) * alpha;
    colour.a = static_cast<unsigned char>(a < 0.0f ? 0.0f : (a > 255.0f ? 255.0f : a));
    return colour;
}

// The same colours at the dim row's alpha: a row whose parent switch is off is drawn at 0.55,
// the game's `kDependentAlpha`, and stays usable.
WidgetColours dim_colours(WidgetColours colours) {
    constexpr float kAlpha = farlands::ui::dim::kAlpha;
    colours.text = faded(colours.text, kAlpha);
    colours.shadow = faded(colours.shadow, kAlpha);
    colours.frame = faded(colours.frame, kAlpha);
    colours.hint = faded(colours.hint, kAlpha);
    colours.track = faded(colours.track, kAlpha);
    colours.fill = faded(colours.fill, kAlpha);
    return colours;
}

// A row's reset arrow: a small left-pointing chevron in its own column at the row's right end.
void draw_reset_arrow(UiRenderer& ui, const farlands::ui::Rect& rect, float s, UiColour colour) {
    const float cx = rect.x + rect.w * 0.5f;
    const float cy = rect.y + rect.h * 0.5f;
    ui.add_rect(cx - 3.0f * s, cy - 0.5f * s, 3.0f * s, s, colour);
    ui.add_rect(cx - 3.0f * s, cy - 2.5f * s, s, 2.0f * s, colour);
    ui.add_rect(cx - 3.0f * s, cy + 0.5f * s, s, 2.0f * s, colour);
}

// The row's label on the screen, with the plain statement when V1 cannot honour it. A value a
// person can move and nothing reads must say so where it is moved, not only in a log line:
// the game's rows come from the hook table, so a new hook removes the words by itself.
std::string row_label(const Row& row) {
    std::string label(row.label);
    if (!is_table_row(row.key)) return label; // V1's own rows: applied in vk_menu_apply.cpp.
    if (find_hook(row.key) != nullptr) return label;
    label += " - not applied in V1";
    return label;
}

} // namespace

using farlands::ui::RowKind;

void Menu::draw(UiRenderer& ui, VkExtent2D extent, float hud_scale) const {
    if (!open_) {
        return;
    }
    // `begin` lays the panel out; a frame that skipped it falls back to the HUD's scale so
    // the menu is still on screen rather than at zero size.
    const float s = scale_ > 0.0f ? scale_ : hud_scale;
    const float panel_x = scale_ > 0.0f ? panel_x_
                                        : (static_cast<float>(extent.width) -
                                           panel_w_ * s) * 0.5f;
    const float panel_y = scale_ > 0.0f ? panel_y_
                                        : (static_cast<float>(extent.height) -
                                           kPanelUnitsH * s) * 0.5f;

    // A dim behind the panel: the world is still there, but the menu is what is being read.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), hud_detail::kDimColour);
    // The panel through the art's nine-slice rule: the game's frame is the same thickness
    // here as it is at the atlas's own scale, and the middle is a dark slab rather than the
    // inventory's light grey, because this screen's text is white.
    const farlands::ui::Rect panel{panel_x, panel_y, panel_w_ * s, kPanelUnitsH * s};
    draw_slice_panel(ui, panel, s, hud_detail::kFrameColour, kPanelColour);
    // The heading band and the footer band, each with its rule.
    const float band = 14.0f * s;
    ui.add_rect(panel_x, panel_y + kPanelUnitsH * s - band, panel_w_ * s, band, kBandColour);
    ui.add_rect(panel_x, panel_y + kPanelUnitsH * s - band - s * 0.25f, panel_w_ * s,
                s * 0.25f, kRuleColour);

    const WidgetColours colours;
    const bool pause = mode_ == ScreenMode::kPause;

    // The heading names the page. The Settings page is one page of categories, so it needs no
    // counter; Controls and Shaders are pages of their own and say where they sit.
    char heading[64] = {};
    if (pause) {
        std::snprintf(heading, sizeof(heading), "Paused");
    } else if (page_ == kSettingsPage) {
        std::snprintf(heading, sizeof(heading), "Settings");
    } else {
        std::snprintf(heading, sizeof(heading), "Settings  %d/%d  %s", page_ + 1, page_count(),
                      page_title());
    }
    const farlands::ui::Rect heading_band{panel_x, panel_y, panel_w_ * s, 14.0f * s};
    draw_section_band(ui, heading_band, s, heading, kBandColour, hud_detail::kNameColour,
                      s * 0.55f);

    // The page's categories, each a heading band on its own line, before the rows so a hovered
    // row is never covered by the band above it.
    draw_headings(ui, s);

    // The rows, through the widgets. `row_rect` is the pointer's own answer for where a
    // row is, so the tint the pointer lights and the tint the selection gets cannot drift.
    const int32_t rows = row_count();
    for (int32_t index = 0; index < rows; ++index) {
        const farlands::ui::Rect rect = row_rect(index);
        if (rect.w <= 0.0f) continue;
        // The search's own answer: a row that does not match is not drawn, and the rows below it
        // keep their places rather than closing up, which is what the game's filter does.
        if (!pause && !row_visible(index)) continue;
        const Row& row = *row_at(index);
        const bool selected = index == selected_;
        const bool hovered = index == hover_row_;
        const std::string label = row_label(row);
        const WidgetColours row_colours = pause ? colours
                                                : (row_dimmed(index) ? dim_colours(colours)
                                                                     : colours);
        // The widget's cell stops short of the reset column, so the arrow is a button beside the
        // row rather than a mark on top of the value.
        farlands::ui::Rect content = rect;
        if (!pause && row.kind != RowKind::kAction) {
            content.w = std::max(0.0f, rect.w - (kResetWUnits + 2.0f) * s);
        }
        if (pause) {
            // Every pause entry is a button: its label and nothing to its right.
            draw_value_row(ui, rect, s, label.c_str(), "", selected, hovered, row_colours);
            continue;
        }
        const farlands::ui::Value& value = values_[static_cast<size_t>(value_index(index))];
        switch (row.kind) {
            case RowKind::kToggle:
                draw_toggle_row(ui, rect, s, label.c_str(), value.flag, selected, hovered,
                                row_colours);
                break;
            case RowKind::kSlider: {
                farlands::ui::Slider slider;
                slider.rect = rect;
                slider.min = row.min_value;
                slider.max = row.max_value;
                slider.step = row.step;
                slider.value = value.number;
                draw_slider_row(ui, content, s, label.c_str(), slider, selected, hovered,
                                row_colours);
                break;
            }
            case RowKind::kChoice: {
                // The game's choice row shows the option between arrows, so the key that moves
                // it is on the row rather than in the footer's one line.
                const std::string text = "<  " + display(index) + "  >";
                draw_value_row(ui, content, s, label.c_str(), text.c_str(), selected, hovered,
                               row_colours);
                break;
            }
            case RowKind::kColour: {
                // The colour itself as a swatch, then its three numbers: a row of numbers alone
                // says nothing about what it paints.
                char text[64] = {};
                std::snprintf(text, sizeof(text), "%.2f %.2f %.2f",
                              static_cast<double>(value.colour.r),
                              static_cast<double>(value.colour.g),
                              static_cast<double>(value.colour.b));
                draw_value_row(ui, content, s, label.c_str(), text, selected, hovered,
                               row_colours);
                const float side = 8.0f * s;
                const float sx = content.x + content.w - side - 2.0f * s;
                const float sy = rect.y + (rect.h - side) * 0.5f;
                ui.add_rect(sx - s * 0.5f, sy - s * 0.5f, side + s, side + s,
                            hud_detail::kFrameColour);
                const auto byte = [](float channel) {
                    const float clamped = channel < 0.0f ? 0.0f : (channel > 1.0f ? 1.0f : channel);
                    return static_cast<uint8_t>(clamped * 255.0f + 0.5f);
                };
                ui.add_rect(sx, sy, side, side,
                            UiColour{byte(value.colour.r), byte(value.colour.g),
                                     byte(value.colour.b), 255});
                break;
            }
            default:
                draw_value_row(ui, content, s, label.c_str(), display(index), selected, hovered,
                               row_colours);
                break;
        }
        // The reset arrow: every row that carries a value has one, and a button does not.
        if (row.kind != RowKind::kAction) {
            const farlands::ui::Rect reset = reset_rect(index);
            if (reset.w > 0.0f) {
                draw_reset_arrow(ui, reset, s, selected ? colours.text : colours.hint);
            }
        }
    }

    // The search field above the page, its text and its caret.
    draw_search(ui, s);
    // The category rail outside the panel's right edge, the one being read lit.
    if (!pause) {
        draw_rail(ui, extent, s);
    }
    // Back and Done under the page.
    draw_footer(ui, s);

    // A scrollbar beside the body: the page says how much of itself is below the frame, so a
    // list that continues is not mistaken for a list that ended.
    if (!pause) {
        const float limit = max_scroll();
        if (limit > 0.0f) {
            const farlands::ui::Rect body = body_rect();
            const float track_w = 2.0f * s;
            const float track_x = panel_x + panel_w_ * s - kRowInset * s - track_w;
            const float track_h = body.h;
            const float knob_h = std::max(10.0f * s, track_h * (track_h / (track_h + limit)));
            const float t = std::clamp(clamped_scroll() / limit, 0.0f, 1.0f);
            const float knob_y = body.y + (track_h - knob_h) * t;
            ui.add_rect(track_x, body.y, track_w, track_h, kRuleColour);
            ui.add_rect(track_x - s * 0.5f, knob_y, track_w + s, knob_h,
                        hud_detail::kFrameColour);
        }
    }

    // What the keys do, on the page that has no buttons: the pause column explains itself. The
    // settings page's footer holds Back and Done instead, so a hint line there would be a third
    // thing in one band.
    if (pause) {
        draw_line(ui, panel_x + kTextInset * s, panel_y + kPanelUnitsH * s - 18.0f * s,
                  "Up/Down select   Enter choose   Escape resumes", kHintColour, s * 0.55f);
    }
}

} // namespace detail
} // namespace vk1
