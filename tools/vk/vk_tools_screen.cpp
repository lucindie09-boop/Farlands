// The Tools page on screen: the game's four rows, each opening the maker it names.
//
// The rows and the sentence a refused row says are `ui/tools_page.hpp`'s; this file only draws
// them and answers the press. The page is the same plate and buttons every other screen in the
// HUD is made of (`vk_menu_widgets.hpp`, `vk_widgets.hpp`), so a maker's page and this one cannot
// drift apart in look.

#include "tools/vk/vk_tools_screen.hpp"

#include "tools/vk/vk_block_gallery.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_liquid_screen.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_skin_maker.hpp"
#include "tools/vk/vk_widgets.hpp"
#include "tools/vk/vk_window.hpp"

#include "ui/tools_page.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

namespace tools = farlands::ui::tools_page;

// The page's own box in UI units: wide enough for a maker's name, and tall enough for the four
// rows at the game's 24-unit pitch plus the title and the hint.
constexpr float kPanelWUnits = 260.0f;
constexpr float kPadUnits = 10.0f;
constexpr float kRowUnits = 20.0f;
constexpr float kGapUnits = 4.0f;
constexpr float kHintUnits = 12.0f;

constexpr UiColour kPanelFrame{255, 255, 255, 220};
constexpr UiColour kPanelFill{28, 28, 32, 232};
constexpr UiColour kHintText{190, 190, 190, 255};
constexpr UiColour kRowText{255, 255, 255, 235};

}  // namespace

ToolsScreen& tools_screen() {
    static ToolsScreen screen;
    return screen;
}

void ToolsScreen::open() {
    open_ = true;
    hover_ = -1;
    left_down_ = false;
}

void ToolsScreen::close() {
    open_ = false;
    hover_ = -1;
}

void ToolsScreen::layout(VkExtent2D extent, float scale) {
    const float rows = static_cast<float>(tools::kEntryCount);
    const float panel_h = kPadUnits + kRowUnits + kGapUnits +
                          rows * kRowUnits + (rows - 1.0f) * kGapUnits +
                          kGapUnits + kHintUnits + kPadUnits;
    panel_.w = kPanelWUnits * scale;
    panel_.h = panel_h * scale;
    panel_.x = (static_cast<float>(extent.width) - panel_.w) * 0.5f;
    panel_.y = (static_cast<float>(extent.height) - panel_.h) * 0.5f;
    const float x = panel_.x + kPadUnits * scale;
    float y = panel_.y + kPadUnits * scale + kRowUnits * scale + kGapUnits * scale;
    for (int32_t i = 0; i < tools::kEntryCount; ++i) {
        rows_[i] = farlands::ui::Rect{x, y, (kPanelWUnits - 2.0f * kPadUnits) * scale,
                                      kRowUnits * scale};
        y += (kRowUnits + kGapUnits) * scale;
    }
    hint_y_ = panel_.y + panel_.h - (kHintUnits + kPadUnits) * scale;
}

void ToolsScreen::pointer(Window& window, float px, float py) {
    if (!open_) return;
    hover_ = -1;
    for (int32_t i = 0; i < tools::kEntryCount; ++i) {
        const farlands::ui::Rect& rect = rows_[i];
        if (px >= rect.x && px < rect.x + rect.w && py >= rect.y && py < rect.y + rect.h) {
            hover_ = i;
        }
    }
    const bool left = window.mouse_down(MouseButton::kLeft);
    const bool pressed = left && !left_down_;
    left_down_ = left;
    if (!pressed || hover_ < 0) return;

    const tools::Entry& entry = tools::kEntries[hover_];
    if (!entry.available) {
        std::printf("[v1] tools: %s\n", entry.answer);
        std::fflush(stdout);
        return;
    }
    // The four rows in the game's order: block maker, skin maker, liquid lab, spawn.
    switch (hover_) {
        case 0:
            close();
            block_gallery().open();
            break;
        case 1:
            close();
            skin_maker().open();
            break;
        case 2:
            close();
            liquid_lab_screen().open();
            break;
        default:
            // The crowd lives in the world, which the HUD does not own: the press says what it
            // asked for and the page stays up, which is the game's own `Summoned 1 goblin`.
            std::printf("[v1] tools: %s\n", entry.answer);
            std::fflush(stdout);
            break;
    }
    std::printf("[v1] tools: pressed '%s' -- %s\n", entry.label, entry.answer);
    std::fflush(stdout);
}

void ToolsScreen::draw(UiRenderer& ui, VkExtent2D extent, float scale) {
    if (!open_ || scale <= 0.0f || extent.width == 0 || extent.height == 0) return;
    layout(extent, scale);

    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), hud_detail::kDimColour);
    draw_slice_panel(ui, panel_, scale, kPanelFrame, kPanelFill);

    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    draw_line(ui, panel_.x + kPadUnits * scale, panel_.y + kPadUnits * scale, "Tools",
              kHeadingColour, text_scale);
    for (int32_t i = 0; i < tools::kEntryCount; ++i) {
        const tools::Entry& entry = tools::kEntries[i];
        // A row this build cannot open keeps the plate but dims: the sentence is still printed on
        // the press, so nothing is silently missing.
        const UiColour tint = entry.available ? UiColour{255, 255, 255, 255}
                                              : UiColour{255, 255, 255, 96};
        draw_button_plate(ui, rows_[i], i == hover_, false, tint);
        draw_line(ui, rows_[i].x + kGapUnits * 2.0f * scale,
                  rows_[i].y + (rows_[i].h - text_scale * 7.0f) * 0.5f, entry.label,
                  entry.available ? kRowText : kHintText, text_scale);
    }
    draw_line(ui, panel_.x + kPadUnits * scale, hint_y_, "Escape closes", kHintText, text_scale);
}

void draw_tools_screen(UiRenderer& ui, VkExtent2D extent, float scale) {
    tools_screen().draw(ui, extent, scale);
}

}  // namespace detail
}  // namespace vk1
