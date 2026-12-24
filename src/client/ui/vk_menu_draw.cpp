// The pause menu's painting. Split from vk_menu.cpp at the 500-line cap along its own
// responsibility: vk_menu.cpp owns the rows and the keys, vk_menu_page.cpp owns the geometry,
// and this file draws.
//
// The rows go through `src/client/ui/vk_widgets.*`: the same widget look every screen that takes a
// pointer will use. Hover, the toggle's switch and the slider's track are one implementation
// rather than a fourth copy in this file, and the Chinese-box text placement is the settings
// screens' own (shadow first, then the line).

#include "src/client/ui/vk_menu.hpp"

#include "src/client/ui/vk_menu_internal.hpp"
#include "src/client/ui/vk_menu_widgets.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_hud_inventory_effects.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include "src/client/platform/vk_apply.hpp"

#include "ui/settings_dim.hpp"
#include "ui/settings_schema.hpp"

#include <algorithm>
#include <chrono>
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

// The page's title is pure white, the game's `Color(1, 1, 1)`, and not the heading grey the
// sections use (`settings_menu_frame.cpp:168`).
constexpr UiColour kTitleColour{255, 255, 255, 255};

// A shader's page dims its title while that shader is off: the game breathes between 0.35 and
// 1.0 at 0.5 Hz (`settings_menu.cpp:264-291`, `kTitlePulseLow` and `kTitlePulseHz`).
constexpr double kTitlePulseLow = 0.35;
constexpr double kTitlePulseHz = 0.5;
constexpr double kTau = 6.283185307179586;

// The title's colour for a page of a switched-off shader, from a steady clock this file keeps
// for itself: the menu carries no time of its own and its callers pass none.
UiColour pulsed_title(UiColour colour) {
    static const auto start = std::chrono::steady_clock::now();
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const double wave = 0.5 + 0.5 * std::sin(kTau * kTitlePulseHz * seconds);
    const double shade = kTitlePulseLow + (1.0 - kTitlePulseLow) * wave;
    const auto level = static_cast<unsigned char>(std::clamp(shade, 0.0, 1.0) * 255.0 + 0.5);
    colour.r = level;
    colour.g = level;
    colour.b = level;
    return colour;
}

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

// The game's `card_desc_color()`: the grey a line of description takes, and the pane's answer to
// a search that finds nothing (`settings_menu_frame.cpp:291`).
constexpr UiColour kCardDescColour{158, 168, 184, 255};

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
    if (flow_.mode() == ScreenMode::kPause || share_note_.empty()) return;
    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    if (page_ == kSettingsPage) {
        const farlands::ui::Rect field = search_rect();
        draw_line(ui, field.x + 2.0f * scale, field.y + field.h + 2.0f * scale, share_note_,
                  kHintColour, text_scale);
        return;
    }
    // A page of its own has no search field, so the line takes the place the game gives it: the
    // last row of the list, just under the rows it talks about.
    const int32_t last = row_count() - 1;
    const farlands::ui::Rect rect = last >= 0 ? row_rect(last) : farlands::ui::Rect{};
    const float y = rect.w > 0.0f ? rect.y + rect.h + 2.0f * scale
                                  : panel_y_ + 2.0f * scale;
    draw_line(ui, panel_x_ + 2.0f * scale, y, share_note_, kHintColour, text_scale);
}

void Menu::draw(UiRenderer& ui, VkExtent2D extent, float hud_scale) const {
    if (!flow_.is_open()) {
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
    const bool pause = flow_.mode() == ScreenMode::kPause;

    if (!pause) {
        // One title, the page's own: the game's Controls screen says `Controls` at the top and
        // nothing else, and its category rail is the only place the walk shows.
        char heading[64] = {};
        std::snprintf(heading, sizeof(heading), "%s",
                      page_ == kSettingsPage ? "Settings" : page_title());
        const float text_scale = s * hud_detail::font_scale(hud_detail::kMenuFontUnits);
        const float width = static_cast<float>(text_width(ui.font(), heading)) * text_scale;
        // The game's title band is the page's first 20 units and the line is centred in it, which
        // leaves 6 units of air under the text before the search field starts on the 20th
        // (`build_scrolling_page`). The page's top is the margin above the pane.
        const float band_top = panel_y - farlands::ui::geometry::kMargin * s;
        // A shader's own page breathes its title while that shader is switched off: the switch
        // is the list page's row for the same shader, and its value is the one it was set to.
        UiColour title_colour = kTitleColour;
        if (shader_open_ >= 0) {
            bool on = true;
            for (size_t i = 0; i < shaders_rows_.shader_of_row.size(); ++i) {
                if (shaders_rows_.shader_of_row[i] != shader_open_) continue;
                const auto at = static_cast<size_t>(page_first_value_of(kShadersPage) +
                                                    static_cast<int32_t>(i));
                if (i < shaders_rows_.rows.size() && at < values_.size()) {
                    on = values_[at].flag;
                }
                break;
            }
            if (!on) title_colour = pulsed_title(title_colour);
        }
        draw_line(ui, panel_x + (panel_w_ * s - width) * 0.5f,
                  band_top + (kTitleBandUnits - hud_detail::kMenuFontUnits) * 0.5f * s, heading,
                  title_colour, text_scale);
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
        const bool has_reset = row_has_reset(index);
        if (has_reset) {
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
        // (`undo_button.png`, 20 x 20). Every row that carries a value has one, and a binding row
        // carries one. It is its own control in the game, so a dim row's arrow stays full.
        if (has_reset) {
            const farlands::ui::Rect reset = reset_rect(index);
            if (reset.w > 0.0f) {
                draw_icon_button(ui, reset, ui.art_undo(), false, false,
                                 255);
            }
        }
    }

    // A filter that matches nothing: the game's one centred line over the pane
    // (`settings_menu_frame.cpp:271-291`). It is not a section, so it takes no heading, no plate
    // and no place in the list -- the pane is its whole frame.
    if (!pause && page_ == kSettingsPage && !search_text().empty() && visible_rows() == 0) {
        const float text_scale = s * hud_detail::font_scale(hud_detail::kMenuFontUnits);
        const float text_h = static_cast<float>(ui.font().line_height) * text_scale;
        const float width =
            static_cast<float>(text_width(ui.font(), "No settings match")) * text_scale;
        draw_line(ui, pane.x + (pane.w - width) * 0.5f, pane.y + (pane.h - text_h) * 0.5f,
                  "No settings match", kCardDescColour, text_scale);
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
    // The keyboard's focus on the footer: the game's focused button is the one its Space or Enter
    // presses, so it carries a visible ring. The pointer's hover already lights the button it is
    // over; this is the same marker for a player with no mouse.
    if (!pause && footer_focus() != Footer::kNone) {
        const farlands::ui::Rect focus = footer_rect(footer_focus());
        if (focus.w > 0.0f && focus.h > 0.0f) {
            const float edge = std::max(1.0f, s);
            const UiColour ring{255, 255, 255, 200};
            ui.add_rect(focus.x, focus.y, focus.w, edge, ring);
            ui.add_rect(focus.x, focus.y + focus.h - edge, focus.w, edge, ring);
            ui.add_rect(focus.x, focus.y, edge, focus.h, ring);
            ui.add_rect(focus.x + focus.w - edge, focus.y, edge, focus.h, ring);
        }
    }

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
