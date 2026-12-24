#ifndef FARLANDS_VK_SKIN_MAKER_HPP
#define FARLANDS_VK_SKIN_MAKER_HPP

// -----------------------------------------------------------------------------
// The Skin Maker, as a screen over the world -- the game's own page.
//
// `src/godot_bindings/settings_menu_maker.cpp`'s `build_skin_maker_page`: an opaque page in
// the light/dark palette, the "SKIN MAKER" band, the shared VHS-circle picker at (20, 20)
// with its hex readout under the title band, the player body as the paint surface in the
// middle (V1's `pick_skin_body` ray cast standing in for the game's triangle raycast), the
// tool column at the top right, the name field and LOAD/SAVE at the bottom right, the NOISE
// slider and "ESC to exit" along the bottom, and LOAD's grid as a dialog of the interface.
//
// The rules are `render/skin_paint.hpp` (the brush, fill, box and one-stroke undo) over the
// whole atlas: a press on the body names the face its ray hit, the fill floods that face and
// the box stays inside it, and a press on empty space orbits the camera the way
// `SkinPreview`'s does. Save writes `userdata/skins/<name>.png` plus the `<name>.json` noise
// sidecar, the pair the game's own save makes.
// -----------------------------------------------------------------------------

#include "core/skin_pixels.hpp"
#include "src/client/makers/vk_colour_picker.hpp"
#include "src/client/ui/vk_ui.hpp"
#include "src/client/makers/vk_skin_paint.hpp"

#include "ui/widgets.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>

namespace vk1 {
class Window;
}

namespace vk1 {
namespace detail {

struct WidgetColours;

class UiRenderer;

class SkinMakerScreen {
public:
    // Opens on the run's skin: the body canvas, the picker on white, the tool at draw, dark
    // mode and noise as the stored rows left them, and the gallery read from `userdata/skins`.
    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }
    // LOAD's dialog, which Escape closes before the page itself does.
    [[nodiscard]] bool gallery_open() const { return gallery_open_; }
    // Escape's own order: the dialog first, then false so the HUD closes the page.
    bool dismiss_top();

    // Dark mode, which is the page's one stored row (`gui/skin_dark_mode`): the file sets it
    // before the screen opens, and the row's press marks it for the save.
    [[nodiscard]] bool dark() const { return dark_; }
    void set_dark(bool dark) { dark_ = dark; }
    // The page's noise slider (`gui/skin_noise`), 0..100: the grain the body preview wears,
    // the way the game's `SkinPreview::set_noise` grain its render. It is a display effect
    // and never touches the painted texels, so a save writes what was painted.
    [[nodiscard]] float noise() const { return noise_; }
    void set_noise(float amount);

    // The pointer, in framebuffer pixels, once every frame while open: the picker first,
    // then the page's own buttons, the name field and the body -- a press on it paints or
    // orbits, a held right button zooms. Escape is the HUD's, not this screen's.
    void pointer(Window& window, float px, float py);

    // The name field's keyboard: printable characters while it has focus, Backspace the
    // same. The HUD routes them here from `on_text` and the key edge path.
    void type_char(uint32_t codepoint);
    void name_backspace();
    [[nodiscard]] bool name_focused() const { return name_.focused; }

    // One frame: the page and, while LOAD's dialog is up, the gallery over it.
    void draw(UiRenderer& ui, VkExtent2D extent, float scale);

private:
    // LOAD's dialog: the dim, the panel, the five-column grid of cards, each a spinning body
    // over its name and its delete. Decoded once on open, like the game's refresh.
    static constexpr int32_t kGalleryMax = 24;
    static constexpr int32_t kGalleryColumns = 5;
    struct GallerySkin {
        char name[48] = {};
        bool from_user = false;
        farlands::skin::Image image;
        float noise = 0.0f;
    };

    // Every rect the frame draws, in framebuffer pixels, recomputed per frame because the
    // pointer hit-tests the picture on screen. The units are the game's own: the picker and
    // the preview are fixed pixels, the controls scale with `scale`.
    struct Layout {
        farlands::ui::Rect picker{};
        farlands::ui::Rect hex{};
        farlands::ui::Rect preview{};
        farlands::ui::Rect top[4] = {};
        farlands::ui::Rect name{};
        farlands::ui::Rect save{};
        farlands::ui::Rect load{};
        farlands::ui::Rect noise{};
        farlands::ui::Rect hint{};
        farlands::ui::Rect panel{};
        farlands::ui::Rect grid{};
        farlands::ui::Rect close{};
        // The body as draw_skin_body/pick_skin_body take it: `height` frames the figure the
        // way the game's fov-70 camera at distance 34 does -- 34/47.6 of the box's height.
        float body_x = 0.0f;
        float body_y = 0.0f;
        float body_h = 0.0f;
        farlands::ui::Rect cards[kGalleryMax] = {};
        farlands::ui::Rect card_names[kGalleryMax] = {};
        farlands::ui::Rect card_del[kGalleryMax] = {};
    };
    [[nodiscard]] Layout layout_of(VkExtent2D extent, float scale) const;

    // The page's own answers.
    void toggle_dark();
    void toggle_uv();
    void cycle_tool();
    void undo();
    void save();
    void open_gallery();
    void close_gallery();
    void load_skin(const char* name);
    void delete_skin(const char* name);
    void refresh_gallery();
    void gallery_pointer(Window& window, float px, float py, const Layout& layout,
                         bool pressed, bool released);
    void draw_gallery(UiRenderer& ui, const Layout& layout, float s, UiColour ink,
                      UiColour hint, const WidgetColours& colours);
    void update_noise_preview();

    // The body's camera, the game's own starting values (`skin_preview.hpp`).
    float yaw_ = -35.0f;
    float pitch_ = 14.0f;
    float dist_ = 34.0f;

    bool open_ = false;
    bool has_layout_ = false;
    // The pointer's own edges and holds, for the orbit/zoom drags the painter does not own.
    bool left_down_ = false;
    bool right_down_ = false;
    bool orbiting_ = false;
    bool zooming_ = false;
    float last_px_ = 0.0f;
    float last_py_ = 0.0f;
    bool have_pointer_ = false;
    bool undo_down_ = false;
    // The last texel a body press or drag hit, so a release off the body still ends the
    // stroke where the ray last touched, the game's `commit_stroke`.
    int32_t last_tx_ = 0;
    int32_t last_ty_ = 0;

    // The tool, the colour and the undo stack: `vk_skin_paint.hpp`'s painter over a copy of
    // the run's skin, its canvas the whole atlas because the body is the surface.
    SkinPainter painter_state_;
    // The picker's own colour, which is the painter's once it changes.
    ColourPicker picker_;
    // The body as the noise slider leaves it: a copy of the painted atlas with the grain
    // baked on for the draw, recomputed when either input moves.
    farlands::skin::Image preview_image_;
    bool preview_stale_ = true;

    // The name field: the game's LineEdit, 32 characters, "skin name" its placeholder.
    farlands::ui::TextField name_;
    char current_name_[48] = "skin";
    bool current_from_user_ = false;

    GallerySkin gallery_[kGalleryMax];
    int32_t gallery_count_ = 0;
    bool gallery_open_ = false;
    float gallery_scroll_ = 0.0f;
    // The widget states the frame's `update` calls keep: the four top rows, the save/load
    // pair, CLOSE, the name field's focus, the noise slider and the gallery's cards.
    farlands::ui::Button top_[4];
    farlands::ui::Button save_;
    farlands::ui::Button load_;
    farlands::ui::Button close_;
    farlands::ui::Slider noise_slider_;

    bool grid_ = false;
    bool dark_ = false;
    float noise_ = 0.0f;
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
