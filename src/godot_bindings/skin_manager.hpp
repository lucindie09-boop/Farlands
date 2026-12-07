#ifndef FARLANDS_GODOT_BINDINGS_SKIN_MANAGER_HPP
#define FARLANDS_GODOT_BINDINGS_SKIN_MANAGER_HPP

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <cstdint>

// Owns the current player skin for the whole session: one 64x64 atlas that the
// skin-maker preview and the in-game player model both point their albedo at, so
// a paint edit updates both live.
//
// The working skin is persisted to user://current_skin.png (debounced) so edits
// survive a game restart, and the named SAVE/LOAD buttons work the same way on
// explicit files.
//
// Ported from scripts/skin_manager.gd, and the API is that script's: every call
// site in the extension reaches these methods through `call("set_pixel", ...)`
// and friends, and four nodes look the manager up BY NAME at /root/SkinManager
// (skin_preview, player_model_skin, viewmodel_arm, block_preview's sibling), so
// the node name, the method names, the argument shapes and the property names
// (`image`, `texture`, `noise_severity`, `noise_base`) are unchanged.
//
// Three invariants came over whole and are the reason the code reads the way it
// does:
//   * ONE persistent ImageTexture, updated through update() -- every model's
//     albedo points at that object forever, so a second texture would leave every
//     model but the last reader wearing a stale picture;
//   * noise is only ever redrawn from the CLEAN base snapshot, taken on the first
//     positive severity, so dragging the slider back and forth cannot compound
//     the grain;
//   * while the grain is active the clean base mirrors every pixel edit, or the
//     next redraw silently discards the stroke.
//
// It is a lazy autoload: ToolLoader::ensure_lazy_autoloads() creates it behind
// the title, which is why nothing here may assume it exists during boot.
class SkinManager : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(SkinManager, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The atlas is 64x64: the player skin's own layout, and the size the noise
    // field and every UV-space fill are measured in.
    static constexpr int32_t kAtlasDim = 64;
    // The grain slider's ceiling, as a share of full luminance swing. The
    // settings gallery bakes its cards with the same number.
    static constexpr double kMaxGrain = 0.35;
    // Fixed, so a given skin always gets the same grain pattern -- and the
    // settings gallery's cards match the maker's byte for byte.
    static constexpr int64_t kNoiseSeed = 20240829;
    // How long after the last edit the working skin reaches the disk. A stroke is
    // many set_pixel calls and each one would otherwise be a PNG encode.
    static constexpr double kSaveSeconds = 0.5;

    // The factory skin, and where the session's working copy lives.
    static constexpr const char* kDefaultSkinPath = "res://assets/textures/skin.png";
    static constexpr const char* kCurrentSkinPath = "user://current_skin.png";
    // Restart-recovery snapshot of the clean pre-noise skin: while noise is
    // active the reversibility base is kept on disk so the slider can still undo
    // it in a fresh game session (the working image itself is saved noisy).
    static constexpr const char* kNoiseBasePath = "user://skin_noise_base.png";

    SkinManager();
    ~SkinManager() override = default;

    static void _bind_methods();

    // The one texture every model's albedo points at, and the image behind it.
    [[nodiscard]] godot::Ref<godot::ImageTexture> get_texture() const { return texture_; }
    [[nodiscard]] godot::Ref<godot::Image> get_image() const { return image_; }

    // The clean (noise-free) image for saving: the base while the grain is
    // active, otherwise the working image. Both are duplicates, so a caller may
    // write into what it gets back.
    [[nodiscard]] godot::Ref<godot::Image> get_clean_image() const;

    // Forget the reversibility base and return the slider to 0 (a clean skin was
    // just loaded, so there is nothing to revert to).
    void reset_noise_base();

    // Apply a whole new skin (named load or factory default). The input is
    // duplicated, so later external mutations cannot corrupt the shared copy.
    void set_from_image(const godot::Ref<godot::Image>& img);

    // Paint one texel. Answers true when the pixel actually changed, because a
    // caller records an undo stroke from exactly the changes.
    bool set_pixel(int32_t px, int32_t py, const godot::Color& color);

    // Bulk fill the axis-aligned texel rectangle between `lo` and `hi` (the two
    // UV corners, a min/max pair) with one colour and a single texture update
    // (the box-fill tool). Texels are picked by CENTRE position so clamping the
    // rect to a face boundary never bleeds a column into the neighbouring island.
    void fill_uv_rect(const godot::Vector2& lo, const godot::Vector2& hi, const godot::Color& color);

    // Replace the working image with `base` plus grayscale grain from
    // `noise_map` at `amount` (0..~1). One texture update for the whole atlas.
    void apply_gray_noise(const godot::Ref<godot::Image>& base, const godot::Ref<godot::Image>& noise_map,
                          double amount);

    // Live noise severity, 0..100. The effect always redraws from the clean base
    // snapshot taken on the first positive value, so repeated slider changes
    // never compound. Going (or restarting) to 0 restores the base and forgets
    // it.
    void set_noise(double severity);

    [[nodiscard]] double get_noise_severity() const { return noise_severity_; }
    [[nodiscard]] godot::Ref<godot::Image> get_noise_base() const { return noise_base_; }

    void _ready() override;
    void _exit_tree() override;

private:
    // The one place an image reaches the texture: a first call builds the
    // persistent texture, every later one updates it in place.
    void set_image_internal(const godot::Ref<godot::Image>& img);
    [[nodiscard]] godot::Ref<godot::Image> default_image() const;
    [[nodiscard]] godot::Ref<godot::Image> load_noise_base() const;
    [[nodiscard]] godot::Ref<godot::Image> make_noise_map() const;
    // Write the clean base to the working image under the active severity.
    void redraw_noise(double severity);
    void schedule_save();
    void save_current();

    godot::Ref<godot::Image> image_;
    // A single persistent texture: every model's albedo points at this object
    // forever, so ALL image swaps go through update() and never leave a stale
    // texture behind.
    godot::Ref<godot::ImageTexture> texture_;

    // Active noise severity (0..100) plus the clean base it reverts to. These
    // live HERE (not in the skin-maker page) because the settings page is
    // rebuilt every time the menu opens: this node survives rebuilds, so the
    // value and the reversibility snapshot follow the texture around the UI.
    double noise_severity_ = 0.0;
    godot::Ref<godot::Image> noise_base_;
    godot::Ref<godot::Image> noise_map_;

    // The debounced save, made on first use: a manager that never paints costs no
    // timer.
    godot::Timer* save_timer_ = nullptr;
};

#endif // FARLANDS_GODOT_BINDINGS_SKIN_MANAGER_HPP
