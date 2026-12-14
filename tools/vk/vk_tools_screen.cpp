// The Tools page on screen: the game's five rows, each opening the maker it names, and the page's
// Back and Done.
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

// The page's box in UI units: the game's 400-unit settings box, so its 200-unit buttons and the
// 408-unit footer stand inside the same frame the game's own page has. The title's 20-unit band
// and the 4-unit row gap are the game's too.
constexpr float kPanelWUnits = 400.0f;
constexpr float kPadUnits = 10.0f;
constexpr float kRowWUnits = 200.0f;
constexpr float kRowUnits = 20.0f;
constexpr float kGapUnits = 4.0f;
constexpr float kTitleUnits = 20.0f;
constexpr float kSectionGapUnits = 24.0f;
constexpr float kFooterGapUnits = 8.0f;

constexpr UiColour kPanelFrame{255, 255, 255, 220};
constexpr UiColour kPanelFill{28, 28, 32, 232};

}  // namespace

ToolsScreen& tools_screen() {
    static ToolsScreen screen;
    return screen;
}

void ToolsScreen::open() {
    open_ = true;
    hover_ = -1;
    hover_footer_ = -1;
    left_down_ = false;
}

void ToolsScreen::close() {
    open_ = false;
    hover_ = -1;
    hover_footer_ = -1;
}

ToolsScreen::Footer ToolsScreen::take_footer() {
    const Footer footer = pending_footer_;
    pending_footer_ = Footer::kNone;
    return footer;
}

void ToolsScreen::layout(VkExtent2D extent, float scale) {
    const float rows = static_cast<float>(tools::kEntryCount);
    const float rows_h = rows * kRowUnits + (rows - 1.0f) * kGapUnits;
    const float panel_h = kPadUnits + kTitleUnits + kGapUnits + rows_h + kSectionGapUnits +
                          kRowUnits + kPadUnits;
    panel_.w = kPanelWUnits * scale;
    panel_.h = panel_h * scale;
    panel_.x = (static_cast<float>(extent.width) - panel_.w) * 0.5f;
    panel_.y = (static_cast<float>(extent.height) - panel_.h) * 0.5f;
    // The game's buttons are one 200-unit column, centred on the box, and its footer is two of
    // them with an 8-unit gap: 408 units, which stands 4 units past the 400-unit box on each
    // side, exactly as the settings pages' footer does.
    const float row_x = panel_.x + (panel_.w - kRowWUnits * scale) * 0.5f;
    float y = panel_.y + (kPadUnits + kTitleUnits + kGapUnits) * scale;
    for (int32_t i = 0; i < tools::kEntryCount; ++i) {
        rows_[i] = farlands::ui::Rect{row_x, y, kRowWUnits * scale, kRowUnits * scale};
        y += (kRowUnits + kGapUnits) * scale;
    }
    const float total = 2.0f * kRowWUnits + kFooterGapUnits;
    const float first = panel_.x + (panel_.w - total * scale) * 0.5f;
    const float footer_y = y - kGapUnits * scale + kSectionGapUnits * scale;
    footer_[0] = farlands::ui::Rect{first, footer_y, kRowWUnits * scale, kRowUnits * scale};
    footer_[1] = farlands::ui::Rect{first + (kRowWUnits + kFooterGapUnits) * scale, footer_y,
                                    kRowWUnits * scale, kRowUnits * scale};
}

void ToolsScreen::pointer(Window& window, float px, float py) {
    if (!open_) return;
    hover_ = -1;
    hover_footer_ = -1;
    for (int32_t i = 0; i < tools::kEntryCount; ++i) {
        const farlands::ui::Rect& rect = rows_[i];
        if (px >= rect.x && px < rect.x + rect.w && py >= rect.y && py < rect.y + rect.h) {
            hover_ = i;
        }
    }
    for (int32_t i = 0; i < 2; ++i) {
        const farlands::ui::Rect& rect = footer_[i];
        if (px >= rect.x && px < rect.x + rect.w && py >= rect.y && py < rect.y + rect.h) {
            hover_footer_ = i;
        }
    }
    const bool left = window.mouse_down(MouseButton::kLeft);
    const bool pressed = left && !left_down_;
    left_down_ = left;
    if (!pressed) return;

    if (hover_footer_ >= 0) {
        // The page's own Back and Done. The HUD owns where they lead -- Back returns to the pause
        // column, Done leaves the menu -- so the press names one for it and the page comes down.
        pending_footer_ = hover_footer_ == 0 ? Footer::kBack : Footer::kDone;
        std::printf("[v1] tools: %s\n", hover_footer_ == 0 ? "back" : "done");
        std::fflush(stdout);
        close();
        return;
    }
    if (hover_ < 0) return;

    const tools::Entry& entry = tools::kEntries[hover_];
    if (!entry.available) {
        std::printf("[v1] tools: %s\n", entry.answer);
        std::fflush(stdout);
        return;
    }
    // The five rows in the game's order: skin maker, block maker, liquid lab, then the two
    // spawns.
    std::string summon_answer;
    const char* said = entry.answer;
    switch (hover_) {
        case 0:
            close();
            skin_maker().open();
            break;
        case 1:
            close();
            block_gallery().open();
            break;
        case 2:
            close();
            liquid_lab_screen().open();
            break;
        default: {
            // The crowd lives in the world, which the page does not own: it asks the driver's
            // spawn path and prints what it says, the game's own `Summoned 1 goblin`.
            const std::string mob = hover_ == 3 ? "goblin" : "zombie";
            if (!summon_) {
                said = "the world's spawn path is not installed in this run";
                break;
            }
            summon_answer = summon_(mob, 1);
            said = summon_answer.c_str();
            break;
        }
    }
    std::printf("[v1] tools: pressed '%s' -- %s\n", entry.label, said);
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
    const WidgetColours colours;
    for (int32_t i = 0; i < tools::kEntryCount; ++i) {
        draw_value_row(ui, rows_[i], scale, tools::kEntries[i].label, std::string(), false,
                       i == hover_, colours, false);
    }
    // The game's footer: Back and Done, the same two buttons every settings page carries.
    draw_value_row(ui, footer_[0], scale, "Back", std::string(), false, hover_footer_ == 0,
                   colours, false);
    draw_value_row(ui, footer_[1], scale, "Done", std::string(), false, hover_footer_ == 1,
                   colours, false);
}

void draw_tools_screen(UiRenderer& ui, VkExtent2D extent, float scale) {
    tools_screen().draw(ui, extent, scale);
}

}  // namespace detail
}  // namespace vk1
