#ifndef FARLANDS_VK_SKIN_MAKER_HPP
#define FARLANDS_VK_SKIN_MAKER_HPP

// -----------------------------------------------------------------------------
// The Skin Maker, as a screen over the world.
//
// The game's page (`src/godot_bindings/settings_menu_maker.cpp` and its gallery and palette
// files) is a canvas round a live 3D skin: a colour picker, the texel grid's switch, dark mode,
// undo, save and load, and a gallery of the skins in `user://skins` that a tile loads. The
// rules are `ui/skin_maker_page.hpp` (the rows, the swatches, the gallery's columns) and
// `render/skin_paint.hpp` (the brush, fill, box and one-stroke undo).
//
// V1 had the painter (`vk_skin_paint.cpp`, `--skin-tools-demo`) and nothing drew it. This is
// the page: the head's front face as a texel canvas the pointer paints, the eight swatches in
// place of the game's colour wheel, the page's seven rows, and the gallery drawn as the body
// each saved skin makes (`draw_skin_body`), one card a skin. Save writes the painted atlas as
// `user/skins/<name>.png` through `vk_png_write.hpp`, which is the folder the skin reader
// lists, so a painted skin is one the next run can wear.
//
// The eight texels of a 64x64 skin's head front are the canvas, not the whole atlas: the game
// paints whichever face the cursor's ray hits, and V1's canvas is one face on screen, exactly
// like the painter's own demo. Drawing the whole 64x64 atlas as a grid would be a picture
// nobody can aim at with a pointer.
// -----------------------------------------------------------------------------

#include "core/skin_pixels.hpp"
#include "tools/vk/vk_skin_paint.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>

namespace vk1 {
class Window;
}

namespace vk1 {
namespace detail {

class UiRenderer;

class SkinMakerScreen {
public:
    // Opens on the run's skin: the canvas, the tool at draw, the grid on, dark mode off, and
    // the gallery read from `user/skins`.
    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }
    // Dark mode, which is the page's one stored row (`gui/skin_dark_mode`): the file sets it
    // before the screen opens, and the row's press marks it for the save.
    [[nodiscard]] bool dark() const { return dark_; }
    void set_dark(bool dark) { dark_ = dark; }
    // The page's noise slider (`gui/skin_noise`), 0..100: it grain the canvas reads, the way the
    // game's own `SkinPreview::set_noise` grain its preview. It is a display effect and never
    // touches the painted texels, so a save writes what was painted.
    [[nodiscard]] float noise() const { return noise_; }
    void set_noise(float amount) { noise_ = amount > 0.0f ? amount : 0.0f; }

    // The pointer, in framebuffer pixels, once every frame while open: a press paints the
    // canvas through the painter's own press/drag/release, and the press edge picks a swatch, a
    // row or a gallery card. Escape is the HUD's, not this screen's.
    void pointer(Window& window, float px, float py);

    // One frame: the plate, the canvas with its grid, the swatches, the seven rows and the
    // gallery cards, each holding its skin as the game's player body.
    void draw(UiRenderer& ui, VkExtent2D extent, float scale);

private:
    struct Layout;
    [[nodiscard]] Layout layout_of(VkExtent2D extent, float scale) const;
    // The rows below: the page's answers through the same rule the page's table names.
    void press_row(const char* key);
    void save();
    void load_selected();
    // The gallery's names: `user://skins/*.png`, plus the shipped one.
    void refresh_gallery();

    bool open_ = false;
    bool has_layout_ = false;
    bool mouse_down_ = false;
    // The tool, the colour and the undo stack: `vk_skin_paint.hpp`'s painter, over a copy of
    // the run's skin.
    SkinPainter painter_state_;
    // The run's choice: what Save writes under, and whether that name is already a user file.
    char current_name_[48] = "skin";
    bool current_from_user_ = false;
    // The gallery: up to six saved skins, decoded once on open (a decode a frame would be a
    // PNG read sixty times a second).
    static constexpr int32_t kGalleryMax = 6;
    struct GallerySkin {
        char name[48] = {};
        bool from_user = false;
        farlands::skin::Image image;
    };
    GallerySkin gallery_[kGalleryMax];
    int32_t gallery_count_ = 0;
    int32_t selected_card_ = 0;
    bool grid_ = true;
    bool dark_ = false;
    float noise_ = 0.0f;
    int32_t swatch_ = 2;
    // The pointer's own hover, so a row reads as pressable before it is pressed.
    int32_t hover_row_ = -1;
    // The layout the last frame drew: the pointer hit-tests the picture on screen.
    VkExtent2D extent_{};
    float scale_ = 1.0f;
};

// The process's one screen: the Tools page's Skin Maker row opens it, and the HUD draws it.
SkinMakerScreen& skin_maker();

// The HUD's own call: nothing while the screen is closed.
void draw_skin_maker(UiRenderer& ui, VkExtent2D extent, float scale);

// `--skin-maker-demo`: a stroke, a save, and the saved file read back through the same skin
// reader a run wears, printed. Headless: no window and no GPU.
int run_skin_maker_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_SKIN_MAKER_HPP
