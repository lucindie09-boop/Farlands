// The wand's build menu: the game's `wand_menu.cpp` two pages drawn immediate-mode -- the
// tools page's function cards and the schematics page's build-file cards, the tab row, the
// build line, and the backdrop and panel the load menu's look gives it. Split from
// `vk_hud_wand_input.cpp`, which owns the pointer; the card rects the draw records are what
// the pointer hit-tests, the same hand-off the chat's links use.
//
// The numbers are `src/godot_bindings/wand_internal.hpp`'s, kept here rather than shared
// because this is the only reader: the panel is the load menu's shape (660 x 504 units at
// four times the UI scale, clamped to 92% of the window per axis) and the content inside is
// drawn at the UI scale itself, so a card is 72 units square.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_paste.hpp"
#include "tools/vk/vk_ui_font.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

using namespace hud_detail;

namespace {

// wand_internal.hpp's numbers, named for the widget they size.
constexpr double kUnitFont = 8.0;
constexpr double kUnitButtonH = 20.0;
constexpr double kUnitGap = 4.0;
constexpr double kMenuScale = 4.0;
constexpr double kMenuMaxFraction = 0.92;
constexpr double kMenuUnitsWide = 660.0;
constexpr double kMenuUnitsTall = 504.0;
constexpr double kMenuTileUnits = 72.0;
constexpr double kMenuTileGap = 12.0;
constexpr double kMenuGap = 8.0;
constexpr double kMenuTabW = 130.0;
constexpr double kMenuPanelPadH = 22.0;

// The two pages, the game's own ids and titles.
constexpr const char* kToolsPage = "tools";
constexpr const char* kSchematicsPage = "schematics";

// The one function the tools page carries today (`kFunctions`): the paste, which needs a
// build file chosen before its clicks mean anything.
constexpr const char* kFunctionName = "PASTE BUILD";
constexpr const char* kFunctionHint =
    "Pick a build file, then right click in the world to aim it.";

UiColour colour(float r, float g, float b, float a) {
    return UiColour{static_cast<uint8_t>(r * 255.0f), static_cast<uint8_t>(g * 255.0f),
                    static_cast<uint8_t>(b * 255.0f), static_cast<uint8_t>(a * 255.0f)};
}

// panel_bg / panel_border / backdrop / tab_current / tab_idle / chosen_tint / build_line /
// missing_line, the wand's own states.
const UiColour kPanelBg = colour(0.1f, 0.1f, 0.12f, 0.5f);
const UiColour kPanelBorder = colour(0.28f, 0.28f, 0.3f, 1.0f);
const UiColour kBackdrop = colour(0.0f, 0.0f, 0.0f, 0.45f);
const UiColour kTabCurrent = colour(0.7f, 1.0f, 0.8f, 1.0f);
const UiColour kTabIdle = colour(0.72f, 0.72f, 0.72f, 1.0f);
const UiColour kBuildLine = colour(0.75f, 1.0f, 0.95f, 1.0f);
const UiColour kMissingLine = colour(1.0f, 0.8f, 0.8f, 1.0f);
// The card states the game's modulate tints stand in for: the interface has no HDR
// multiply, so hover brightens and press darkens with a wash instead.
const UiColour kCardHover = colour(1.0f, 1.0f, 1.0f, 0.18f);
const UiColour kCardChosen = colour(0.7f, 1.0f, 0.8f, 0.28f);
const UiColour kTextShadow = colour(0.0f, 0.0f, 0.0f, 0.7f);

bool sprite_has_area(const GuiSprite& sprite) { return sprite.u1 > sprite.u0 && sprite.v1 > sprite.v0; }

float text_w(UiRenderer& ui, const std::string& text) {
    return static_cast<float>(text_width(ui.font(), text.c_str()));
}

// The name clipped to the card the way the game's `set_clip_text` does: cut, not wrapped.
std::string clip_label(UiRenderer& ui, const std::string& label, float max_w, float text_scale) {
    std::string shown = label;
    while (!shown.empty() && text_w(ui, shown) * text_scale > max_w) shown.pop_back();
    return shown;
}

// One widget of the tab row: the row button's art with the current page's tint over it, the
// label centred on it.
void draw_tab(UiRenderer& ui, const HudWandCard& card, const char* label, bool current,
              float text_scale, float line_h) {
    const GuiSlice& slice = ui.art_row_button();
    if (sprite_has_area(slice.sprite)) {
        ui.add_gui(card.x, card.y, card.w, card.h, slice.sprite.u0, slice.sprite.v0,
                   slice.sprite.u1, slice.sprite.v1, UiColour{});
    } else {
        ui.add_rect(card.x, card.y, card.w, card.h, UiColour{70, 70, 76, 255});
    }
    if (current) {
        ui.add_rect(card.x, card.y, card.w, card.h, colour(0.7f, 1.0f, 0.8f, 0.22f));
    }
    const float width = text_w(ui, label) * text_scale;
    const float tx = card.x + (card.w - width) * 0.5f;
    const float ty = card.y + (card.h - line_h) * 0.5f;
    ui.add_text(tx + text_scale, ty, label, kTextShadow, text_scale);
    ui.add_text(tx, ty, label, current ? kTabCurrent : kTabIdle, text_scale);
}

// One card of either page: the large square stretched over the whole tile, the chosen and
// hover washes over it, and the name centred and clipped.
void draw_card(UiRenderer& ui, const HudWandCard& card, const std::string& label, bool chosen,
               int32_t hover_index, int32_t index, float text_scale, float line_h) {
    const GuiSprite& art = ui.art_card_button();
    if (sprite_has_area(art)) {
        ui.add_gui(card.x, card.y, card.w, card.h, art.u0, art.v0, art.u1, art.v1, UiColour{});
    } else {
        ui.add_rect(card.x, card.y, card.w, card.h, UiColour{70, 70, 76, 255});
        ui.add_rect(card.x + 1.0f, card.y + 1.0f, card.w - 2.0f, card.h - 2.0f,
                    UiColour{45, 45, 50, 255});
    }
    if (chosen) ui.add_rect(card.x, card.y, card.w, card.h, kCardChosen);
    if (hover_index == index) ui.add_rect(card.x, card.y, card.w, card.h, kCardHover);
    const std::string shown = clip_label(ui, label, card.w - 4.0f, text_scale);
    const float width = text_w(ui, shown) * text_scale;
    const float tx = card.x + (card.w - width) * 0.5f;
    const float ty = card.y + (card.h - line_h) * 0.5f;
    ui.add_text(tx + text_scale, ty, shown, kTextShadow, text_scale);
    ui.add_text(tx, ty, shown, UiColour{255, 255, 255, 255}, text_scale);
}

} // namespace

void Hud::toggle_wand_menu() {
    if (wand_.open) {
        close_wand_menu();
        return;
    }
    // A modal like the inventory: the pack and the table it may have been read through go,
    // because a button belongs to one screen at a time.
    open_ = false;
    table_open_ = false;
    wand_.open = true;
    wand_.page = kToolsPage;
    wand_.cards.clear();
    wand_.hover = -1;
    wand_.scroll = 0.0f;
    std::printf("[v1] wand: the build menu opens on the tools page\n");
    std::fflush(stdout);
}

void Hud::close_wand_menu() {
    if (!wand_.open) return;
    wand_.open = false;
    wand_.cards.clear();
    wand_.hover = -1;
    std::printf("[v1] wand: the build menu closes\n");
    std::fflush(stdout);
}

void Hud::draw_wand_menu(VkExtent2D extent) {
    if (!wand_.open) return;
    const float m = scale_;
    const float w = static_cast<float>(extent.width);
    const float h = static_cast<float>(extent.height);

    // The panel's box: the load menu's units at four times the UI scale, the smaller of that
    // and 92% of the window per axis, whole pixels so the two gaps match.
    float panel_w = std::floor(kMenuUnitsWide * m * kMenuScale);
    float panel_h = std::floor(kMenuUnitsTall * m * kMenuScale);
    panel_w = std::min(panel_w, std::floor(w * static_cast<float>(kMenuMaxFraction)));
    panel_h = std::min(panel_h, std::floor(h * static_cast<float>(kMenuMaxFraction)));
    const float panel_x = (w - panel_w) * 0.5f;
    const float panel_y = (h - panel_h) * 0.5f;
    const float content_w = panel_w - 2.0f * static_cast<float>(kMenuPanelPadH) * m;
    const float text_scale = static_cast<float>(font_scale(kUnitFont)) * m;
    const float line_h = static_cast<float>(ui_.font().line_height) * text_scale;

    wand_.cards.clear();

    ui_.add_rect(0.0f, 0.0f, w, h, kBackdrop);
    draw_slice_panel(ui_, farlands::ui::Rect{panel_x, panel_y, panel_w, panel_h}, m,
                     kPanelBorder, kPanelBg);

    // The tab row: the two pages and the close button, at the panel's own top padding.
    float y = panel_y + (10.0f + 6.0f) * m;
    const float tab_h = static_cast<float>(kUnitButtonH) * m;
    const float tab_w = static_cast<float>(kMenuTabW) * m;
    const float row_gap = static_cast<float>(kMenuGap) * m;
    const float row_x = panel_x + static_cast<float>(kMenuPanelPadH) * m;
    {
        HudWandCard tools{row_x, y, tab_w, tab_h, 0, 0};
        draw_tab(ui_, tools, "BUILDING TOOLS", wand_.page == kToolsPage, text_scale, line_h);
        wand_.cards.push_back(tools);
        HudWandCard schematics{row_x + tab_w + row_gap, y, tab_w, tab_h, 1, 0};
        draw_tab(ui_, schematics, "SCHEMATICS", wand_.page == kSchematicsPage, text_scale,
                 line_h);
        wand_.cards.push_back(schematics);
        // The close button: the icon at the row's right end, the game's `MenuClose`.
        const float close_side = static_cast<float>(kUnitButtonH) * m;
        const GuiSprite& close_art = ui_.art_close_button();
        const float close_x = panel_x + panel_w - static_cast<float>(kMenuPanelPadH) * m -
                              close_side;
        HudWandCard close{close_x, y + (tab_h - close_side) * 0.5f, close_side, close_side, 2, 0};
        if (sprite_has_area(close_art)) {
            ui_.add_gui(close.x, close.y, close.w, close.h, close_art.u0, close_art.v0,
                        close_art.u1, close_art.v1, UiColour{});
        } else {
            ui_.add_rect(close.x, close.y, close.w, close.h, UiColour{70, 70, 76, 255});
            ui_.add_text(close.x + close.w * 0.5f - text_scale * 0.5f,
                         close.y + close.h * 0.5f - line_h * 0.5f, "X", kTabIdle, text_scale);
        }
        wand_.cards.push_back(close);
    }
    y += tab_h + static_cast<float>(kMenuGap) * m;

    // The body: the cards' scroll region over the build line. The build line sits on the
    // panel's bottom edge, the way the game's `menu_body_` puts its state line there.
    const float body_bottom = panel_y + panel_h - (14.0f + 4.0f) * m - line_h - 2.0f * m;
    const float view_h = body_bottom - y;
    const float tile = static_cast<float>(kMenuTileUnits) * m;
    const float gap = static_cast<float>(kMenuTileGap) * m;
    const int32_t columns = std::max(
        1, static_cast<int32_t>(std::floor((content_w + gap) / (tile + gap))));
    const float grid_w = static_cast<float>(columns) * tile +
                         static_cast<float>(columns - 1) * gap;
    const float grid_x = row_x + (content_w - grid_w) * 0.5f;

    // The files, listed on the schematics page's first draw and again each time the page is
    // re-entered: `paste_files` is a directory read, not a frame's work.
    if (wand_.page == kSchematicsPage) {
        if (!wand_.files_listed) {
            wand_.files_listed = true;
            wand_.files = paste_files();
        }
    } else {
        wand_.files_listed = false;
    }
    const std::vector<std::string>& files = wand_.files;

    const int32_t count =
        wand_.page == kToolsPage ? 1 : static_cast<int32_t>(files.size());
    const int32_t rows = count == 0 ? 0 : (count + columns - 1) / columns;
    const float content_h = static_cast<float>(rows) * (tile + gap);
    const float max_scroll = std::max(0.0f, content_h - view_h);
    wand_.scroll = std::clamp(wand_.scroll, 0.0f, max_scroll);

    for (int32_t i = 0; i < count; ++i) {
        const int32_t row = i / columns;
        const int32_t col = i % columns;
        const float cx = grid_x + static_cast<float>(col) * (tile + gap);
        const float cy = y + static_cast<float>(row) * (tile + gap) - wand_.scroll;
        // The scroll region's own clip, as rectangles: a card outside it is neither drawn
        // nor clickable, which is what the ScrollContainer's clip does in the game.
        if (cy + tile <= y || cy >= body_bottom) continue;
        if (wand_.page == kToolsPage) {
            HudWandCard card{cx, cy, tile, tile, 3, i};
            draw_card(ui_, card, kFunctionName, !wand_.file.empty(), wand_.hover, i, text_scale,
                      line_h);
            wand_.cards.push_back(card);
        } else {
            const std::string& path = files[static_cast<size_t>(i)];
            HudWandCard card{cx, cy, tile, tile, 4, i};
            draw_card(ui_, card, wand_file_label(path), path == wand_.file, wand_.hover, i,
                      text_scale, line_h);
            wand_.cards.push_back(card);
        }
    }

    if (wand_.page == kSchematicsPage && files.empty()) {
        const char* none = "No build files. Put them in schematics/.";
        const float none_w = text_w(ui_, none) * text_scale;
        ui_.add_text(row_x + (content_w - none_w) * 0.5f, y + view_h * 0.5f - line_h * 0.5f,
                     none, kMissingLine, text_scale);
    }

    // The build line, on the bottom edge: the chosen file and the plan's cell count, or the
    // game's own "(none chosen)".
    const float line_y = panel_y + panel_h - (14.0f + 4.0f) * m;
    std::string build;
    if (wand_.file.empty()) {
        build = "build: (none chosen)";
    } else {
        build = "build: " + wand_.file_label + " \xC2\xB7 " +
                std::to_string(wand_.planned) + " cells";
    }
    ui_.add_text(row_x + text_scale, line_y + text_scale, build, kTextShadow, text_scale);
    ui_.add_text(row_x, line_y, build, kBuildLine, text_scale);

    // The hover itself, read off this frame's own cards: the draw is where the pointer's
    // framebuffer position and the card rects meet, so the state is set here and the pointer
    // file only ever reads it for clicks.
    wand_.hover = -1;
    if (pointer_.known) {
        for (size_t i = 0; i < wand_.cards.size(); ++i) {
            const HudWandCard& card = wand_.cards[i];
            if (pointer_.x >= card.x && pointer_.x < card.x + card.w && pointer_.y >= card.y &&
                pointer_.y < card.y + card.h) {
                wand_.hover = static_cast<int32_t>(i);
                break;
            }
        }
    }
    // The hover's own line: a card's hint is its tooltip, the game's `set_tooltip_text`.
    if (wand_.hover >= 0) {
        const HudWandCard& card = wand_.cards[static_cast<size_t>(wand_.hover)];
        if (card.kind == 3) {
            tooltip_ = {TooltipLine{std::string(kFunctionHint), {255, 255, 255, 255}}};
        } else if (card.kind == 4) {
            tooltip_ = {TooltipLine{files[static_cast<size_t>(card.index)],
                                    {255, 255, 255, 255}}};
        }
    }
}

} // namespace detail
} // namespace vk1
