// The Tools page on screen: the game's five rows, each opening the maker it names, and the page's
// Back and Done.
//
// The rows and the sentence a refused row says are `ui/tools_page.hpp`'s; this file only draws
// them and answers the press. The page is `SettingsMenu::build_tools_page` -- the transparent
// `build_scrolling_page` variant: no panel at all, a title band, the button column on its
// section plate, and the footer at the bottom edge. The geometry below is that builder's own
// arithmetic in interface units (`settings_menu.hpp`'s kUnit block), so the page cannot drift
// from the settings pages' frame.

#include "src/client/ui/vk_tools_screen.hpp"

#include "src/client/makers/vk_block_maker.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_hud_inventory_effects.hpp"
#include "src/client/makers/vk_liquid_screen.hpp"
#include "src/client/ui/vk_menu_widgets.hpp"
#include "src/client/makers/vk_skin_maker.hpp"
#include "src/client/ui/vk_widgets.hpp"
#include "src/client/platform/vk_window.hpp"

#include "ui/tools_page.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

namespace tools = farlands::ui::tools_page;

// `build_scrolling_page`'s metrics for this page, in interface units. The page asks for one
// column of 200-unit buttons and no jumps, so the content box is the grid plus its padding,
// the scrollbar's room and the section halo on both sides:
//   box_w = 200 + 2*4 + 6 + 4 + 2*10 + 4 + 6 = 248
constexpr float kButtonWUnits = 200.0f;   // kUnitButtonW, the row and the option column
constexpr float kButtonHUnits = 20.0f;    // kUnitButtonH
constexpr float kRowGapUnits = 4.0f;      // kUnitGap, the grid's v_separation
constexpr float kTitleUnits = 20.0f;      // kUnitBarH, the title's band
constexpr float kMarginUnits = 8.0f;      // kUnitMargin
constexpr float kPaneGrowUnits = 4.0f;    // kUnitPaneGrow
constexpr float kBoxPadUnits = 4.0f;      // kUnitBoxPad
constexpr float kScrollBarUnits = 6.0f;   // kUnitScrollbarW
constexpr float kScrollGapUnits = 4.0f;   // kUnitGap beside the scrollbar
constexpr float kShadowBlurUnits = 10.0f; // kUnitSectionShadowBlur
constexpr float kFooterGapUnits = 8.0f;   // kUnitColGap between Back and Done

constexpr float kBoxWidthUnits =
    kButtonWUnits + kBoxPadUnits * 2.0f + kScrollBarUnits + kBoxPadUnits +
    kShadowBlurUnits * 2.0f + kBoxPadUnits + kScrollBarUnits;
constexpr float kFooterUnits = kButtonHUnits + kMarginUnits * 2.0f;
// The scroll's own insets inside the box: the halo, the bar and the air beside it on the
// left; the padding and the bar on the right (`build_scrolling_page`'s offsets).
constexpr float kScrollLeftUnits =
    kBoxPadUnits + kShadowBlurUnits + kScrollBarUnits + kScrollGapUnits;
constexpr float kScrollRightUnits = kBoxPadUnits + kScrollBarUnits;
constexpr float kShadowPadUnits = kBoxPadUnits + kShadowBlurUnits;

UiColour kText{255, 255, 255, 255};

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
    const float wu = static_cast<float>(extent.width) / scale;
    const float hu = static_cast<float>(extent.height) / scale;
    // The content box: centred, from under the title band to above the footer, its width the
    // grid's plus the halo, the padding and the scrollbar's room.
    const float box_x = (wu - kBoxWidthUnits) * 0.5f;
    const float box_top = kTitleUnits + (kMarginUnits - kPaneGrowUnits);
    const float box_bottom = hu - (kFooterUnits + (kMarginUnits - kPaneGrowUnits));
    box_ = farlands::ui::Rect{box_x * scale, box_top * scale,
                              kBoxWidthUnits * scale, (box_bottom - box_top) * scale};
    // The grid inside the scroll: the scroll is inset by its own margins, the grid is centred
    // in what is left, and the section plate is the grid's own rect.
    const float scroll_x = box_x + kScrollLeftUnits;
    const float scroll_w = kBoxWidthUnits - kScrollLeftUnits - kScrollRightUnits;
    const float grid_x = scroll_x + (scroll_w - kButtonWUnits) * 0.5f;
    const float grid_y = box_top + kShadowPadUnits;
    const float pitch = kButtonHUnits + kRowGapUnits;
    const float rows_h =
        static_cast<float>(tools::kEntryCount) * kButtonHUnits +
        (static_cast<float>(tools::kEntryCount) - 1.0f) * kRowGapUnits;
    section_ = farlands::ui::Rect{grid_x * scale, grid_y * scale, kButtonWUnits * scale,
                                  rows_h * scale};
    for (int32_t i = 0; i < tools::kEntryCount; ++i) {
        rows_[i] = farlands::ui::Rect{grid_x * scale, (grid_y + pitch * i) * scale,
                                      kButtonWUnits * scale, kButtonHUnits * scale};
    }
    // The footer: Back and Done in one centred row, its band from `kFooterUnits` above the
    // bottom margin to the margin itself.
    const float foot_top = hu - kFooterUnits + kMarginUnits;
    const float foot_w = 2.0f * kButtonWUnits + kFooterGapUnits;
    const float foot_x = (wu - foot_w) * 0.5f;
    footer_[0] = farlands::ui::Rect{foot_x * scale, foot_top * scale, kButtonWUnits * scale,
                                    kButtonHUnits * scale};
    footer_[1] = farlands::ui::Rect{(foot_x + kButtonWUnits + kFooterGapUnits) * scale,
                                    foot_top * scale, kButtonWUnits * scale,
                                    kButtonHUnits * scale};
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
            block_maker().open();
            break;
        case 2:
            close();
            liquid_lab_screen().open();
            break;
        default: {
            // The crowd lives in the world, which the page does not own: it asks the driver's
            // spawn path and prints what it says, the game's own `Summoned 1 goblin`. The mob
            // is the row's own name -- `tool_spawn_skeleton` spawns the skeleton.
            const std::string mob = entry.key + 11;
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
    add_screen_vignette(ui, extent);
    // The game's page has no panel: the section plate is the only thing behind the column.
    draw_section_plate(ui, section_, box_, scale);

    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    const float title_h = kTitleUnits * scale;
    const float line = static_cast<float>(ui.font().line_height) * text_scale;
    const std::string title = "Tools";
    const float title_w = static_cast<float>(text_width(ui.font(), title.c_str())) * text_scale;
    draw_line(ui, (static_cast<float>(extent.width) - title_w) * 0.5f,
              (title_h - line) * 0.5f, title, kText, text_scale);

    for (int32_t i = 0; i < tools::kEntryCount; ++i) {
        draw_widget_button(ui, rows_[i], scale, tools::kEntries[i].label,
                           i == hover_, false, kText);
    }
    // The game's footer: Back and Done, the same two buttons every settings page carries.
    draw_widget_button(ui, footer_[0], scale, "Back", hover_footer_ == 0, false, kText);
    draw_widget_button(ui, footer_[1], scale, "Done", hover_footer_ == 1, false, kText);
}

void draw_tools_screen(UiRenderer& ui, VkExtent2D extent, float scale) {
    tools_screen().draw(ui, extent, scale);
}

}  // namespace detail
}  // namespace vk1
