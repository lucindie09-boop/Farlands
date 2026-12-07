#ifndef FARLANDS_GODOT_BINDINGS_BLOCK_ICON_RENDERER_HPP
#define FARLANDS_GODOT_BINDINGS_BLOCK_ICON_RENDERER_HPP

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <vector>

// The isometric block icons the inventory, hotbar drags and the block maker draw,
// native (ported from scripts/block_icon_renderer.gd, now deleted). `BlockIconRenderer`
// is an autoload, so every caller reaches it at `/root/BlockIconRenderer` and the only
// thing they ask is `get_block_icon(id)`.
//
// Two numbers are load-bearing and stay as they were:
//  - ICON_SIZE is 192 because an icon is drawn into a 16-unit slot at GUI scales 1..4,
//    so the destination is 16/32/48/64 px and 192 divides every one of them exactly. A
//    size that leaves a different remainder per scale loses rows unevenly.
//  - the camera sits 300 units away from a world it never moves through. An
//    orthographic camera ignores distance for scale, but the engine takes the
//    per-fragment view vector from the camera POSITION, so a near camera gives each
//    cell of the batched grid a different specular lobe. Far away, every cell sees one
//    direction, which is the look the single-icon path had.
//
// The pre-render is batched on purpose: one viewport render and one readback for every
// icon, instead of a render and five awaited frames per block. It waits for the world's
// first draw (or three seconds, whichever comes first) because a launch's first 3D
// render pays pipeline creation the world will have paid anyway.
class BlockIconRenderer : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(BlockIconRenderer, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // A 16-unit slot at scale 1..4 lands on 16/32/48/64 px, and 192 divides all of them.
    static constexpr int32_t kIconSize = 192;
    // Seconds to wait for the world's first frame before rendering the icons anyway.
    static constexpr double kWorldWaitSeconds = 3.0;

    BlockIconRenderer() = default;

    static void _bind_methods();

    void _ready() override;

    // The cache, and nothing else: an id that is not rendered yet answers null, so the
    // caller falls back to the block's own texture rather than blocking the frame.
    godot::Ref<godot::ImageTexture> get_block_icon(int32_t block_id);
    // Starts the batched pre-render once; later calls are no-ops.
    void start_pre_render();
    void clear_cache();
    // Writes a handful of icons to `user://` for a human to look at.
    void test_render_icons();

    // Probe surface: how many icons the cache holds.
    int32_t get_icon_count() const { return static_cast<int32_t>(icons_.size()); }
    // Probe surface: whether the batch has started.
    bool is_started() const { return started_; }

private:
    // One icon's cell in the batch: its id and its mesh.
    struct IconCell {
        int32_t id = 0;
        godot::Ref<godot::ArrayMesh> mesh;
    };

    void load_block_definitions();
    void load_block_shapes();
    void setup_viewport();
    // The batch's first half: build the grid, size the viewport, ask for one frame.
    void begin_batch();
    // The batch's second half, on the engine's frame_post_draw: read the atlas back,
    // slice it, and put the viewport and camera where they were.
    void capture_batch();
    [[nodiscard]] godot::Ref<godot::ArrayMesh> build_block_mesh(const godot::Dictionary& definition);
    [[nodiscard]] godot::Ref<godot::ArrayMesh> build_shaped_mesh(const godot::String& shape);
    void apply_block_textures(const godot::Dictionary& definition, godot::MeshInstance3D* target);

    godot::SubViewport* viewport_ = nullptr;
    godot::Camera3D* camera_ = nullptr;
    godot::MeshInstance3D* block_mesh_ = nullptr;

    godot::Array block_defs_;
    godot::Dictionary block_shapes_;
    // Id -> ImageTexture. A Dictionary rather than a map keyed by int, because the
    // hologram of the whole registry is what the probe prints.
    godot::Dictionary icons_;

    bool started_ = false;
    bool batch_running_ = false;
    int32_t post_draw_count_ = 0;
    std::vector<IconCell> cells_;
    std::vector<godot::MeshInstance3D*> batch_instances_;
    int32_t batch_columns_ = 0;
    int32_t batch_rows_ = 0;
    godot::Vector2i restore_size_;
    double restore_camera_size_ = 0.0;
};

#endif // FARLANDS_GODOT_BINDINGS_BLOCK_ICON_RENDERER_HPP
