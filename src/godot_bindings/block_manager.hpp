#ifndef FARLANDS_GODOT_BINDINGS_BLOCK_MANAGER_HPP
#define FARLANDS_GODOT_BINDINGS_BLOCK_MANAGER_HPP

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <cstdint>

// Manages the block texture for the block-maker tool. It mirrors SkinManager
// deliberately -- the block maker has to behave identically to the skin maker --
// so this class is that class at 16x16 instead of 64x64: one persistent
// ImageTexture every cube's albedo points at, debounced saves to
// user://current_block.png, and a reversible grayscale-noise slider.
//
// Ported from scripts/block_manager.gd. BlockPreview looks the manager up BY NAME
// at /root/BlockManager and paints through `call("set_pixel", ...)` /
// `call("fill_uv_rect", ...)`, so the node name, the method names, the argument
// shapes and the property names (`image`, `texture`, `noise_severity`,
// `noise_base`) are unchanged.
//
// The two differences from SkinManager are the ones the script had:
//   * a 16x16 atlas, and a saved image of any other size is resized onto 16x16
//     with NEAREST interpolation at load (a block texture is pixels, not a
//     filtered picture);
//   * `fill_rect` takes integer texels rather than a UV box -- the block maker's
//     box tool works on the whole face, not on a UV island -- and, as in the
//     script, it does NOT mirror the fill into the noise base.
//
// It is a lazy autoload: ToolLoader::ensure_lazy_autoloads() creates it behind
// the title, which is why nothing here may assume it exists during boot.
class BlockManager : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(BlockManager, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // A single 16x16 texture for all faces: a block is one square of art, and
    // the noise field and the UV fills are measured in this size.
    static constexpr int32_t kAtlasWidth = 16;
    static constexpr int32_t kAtlasHeight = 16;
    // The same grain ceiling and seed as SkinManager, so a card's grain matches
    // the maker's.
    static constexpr double kMaxGrain = 0.35;
    static constexpr int64_t kNoiseSeed = 20240829;
    static constexpr double kSaveSeconds = 0.5;

    // The factory texture, and where the session's working copy lives.
    static constexpr const char* kDefaultBlockPath = "res://assets/textures/blocks/stone.png";
    static constexpr const char* kCurrentBlockPath = "user://current_block.png";
    // Restart-recovery snapshot of the clean pre-noise texture, for the same
    // reason as SkinManager's.
    static constexpr const char* kNoiseBasePath = "user://block_noise_base.png";

    BlockManager();
    ~BlockManager() override = default;

    static void _bind_methods();

    // The one texture every cube's albedo points at, and the image behind it.
    [[nodiscard]] godot::Ref<godot::ImageTexture> get_texture() const { return texture_; }
    [[nodiscard]] godot::Ref<godot::Image> get_image() const { return image_; }

    // The clean (noise-free) image for saving: the base while the grain is
    // active, otherwise the working image. Both are duplicates.
    [[nodiscard]] godot::Ref<godot::Image> get_clean_image() const;

    // Forget the reversibility base and return the slider to 0.
    void reset_noise_base();

    // Apply a whole new texture (named load or factory default). The input is
    // duplicated, so later external mutations cannot corrupt the shared copy.
    void set_from_image(const godot::Ref<godot::Image>& img);

    // Paint one texel. Answers true when the pixel actually changed.
    bool set_pixel(int32_t px, int32_t py, const godot::Color& color);

    // Bulk fill an inclusive texel rectangle, one texture update. The block
    // maker's box tool. Deliberately does not touch the noise base (the script
    // did not either: a box fill under the grain is read back from the base on
    // the next redraw).
    void fill_rect(int32_t x0, int32_t y0, int32_t x1, int32_t y1, const godot::Color& color);

    // Bulk fill the axis-aligned texel rectangle between `lo` and `hi` (the two
    // UV corners), texels picked by CENTRE position so clamping to a face
    // boundary never bleeds a neighbouring texel. Mirrors into the noise base
    // while the grain is active.
    void fill_uv_rect(const godot::Vector2& lo, const godot::Vector2& hi, const godot::Color& color);

    // Replace the working image with `base` plus grayscale grain from
    // `noise_map` at `amount` (0..~1), in one texture update for the whole map.
    void apply_gray_noise(const godot::Ref<godot::Image>& base, const godot::Ref<godot::Image>& noise_map,
                          double amount);

    // Live noise severity, 0..100, always redrawn from the clean base.
    void set_noise(double severity);

    [[nodiscard]] double get_noise_severity() const { return noise_severity_; }
    [[nodiscard]] godot::Ref<godot::Image> get_noise_base() const { return noise_base_; }

    void _ready() override;
    void _exit_tree() override;

private:
    void set_image_internal(const godot::Ref<godot::Image>& img);
    // The session's saved block, resized onto 16x16 when it is not already that
    // size. Null when there is no saved texture.
    [[nodiscard]] godot::Ref<godot::Image> load_current_image() const;
    [[nodiscard]] godot::Ref<godot::Image> default_image() const;
    [[nodiscard]] godot::Ref<godot::Image> load_noise_base() const;
    [[nodiscard]] godot::Ref<godot::Image> make_noise_map() const;
    void redraw_noise(double severity);
    void schedule_save();
    void save_current();

    godot::Ref<godot::Image> image_;
    // A single persistent texture: every cube's albedo points at this object
    // forever, so ALL image swaps go through update().
    godot::Ref<godot::ImageTexture> texture_;

    // Active noise severity (0..100) plus the clean base it reverts to, held
    // here because the settings page is rebuilt every time the menu opens.
    double noise_severity_ = 0.0;
    godot::Ref<godot::Image> noise_base_;
    godot::Ref<godot::Image> noise_map_;

    godot::Timer* save_timer_ = nullptr;
};

#endif // FARLANDS_GODOT_BINDINGS_BLOCK_MANAGER_HPP
