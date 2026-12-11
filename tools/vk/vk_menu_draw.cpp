// The pause menu's painting. Split from vk_menu.cpp at the 500-line cap along its own
// responsibility: vk_menu.cpp owns the rows and the keys, vk_menu_pointer.cpp maps the
// pointer, and this file draws.
//
// The rows go through `tools/vk/vk_widgets.*`: the same widget look every screen that
// takes a pointer will use. Hover, the toggle's switch and the slider's track are one
// implementation rather than a fourth copy in this file, and the Chinese-box text
// placement is the settings screens' own (shadow first, then the line).

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_widgets.hpp"

#include "tools/vk/vk_apply.hpp"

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
                                           kPanelUnitsW * s) * 0.5f;
    const float panel_y = scale_ > 0.0f ? panel_y_
                                        : (static_cast<float>(extent.height) -
                                           kPanelUnitsH * s) * 0.5f;

    // A dim behind the panel: the world is still there, but the menu is what is being read.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), hud_detail::kDimColour);
    // The panel through the art's nine-slice rule: the game's frame is the same thickness
    // here as it is at the atlas's own scale, and the middle is a dark slab rather than the
    // inventory's light grey, because this screen's text is white.
    const farlands::ui::Rect panel{panel_x, panel_y, kPanelUnitsW * s, kPanelUnitsH * s};
    draw_slice_panel(ui, panel, s, hud_detail::kFrameColour, kPanelColour);
    // The heading band and the footer band, each with its rule.
    const float band = 14.0f * s;
    ui.add_rect(panel_x, panel_y + kPanelUnitsH * s - band, kPanelUnitsW * s, band, kBandColour);
    ui.add_rect(panel_x, panel_y + kPanelUnitsH * s - band - s * 0.25f, kPanelUnitsW * s,
                s * 0.25f, kRuleColour);

    const WidgetColours colours;
    const bool pause = mode_ == ScreenMode::kPause;

    // The heading names the page: `2/7  Sky`. A screen with 69 rows in it has to say which
    // of them the arrows are on. The pause column has no page: it is the game's five entries.
    char heading[64] = {};
    if (pause) {
        std::snprintf(heading, sizeof(heading), "Paused");
    } else {
        std::snprintf(heading, sizeof(heading), "Settings  %d/%d  %s", page_ + 1, page_count(),
                      page_title());
    }
    // The heading band names the page, through the same band the page's own art uses.
    const farlands::ui::Rect heading_band{panel_x, panel_y, kPanelUnitsW * s, 14.0f * s};
    draw_section_band(ui, heading_band, s, heading, kBandColour, hud_detail::kNameColour,
                      s * 0.55f);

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
        if (pause) {
            // Every pause entry is a button: its label and nothing to its right.
            draw_value_row(ui, rect, s, label.c_str(), "", selected, hovered, colours);
            continue;
        }
        const farlands::ui::Value& value = values_[static_cast<size_t>(value_index(index))];
        switch (row.kind) {
            case RowKind::kToggle:
                draw_toggle_row(ui, rect, s, label.c_str(), value.flag, selected, hovered,
                                colours);
                break;
            case RowKind::kSlider: {
                farlands::ui::Slider slider;
                slider.rect = rect;
                slider.min = row.min_value;
                slider.max = row.max_value;
                slider.step = row.step;
                slider.value = value.number;
                draw_slider_row(ui, rect, s, label.c_str(), slider, selected, hovered, colours);
                break;
            }
            case RowKind::kChoice: {
                // The game's choice row shows the option between arrows, so the key that moves
                // it is on the row rather than in the footer's one line.
                const std::string text = "<  " + display(index) + "  >";
                draw_value_row(ui, rect, s, label.c_str(), text.c_str(), selected, hovered,
                               colours);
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
                draw_value_row(ui, rect, s, label.c_str(), text, selected, hovered, colours);
                const float side = 8.0f * s;
                const float sx = rect.x + rect.w - side - 10.0f * s;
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
                draw_value_row(ui, rect, s, label.c_str(), display(index), selected, hovered,
                               colours);
                break;
        }
    }

    // The section rail: the page's own sections down the right edge, the one being read lit.
    if (!pause) {
        draw_rail(ui, extent, s);
    }

    // A scrollbar beside the body: the page says how much of itself is below the frame, so a
    // list that continues is not mistaken for a list that ended.
    if (!pause) {
        const float limit = max_scroll();
        if (limit > 0.0f) {
            const farlands::ui::Rect body = body_rect();
            const float track_w = 2.0f * s;
            const float track_x = panel_x + kPanelUnitsW * s - kRowInset * s - track_w;
            const float track_h = body.h;
            const float knob_h = std::max(10.0f * s, track_h * (track_h / (track_h + limit)));
            const float t = std::clamp(clamped_scroll() / limit, 0.0f, 1.0f);
            const float knob_y = body.y + (track_h - knob_h) * t;
            ui.add_rect(track_x, body.y, track_w, track_h, kRuleColour);
            ui.add_rect(track_x - s * 0.5f, knob_y, track_w + s, knob_h,
                        hud_detail::kFrameColour);
        }
    }

    // What the keys do, so the menu explains itself without a second screen.
    const std::string hint = pause
        ? "Up/Down select   Enter choose   Escape resumes"
        : "Up/Down select   Left/Right change   Wheel scrolls   [ ] page   Escape closes";
    draw_line(ui, panel_x + kTextInset * s, panel_y + kPanelUnitsH * s - 18.0f * s, hint,
              kHintColour, s * 0.55f);
}

} // namespace detail
} // namespace vk1
