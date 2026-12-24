#ifndef FARLANDS_VK_UI_HPP
#define FARLANDS_VK_UI_HPP

// -----------------------------------------------------------------------------
// V1's 2D renderer: every quad of a frame in one buffer and one draw call.
//
// This is the surface the HUD, the inventory, the menus and the chat stand on, so it
// is written as a batcher and nothing more: the caller converts its own layout into
// quads, and this moves them. Three kinds of quad, which is what those screens are
// made of:
//   * a solid rectangle (slot backgrounds, panel fills, the selection tint);
//   * a piece of the block texture array (an item's icon, painted with the atlas the
//     world already sampled, so an icon is the block's own art at layer L);
//   * a glyph of the font atlas (see vk_ui_font.hpp).
//
// Pixels, y down from the top left, because that is how the game's UI numbers read
// (`src/ui/inventory_layout.hpp` measures the atlas in texture units with y down).
//
// The pipeline is one set at 1 for the two UI images (the interface atlas and the
// font) and set 0 for the block array the icons come from, so a HUD quad and an item
// icon are in the same batch and the same draw.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/ui/vk_ui_font.hpp"
#include "src/client/ui/vk_ui_image.hpp"

#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class Context;

namespace detail {

// What a quad is painted with.
enum class UiMode : uint8_t {
    kSolid = 0,   // the colour alone
    kBlock = 1,   // the block array at `layer`
    kGui = 2,     // the hotbar strip
    kFont = 3,    // the font atlas, as coverage
    kPanel = 4,   // the inventory screen's atlas
    kLit = 5,     // the block array at `layer`, lit: red is gain / 2, green is sheen * 8
    kChecker = 6, // the transparency checker, drawn as a pattern: `layer` is its cell in pixels
    kMask = 7,    // a tint clipped to the gui image's own coverage, for a hover's white wash
    kGuiTint = 8, // the gui image times a factor over 1: rgb is factor/56 per byte, a opacity
    kWheel = 9,   // the colour wheel's disc: rgb is the v=1 hue/sat field; `layer` is the
                  // value on a /255 byte scale, the colour's alpha the opacity
};

struct UiVertex {
    float x;
    float y;
    float u;
    float v;
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
    uint8_t layer;
    uint8_t mode;
    uint8_t pad0;
    uint8_t pad1;
};

// A colour, premultiplied nowhere: straight alpha, which is what the blend state is.
struct UiColour {
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};

class UiRenderer {
public:
    // `block_layout` is set 0 (the world's texture array, for icons), `shader_dir`
    // holds ui.vert.spv and ui.frag.spv. The font is built here, so a caller needs
    // no separate font step.
    bool create(Context& context, VkDescriptorSetLayout block_layout, const char* shader_dir);
    void destroy();

    // Starts a frame: the screen size the pixels are measured in, and the capacity the
    // batch keeps between frames.
    void begin(VkExtent2D extent);

    // The three kinds of quad. All in pixels; `w`/`h` may be negative for a flipped
    // quad, which the inventory's dragged icon uses.
    void add_rect(float x, float y, float w, float h, UiColour colour);
    // The checker a see-through colour shows through, as one quad: the shader draws the pattern
    // from the pixel position, so a row's checker is one quad and not one per cell.
    void add_checker(float x, float y, float w, float h, float cell);
    void add_gui(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                 UiColour colour);
    // The same piece of the gui atlas, but only its coverage: the colour is drawn where the texel
    // is opaque. A hover's white wash is the button art's own shape, not the rectangle round it
    // (the game's hover is a modulate on the texture, so its corners are the art's).
    void add_gui_mask(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                      UiColour colour);
    // The gui image times a factor that can pass 1 (`UiMode::kGuiTint`): the title rows'
    // per-row hover, which is the game's button modulate -- target over the art's own fill,
    // and several of those run past a plain colour's 1.0. `colour`'s rgb bytes are the
    // factor on a /56 scale (up to ~4.5), its alpha the opacity.
    void add_gui_tint(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                      UiColour colour);
    // A piece of the inventory screen's atlas (`assets/textures/gui/inventory.png`),
    // which holds the panel, its slots and the crafting boxes.
    void add_panel(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                   UiColour colour);
    // The VHS colour wheel's disc, `size` pixels square: `v` is the picker's value (0..1,
    // carried on the layer byte), `colour.a` the opacity. Corners outside the disc are
    // transparent in the wheel's own texture.
    void add_wheel(float x, float y, float size, float v, UiColour colour);
    void add_block_icon(float x, float y, float size, uint8_t layer, UiColour colour);
    // One face of a 3D icon: four corners, clockwise on screen from the texture's top left, lit
    // in linear light as `albedo * gain + sheen` (`gain` below 2, `sheen` below 0.125).
    void add_lit_face(const float (&corners)[4][2], uint8_t layer, float gain, float sheen,
                      uint8_t alpha);
    // One heart of the health row, `state` in `farlands::ui::vitals::Heart`'s order (0 empty,
    // 1 half, 2 full), and one bubble of the breath row. Both are the game's own 9x9 art, which
    // the atlas put beside the hotbar strip.
    void add_heart(float x, float y, float size, int32_t state);
    // The hotbar strip itself: its own place in the atlas, which is no longer the whole image now
    // that the hearts and the bubble sit beside it.
    void add_hotbar(float x, float y, float width, float height);
    void add_bubble(float x, float y, float size, bool filled);
    // One line of text with its top left at (x, y), at `scale` times the atlas's own
    // size. Returns the width it used.
    int32_t add_text(float x, float y, const std::string& text, UiColour colour, float scale);

    // A filled quad with four arbitrary corners in the order top-left, top-right, bottom-right,
    // bottom-left. For the shapes a rectangle cannot make: the title's tapered steel rule.
    void add_solid_quad(const float (&corners)[4][2], UiColour colour);
    // A filled polygon as a triangle fan, `xy` pairs in order -- the title rule's rim is one
    // hexagon, which no four-cornered quad can be.
    void add_solid_polygon(const float* xy, int32_t count, UiColour colour);
    // The same quad with a colour at each corner, interpolated across it: one band of a
    // shader's falloff is this, its two edges at their own alphas rather than a step between
    // them (`vk_hud_inventory_effects.cpp`).
    void add_solid_quad_colours(const float (&corners)[4][2], const UiColour (&colours)[4]);

    // A block icon with the same four arbitrary corners, so a caller with an angle can turn it:
    // the thrown stack's spin (`ui/icon_throw.hpp`). The icon's whole square is the uv, one
    // corner a corner, in `add_solid_quad`'s order.
    void add_icon_quad(const float (&corners)[4][2], uint8_t layer, UiColour colour);

    // The pane's two edges, both halves of the game's treatment (`settings_menu_frame.cpp`,
    // `pane_fade_texture`): a quad is cut at `top` and `bottom`, so nothing stands outside the
    // pane, and its alpha is scaled by the band's smoothstep from 0 on the edge to 1 `depth`
    // pixels inside it, so a row scrolling out thins away instead of stopping at a line. Set it
    // around the page's content and clear it after, so the title, the rail, the search, the
    // scrollbar and the footer stay outside it.
    void set_pane_fade(float top, float bottom, float depth);
    void clear_pane_fade();

    // Records the batch. Called last in the frame: the UI is over everything.
    void draw(VkCommandBuffer cmd, VkDescriptorSet block_set);

    [[nodiscard]] uint32_t quad_count() const { return quad_count_; }
    [[nodiscard]] VkDescriptorSet descriptor_set() const { return set_; }
    [[nodiscard]] bool font_ready() const { return font_.valid; }
    [[nodiscard]] const FontAtlas& font() const { return font_; }
    // The two nine-slice images of the gui atlas: the settings panel (`effect_background.png`) and
    // a square button (`button_square.png`), each with the cap its corners keep in atlas units.
    // An image the run could not load comes back with a zero-size sprite, so a caller can fall
    // back to rectangles instead of sampling the wrong texels.
    [[nodiscard]] const GuiSlice& art_panel() const { return art_panel_; }
    [[nodiscard]] const GuiSlice& art_button() const { return art_button_; }
    // The game's widget art: the row button and the slider's track (nine-sliced), the slider's
    // handle, and the three icon buttons (`undo_button.png`, `export_button.png`,
    // `import_button.png`), each a whole 20 x 20 sprite stretched to its square.
    [[nodiscard]] const GuiSlice& art_row_button() const { return art_row_button_; }
    [[nodiscard]] const GuiSlice& art_slider_track() const { return art_slider_track_; }
    // The title rows' own art: the game's 200 x 40 `test_menu_button.png`, which is not the
    // settings screens' 200 x 20 `button.png`.
    [[nodiscard]] const GuiSprite& art_title_button() const { return art_title_button_; }
    [[nodiscard]] const GuiSprite& art_slider_handle() const { return art_slider_handle_; }
    [[nodiscard]] const GuiSprite& art_undo() const { return art_undo_; }
    [[nodiscard]] const GuiSprite& art_export() const { return art_export_; }
    [[nodiscard]] const GuiSprite& art_import() const { return art_import_; }
    // `settings_button.png`: the square a shader's row carries to open that shader's own page.
    [[nodiscard]] const GuiSprite& art_settings() const { return art_settings_; }
    // The crafting table's panel, and the game's recoloured slot crops.
    [[nodiscard]] const GuiSprite& art_table() const { return art_table_; }
    [[nodiscard]] const GuiSlice& art_tooltip() const { return art_tooltip_; }
    [[nodiscard]] const GuiSprite& art_slot_selected() const { return art_slot_selected_; }
    [[nodiscard]] const GuiSprite& art_slot_hover() const { return art_slot_hover_; }
    [[nodiscard]] const GuiSprite& art_craft_hover() const { return art_craft_hover_; }
    [[nodiscard]] const GuiSprite& art_out_hover() const { return art_out_hover_; }
    [[nodiscard]] const GuiSprite& art_card_button() const { return art_card_button_; }
    [[nodiscard]] const GuiSprite& art_close_button() const { return art_close_button_; }

private:
    // create()'s two halves, each in its own file (vk_ui_device_images.cpp and
    // vk_ui_device_pipeline.cpp): the images and their descriptor set, then the pipeline.
    bool upload_interface_images(Context& context);
    bool create_pipeline(Context& context, VkDescriptorSetLayout block_layout,
                         const char* shader_dir);
    void push_quad(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                   UiColour colour, UiMode mode, uint8_t layer);
    // One quad, uncut: what `push_quad` falls back to outside the pane's edges.
    void push_quad_raw(float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                       UiColour colour, UiMode mode, uint8_t layer);
    // The band's own value at a row of pixels: 1 with no band set.
    [[nodiscard]] float fade_at(float y) const;
    // Scales the alpha of the six vertices from `first` by the band at each one's own y.
    void fade_quads(std::size_t first);
    // One quad at four given corners with a colour at each, faded by the band: the piece of a
    // shape that `add_solid_quad_colours` hands in.
    void push_colour_quad(const float (&corners)[4][2], const UiColour (&colours)[4]);

    Context* context_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    // The font's own sampler: linear, because a line of text is drawn at sizes the fixed raster
    // is not (see `vk_ui_device.cpp`).
    VkSampler font_sampler_ = VK_NULL_HANDLE;
    VkImageView gui_view_ = VK_NULL_HANDLE;
    VkImage gui_image_ = VK_NULL_HANDLE;
    VmaAllocation gui_allocation_ = VK_NULL_HANDLE;
    VkImageView font_view_ = VK_NULL_HANDLE;
    VkImage font_image_ = VK_NULL_HANDLE;
    VmaAllocation font_allocation_ = VK_NULL_HANDLE;
    VkImageView panel_view_ = VK_NULL_HANDLE;
    // The colour wheel: generated once at create() from ui/colour_wheel.hpp's own math,
    // sampled linearly because a hue ramp wants the blend a NEAREST tap would band.
    VkSampler wheel_sampler_ = VK_NULL_HANDLE;
    VkImageView wheel_view_ = VK_NULL_HANDLE;
    VkImage wheel_image_ = VK_NULL_HANDLE;
    VmaAllocation wheel_allocation_ = VK_NULL_HANDLE;
    // The atlas's own sprites: the hearts (empty, half, full) and the bubble, in atlas units.
    GuiSprite hotbar_;
    std::array<GuiSprite, 3> heart_{};
    GuiSprite bubble_;
    GuiSlice art_panel_;
    GuiSlice art_button_;
    GuiSlice art_row_button_;
    GuiSlice art_slider_track_;
    GuiSprite art_title_button_;
    GuiSprite art_slider_handle_;
    GuiSprite art_undo_;
    GuiSprite art_export_;
    GuiSprite art_import_;
    GuiSprite art_settings_;
    GuiSprite art_table_;
    GuiSlice art_tooltip_;
    GuiSprite art_slot_selected_;
    GuiSprite art_slot_hover_;
    GuiSprite art_craft_hover_;
    GuiSprite art_out_hover_;
    GuiSprite art_card_button_;
    GuiSprite art_close_button_;
    VkImage panel_image_ = VK_NULL_HANDLE;
    VmaAllocation panel_allocation_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    // One vertex buffer a frame slot: the batch is host-written every frame, and a
    // slot's previous use is fenced two frames back (vk_context.hpp's `frame_slot`).
    VkBuffer vertex_buffer_[Context::kFrameSlots] = {};
    VmaAllocation vertex_allocation_[Context::kFrameSlots] = {};
    void* mapped_[Context::kFrameSlots] = {};
    uint32_t capacity_ = 0;  // quads
    std::vector<UiVertex> vertices_;
    uint32_t quad_count_ = 0;
    float extent_width_ = 0.0f;
    float extent_height_ = 0.0f;
    // The pane's edges, in pixels; `clip_on_` false is no cut and a depth of 0 is no band.
    float clip_top_ = 0.0f;
    float clip_bottom_ = 0.0f;
    bool clip_on_ = false;
    float fade_top_ = 0.0f;
    float fade_bottom_ = 0.0f;
    float fade_depth_ = 0.0f;
    FontAtlas font_;
};

// The interface atlas: one PNG on disk, decoded with the same reader the block art
// uses (`decode_image_rgba8`, src/client/render/vk_texture_sources.hpp).
[[nodiscard]] bool load_ui_image(const char* path, UiImage& out);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_UI_HPP
