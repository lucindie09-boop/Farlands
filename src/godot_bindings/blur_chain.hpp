#ifndef FARLANDS_GODOT_BINDINGS_BLUR_CHAIN_HPP
#define FARLANDS_GODOT_BINDINGS_BLUR_CHAIN_HPP

#include <godot_cpp/classes/back_buffer_copy.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>
#include <vector>

class ShaderOverlay;

// Screen Blur's dual-Kawase chain: the five passes around the registry's entry.
//
// The registry's `blur` entry is the chain's last pass. The overlay builds it with the rest of the
// stack, it carries the two rows the Shaders page shows, and it is the pass the saved
// `blur_enabled` and the N key switch. The three downsamples and two earlier upsamples are added
// here, immediately before it in draw order, because a pass chain is not a registry kind: the
// registry describes one rect and one shader per switch, and one switch whose effect needs six
// rects is still one effect. Keeping the entry in the registry is what keeps the menu, the saved
// state and the switch unchanged.
//
// Each pass is a ColorRect with its own BackBufferCopy, the same pair the overlay's screen passes
// use. The copy is what lets the chain stack: every pass samples the frame as drawn up to where it
// sits, so the first downsample sees the frame before the blur and the last upsample is the picture
// the frame ends on. They are full-frame passes; a CanvasItem screen texture is the only copy of the
// frame a pass can read and it cannot be sampled into a half-resolution target, so the
// half-resolution pyramid's reach is reproduced in the offsets (`blur_scale` 1, 2, 4 on the way down
// and 4, 2, 1 on the way up) rather than in the render targets.
//
// Ported from scripts/blur_chain.gd with its API: the inventory, the settings menu, the Shaders
// page and the saved-settings writer reach it through `call("set_under_hud", ...)` and friends, and
// the node's name under the overlay is still `BlurChain`. It follows the registry's switch and rows
// instead of being told about them (the native overlay is the only writer of its own state and has
// no signal), which is a read of two floats and one bool a frame -- the same order of work as the
// overlay's own idle walk.
class BlurChain : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(BlurChain, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr const char* kBlurId = "blur";
    // The pass the registry builds, and its copy, under the overlay.
    static constexpr const char* kLastPassName = "blur";
    static constexpr const char* kLastCopyName = "blurBackBuffer";

    BlurChain() = default;
    ~BlurChain() override = default;

    static void _bind_methods();

    // Draw the whole chain below the HUD while the screen that asked for it is up: the copies then
    // capture the world without the HUD art, and the hotbar, the inventory and every other panel
    // stay crisp over the blur. `-1` is the world pass's own depth and every blur pass is later in
    // the tree, so the blur still draws over the world.
    void set_under_hud(bool on);
    // A screen is about to set the Screen Blur numbers to its panel's: remember the player's own
    // first, so a save taken while the panel is up still writes those.
    void begin_panel_blur(double panel_amount, double panel_radius);
    void end_panel_blur();
    // A press on the Screen Blur switch while a screen holds the pass is the player's own choice.
    void note_player_switch(bool on);
    // What the player set, in the registry's own keys.
    [[nodiscard]] godot::Dictionary player_blur_state() const;

    void _ready() override;
    void _process(double delta) override;

private:
    void build();
    void sync();
    void push(double amount, double radius);
    void show_passes(bool on);

    ShaderOverlay* overlay_ = nullptr;
    std::vector<godot::ColorRect*> rects_;
    std::vector<godot::BackBufferCopy*> copies_;
    std::vector<godot::Ref<godot::ShaderMaterial>> materials_;
    godot::Ref<godot::ShaderMaterial> last_material_;
    godot::ColorRect* last_rect_ = nullptr;
    godot::BackBufferCopy* last_copy_ = nullptr;
    int32_t pass_z_ = 0;
    bool built_ = false;
    // True so the first sync always applies the switch: the rects and copies are created drawing,
    // and a blur that starts off has to be hidden once.
    bool on_ = true;
    double amount_ = -1.0;
    double radius_ = -1.0;

    // The entry's own state while a screen has borrowed the pass: the menu and the inventory set
    // the Screen Blur numbers to their panel's while they are up, and a settings save that ran then
    // wrote the panel's numbers into the player's own Screen Blur.
    int32_t hold_depth_ = 0;
    bool held_enabled_ = false;
    double held_amount_ = 0.0;
    double held_radius_ = 0.0;
    // What the borrowing screen set the pass to, so its numbers can be told apart from the
    // player's, and the switch they pressed while it was up: -1 untouched, 0 off, 1 on.
    double panel_amount_ = 0.0;
    double panel_radius_ = 0.0;
    int32_t player_switch_ = -1;
};

#endif // FARLANDS_GODOT_BINDINGS_BLUR_CHAIN_HPP
