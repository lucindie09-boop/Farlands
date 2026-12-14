// The block maker on screen: the game's cards, the picked block's painted cube, the face's
// canvas, and the page's rows (tool, colour, noise, grid, undo, save, load).
//
// The numbers are the game's (`src/godot_bindings/settings_menu_maker_blocks.cpp`): a card, 4
// units between, the border 2 and the corner 4, and the page's 400-unit box. The card is drawn by
// `draw_gallery` (`vk_block_tools_gallery.cpp`), so the picture the player presses is the picture
// the hit test walks. Everything on the canvas and the cube is `vk_block_painter.*`.

#include "tools/vk/vk_block_gallery.hpp"

#include "tools/vk/vk_maker_rows.hpp"

#include "core/block_types.hpp"
#include "core/platform.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_widgets.hpp"
#include "tools/vk/vk_window.hpp"
#include "ui/block_maker_page.hpp"
#include "ui/skin_maker_page.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace maker = farlands::ui::block_maker;
namespace skin_page = farlands::ui::skin_maker;

// The game's gap, the page's margin and its own 400-unit box, and the sizes the rows share.
constexpr float kCardUnits = 72.0f;
constexpr float kGapUnits = 4.0f;
constexpr float kPadUnits = 8.0f;
constexpr float kPanelWUnits = 400.0f;
constexpr float kRowUnits = 20.0f;
constexpr float kPreviewUnits = 88.0f;
constexpr float kSwatchUnits = 16.0f;
// The line under the rows: what the screen is, and the key that leaves it.
constexpr float kHintUnits = 12.0f;
// The preview's own yaw: the page opens its cube at an angle a person can paint on.
constexpr float kPreviewYaw = 30.0f;

constexpr UiColour kPanelFrame{255, 255, 255, 220};
constexpr UiColour kPanelFill{28, 28, 32, 232};
constexpr UiColour kPlateFill{36, 36, 43, 255};
constexpr UiColour kPlateFrame{89, 89, 102, 255};
// The hint's grey: the settings pages' own, readable on the plate without shouting.
constexpr UiColour kHintText{190, 190, 190, 255};
constexpr UiColour kTrackColour{255, 255, 255, 60};

// The tool button's word. The game's button carries DRAW, FILL or BOX in capitals
// (`settings_menu_maker_callbacks.cpp:63`), and its art does not print the tool's own
// lower-case name.
std::string game_tool_word(VoxelEngine::skin_paint::Tool tool) {
    switch (tool) {
        case VoxelEngine::skin_paint::Tool::kDraw: return "DRAW";
        case VoxelEngine::skin_paint::Tool::kFill: return "FILL";
        case VoxelEngine::skin_paint::Tool::kBox: return "BOX";
    }
    return "DRAW";
}

// ---- The painted cube ----------------------------------------------------------
//
// `vk_block_icon.hpp`'s camera and light: the same screen axes, the same three faces and the
// same gains, so a painted cube sits at the angle and in the light a hotbar slot's does. The
// difference is where the colour comes from: each face is split into the image's texels rather
// than drawn as one quad of the block array, which is what lets a stroke show on the block.
constexpr float kRight[3] = {0.70710678f, 0.0f, -0.70710678f};
constexpr float kUp[3] = {-0.35355339f, 0.86602540f, -0.35355339f};
constexpr float kViewBlocks = 1.75f;

struct Light {
    float gain = 1.0f;
    float sheen = 0.0f;
};
// The game's two lights and its ambient, read off the icon rig: top, the +z face, the +x face.
constexpr Light kTopLight{1.36f, 0.0175f};
constexpr Light kLeftLight{1.175f, 0.0145f};
constexpr Light kRightLight{0.451f, 0.0055f};

// One face's four corners as (x, y, z) sign bits, top-left first: `vk_block_icon.hpp`'s table.
struct Face {
    int corners[4];
};

// A texel through the face's light: `albedo * gain + sheen` in linear light, which is the
// arithmetic the lit icon's shader does on the block array.
std::uint8_t lit(std::uint8_t channel, const Light& light) {
    const float s = static_cast<float>(channel) / 255.0f;
    float value = s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    value = value * light.gain + light.sheen;
    const float out = value <= 0.0031308f ? value * 12.92f
                                          : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
    const float byte = out * 255.0f;
    if (byte <= 0.0f) return 0;
    if (byte >= 255.0f) return 255;
    return static_cast<std::uint8_t>(byte + 0.5f);
}

struct Point {
    float x = 0.0f;
    float y = 0.0f;
};

Point mix(const Point (&corners)[4], float u, float v) {
    const Point top{corners[0].x + (corners[1].x - corners[0].x) * u,
                    corners[0].y + (corners[1].y - corners[0].y) * u};
    const Point bottom{corners[3].x + (corners[2].x - corners[3].x) * u,
                       corners[3].y + (corners[2].y - corners[3].y) * u};
    return Point{top.x + (bottom.x - top.x) * v, top.y + (bottom.y - top.y) * v};
}

// One face, split into the image's texels.
void draw_face(UiRenderer& ui, const farlands::skin::Image& image, const Point (&corners)[4],
               const Light& light) {
    for (int32_t row = 0; row < image.height; ++row) {
        for (int32_t column = 0; column < image.width; ++column) {
            const std::array<std::uint8_t, 4> texel = image.at(column, row);
            if (texel[3] == 0) continue;
            const float u0 = static_cast<float>(column) / static_cast<float>(image.width);
            const float u1 = static_cast<float>(column + 1) / static_cast<float>(image.width);
            const float v0 = static_cast<float>(row) / static_cast<float>(image.height);
            const float v1 = static_cast<float>(row + 1) / static_cast<float>(image.height);
            const Point p00 = mix(corners, u0, v0);
            const Point p10 = mix(corners, u1, v0);
            const Point p11 = mix(corners, u1, v1);
            const Point p01 = mix(corners, u0, v1);
            const float quad[4][2] = {
                {p00.x, p00.y}, {p10.x, p10.y}, {p11.x, p11.y}, {p01.x, p01.y}};
            ui.add_solid_quad(quad,
                              UiColour{lit(texel[0], light), lit(texel[1], light),
                                       lit(texel[2], light), texel[3]});
        }
    }
}

// The cube, painted from the image: three faces, the same ones an icon shows.
void draw_painted_cube(UiRenderer& ui, float x, float y, float side,
                       const farlands::skin::Image& image, float yaw_degrees, bool grid) {
    if (image.empty() || side <= 0.0f) return;
    static constexpr Face kFaces[3] = {{{6, 7, 5, 4}}, {{7, 3, 1, 5}}, {{2, 6, 7, 3}}};
    static constexpr Light kLights[3] = {kLeftLight, kRightLight, kTopLight};
    const float angle = static_cast<float>(yaw_degrees * 3.14159265358979 / 180.0);
    const float turn_cos = std::cos(angle);
    const float turn_sin = std::sin(angle);
    for (int32_t f = 0; f < 3; ++f) {
        Point corners[4];
        for (int32_t i = 0; i < 4; ++i) {
            const int32_t c = kFaces[f].corners[i];
            const float p[3] = {(c & 1) != 0 ? 1.0f : 0.0f, (c & 2) != 0 ? 1.0f : 0.0f,
                                (c & 4) != 0 ? 1.0f : 0.0f};
            float right = 0.0f;
            float up = 0.0f;
            for (int32_t axis = 0; axis < 3; ++axis) {
                const float q = p[axis] - 0.5f;
                right += q * kRight[axis];
                up += q * kUp[axis];
            }
            const float dx = right / kViewBlocks * side;
            const float dy = -up / kViewBlocks * side;
            corners[i].x = x + side * 0.5f + dx * turn_cos - dy * turn_sin;
            corners[i].y = y + side * 0.5f + dx * turn_sin + dy * turn_cos;
        }
        draw_face(ui, image, corners, kLights[f]);
    }
    if (grid) draw_block_grid(ui, x, y, side, image.width);
}

}  // namespace

BlockGallery& block_gallery() {
    static BlockGallery gallery;
    return gallery;
}

void BlockGallery::open() {
    open_ = true;
    selected_ = 0;
    tile_count_ = 0;
    painted_block_ = -1;
    left_down_ = false;
}

void BlockGallery::close() {
    open_ = false;
    tile_count_ = 0;
    left_down_ = false;
}

int32_t BlockGallery::block_id() const {
    if (selected_ < 0 || selected_ >= tile_count_) return 0;
    return tiles_[selected_].block_id;
}

void BlockGallery::layout(VkExtent2D extent, float scale) {
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    // Block 0 is air: the gallery holds the blocks a person can place, in the registry's own
    // order, which is the order the game's cards walk.
    const int32_t blocks = static_cast<int32_t>(registry.get_count()) - 1;
    const int32_t count = std::clamp(blocks, 0, kGalleryTiles);
    const int32_t columns = maker::gallery_columns(
        static_cast<int32_t>(kPanelWUnits - 2.0f * kPadUnits), static_cast<int32_t>(kCardUnits),
        static_cast<int32_t>(kGapUnits));
    const int32_t rows = count > 0 ? (count + columns - 1) / columns : 1;

    const float grid_h = static_cast<float>(rows) * (kCardUnits + kGapUnits) - kGapUnits;
    const float panel_h = kPadUnits + grid_h + kGapUnits + kPreviewUnits + kGapUnits +
                          kRowUnits + kGapUnits + kRowUnits + kGapUnits + kRowUnits +
                          kGapUnits + kHintUnits + kPadUnits;
    panel_.x = (static_cast<float>(extent.width) - kPanelWUnits * scale) * 0.5f;
    panel_.y = (static_cast<float>(extent.height) - panel_h * scale) * 0.5f;
    panel_.w = kPanelWUnits * scale;
    panel_.h = panel_h * scale;

    const float inner = kPanelWUnits - 2.0f * kPadUnits;
    const float x = panel_.x + kPadUnits * scale;
    const float y = panel_.y + kPadUnits * scale;
    tile_count_ = gallery_tiles(x, y, kCardUnits * scale, kGapUnits * scale, columns, count, tiles_,
                                kGalleryTiles);

    // The cube and the canvas share one row, centred: the cube on the left, the face beside it.
    const float row_y = y + grid_h * scale + kGapUnits * scale;
    const float side = kPreviewUnits * scale;
    const float pair_w = 2.0f * side + kGapUnits * scale;
    const float pair_x = panel_.x + (panel_.w - pair_w) * 0.5f;
    preview_ = farlands::ui::Rect{pair_x, row_y, side, side};
    canvas_ = farlands::ui::Rect{pair_x + side + kGapUnits * scale, row_y, side, side};

    // The swatches: eight squares, then the tool button at the right of the same line.
    float row = canvas_.y + canvas_.h + kGapUnits * scale;
    for (int32_t i = 0; i < kGallerySwatches; ++i) {
        swatch_[i] = farlands::ui::Rect{
            x + static_cast<float>(i) * (kSwatchUnits + kGapUnits) * scale, row,
            kSwatchUnits * scale, kSwatchUnits * scale};
    }
    const float tool_w = 100.0f * scale;
    tool_row_ = farlands::ui::Rect{x + static_cast<float>(inner) * scale - tool_w, row, tool_w,
                                   kRowUnits * scale};
    // The noise row takes the whole inner width under the swatches.
    row += kRowUnits * scale + kGapUnits * scale;
    noise_row_ = farlands::ui::Rect{x, row, inner * scale, kRowUnits * scale};
    // The four buttons share the last line.
    row += kRowUnits * scale + kGapUnits * scale;
    const float button_w = (inner * scale - 3.0f * kGapUnits * scale) * 0.25f;
    undo_row_ = farlands::ui::Rect{x, row, button_w, kRowUnits * scale};
    grid_row_ = farlands::ui::Rect{x + button_w + kGapUnits * scale, row, button_w,
                                   kRowUnits * scale};
    save_row_ = farlands::ui::Rect{x + 2.0f * (button_w + kGapUnits * scale), row, button_w,
                                   kRowUnits * scale};
    load_row_ = farlands::ui::Rect{x + 3.0f * (button_w + kGapUnits * scale), row, button_w,
                                   kRowUnits * scale};
    hint_y_ = load_row_.y + load_row_.h + kGapUnits * scale;
}

void BlockGallery::pointer(Window& window, float px, float py) {
    if (!open_) return;
    const bool down = window.mouse_down(MouseButton::kLeft);
    const bool pressed = down && !left_down_;
    left_down_ = down;
    // The painter needs the drag and the release as well, so the pointer is handed in every
    // frame: a press starts a stroke, the held button extends it, and the release ends it.
    if (pressed) this->press(px, py);
    if (!down) {
        if (!painter_.painting) return;
        // A release off the canvas ends the stroke at the last texel it touched, which is what
        // the skin painter's own release does.
        int32_t tx = painter_.box_x;
        int32_t ty = painter_.box_y;
        if (!block_painter_texel_at(painter_, px, py, canvas_.x, canvas_.y, canvas_.w, tx, ty)) {
            tx = painter_.box_x;
            ty = painter_.box_y;
        }
        block_painter_release(painter_, tx, ty);
        std::printf("[v1] block painter: %s painted %d texels, undo depth %d\n",
                    VoxelEngine::skin_paint::tool_name(painter_.tool), painter_.last_texels,
                    painter_.history.depth());
        std::fflush(stdout);
        return;
    }
    if (!painter_.painting) return;
    int32_t tx = 0;
    int32_t ty = 0;
    if (block_painter_texel_at(painter_, px, py, canvas_.x, canvas_.y, canvas_.w, tx, ty)) {
        block_painter_drag(painter_, tx, ty);
    }
}

void BlockGallery::press(float px, float py) {
    // A card the last frame drew answers the press: the picture on screen is the one hit, which
    // is why the grid is kept between frames.
    const int32_t hit = gallery_hit(tiles_, tile_count_, px, py);
    if (hit >= 0) {
        selected_ = hit;
        painted_block_ = -1;  // the next frame seeds the new block's image
        return;
    }
    // The canvas: a press starts a stroke in its own texels.
    int32_t tx = 0;
    int32_t ty = 0;
    if (block_painter_texel_at(painter_, px, py, canvas_.x, canvas_.y, canvas_.w, tx, ty)) {
        const int32_t changed = block_painter_press(painter_, tx, ty);
        // A fill finishes on the press, so its line is printed here; draw and box finish on the
        // release and print there.
        if (painter_.tool == VoxelEngine::skin_paint::Tool::kFill) {
            std::printf("[v1] block painter: fill painted %d texels, undo depth %d\n", changed,
                        painter_.history.depth());
            std::fflush(stdout);
        }
        return;
    }
    press_row(px, py);
}

void BlockGallery::press_row(float px, float py) {
    const auto inside = [px, py](const farlands::ui::Rect& rect) {
        return px >= rect.x && py >= rect.y && px < rect.x + rect.w && py < rect.y + rect.h;
    };
    // The swatches: the page's eight colours, `skin_maker::swatches`' own table.
    for (int32_t i = 0; i < kGallerySwatches; ++i) {
        if (!inside(swatch_[i])) continue;
        const skin_page::Swatch* swatch = skin_page::swatches() + i;
        painter_.colour = {swatch->r, swatch->g, swatch->b, 255};
        std::printf("[v1] block painter: colour %u,%u,%u\n", swatch->r, swatch->g, swatch->b);
        std::fflush(stdout);
        return;
    }
    if (inside(tool_row_)) {
        block_painter_cycle_tool(painter_);
        std::printf("[v1] block painter: tool %s\n",
                    VoxelEngine::skin_paint::tool_name(painter_.tool));
        std::fflush(stdout);
        return;
    }
    if (inside(noise_row_)) {
        const float fraction = std::clamp((px - noise_row_.x) / noise_row_.w, 0.0f, 1.0f);
        painter_.noise = fraction * 100.0f;
        maker_row_changed();
        std::printf("[v1] block painter: noise %.0f\n", static_cast<double>(painter_.noise));
        std::fflush(stdout);
        return;
    }
    if (inside(undo_row_)) {
        const bool undone = block_painter_undo(painter_);
        std::printf("[v1] block painter: undo %s, depth %d\n",
                    undone ? "restored the last stroke" : "had nothing to restore",
                    painter_.history.depth());
        std::fflush(stdout);
        return;
    }
    if (inside(grid_row_)) {
        painter_.grid = !painter_.grid;
        std::printf("[v1] block painter: grid %s\n", painter_.grid ? "on" : "off");
        std::fflush(stdout);
        return;
    }
    if (inside(save_row_)) {
        std::string error;
        if (!block_painter_save(painter_, &error)) {
            std::printf("[v1] block painter: save failed: %s\n", error.c_str());
            std::fflush(stdout);
        }
        return;
    }
    if (inside(load_row_)) {
        std::string error;
        if (!block_painter_load(painter_, &error)) {
            std::printf("[v1] block painter: load failed: %s\n", error.c_str());
            std::fflush(stdout);
        }
    }
}

void BlockGallery::draw(UiRenderer& ui, VkExtent2D extent, float scale) {
    if (!open_ || scale <= 0.0f || extent.width == 0 || extent.height == 0) return;
    // The page is taller than a 648-pixel window at the HUD's own scale, so it shrinks to fit:
    // a plate whose cards stand above the screen's top edge is a page nobody can press. The
    // liquid lab's panel uses the same rule. Laid out twice at most, because the height the
    // first pass measures is the number the second needs.
    layout(extent, scale);
    if (panel_.h > 0.0f && panel_.h > static_cast<float>(extent.height) - 8.0f) {
        scale = std::max(0.5f, scale * (static_cast<float>(extent.height) - 8.0f) / panel_.h);
        layout(extent, scale);
    }
    if (panel_.w > 0.0f && panel_.w > static_cast<float>(extent.width) - 8.0f) {
        scale = std::max(0.5f, scale * (static_cast<float>(extent.width) - 8.0f) / panel_.w);
        layout(extent, scale);
    }
    // The picked card's block is the painter's block: a pick from a key or a run's first frame
    // seeds the image here, once a block, rather than every frame.
    if (painted_block_ != block_id()) {
        painted_block_ = block_id();
        block_painter_seed(painter_, painted_block_);
    }

    // The world behind it dimmed, as every screen over the world is, then the page's own plate.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), hud_detail::kDimColour);
    draw_slice_panel(ui, panel_, scale, kPanelFrame, kPanelFill);

    // The cards: the game's frame, the picked one in the page's white, each block as the slot
    // icons' cube turning on the run's clock.
    const double seconds = farlands::active_platform().monotonic_seconds();
    draw_gallery(ui, tiles_, tile_count_, selected_, scale, static_cast<float>(seconds));

    // The painted cube: a plate of its own, then the image's own texels on its three faces.
    ui.add_rect(preview_.x, preview_.y, preview_.w, preview_.h, kPlateFrame);
    ui.add_rect(preview_.x + 1.0f, preview_.y + 1.0f, preview_.w - 2.0f, preview_.h - 2.0f,
                kPlateFill);
    if (!painter_.image.empty()) {
        draw_painted_cube(ui, preview_.x, preview_.y, preview_.w, painter_.image, kPreviewYaw,
                          painter_.grid);
    }
    // The face, texel for texel, and its grid -- the surface the pointer paints on.
    ui.add_rect(canvas_.x, canvas_.y, canvas_.w, canvas_.h, kPlateFrame);
    draw_block_canvas(ui, painter_, canvas_.x, canvas_.y, canvas_.w, painter_.grid);

    // The swatches, with the painter's own colour marked by a white edge.
    const skin_page::Swatch* swatches = skin_page::swatches();
    for (int32_t i = 0; i < kGallerySwatches; ++i) {
        const farlands::ui::Rect& rect = swatch_[i];
        ui.add_rect(rect.x, rect.y, rect.w, rect.h,
                    UiColour{swatches[i].r, swatches[i].g, swatches[i].b, 255});
        const bool picked = painter_.colour[0] == swatches[i].r &&
                            painter_.colour[1] == swatches[i].g &&
                            painter_.colour[2] == swatches[i].b;
        if (picked) {
            ui.add_rect(rect.x - 1.0f, rect.y - 1.0f, rect.w + 2.0f, 1.0f, kPanelFrame);
            ui.add_rect(rect.x - 1.0f, rect.y + rect.h, rect.w + 2.0f, 1.0f, kPanelFrame);
            ui.add_rect(rect.x - 1.0f, rect.y, 1.0f, rect.h, kPanelFrame);
            ui.add_rect(rect.x + rect.w, rect.y, 1.0f, rect.h, kPanelFrame);
        }
    }

    // The rows, in the page's own words and art.
    const WidgetColours colours{};
    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    const std::string tool_label = game_tool_word(painter_.tool);
    draw_button(ui, tool_row_, scale, tool_label.c_str(), false, colours);
    // The noise row is the page's slider: its label on the plate, and a track whose knob is the
    // value. The value is stored and drawn; it does not touch the pixels (the V1 limitation).
    ui.add_rect(noise_row_.x, noise_row_.y, noise_row_.w, noise_row_.h, kPlateFill);
    draw_line(ui, noise_row_.x + 4.0f * scale, noise_row_.y + 5.0f * scale,
              "Noise: " + std::to_string(static_cast<int32_t>(painter_.noise + 0.5f)),
              kHintText, text_scale);
    const float track_x = noise_row_.x + noise_row_.w * 0.45f;
    const float track_w = noise_row_.w * 0.5f;
    const float track_y = noise_row_.y + noise_row_.h * 0.5f;
    ui.add_rect(track_x, track_y - 1.0f, track_w, 2.0f, kTrackColour);
    const float knob = track_x + track_w * (painter_.noise / 100.0f);
    ui.add_rect(knob - 2.0f * scale, noise_row_.y + 3.0f * scale, 4.0f * scale, noise_row_.h -
                                                                                     6.0f * scale,
                kPanelFrame);
    draw_button(ui, undo_row_, scale, "UNDO", false, colours);
    // The game's UV OVERLAY is a toggle button: its word never changes and its pressed art says
    // the state, so the off button is the same word dimmed.
    WidgetColours grid_colours = colours;
    if (!painter_.grid) {
        grid_colours.text.a = 150;
        grid_colours.plate.a = 170;
    }
    draw_button(ui, grid_row_, scale, "UV OVERLAY", false, grid_colours);
    draw_button(ui, save_row_, scale, "SAVE", false, colours);
    draw_button(ui, load_row_, scale, "LOAD", false, colours);

    // The hint line: the game's own words, bottom-left on both maker pages (`maker_exit_hint`).
    draw_line(ui, panel_.x + kPadUnits * scale, hint_y_, "ESC to exit", kHintText, text_scale);
}

void draw_block_gallery(UiRenderer& ui, VkExtent2D extent, float scale) {
    block_gallery().draw(ui, extent, scale);
}

}  // namespace detail
}  // namespace vk1
