// The gui atlas: see vk_ui_atlas.hpp. The game's own images, blitted into one.

#include "src/client/ui/vk_ui_atlas.hpp"

#include "src/client/ui/vk_ui.hpp"

#include "ui/campfire_layout.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/ui_art.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

// The five files, in the order they are laid out. The three heart states are empty, half, full --
// the order the layout rule counts them in, so `heart[state]` needs no mapping.
struct Piece {
    const char* path;
    UiImage image;
    int32_t x = 0;
};

// One texel of air between pieces: a nearest sample at a sprite's edge cannot reach its neighbour.
constexpr int32_t kGap = 1;

void blit(UiImage& canvas, const UiImage& piece, int32_t at_x) {
    for (int32_t y = 0; y < piece.height; ++y) {
        const size_t source = static_cast<size_t>(y) * piece.width * 4u;
        const size_t target =
            (static_cast<size_t>(y) * canvas.width + static_cast<size_t>(at_x)) * 4u;
        std::memcpy(canvas.pixels.data() + target, piece.pixels.data() + source,
                    static_cast<size_t>(piece.width) * 4u);
    }
}

// The hotbar's slot fill, in the strip's texels (`hotbar_internal.hpp` kSlotFill*).
constexpr int32_t kFillX = 3;
constexpr int32_t kFillY = 3;
constexpr int32_t kFillSide = 16;

struct Rgb {
    float r;
    float g;
    float b;
};

// A crop of `art` in which the pixels of one fill colour are recoloured and everything else (the
// frame, the bevel) is copied untouched. `to` null lightens each fill pixel by a fifth, which is
// Godot's `Color::lightened(0.2)`; otherwise the fill becomes `to`.
UiImage recoloured(const UiImage& art, int32_t at_x, int32_t at_y, int32_t side, Rgb fill,
                   const Rgb* to) {
    UiImage out;
    out.width = side;
    out.height = side;
    out.pixels.assign(static_cast<size_t>(side) * side * 4u, 0u);
    constexpr float kTolerance =
        static_cast<float>(farlands::ui::inventory_layout::kFillTolerance);
    for (int32_t y = 0; y < side; ++y) {
        for (int32_t x = 0; x < side; ++x) {
            if (at_x + x >= art.width || at_y + y >= art.height) continue;
            const uint8_t* source =
                art.pixels.data() + (static_cast<size_t>(at_y + y) * art.width + at_x + x) * 4u;
            uint8_t* target = out.pixels.data() + (static_cast<size_t>(y) * side + x) * 4u;
            std::memcpy(target, source, 4u);
            const float channel[3] = {source[0] / 255.0f, source[1] / 255.0f,
                                      source[2] / 255.0f};
            if (std::fabs(channel[0] - fill.r) > kTolerance ||
                std::fabs(channel[1] - fill.g) > kTolerance ||
                std::fabs(channel[2] - fill.b) > kTolerance) {
                continue;
            }
            const float next[3] = {to != nullptr ? to->r : channel[0] + (1.0f - channel[0]) * 0.2f,
                                   to != nullptr ? to->g : channel[1] + (1.0f - channel[1]) * 0.2f,
                                   to != nullptr ? to->b : channel[2] + (1.0f - channel[2]) * 0.2f};
            for (int32_t c = 0; c < 3; ++c) {
                target[c] = static_cast<uint8_t>(std::lround(static_cast<double>(next[c]) * 255.0));
            }
        }
    }
    return out;
}

GuiSprite rect_of(const UiImage& canvas, int32_t x, int32_t y, int32_t width, int32_t height) {
    GuiSprite sprite;
    const auto width_f = static_cast<float>(canvas.width);
    const auto height_f = static_cast<float>(canvas.height);
    sprite.u0 = static_cast<float>(x) / width_f;
    sprite.v0 = static_cast<float>(y) / height_f;
    sprite.u1 = static_cast<float>(x + width) / width_f;
    sprite.v1 = static_cast<float>(y + height) / height_f;
    return sprite;
}

} // namespace

bool build_gui_atlas(GuiAtlas& out) {
    out = GuiAtlas{};

    Piece pieces[26] = {{"assets/textures/gui/hotbar.png", {}, 0},
                        {"assets/textures/gui/heart_empty.png", {}, 0},
                        {"assets/textures/gui/heart_half.png", {}, 0},
                        {"assets/textures/gui/heart_full.png", {}, 0},
                        {"assets/textures/gui/bubble.png", {}, 0},
                        {"assets/textures/gui/Playercard.png", {}, 0},
                        {"assets/textures/gui/Friendscard.png", {}, 0},
                        {"assets/textures/gui/Patchcard.png", {}, 0},
                        {"assets/textures/gui/effect_background.png", {}, 0},
                        {"assets/textures/gui/button_square.png", {}, 0},
                        // The widgets' own art: the row button, the slider's track and handle,
                        // and the three icon buttons.
                        {"assets/textures/gui/button.png", {}, 0},
                        {"assets/textures/gui/slider_button.png", {}, 0},
                        {"assets/textures/gui/slider.png", {}, 0},
                        {"assets/textures/gui/undo_button.png", {}, 0},
                        {"assets/textures/gui/export_button.png", {}, 0},
                        {"assets/textures/gui/import_button.png", {}, 0},
                        // The title's own row art, which is a different picture from the
                        // settings screens' `button.png`.
                        {"assets/textures/gui/test_menu_button.png", {}, 0},
                        {"assets/textures/gui/crafting_table.png", {}, 0},
                        {"assets/textures/gui/tooltip.png", {}, 0},
                        // The shader row's own square: the button that opens that shader's page.
                        {"assets/textures/gui/settings_button.png", {}, 0},
                        // The wand menu's own art: the large square the file and function
                        // cards wear, and the close button its tab row ends on.
                        {"assets/textures/gui/button_square_large.png", {}, 0},
                        {"assets/textures/gui/close_button.png", {}, 0},
                        // The profile card's portrait source: the player's skin, from which
                        // the head's 8x8 region is cropped below.
                        {"assets/textures/skin.png", {}, 0},
                        // The campfire menu and its two overlays: the panel already shows
                        // both empty, so only the filled part of each is drawn.
                        {"assets/textures/gui/campfire_menu.png", {}, 0},
                        {"assets/textures/gui/campfire_flame.png", {}, 0},
                        {"assets/textures/gui/campfire_arrow.png", {}, 0}};
    int32_t width = 0;
    int32_t height = 0;
    for (Piece& piece : pieces) {
        if (!load_ui_image(piece.path, piece.image)) {
            std::fprintf(stderr, "ui: the gui atlas is missing %s\n", piece.path);
            return false;
        }
        piece.x = width;
        width += piece.image.width + kGap;
        if (piece.image.height > height) height = piece.image.height;
    }

    // The recoloured slots, after the files. The colours are the game's own: the hotbar's fill
    // and highlight, and the inventory's three fill bases.
    UiImage inventory;
    if (!load_ui_image("assets/textures/gui/inventory.png", inventory)) {
        std::fprintf(stderr, "ui: the gui atlas is missing inventory.png\n");
        return false;
    }
    namespace layout = farlands::ui::inventory_layout;
    const Rgb selected{0.227f, 0.224f, 0.027f};
    const layout::CraftCell craft = layout::craft_cell(0);
    std::vector<Piece> crops = {
        {"", recoloured(pieces[0].image, kFillX, kFillY, kFillSide,
                        Rgb{0.149f, 0.145f, 0.0196f}, &selected), 0},
        {"", recoloured(inventory, static_cast<int32_t>(layout::kGridLeft),
                        static_cast<int32_t>(layout::kMainGridTop),
                        static_cast<int32_t>(layout::kSlotSizePx),
                        Rgb{0.494f, 0.490f, 0.490f}, nullptr), 0},
        {"", recoloured(inventory, craft.tx, craft.ty, craft.size,
                        Rgb{0.494118f, 0.490196f, 0.494118f}, nullptr), 0},
        {"", recoloured(inventory, layout::kCraftOutX, layout::kCraftOutY, layout::kCraftOutSize,
                        Rgb{0.494118f, 0.490196f, 0.498039f}, nullptr), 0},
        // The campfire stations' fill is `(51,35,26)` in `campfire_menu.png`;
        // the crop is the input station's 19x19, uniform, so the one sprite
        // serves all three stations stretched to their own inner boxes.
        {"", recoloured(pieces[23].image,
                        static_cast<int32_t>(farlands::ui::campfire_layout::kInputX),
                        static_cast<int32_t>(farlands::ui::campfire_layout::kInputY),
                        static_cast<int32_t>(farlands::ui::campfire_layout::kStationW),
                        Rgb{0.2f, 0.13725f, 0.10196f}, nullptr), 0}};
    for (Piece& crop : crops) {
        crop.x = width;
        width += crop.image.width + kGap;
    }

    out.image.width = width;
    out.image.height = height;
    out.image.pixels.assign(static_cast<size_t>(width) * height * 4u, 0u);
    for (const Piece& piece : pieces) {
        blit(out.image, piece.image, piece.x);
    }
    for (const Piece& crop : crops) {
        blit(out.image, crop.image, crop.x);
    }

    out.hotbar = rect_of(out.image, pieces[0].x, 0, pieces[0].image.width, pieces[0].image.height);
    for (int32_t state = 0; state < 3; ++state) {
        const Piece& piece = pieces[1 + state];
        out.heart[static_cast<size_t>(state)] =
            rect_of(out.image, piece.x, 0, piece.image.width, piece.image.height);
    }
    out.bubble = rect_of(out.image, pieces[4].x, 0, pieces[4].image.width, pieces[4].image.height);
    out.profile_card =
        rect_of(out.image, pieces[5].x, 0, pieces[5].image.width, pieces[5].image.height);
    out.friends_card =
        rect_of(out.image, pieces[6].x, 0, pieces[6].image.width, pieces[6].image.height);
    out.patch_card =
        rect_of(out.image, pieces[7].x, 0, pieces[7].image.width, pieces[7].image.height);

    // The two nine-slice images, with the cap `ui/ui_art.hpp` measured in texels turned into the
    // fraction of the image the caller's UVs use.
    const auto slice_of = [&out](const Piece& piece, float cap) {
        GuiSlice slice;
        slice.sprite = rect_of(out.image, piece.x, 0, piece.image.width, piece.image.height);
        slice.cap_u = cap / static_cast<float>(piece.image.width);
        slice.cap_v = cap / static_cast<float>(piece.image.height);
        return slice;
    };
    out.panel = slice_of(pieces[8], farlands::ui::art::kPanelCap);
    out.button = slice_of(pieces[9], farlands::ui::art::kButtonCap);
    out.row_button = slice_of(pieces[10], farlands::ui::art::kButtonCap);
    out.slider_track = slice_of(pieces[11], farlands::ui::art::kSliderCap);
    // `ui_art.cpp` kTooltipCap.
    out.tooltip = slice_of(pieces[18], 2.0f);
    out.slider_handle =
        rect_of(out.image, pieces[12].x, 0, pieces[12].image.width, pieces[12].image.height);
    out.undo = rect_of(out.image, pieces[13].x, 0, pieces[13].image.width, pieces[13].image.height);
    out.export_icon =
        rect_of(out.image, pieces[14].x, 0, pieces[14].image.width, pieces[14].image.height);
    out.import_icon =
        rect_of(out.image, pieces[15].x, 0, pieces[15].image.width, pieces[15].image.height);
    out.settings_icon =
        rect_of(out.image, pieces[19].x, 0, pieces[19].image.width, pieces[19].image.height);
    out.card_button =
        rect_of(out.image, pieces[20].x, 0, pieces[20].image.width, pieces[20].image.height);
    out.close_button =
        rect_of(out.image, pieces[21].x, 0, pieces[21].image.width, pieces[21].image.height);
    // The skin's whole sprite first; `skin_head_sprite` crops the head's region out of it.
    const GuiSprite skin =
        rect_of(out.image, pieces[22].x, 0, pieces[22].image.width, pieces[22].image.height);
    const float skin_w = static_cast<float>(pieces[22].image.width);
    const float skin_h = static_cast<float>(pieces[22].image.height);
    if (skin_w > 0.0f && skin_h > 0.0f) {
        // `title_screen_draw.cpp` draws region (8, 8, 8, 8) of the 64x64 skin.
        const float u0 = skin.u0 + (8.0f / skin_w) * (skin.u1 - skin.u0);
        const float u1 = skin.u0 + (16.0f / skin_w) * (skin.u1 - skin.u0);
        const float v0 = skin.v0 + (8.0f / skin_h) * (skin.v1 - skin.v0);
        const float v1 = skin.v0 + (16.0f / skin_h) * (skin.v1 - skin.v0);
        out.skin_head = GuiSprite{u0, v0, u1, v1};
    }
    out.title_button =
        rect_of(out.image, pieces[16].x, 0, pieces[16].image.width, pieces[16].image.height);
    out.table = rect_of(out.image, pieces[17].x, 0, pieces[17].image.width, pieces[17].image.height);
    const auto crop_of = [&out](const Piece& crop) {
        return rect_of(out.image, crop.x, 0, crop.image.width, crop.image.height);
    };
    out.slot_selected = crop_of(crops[0]);
    out.slot_hover = crop_of(crops[1]);
    out.craft_hover = crop_of(crops[2]);
    out.out_hover = crop_of(crops[3]);
    out.campfire_menu =
        rect_of(out.image, pieces[23].x, 0, pieces[23].image.width, pieces[23].image.height);
    out.campfire_flame =
        rect_of(out.image, pieces[24].x, 0, pieces[24].image.width, pieces[24].image.height);
    out.campfire_arrow =
        rect_of(out.image, pieces[25].x, 0, pieces[25].image.width, pieces[25].image.height);
    out.campfire_station_hover = crop_of(crops[4]);
    return true;
}

GuiSprite card_sprite(int32_t index) {
    // The layout is the one the renderer uploaded, so the UVs cannot drift from the image. The
    // build decodes the eight files once; a title that never draws a card never calls this.
    static GuiAtlas atlas;
    static const bool built = build_gui_atlas(atlas);
    if (!built) {
        return GuiSprite{};
    }
    switch (index) {
        case 0: return atlas.profile_card;
        case 1: return atlas.friends_card;
        case 2: return atlas.patch_card;
        default: break;
    }
    return GuiSprite{};
}

GuiSprite skin_head_sprite() {
    // The same once-built atlas `card_sprite` uses, so the UVs cannot drift from the image
    // the renderer uploaded.
    static GuiAtlas atlas;
    static const bool built = build_gui_atlas(atlas);
    if (!built) {
        return GuiSprite{};
    }
    return atlas.skin_head;
}

} // namespace detail
} // namespace vk1
