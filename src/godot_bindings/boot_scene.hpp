#ifndef FARLANDS_GODOT_BINDINGS_BOOT_SCENE_HPP
#define FARLANDS_GODOT_BINDINGS_BOOT_SCENE_HPP

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>

namespace godot {
class Node;
}  // namespace godot

// The first scene of a launch: an empty stage for the title screen. Replaces
// scripts/boot_scene.gd.
//
// The title is drawn by the `MenuLayer` autoload and needs the world only to sit
// over one, so the game boots here and loads Main.tscn on a thread behind the
// menu instead of in front of it. When the world lands it is added to the root
// and made the current scene — the single fact MenuLayer watches — so the title
// never changes and the world simply arrives behind it.
//
// The script's `await get_tree().process_frame` steps are a phase counter here:
// the work each one defers still lands on the frame after the previous one, which
// is what puts it behind the title rather than in front of it.
class BootScene : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(BootScene, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr const char* kWorldScene = "res://Main.tscn";
    static constexpr const char* kGoblinMesh = "res://assets/models/Goblin.obj";
    static constexpr const char* kGoblinTexture = "res://assets/models/Goblin.png";

    BootScene() = default;
    ~BootScene() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;

    bool is_loading() const { return loading_; }
    int32_t get_phase() const { return phase_; }

private:
    // `SkinManager` and `BlockManager` are no longer autoloads (their script parse
    // and their PNG reads sat in the engine's boot for two nodes the title never
    // reads). Wait out the title's own frame first, so the cost lands behind it.
    void warm_deferred_autoloads();
    void warm_goblin(godot::Node* world);
    void ensure_lazy_autoloads();

    bool loading_ = false;
    // The world between its phases: the frame it was added on and the frame the
    // goblin warms on are different frames, which is the whole point.
    godot::Node* pending_world_ = nullptr;
    // 0 = nothing queued, 1 = waiting out the title's two frames for the
    // deferred autoloads, 2 = the world is in and the goblin warms next frame,
    // 3 = the goblin is warming, 4 = free the stage next frame.
    int32_t phase_ = 0;
    int32_t warm_frames_ = 0;
};

#endif  // FARLANDS_GODOT_BINDINGS_BOOT_SCENE_HPP
