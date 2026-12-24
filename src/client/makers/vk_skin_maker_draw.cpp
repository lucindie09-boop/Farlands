// The Skin Maker's frame: the opaque page in the game's own palette, the picker and its
// hex readout, the body preview, the two button columns, the name field, the NOISE slider,
// the hints -- and LOAD's gallery dialog over it all. The geometry is
// settings_menu_maker.cpp's: the picker and preview are fixed pixels, the controls scale.

#include "src/client/makers/vk_skin_maker.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_menu_widgets.hpp"
#include "src/client/makers/vk_skin.hpp"
#include "src/client/ui/vk_ui.hpp"
#include "src/client/ui/vk_ui_font.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vk1 {
namespace detail {

namespace {

// The palette the page paints itself in, `settings_menu_palette.cpp`'s two inks: the page
// is opaque, so the world behind it never shows.
constexpr UiColour kLightBg{255, 255, 255, 255};
constexpr UiColour kDarkBg{20, 20, 26, 255};
constexpr UiColour kLightInk{0, 0, 0, 255};
constexpr UiColour kDarkInk{255, 255, 255, 255};
constexpr UiColour kLightHint{51, 51, 51, 255};
constexpr UiColour kDarkHint{191, 191, 191, 255};
constexpr UiColour kGalleryDim{0, 0, 0, 140};   // the dialog's 0.55 black

// The game's own metrics, in interface units (`settings_menu.hpp`'s kUnit*).
constexpr float kUnitFont = 8.0f;
constexpr float kUnitButtonW = 200.0f;
constexpr float kUnitButtonH = 20.0f;
constexpr float kUnitGap = 4.0f;
constexpr float kUnitMargin = 8.0f;
constexpr float kUnitBarH = 20.0f;
constexpr float kUnitResetW = 60.0f;
constexpr float kCard = 96.0f;
constexpr float kCardGap = 12.0f;

UiColour page_bg(bool dark) { return dark ? kDarkBg : kLightBg; }
UiColour page_ink(bool dark) { return dark ? kDarkInk : kLightInk; }
UiColour page_hint(bool dark) { return dark ? kDarkHint : kLightHint; }
// A switch that is ON still wears the button art, not the pressed dim -- the game's own
// rule (`style_skin_button`'s toggle branch).
UiColour ink_or_disabled(UiColour ink, bool disabled) {
    if (!disabled) return ink;
    const UiColour grey{128, 128, 128, 255};
    return UiColour{static_cast<std::uint8_t>(ink.r * 0.4f + grey.r * 0.6f),
                    static_cast<std::uint8_t>(ink.g * 0.4f + grey.g * 0.6f),
                    static_cast<std::uint8_t>(ink.b * 0.4f + grey.b * 0.6f), ink.a};
}

const char* tool_label(VoxelEngine::skin_paint::Tool tool) {
    switch (tool) {
        case VoxelEngine::skin_paint::Tool::kDraw: return "DRAW";
        case VoxelEngine::skin_paint::Tool::kFill: return "FILL";
        case VoxelEngine::skin_paint::Tool::kBox: return "BOX";
    }
    return "DRAW";
}

// One centred line of interface text in a band `top..bottom` pixels tall.
void centred_line(UiRenderer& ui, float cx, float top, float bottom, const std::string& text,
                  UiColour colour, float scale) {
    const float text_scale = scale * hud_detail::font_scale(kUnitFont);
    const float line = static_cast<float>(ui.font().line_height) * text_scale;
    const float w = static_cast<float>(text_width(ui.font(), text.c_str())) * text_scale;
    draw_line(ui, cx - w * 0.5f, top + (bottom - top - line) * 0.5f, text, colour,
              text_scale);
}

}  // namespace

SkinMakerScreen::Layout SkinMakerScreen::layout_of(VkExtent2D extent, float scale) const {
    Layout out;
    const float w = static_cast<float>(extent.width);
    const float h = static_cast<float>(extent.height);
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;
    const float s = scale;

    // The picker and the hex readout are the game's fixed pixels; the preview's 400x440
    // box and the body's framing inside it are fixed too.
    out.picker = farlands::ui::Rect{20.0f, 20.0f, ColourPicker::kWidth,
                                    ColourPicker::kHeight};
    out.hex = farlands::ui::Rect{cx - 120.0f, 60.0f * s + 8.0f, 240.0f, kUnitButtonH * s};
    out.preview = farlands::ui::Rect{cx - 200.0f, cy - 220.0f, 400.0f, 440.0f};
    // The body's own frame: draw_skin_body's `height` gives 34/dist of the game's visible
    // 47.6 units, so the figure stands the same size the fov-70 camera shows it.
    out.body_h = out.preview.h * (34.0f / 47.6f);
    out.body_x = cx - out.body_h * 0.31f;
    out.body_y = cy - out.body_h * 0.5f;

    // The top-right column: 200s x 20s buttons stepping down from the title band, the
    // game's maker_row_top.
    for (int32_t i = 0; i < 4; ++i) {
        const float top = (kUnitBarH + kUnitGap + i * (kUnitButtonH + kUnitGap)) * s;
        out.top[i] = farlands::ui::Rect{w - (kUnitButtonW + kUnitMargin) * s, top,
                                        kUnitButtonW * s, kUnitButtonH * s};
    }
    // The bottom-right column: the name field above SAVE above LOAD, each 200s x 20s with
    // its bottom edge on the game's maker_slot.
    const float col_x = w - (kUnitButtonW + kUnitMargin) * s;
    for (int32_t slot = 0; slot < 3; ++slot) {
        const float bottom_edge = h - (kUnitMargin + slot * (kUnitButtonH + kUnitGap)) * s;
        farlands::ui::Rect rect{col_x, bottom_edge - kUnitButtonH * s,
                                kUnitButtonW * s, kUnitButtonH * s};
        if (slot == 0) out.load = rect;
        if (slot == 1) out.save = rect;
        if (slot == 2) out.name = rect;
    }
    // NOISE bottom-centre and "ESC to exit" bottom-left, the same 20s band.
    out.noise = farlands::ui::Rect{cx - 130.0f * s, h - (kUnitMargin + kUnitButtonH) * s,
                                   260.0f * s, kUnitButtonH * s};
    out.hint = farlands::ui::Rect{kUnitMargin * s, h - (kUnitMargin + kUnitButtonH) * s,
                                  190.0f * s, kUnitButtonH * s};

    // LOAD's dialog: the dim covers the page, the panel is centred at 660s x 504s, and the
    // grid scrolls under its header. The insets are the stylebox's 12-unit content margin
    // plus the MarginContainer's 8/6/4 (`UIArt::panel`'s `content_units` and
    // `build_skin_gallery`'s margins), so 20s sides, 18s top, 16s foot.
    out.panel = farlands::ui::Rect{cx - 330.0f * s, cy - 252.0f * s, 660.0f * s,
                                   504.0f * s};
    const float inner_x = out.panel.x + 20.0f * s;
    const float inner_right = out.panel.x + out.panel.w - 20.0f * s;
    const float header_h = kUnitButtonH * s;
    const float header_y = out.panel.y + 18.0f * s;
    out.close = farlands::ui::Rect{inner_right - kUnitResetW * s, header_y, kUnitResetW * s,
                                   header_h};
    out.grid = farlands::ui::Rect{inner_x, header_y + header_h + 8.0f * s, inner_right - inner_x,
                                  out.panel.y + out.panel.h - 16.0f * s -
                                      (header_y + header_h + 8.0f * s)};
    const float card_w = kCard * s;
    const float pitch_x = (card_w + kCardGap * s);
    const float pitch_y = card_w + 4.0f * s + 12.0f * s + kCardGap * s;
    for (int32_t i = 0; i < kGalleryMax; ++i) {
        const int32_t col = i % kGalleryColumns;
        const int32_t row = i / kGalleryColumns;
        const float x = out.grid.x + col * pitch_x;
        const float y = out.grid.y + row * pitch_y - gallery_scroll_;
        out.cards[i] = farlands::ui::Rect{x, y, card_w, card_w};
        out.card_names[i] = farlands::ui::Rect{x, y + card_w + 2.0f * s, card_w, 12.0f * s};
        out.card_del[i] = farlands::ui::Rect{x + card_w - 24.0f * s, y + card_w + 2.0f * s,
                                             24.0f * s, 12.0f * s};
    }
    return out;
}

void SkinMakerScreen::draw(UiRenderer& ui, VkExtent2D extent, float scale) {
    if (!open_ || scale <= 0.0f || extent.width == 0 || extent.height == 0) return;
    extent_ = extent;
    scale_ = scale;
    has_layout_ = true;
    const Layout layout = layout_of(extent, scale);
    const float w = static_cast<float>(extent.width);
    const float h = static_cast<float>(extent.height);
    const float s = scale;
    const UiColour ink = page_ink(dark_);
    const UiColour hint = page_hint(dark_);
    const WidgetColours colours{UiColour{}, ink, UiColour{0, 0, 0, 120}, UiColour{},
                                UiColour{255, 255, 255, 220}, hint,
                                UiColour{255, 255, 255, 40}, UiColour{255, 255, 255, 150}};

    // The page is opaque ink, the game's ColorRect over the whole rect.
    ui.add_rect(0.0f, 0.0f, w, h, page_bg(dark_));

    // The title band: "SKIN MAKER" centred in 20s..60s.
    centred_line(ui, w * 0.5f, 20.0f * s, 60.0f * s, "SKIN MAKER", ink, s);

    // The picker and the hex readout under the title band.
    picker_.draw(ui, layout.picker.x, layout.picker.y, dark_);
    centred_line(ui, w * 0.5f, layout.hex.y, layout.hex.y + layout.hex.h, picker_.hex(), ink, s);

    // The body: the painted atlas with the slider's grain baked on, the game's own camera
    // angles unless the pointer has orbited or zoomed it.
    update_noise_preview();
    if (!preview_image_.empty()) {
        draw_skin_body(ui, preview_image_, layout.body_x, layout.body_y,
                       layout.body_h * (34.0f / dist_), yaw_, pitch_, grid_);
    }

    // The top-right column: the mode switch, the UV toggle, the tool cycle and UNDO, the
    // game's own order and labels.
    const char* top_labels[4] = {dark_ ? "LIGHT MODE" : "DARK MODE", "UV OVERLAY",
                                 tool_label(painter_state_.tool), "UNDO"};
    for (int32_t i = 0; i < 4; ++i) {
        const bool disabled = i == 3 && painter_state_.history.depth() == 0;
        draw_widget_button(ui, layout.top[i], s, top_labels[i], top_[i].hovered,
                           top_[i].armed, ink_or_disabled(ink, disabled));
    }

    // The bottom-right column: the name field over SAVE over LOAD.
    name_.rect = layout.name;
    draw_text_field(ui, layout.name, s, name_, colours);
    if (name_.text.empty() && name_.focused) {
        // The LineEdit's placeholder, which draw_text_field does not draw itself.
        const float text_scale = s * hud_detail::font_scale(kUnitFont);
        draw_line(ui, layout.name.x + 4.0f * s,
                  layout.name.y + (layout.name.h -
                                   static_cast<float>(ui.font().line_height) * text_scale) *
                                       0.5f,
                  "skin name", hint, text_scale);
    }
    draw_widget_button(ui, layout.save, s, "SAVE", save_.hovered, save_.armed, ink);
    draw_widget_button(ui, layout.load, s, "LOAD", load_.hovered, load_.armed, ink);

    // NOISE and "ESC to exit" along the bottom band.
    draw_slider_row(ui, layout.noise, s, "NOISE", noise_slider_, "", false,
                    noise_slider_.hovered, colours);
    draw_line(ui, layout.hint.x + 4.0f * s,
              layout.hint.y + (layout.hint.h -
                               static_cast<float>(ui.font().line_height) *
                                   s * hud_detail::font_scale(kUnitFont)) *
                                  0.5f,
              "ESC to exit", hint, s * hud_detail::font_scale(kUnitFont));

    if (gallery_open_) draw_gallery(ui, layout, s, ink, hint, colours);
}

void SkinMakerScreen::draw_gallery(UiRenderer& ui, const Layout& layout, float s,
                                   UiColour ink, UiColour hint,
                                   const WidgetColours& colours) {
    const float w = static_cast<float>(extent_.width);
    const float h = static_cast<float>(extent_.height);
    ui.add_rect(0.0f, 0.0f, w, h, kGalleryDim);
    draw_slice_panel(ui, layout.panel, s, ink, page_bg(dark_));

    // The header: "LOAD SKIN" on the left, CLOSE on the right.
    const float text_scale = s * hud_detail::font_scale(kUnitFont);
    const float line = static_cast<float>(ui.font().line_height) * text_scale;
    draw_line(ui, layout.panel.x + 20.0f * s,
              layout.panel.y + 18.0f * s + (kUnitButtonH * s - line) * 0.5f, "LOAD SKIN", ink,
              text_scale);
    close_.rect = layout.close;
    draw_widget_button(ui, layout.close, s, "CLOSE", close_.hovered, close_.armed, ink);

    if (gallery_count_ == 0) {
        draw_line(ui, layout.grid.x, layout.grid.y + 8.0f * s,
                  "No saved skins yet - use SAVE to create one.", hint, text_scale);
        return;
    }
    // The grid clips to its scroll area: a card row outside it is not drawn.
    const float grid_bottom = layout.grid.y + layout.grid.h;
    const float card_w = kCard * s;
    // The cards spin the way the game's GallerySpin timer turns them: 0.03 rad every
    // 16 ms, about 107 degrees a second.
    const double spin_deg =
        std::fmod(std::chrono::duration<double>(
                      std::chrono::steady_clock::now().time_since_epoch())
                      .count() *
                      107.4,
                  360.0);
    for (int32_t i = 0; i < gallery_count_; ++i) {
        const farlands::ui::Rect& card = layout.cards[i];
        if (card.y + card.h < layout.grid.y || card.y > grid_bottom) continue;
        // The card's own plate: the game's card_state, light or dark by the page's ink.
        const UiColour card_bg = dark_ ? UiColour{36, 36, 43, 255}
                                       : UiColour{252, 252, 252, 255};
        const UiColour border = dark_ ? UiColour{89, 89, 102, 255}
                                      : UiColour{140, 140, 148, 255};
        ui.add_rect(card.x, card.y, card.w, card.h, card_bg);
        ui.add_rect(card.x, card.y, card.w, 1.0f, border);
        ui.add_rect(card.x, card.y + card.h - 1.0f, card.w, 1.0f, border);
        ui.add_rect(card.x, card.y, 1.0f, card.h, border);
        ui.add_rect(card.x + card.w - 1.0f, card.y, 1.0f, card.h, border);
        if (!gallery_[i].image.empty()) {
            draw_skin_body(ui, gallery_[i].image, card.x + 4.0f * s, card.y + 2.0f * s,
                           card_w * 0.82f, static_cast<float>(-40.0 + spin_deg), 12.0f);
        }
        draw_line(ui, layout.card_names[i].x, layout.card_names[i].y + 2.0f * s,
                  gallery_[i].name, ink, text_scale);
        draw_line(ui, layout.card_del[i].x, layout.card_del[i].y + 2.0f * s, "X",
                  UiColour{255, 107, 107, 255}, text_scale);
    }
    (void)colours;
}

void draw_skin_maker(UiRenderer& ui, VkExtent2D extent, float scale) {
    skin_maker().draw(ui, extent, scale);
}

}  // namespace detail
}  // namespace vk1
