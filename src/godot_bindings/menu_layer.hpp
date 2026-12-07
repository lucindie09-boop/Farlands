#ifndef FARLANDS_GODOT_BINDINGS_MENU_LAYER_HPP
#define FARLANDS_GODOT_BINDINGS_MENU_LAYER_HPP

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/variant.hpp>

namespace godot {
class Node;
}  // namespace godot

class TitleScreen;
class UIBlockCurtain;

// The title screen and the transition, in one autoload that owns their state.
// Replaces scripts/menu_layer.gd.
//
// Why an autoload rather than a node in Main.tscn: the probe suite instantiates
// Main.tscn directly and drives the player, and a title screen living inside that
// scene would freeze every one of those probes. This layer only arms itself when
// `SceneTree.current_scene` is the scene — that is, when the game booted normally.
//
// Why it reuses `PlayerController::set_settings_open`: that flag is already the one
// gate every system respects (input, mouse capture, the block outline, the
// crosshair, the compass, the interaction door). A second "menu is open" flag
// would be one a future system could forget, and the failure would be a player who
// can break blocks through the title screen.
//
// The transition is the script's two `await`s as one-shot signal connections: the
// curtain says `covered`, the layer releases the player and asks for the reveal;
// the curtain says `revealed` and the layer stops being busy.
class MenuLayer : public godot::CanvasLayer {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(MenuLayer, godot::CanvasLayer)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr const char* kMetaPath = "user://chunks/world.meta";
    static constexpr double kDriftRadPerSec = 0.035;
    static constexpr uint32_t kWorldMagic = 0x574F524C;

    MenuLayer() = default;
    ~MenuLayer() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;

    // Find the scene this layer belongs to. Anything that is not the running game
    // — a probe's hand-made fixture, the editor — is left alone.
    void try_boot();
    void open_title();

    void on_start();
    void on_settings();
    void on_quit();

    // The transition's two halves, connected one-shot to the curtain's signals.
    void on_covered();
    void on_revealed();

    void show_title();
    void hide_hud();
    void restore_hud();
    void release();
    void ensure_curtain();

    // The saves this install has, for the world list, and the seed of the world
    // that is running now (null when the file is not there yet).
    godot::Array worlds();
    godot::Variant current_seed();

    bool is_open() const { return open_; }
    bool is_busy() const { return busy_; }

    // The probe's view of the layer, under the script's own field names.
    TitleScreen* get_title() const { return title_; }
    UIBlockCurtain* get_curtain() const { return curtain_; }
    godot::Node* get_settings_menu() const { return settings_menu_; }

private:
    void bind_world();

    TitleScreen* title_ = nullptr;
    UIBlockCurtain* curtain_ = nullptr;
    godot::Node* player_ = nullptr;
    godot::Node* chunk_manager_ = nullptr;
    godot::Node* settings_menu_ = nullptr;
    godot::Node* hud_ = nullptr;
    godot::Dictionary hidden_;
    bool open_ = false;
    bool booted_ = false;
    bool title_up_ = false;
    bool start_pending_ = false;
    bool busy_ = false;
    // Whether a world existed BEFORE this launch: the world behind the title is
    // already running, so by the time the title is up the file always exists.
    bool had_world_ = false;
};

#endif  // FARLANDS_GODOT_BINDINGS_MENU_LAYER_HPP
