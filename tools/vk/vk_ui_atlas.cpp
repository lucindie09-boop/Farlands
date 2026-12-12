// The gui atlas: see vk_ui_atlas.hpp. Ten of the game's own images, blitted into one.

#include "tools/vk/vk_ui_atlas.hpp"

#include "tools/vk/vk_ui.hpp"

#include "ui/ui_art.hpp"

#include <cstdio>
#include <cstring>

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

    Piece pieces[17] = {{"assets/textures/gui/hotbar.png", {}, 0},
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
                        {"assets/textures/gui/test_menu_button.png", {}, 0}};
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

    out.image.width = width;
    out.image.height = height;
    out.image.pixels.assign(static_cast<size_t>(width) * height * 4u, 0u);
    for (const Piece& piece : pieces) {
        blit(out.image, piece.image, piece.x);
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
    out.slider_handle =
        rect_of(out.image, pieces[12].x, 0, pieces[12].image.width, pieces[12].image.height);
    out.undo = rect_of(out.image, pieces[13].x, 0, pieces[13].image.width, pieces[13].image.height);
    out.export_icon =
        rect_of(out.image, pieces[14].x, 0, pieces[14].image.width, pieces[14].image.height);
    out.import_icon =
        rect_of(out.image, pieces[15].x, 0, pieces[15].image.width, pieces[15].image.height);
    out.title_button =
        rect_of(out.image, pieces[16].x, 0, pieces[16].image.width, pieces[16].image.height);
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

} // namespace detail
} // namespace vk1
