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
#include "tools/vk/vk_widgets.hpp"

#include "ui/settings_schema.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

using farlands::ui::Row;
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
    // A dark slab, not the inventory's own atlas: this screen's text is white, and the
    // panel art is a light grey that a white line cannot be read on. The frame is one
    // pixel of the same white the hotbar's selection uses.
    ui.add_rect(panel_x, panel_y, kPanelUnitsW * s, kPanelUnitsH * s, kPanelColour);
    const float edge = s * 0.5f;
    ui.add_rect(panel_x, panel_y, kPanelUnitsW * s, edge, hud_detail::kFrameColour);
    ui.add_rect(panel_x, panel_y + kPanelUnitsH * s - edge, kPanelUnitsW * s, edge,
                hud_detail::kFrameColour);
    ui.add_rect(panel_x, panel_y, edge, kPanelUnitsH * s, hud_detail::kFrameColour);
    ui.add_rect(panel_x + kPanelUnitsW * s - edge, panel_y, edge, kPanelUnitsH * s,
                hud_detail::kFrameColour);

    const WidgetColours colours;

    // The heading names the page: `2/7  Sky`. A screen with 69 rows in it has to say which
    // of them the arrows are on.
    char heading[64] = {};
    std::snprintf(heading, sizeof(heading), "Settings  %d/%d  %s", page_ + 1, page_count(),
                  page_title());
    draw_line(ui, panel_x + kTextInset * s, panel_y + kHeadingY * s, heading,
              hud_detail::kNameColour, s * 0.55f);

    // The rows, through the widgets. `row_rect` is the pointer's own answer for where a
    // row is, so the tint the pointer lights and the tint the selection gets cannot drift.
    const int32_t rows = row_count();
    for (int32_t index = 0; index < rows; ++index) {
        const farlands::ui::Rect rect = row_rect(index);
        if (rect.w <= 0.0f) continue;
        const Row& row = *row_at(index);
        const farlands::ui::Value& value = values_[static_cast<size_t>(value_index(index))];
        const bool selected = index == selected_;
        const bool hovered = index == hover_row_;
        switch (row.kind) {
            case RowKind::kToggle:
                draw_toggle_row(ui, rect, s, row.label.data(), value.flag, selected, hovered,
                                colours);
                break;
            case RowKind::kSlider: {
                farlands::ui::Slider slider;
                slider.rect = rect;
                slider.min = row.min_value;
                slider.max = row.max_value;
                slider.step = row.step;
                slider.value = value.number;
                draw_slider_row(ui, rect, s, row.label.data(), slider, selected, hovered,
                                colours);
                break;
            }
            default:
                draw_value_row(ui, rect, s, row.label.data(), display(index), selected, hovered,
                               colours);
                break;
        }
    }

    // What the keys do, so the menu explains itself without a second screen.
    const std::string hint = "Up/Down select   Left/Right change   [ ] page   Escape closes";
    draw_line(ui, panel_x + kTextInset * s, panel_y + kPanelUnitsH * s - 18.0f * s, hint,
              kHintColour, s * 0.55f);
}

} // namespace detail
} // namespace vk1
