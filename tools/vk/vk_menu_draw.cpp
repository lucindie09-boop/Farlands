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
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_hud_inventory_effects.hpp"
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

// The one rule this file still draws: the scrollbar's track. Every other line of the page is
// the game's own button art now, so a band or a frame here would be a fifth look.
constexpr UiColour kRuleColour{255, 255, 255, 90};

UiColour faded(UiColour colour, float alpha) {
    const float a = static_cast<float>(colour.a) * alpha;
    colour.a = static_cast<unsigned char>(a < 0.0f ? 0.0f : (a > 255.0f ? 255.0f : a));
    return colour;
}

// The same colours at the dim row's alpha: a row whose parent switch is off is drawn at 0.55,
// the game's `kDependentAlpha`, and stays usable. The game modulates the whole control, so the
// plate goes down with the text.
WidgetColours dim_colours(WidgetColours colours) {
    constexpr float kAlpha = farlands::ui::dim::kAlpha;
    colours.plate = faded(colours.plate, kAlpha);
    colours.text = faded(colours.text, kAlpha);
    colours.shadow = faded(colours.shadow, kAlpha);
    colours.frame = faded(colours.frame, kAlpha);
    colours.hint = faded(colours.hint, kAlpha);
    colours.track = faded(colours.track, kAlpha);
    colours.fill = faded(colours.fill, kAlpha);
    return colours;
}

// The row's label on the screen, with the plain statement when V1 cannot honour it. A value a
// person can move and nothing reads must say so where it is moved, not only in a log line:
// the game's rows come from the hook table, so a new hook removes the words by itself.
// The option's own name when the table carries it ("2x", "Exponential"), else the page's
// index form ("2 / 4"): a row with four options and no names prints as it did before.
std::string option_text(const Row& row, int32_t choice, const std::string& fallback) {
    if (row.choices == nullptr || choice < 0 || choice >= row.options) return fallback;
    const char* const name = row.choices[choice];
    return std::string(name != nullptr ? name : "");
}

// One line, the first frame the page is drawn: what a row now prints, so a run says it.
void print_rows_once() {
    static bool printed = false;
    if (printed) return;
    printed = true;
    std::printf("[v1] rows: centred label: value, units from the table, option names, "
                "filled colour rows\n");
}

std::string row_label(const Row& row) {
    std::string label(row.label);
    if (!is_table_row(row.key)) return label; // V1's own rows: applied in vk_menu_apply.cpp.
    if (find_hook(row.key) != nullptr) return label;
    label += " - not applied in V1";
    return label;
}

} // namespace

using farlands::ui::RowKind;

void Menu::draw_share_note(UiRenderer& ui, float scale) const {
    if (page_ != kSettingsPage || mode_ == ScreenMode::kPause || share_note_.empty()) return;
    const farlands::ui::Rect field = search_rect();
    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    draw_line(ui, field.x + 2.0f * scale, field.y + field.h + 2.0f * scale, share_note_,
              kHintColour, text_scale);
}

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
    // The game drops the inventory's vignette over its 35% scrim (`SettingsMenu::_ready` adds
    // `bg_` and then `MenuVignette` at 0.62 and 0.30), under every page.
    add_screen_vignette(ui, extent);
    // No plate and no title bar: the game's page is its widgets on the blurred world
    // (`settings_menu_frame.cpp` draws no background of its own), so a widget's own art is the
    // only thing that says where it is. The word "Settings" is the plain white label the
    // game's frame centres at the top, and the pause column has no title at all.
    print_rows_once();
    const WidgetColours colours;
    const bool pause = mode_ == ScreenMode::kPause;

    if (!pause) {
        // The Settings page is one page of categories, so it needs no counter; Controls and
        // Shaders are pages of their own and say where they sit.
        char heading[64] = {};
        if (page_ == kSettingsPage) {
            std::snprintf(heading, sizeof(heading), "Settings");
        } else {
            std::snprintf(heading, sizeof(heading), "Settings  %d/%d  %s", page_ + 1,
                          page_count(), page_title());
        }
        const float text_scale = s * hud_detail::font_scale(hud_detail::kMenuFontUnits);
        const float width = static_cast<float>(text_width(ui.font(), heading)) * text_scale;
        // The game's title band is the page's first 20 units and the line is centred in it, which
        // leaves 6 units of air under the text before the search field starts on the 20th
        // (`build_scrolling_page`). The page's top is the margin above the pane.
        const float band_top = panel_y - farlands::ui::geometry::kMargin * s;
        draw_line(ui, panel_x + (panel_w_ * s - width) * 0.5f,
                  band_top + (kTitleBandUnits - hud_detail::kMenuFontUnits) * 0.5f * s, heading,
                  kCategoryColour, text_scale);
    }

    // The pane's edge treatment: the game's mask over everything that scrolls, so a row and the
    // plate under it thin out over the last 12 units and nothing shows past the pane's
    // rectangle. Set before the plates because the game's mask is over them too, and cleared
    // before the search, the rail and the footer, which stand outside it.
    const farlands::ui::Rect pane = body_rect();
    if (!pause) {
        ui.set_pane_fade(pane.y, pane.y + pane.h, farlands::ui::geometry::kPaneFade * s);
    }
    // The plate behind each section first, then the bands on it, then the rows: the shadow is
    // the plate the rows stand on, so it has to be under everything that stands on it.
    draw_section_shadows(ui, s);
    draw_headings(ui, s);

    // The rows, through the widgets. `row_rect` is the pointer's own answer for where a
    // row is, so the tint the pointer lights and the tint the selection gets cannot drift.
    const int32_t rows = row_count();
    for (int32_t index = 0; index < rows; ++index) {
        const farlands::ui::Rect rect = row_rect(index);
        if (rect.w <= 0.0f) continue;
        // A row wholly below the pane is not drawn; one that straddles an edge is cut there by
        // the pane's clip, so the part still on the page shows.
        const farlands::ui::Rect body = body_rect();
        if (rect.y >= body.y + body.h) continue;
        // The search's own answer: a row that does not match is not drawn, and the rows below it
        // keep their places rather than closing up, which is what the game's filter does.
        if (!pause && !row_visible(index)) continue;
        const Row& row = *row_at(index);
        const bool selected = index == selected_;
        // A pinned hover is what a still picture shows; a live one comes from the pointer.
        const bool hovered = hover_pin_ >= 0 ? index == hover_pin_ : index == hover_row_;
        const bool pressed = index == pressed_row_;
        const std::string label = row_label(row);
        const WidgetColours row_colours = pause ? colours
                                                : (row_dimmed(index) ? dim_colours(colours)
                                                                     : colours);
        // The widget's cell stops short of the reset column, so the arrow is a button beside the
        // row rather than a mark on top of the value.
        farlands::ui::Rect content = rect;
        if (!pause && row.kind != RowKind::kAction) {
            content.w = std::max(
                0.0f, rect.w - (kResetWUnits + farlands::ui::geometry::kOptionGap) * s);
        }
        if (pause) {
            // Every pause entry is a button: its label and nothing to its right.
            draw_value_row(ui, rect, s, label.c_str(), "", selected, hovered, row_colours,
                           pressed);
            continue;
        }
        const farlands::ui::Value& value = values_[static_cast<size_t>(value_index(index))];
        switch (row.kind) {
            case RowKind::kToggle: {
                // The option's own width, like a slider's track: a toggle is one button 150 units
                // wide, with the reset's gap and the reset beside it.
                const int32_t shader = shader_row_page(index);
                if (shader < 0) {
                    draw_toggle_row(ui, content, s, label.c_str(), value.flag, selected, hovered,
                                    row_colours, pressed);
                    break;
                }
                // A shader's row is the game's pair: the switch gives the settings square its 20
                // units and the 2-unit gap beside it up (`build_shader_rows`), and the square
                // opens that shader's own page.
                farlands::ui::Rect toggle = content;
                toggle.w = std::max(
                    0.0f, content.w - (kResetWUnits + farlands::ui::geometry::kOptionGap) * s);
                draw_toggle_row(ui, toggle, s, label.c_str(), value.flag, selected, hovered,
                                row_colours, pressed);
                draw_icon_button(ui, shader_icon_rect(index), ui.art_settings(), false, false,
                                 255);
                break;
            }
            case RowKind::kSlider: {
                farlands::ui::Slider slider;
                slider.rect = content;
                slider.min = row.min_value;
                slider.max = row.max_value;
                slider.step = row.step;
                slider.value = value.number;
                // The track is the option's own 150 units, not the cell: the reset stands
                // beside it rather than on the end of it.
                draw_slider_row(ui, content, s, label.c_str(), slider, row.unit, selected,
                                hovered, row_colours, pressed);
                break;
            }
            case RowKind::kChoice: {
                // The game's choice row prints the option's own name ("GUI Scale: 2x"); the
                // arrows that move it are the footer's line, as they are for a slider.
                const std::string text = option_text(row, value.choice, display(index));
                draw_value_row(ui, content, s, label.c_str(), text, selected, hovered,
                               row_colours, pressed);
                break;
            }
            case RowKind::kColour:
                // The row is the colour itself, its name outlined on top: the game's colour
                // row, and no numbers.
                draw_colour_row(ui, content, s, label.c_str(), value.colour, selected, hovered,
                                row_colours, pressed);
                break;
            default:
                draw_value_row(ui, content, s, label.c_str(), display(index), selected, hovered,
                               row_colours, pressed);
                break;
        }
        // The reset: the game's own undo icon button at the row's right end, drawn whole
        // (`undo_button.png`, 20 x 20). Every row that carries a value has one, a button does
        // not. It is its own control in the game, so a dim row's arrow stays full.
        if (row.kind != RowKind::kAction) {
            const farlands::ui::Rect reset = reset_rect(index);
            if (reset.w > 0.0f) {
                draw_icon_button(ui, reset, ui.art_undo(), false, false,
                                 255);
            }
        }
    }

    ui.clear_pane_fade();
    // The search field above the page, its text and its caret, and the share code's message
    // under it when the page has one.
    draw_search(ui, s);
    draw_share_note(ui, s);
    // The category rail outside the panel's right edge, the one being read lit.
    if (!pause) {
        draw_rail(ui, extent, s);
    }
    // Back and Done under the page.
    draw_footer(ui, s);

    // A scrollbar beside the body: the page says how much of itself is below the frame, so a
    // list that continues is not mistaken for a list that ended. The game's VScrollBar is two
    // pills -- a black track at 45% and a light grabber at 90%, each round-ended by half the
    // bar's width (`settings_menu_frame.cpp:256-264`).
    if (!pause && max_scroll() > 0.0f) {
        const farlands::ui::Rect track = scrollbar_rect();
        const farlands::ui::Rect knob = scroll_grabber_rect();
        const float radius = track.w * 0.5f;
        draw_pill(ui, track, UiColour{0, 0, 0, 115}, radius);
        draw_pill(ui, knob, UiColour{199, 204, 217, 230}, radius);
    }

}

} // namespace detail
} // namespace vk1
