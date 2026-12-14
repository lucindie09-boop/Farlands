// The Skin Maker screen. See vk_skin_maker.hpp: the painter's canvas, the page's seven rows,
// the eight swatches, and the gallery of saved skins drawn as bodies.
//
// The numbers are the page's own where it has them (`ui/skin_maker_page.hpp`): the swatches, the
// rows and the gallery's 24-unit tiles. The plate is V1's layout, because a window has no Godot
// containers to stack the columns: the canvas on the left, the rows on the right, the gallery
// under the canvas.

#include "tools/vk/vk_skin_maker.hpp"

#include "tools/vk/vk_maker_rows.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_png_write.hpp"
#include "tools/vk/vk_skin.hpp"
#include "tools/vk/vk_skin_tools.hpp"
#include "tools/vk/vk_ui.hpp"
#include "tools/vk/vk_widgets.hpp"
#include "tools/vk/vk_window.hpp"

#include "ui/skin_maker_page.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace page = farlands::ui::skin_maker;

// The plate, in page units: the canvas at the top left, the swatches under it, the seven rows
// down the right, and the gallery cards under the swatches.
constexpr float kPanelW = 460.0f;
constexpr float kPanelH = 320.0f;
constexpr float kPad = 10.0f;
constexpr float kCanvas = 160.0f;
constexpr float kSwatch = 20.0f;
constexpr float kSwatchGap = 4.0f;
constexpr float kRowX = 182.0f;
constexpr float kRowW = kPanelW - kRowX - kPad;
constexpr float kRowH = 22.0f;
constexpr float kRowGap = 4.0f;
constexpr float kCard = 56.0f;
constexpr float kCardGap = 4.0f;

// The light plate's own colours and the dark mode's, which is the page's one switch: the game
// re-tints every control from its palette file when dark mode flips.
constexpr UiColour kLightFill{232, 232, 236, 236};
constexpr UiColour kDarkFill{24, 24, 28, 240};
constexpr UiColour kLightText{28, 28, 32, 255};
constexpr UiColour kDarkText{236, 236, 240, 255};
constexpr UiColour kFrame{255, 255, 255, 220};
constexpr UiColour kCanvasBack{44, 44, 52, 255};
constexpr UiColour kSelected{255, 255, 255, 255};

bool inside(const farlands::ui::Rect& rect, float px, float py) {
    return px >= rect.x && py >= rect.y && px < rect.x + rect.w && py < rect.y + rect.h;
}

// The colour of a swatch, as the painter takes it.
std::array<std::uint8_t, 4> swatch_colour(const page::Swatch& swatch) {
    return {swatch.r, swatch.g, swatch.b, 255};
}

// One value line for a row: what the page's row shows beside its label.
std::string row_value(int32_t index, const char* swatch_name, bool grid, bool dark,
                      int32_t undo_depth) {
    const page::Row& row = page::rows()[index];
    switch (row.kind) {
        case page::Kind::kColour:
            return swatch_name != nullptr ? swatch_name : "white";
        case page::Kind::kGrid:
            return grid ? "On" : "Off";
        case page::Kind::kDark:
            return dark ? "On" : "Off";
        case page::Kind::kUndo:
            return std::to_string(undo_depth) + " step" + (undo_depth == 1 ? "" : "s");
        case page::Kind::kSave:
        case page::Kind::kLoad:
        case page::Kind::kExit:
            return {};
    }
    return {};
}

// `user/skins`'s png stems. The plain path, not `user://`, on purpose: the skin reader
// (`vk_skin.cpp`, `load_body_skin`) opens `user/skins` itself, so a save written through the
// platform's own mapping would be a file the very reader this page paints for cannot list.
void saved_skin_names(std::vector<std::string>& out) {
    std::error_code code;
    const std::filesystem::path root{"user/skins"};
    if (!std::filesystem::is_directory(root, code)) return;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(root, code)) {
        if (!entry.is_regular_file(code)) continue;
        if (entry.path().extension() != ".png") continue;
        out.push_back(entry.path().stem().string());
    }
    std::sort(out.begin(), out.end());
}

}  // namespace

struct SkinMakerScreen::Layout {
    farlands::ui::Rect panel{};
    farlands::ui::Rect canvas{};
    farlands::ui::Rect swatches[page::kSwatchCount] = {};
    farlands::ui::Rect rows[page::kRowCount] = {};
    farlands::ui::Rect cards[SkinMakerScreen::kGalleryMax] = {};
    float hint_y = 0.0f;
};

SkinMakerScreen::Layout SkinMakerScreen::layout_of(VkExtent2D extent, float scale) const {
    Layout out;
    out.panel = farlands::ui::Rect{(static_cast<float>(extent.width) - kPanelW * scale) * 0.5f,
                                   (static_cast<float>(extent.height) - kPanelH * scale) * 0.5f,
                                   kPanelW * scale, kPanelH * scale};
    const float x0 = out.panel.x + kPad * scale;
    const float y0 = out.panel.y + kPad * scale;
    out.canvas = farlands::ui::Rect{x0, y0, kCanvas * scale, kCanvas * scale};
    const float swatch_y = out.canvas.y + out.canvas.h + 8.0f * scale;
    const float swatch_step = (kSwatch + kSwatchGap) * scale;
    for (int32_t i = 0; i < page::kSwatchCount; ++i) {
        out.swatches[i] = farlands::ui::Rect{
            x0 + static_cast<float>(i % 4) * swatch_step,
            swatch_y + static_cast<float>(i / 4) * swatch_step, kSwatch * scale, kSwatch * scale};
    }
    const float rows_x = out.panel.x + kRowX * scale;
    for (int32_t i = 0; i < page::kRowCount; ++i) {
        out.rows[i] = farlands::ui::Rect{rows_x,
                                         y0 + static_cast<float>(i) * (kRowH + kRowGap) * scale,
                                         kRowW * scale, kRowH * scale};
    }
    const float cards_y = swatch_y + 2.0f * swatch_step + 8.0f * scale;
    const float card_step = (kCard + kCardGap) * scale;
    for (int32_t i = 0; i < kGalleryMax; ++i) {
        out.cards[i] = farlands::ui::Rect{x0 + static_cast<float>(i) * card_step, cards_y,
                                          kCard * scale, kCard * scale};
    }
    out.hint_y = cards_y + kCard * scale + 6.0f * scale;
    return out;
}

SkinMakerScreen& skin_maker() {
    static SkinMakerScreen screen;
    return screen;
}

void SkinMakerScreen::open() {
    open_ = true;
    has_layout_ = false;
    mouse_down_ = false;
    grid_ = true;
    // `dark_` is not reset: it is a stored row (`gui/skin_dark_mode`), so a run opens on the value
    // the file carried rather than on off.
    swatch_ = 2;  // "skin", the palette's own tan
    hover_row_ = -1;
    selected_card_ = 0;

    std::string error;
    const BodySkin skin = load_body_skin("skin", &error);
    farlands::skin::Image image = skin.image;
    if (image.empty()) {
        // No skin file: the page still paints, on the built-in palette's tan, so Save produces
        // the 64x64 atlas the reader expects rather than nothing.
        image.width = farlands::skin::kLayoutSize;
        image.height = farlands::skin::kLayoutSize;
        image.pixels.resize(static_cast<std::size_t>(image.width * image.height) * 4u, 0);
        for (int32_t y = 0; y < image.height; ++y) {
            for (int32_t x = 0; x < image.width; ++x) {
                const std::size_t at = (static_cast<std::size_t>(y) * image.width + x) * 4u;
                image.pixels[at] = 188;
                image.pixels[at + 1] = 152;
                image.pixels[at + 2] = 120;
                image.pixels[at + 3] = 255;
            }
        }
    }
    if (!error.empty()) std::printf("[v1] skin maker: %s, painting the built-in atlas\n",
                                    error.c_str());
    painter_state_ = make_skin_painter(image, swatch_colour(page::swatches()[swatch_]));
    std::snprintf(current_name_, sizeof current_name_, "%s", skin.choice.name.c_str());
    current_from_user_ = skin.choice.from_user;
    refresh_gallery();
    std::printf("[v1] skin maker: opened, canvas %dx%d of a %dx%d image, %d saved skins\n",
                painter_state_.face.w, painter_state_.face.h, image.width, image.height,
                gallery_count_);
    std::fflush(stdout);
}

void SkinMakerScreen::close() {
    open_ = false;
    has_layout_ = false;
    painter_state_.painting = false;
    painter_state_.boxing = false;
}

void SkinMakerScreen::refresh_gallery() {
    gallery_count_ = 0;
    selected_card_ = 0;
    std::vector<std::string> names;
    saved_skin_names(names);
    for (const std::string& name : names) {
        if (gallery_count_ >= kGalleryMax) break;
        const BodySkin skin = load_body_skin(name);
        if (!skin.loaded) continue;
        GallerySkin& card = gallery_[gallery_count_++];
        std::snprintf(card.name, sizeof card.name, "%s", name.c_str());
        card.from_user = true;
        card.image = skin.image;
    }
    // The shipped skin is a card too: the page's gallery always holds one skin, and a person
    // who painted over it needs the way back without a folder.
    if (gallery_count_ < kGalleryMax) {
        const BodySkin shipped = load_body_skin("skin");
        if (shipped.loaded) {
            GallerySkin& card = gallery_[gallery_count_++];
            std::snprintf(card.name, sizeof card.name, "skin");
            card.from_user = shipped.choice.from_user;
            card.image = shipped.image;
        }
    }
    for (int32_t i = 0; i < gallery_count_; ++i) {
        if (std::strcmp(gallery_[i].name, current_name_) == 0) selected_card_ = i;
    }
}

void SkinMakerScreen::save() {
    const std::string base = current_from_user_ ? std::string(current_name_)
                                                : std::string(current_name_) + "_edit";
    const std::string path = "user/skins/" + base + ".png";
    std::string error;
    if (!write_png_rgba(path, painter_state_.image.pixels.data(), painter_state_.image.width,
                        painter_state_.image.height, &error)) {
        std::printf("[v1] skin maker: save failed: %s\n", error.c_str());
        std::fflush(stdout);
        return;
    }
    std::printf("[v1] skin maker: saved %s (%dx%d, %d stroke(s) kept)\n", path.c_str(),
                painter_state_.image.width, painter_state_.image.height,
                painter_state_.history.depth());
    std::fflush(stdout);
    std::snprintf(current_name_, sizeof current_name_, "%s", base.c_str());
    current_from_user_ = true;
    refresh_gallery();
}

void SkinMakerScreen::load_selected() {
    if (gallery_count_ <= 0) {
        std::printf("[v1] skin maker: load: no saved skins\n");
        std::fflush(stdout);
        return;
    }
    const GallerySkin& card = gallery_[selected_card_];
    const BodySkin skin = load_body_skin(card.name);
    if (!skin.loaded) {
        std::printf("[v1] skin maker: load: %s did not decode\n", card.name);
        std::fflush(stdout);
        return;
    }
    painter_state_ = make_skin_painter(skin.image, swatch_colour(page::swatches()[swatch_]));
    std::snprintf(current_name_, sizeof current_name_, "%s", card.name);
    current_from_user_ = card.from_user;
    std::printf("[v1] skin maker: loaded '%s' (%dx%d)\n", card.name, skin.image.width,
                skin.image.height);
    std::fflush(stdout);
}

void SkinMakerScreen::press_row(const char* key) {
    switch (page::answer_for(key)) {
        case page::Answer::kSetColour:
            swatch_ = (swatch_ + 1) % page::kSwatchCount;
            painter_state_.colour = swatch_colour(page::swatches()[swatch_]);
            break;
        case page::Answer::kToggleGrid:
            grid_ = !grid_;
            break;
        case page::Answer::kToggleDark:
            dark_ = !dark_;
            // The file keeps this row, so the toggle is a change worth writing.
            maker_row_changed();
            std::printf("[v1] skin maker: dark mode %s\n", dark_ ? "on" : "off");
            std::fflush(stdout);
            break;
        case page::Answer::kUndo:
            std::printf("[v1] skin maker: undo %s, %d step(s) left\n",
                        skin_undo(painter_state_) ? "restored" : "had nothing to restore",
                        painter_state_.history.depth());
            std::fflush(stdout);
            break;
        case page::Answer::kSave:
            save();
            break;
        case page::Answer::kLoad:
            load_selected();
            break;
        case page::Answer::kExit:
            close();
            break;
        case page::Answer::kPickSkin:
        case page::Answer::kNone:
            break;
    }
}

void SkinMakerScreen::pointer(Window& window, float px, float py) {
    if (!open_) return;
    const bool was_down = mouse_down_;
    const bool down = window.mouse_down(MouseButton::kLeft);
    const bool edge = down && !mouse_down_;
    mouse_down_ = down;
    if (!has_layout_) return;
    const Layout layout = layout_of(extent_, scale_);
    // The canvas first: the painter owns the press, the drag and the release on it, and its own
    // rule decides what a stroke is. A press off the canvas is spent by `skin_pointer` as a
    // false, so the page's controls below keep their own press. A held button is only fed the
    // painter while a stroke is open (or on the press edge): the fill paints on one press, and
    // the painter's rule would otherwise fill again every frame the button stayed down.
    if (down) {
        if (edge || painter_state_.painting) {
            skin_pointer(painter_state_, window, px, py, layout.canvas.x, layout.canvas.y,
                         layout.canvas.w);
        }
    } else if (was_down) {
        skin_pointer(painter_state_, window, px, py, layout.canvas.x, layout.canvas.y,
                     layout.canvas.w);
    }
    hover_row_ = -1;
    for (int32_t i = 0; i < page::kRowCount; ++i) {
        if (inside(layout.rows[i], px, py)) hover_row_ = i;
    }
    if (!edge) return;
    if (inside(layout.canvas, px, py)) return;
    for (int32_t i = 0; i < page::kSwatchCount; ++i) {
        if (!inside(layout.swatches[i], px, py)) continue;
        swatch_ = i;
        painter_state_.colour = swatch_colour(page::swatches()[i]);
        return;
    }
    for (int32_t i = 0; i < gallery_count_; ++i) {
        if (!inside(layout.cards[i], px, py)) continue;
        selected_card_ = i;
        load_selected();
        return;
    }
    for (int32_t i = 0; i < page::kRowCount; ++i) {
        if (!inside(layout.rows[i], px, py)) continue;
        press_row(page::rows()[i].key);
        return;
    }
}

void SkinMakerScreen::draw(UiRenderer& ui, VkExtent2D extent, float scale) {
    if (!open_ || scale <= 0.0f || extent.width == 0 || extent.height == 0) return;
    extent_ = extent;
    scale_ = scale;
    has_layout_ = true;
    const Layout layout = layout_of(extent, scale);

    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), hud_detail::kDimColour);
    draw_slice_panel(ui, layout.panel, scale, kFrame, dark_ ? kDarkFill : kLightFill);
    const UiColour text = dark_ ? kDarkText : kLightText;

    // The canvas: a dark plate so an unpainted (transparent) texel reads as a hole and not as
    // the page's own paper, then the face's texels and the grid the switch owns.
    ui.add_rect(layout.canvas.x - 2.0f * scale, layout.canvas.y - 2.0f * scale,
                layout.canvas.w + 4.0f * scale, layout.canvas.h + 4.0f * scale, kCanvasBack);
    draw_skin_canvas(ui, painter_state_, layout.canvas.x, layout.canvas.y, layout.canvas.w,
                     grid_);
    // The page's noise slider: a grain over the canvas, one texel a square. It is a picture of
    // the setting rather than a change to the paint, which is what the game's preview noise is.
    if (noise_ > 0.0f && painter_state_.face.w > 0 && painter_state_.face.h > 0) {
        const float step = layout.canvas.w / static_cast<float>(painter_state_.face.w);
        const std::uint8_t alpha = static_cast<std::uint8_t>(
            std::min(noise_ * 0.55f, 55.0f));
        for (int32_t ty = 0; ty < painter_state_.face.h; ++ty) {
            for (int32_t tx = 0; tx < painter_state_.face.w; ++tx) {
                const std::uint32_t hash = static_cast<std::uint32_t>(tx * 73856093) ^
                                           static_cast<std::uint32_t>(ty * 19349663);
                const bool light = (hash >> 8) % 2u == 0u;
                ui.add_rect(layout.canvas.x + static_cast<float>(tx) * step,
                            layout.canvas.y + static_cast<float>(ty) * step, step, step,
                            light ? UiColour{255, 255, 255, alpha}
                                  : UiColour{0, 0, 0, alpha});
            }
        }
    }

    const page::Swatch* swatches = page::swatches();
    for (int32_t i = 0; i < page::kSwatchCount; ++i) {
        const farlands::ui::Rect& rect = layout.swatches[i];
        if (i == swatch_) {
            ui.add_rect(rect.x, rect.y, rect.w, rect.h, kSelected);
            const float inset = 2.0f * scale;
            ui.add_rect(rect.x + inset, rect.y + inset, rect.w - 2.0f * inset,
                        rect.h - 2.0f * inset,
                        UiColour{swatches[i].r, swatches[i].g, swatches[i].b, 255});
        } else {
            const float border = 1.0f * scale;
            ui.add_rect(rect.x, rect.y, rect.w, rect.h, text);
            ui.add_rect(rect.x + border, rect.y + border, rect.w - 2.0f * border,
                        rect.h - 2.0f * border,
                        UiColour{swatches[i].r, swatches[i].g, swatches[i].b, 255});
        }
    }

    // The page's seven rows, in its own order and with its own labels.
    WidgetColours colours;
    colours.text = text;
    colours.shadow = dark_ ? UiColour{0, 0, 0, 140} : UiColour{255, 255, 255, 90};
    colours.hint = text;
    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    const page::Row* rows = page::rows();
    for (int32_t i = 0; i < page::kRowCount; ++i) {
        const std::string value = row_value(i, swatches[swatch_].name, grid_, dark_,
                                            painter_state_.history.depth());
        draw_value_row(ui, layout.rows[i], scale, rows[i].label, value, false,
                       hover_row_ == i, colours);
    }

    // The gallery: each card the body its skin makes, and the picked card framed white.
    for (int32_t i = 0; i < gallery_count_; ++i) {
        const farlands::ui::Rect& rect = layout.cards[i];
        ui.add_rect(rect.x, rect.y, rect.w, rect.h, dark_ ? kDarkFill : kLightFill);
        if (i == selected_card_) {
            const float edge = 2.0f * scale;
            ui.add_rect(rect.x, rect.y, rect.w, edge, kSelected);
            ui.add_rect(rect.x, rect.y + rect.h - edge, rect.w, edge, kSelected);
            ui.add_rect(rect.x, rect.y, edge, rect.h, kSelected);
            ui.add_rect(rect.x + rect.w - edge, rect.y, edge, rect.h, kSelected);
        }
        draw_skin_body(ui, gallery_[i].image, rect.x + 2.0f * scale, rect.y, rect.h * 0.94f);
        draw_line(ui, rect.x + 3.0f * scale,
                  rect.y + rect.h - 9.0f * scale, gallery_[i].name, text,
                  scale * hud_detail::font_scale(7.0f));
    }

    // The game's own hint, bottom-left on both maker pages (`maker_exit_hint`): one line, four
    // words, no page name.
    draw_line(ui, layout.panel.x + kPad * scale, layout.hint_y, "ESC to exit", text, text_scale);
}

void draw_skin_maker(UiRenderer& ui, VkExtent2D extent, float scale) {
    skin_maker().draw(ui, extent, scale);
}

int run_skin_maker_demo() {
    // A headless round trip: one stroke, one save, and the file read back through the reader a
    // run wears. No window and no GPU, which is the check a machine without a display can run.
    const BodySkin skin = load_body_skin("skin");
    if (skin.image.empty()) {
        std::printf("[v1] skin maker demo: no skin to paint\n");
        std::fflush(stdout);
        return 1;
    }
    const page::Swatch* colour = page::swatch_for("skin");
    SkinPainter painter = make_skin_painter(skin.image, swatch_colour(*colour));
    const int32_t pressed = skin_press(painter, 9, 9);
    skin_drag(painter, 12, 9);
    skin_release(painter, 12, 9);
    std::printf("[v1] skin maker demo: painted %d texel(s), %d stroke(s), tool '%s'\n", pressed,
                painter.history.depth(), VoxelEngine::skin_paint::tool_name(painter.tool));
    const char* path = "user/skins/v1_maker_demo.png";
    std::string error;
    if (!write_png_rgba(path, painter.image.pixels.data(), painter.image.width,
                        painter.image.height, &error)) {
        std::printf("[v1] skin maker demo: save failed: %s\n", error.c_str());
        std::fflush(stdout);
        return 1;
    }
    const BodySkin back = load_body_skin("v1_maker_demo");
    const std::array<std::uint8_t, 4> before = painter.image.at(9, 9);
    const std::array<std::uint8_t, 4> after = back.image.at(9, 9);
    std::printf("[v1] skin maker demo: wrote %s, read back %dx%d, texel 9,9 %u,%u,%u,%u "
                "against %u,%u,%u,%u\n",
                path, back.image.width, back.image.height, before[0], before[1], before[2],
                before[3], after[0], after[1], after[2], after[3]);
    std::fflush(stdout);
    return back.loaded && before == after ? 0 : 1;
}

}  // namespace detail
}  // namespace vk1
