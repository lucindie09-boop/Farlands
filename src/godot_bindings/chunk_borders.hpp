#ifndef FARLANDS_GODOT_BINDINGS_CHUNK_BORDERS_HPP
#define FARLANDS_GODOT_BINDINGS_CHUNK_BORDERS_HPP

#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/vector3i.hpp>

#include <cstdint>

// The chunk grid, drawn in world space as lines: the chunk columns' boundaries as verticals,
// plus the floor and ceiling of the chunk slice the player stands in.
//
// Ported from scripts/chunk_borders.gd, which was deleted once the port was proven. The script's
// two decisions are kept because they are the whole point of the overlay: the lines are drawn with
// depth testing OFF (a border buried in rock answers nothing), and the geometry is rebuilt only
// when the player's CHUNK changes, because a world-anchored grid cannot move while the player walks
// inside one chunk. The player's own chunk is drawn in a brighter colour.
class ChunkBorders : public godot::Node {
    GDCLASS(ChunkBorders, godot::Node)

public:
    // The debug key's action, bound to B; the overlay only takes it with F3 held.
    static constexpr const char* kToggleAction = "toggle_chunk_borders";
    // Chunks drawn each way from the player's own: 2 gives a 5x5 chunk grid.
    static constexpr int32_t kRadiusChunks = 2;
    // How far above and below the player's chunk slice the verticals run.
    static constexpr double kVerticalSpan = 64.0;

    ChunkBorders() = default;
    ~ChunkBorders() override = default;

    static void _bind_methods();

    void _ready() override;
    void _unhandled_input(const godot::Ref<godot::InputEvent>& event) override;
    void _process(double delta) override;

    // Toggle from code as well as from the key (the probe drives this).
    void set_enabled(bool on);
    [[nodiscard]] bool is_enabled() const { return enabled_; }
    // The chunk the overlay is (or would be) centred on, in chunk coordinates.
    [[nodiscard]] godot::Vector3i get_built_chunk() const { return built_chunk_; }
    [[nodiscard]] godot::MeshInstance3D* get_mesh_instance() { return instance(); }
    // The grid's own cell size: the engine's CHUNK (a test build is `scons CHUNK=16`).
    [[nodiscard]] int32_t get_chunk_size() const { return chunk_size_; }

private:
    void build(const godot::Vector3i& chunk);
    void square(int32_t cx, int32_t plane_y, int32_t cz, const godot::Color& color);
    void line(const godot::Vector3& a, const godot::Vector3& b, const godot::Color& color);
    void ensure_instance();
    void apply_material();
    // The drawn node, resolved from its instance ID: a scene reload frees the instance while this
    // binding lives on, and a raw pointer to a freed node is a use-after-free, not a miss.
    [[nodiscard]] godot::MeshInstance3D* instance();
    [[nodiscard]] godot::Node3D* player() const;
    [[nodiscard]] godot::Vector3i chunk_of(const godot::Vector3& at) const;

    bool enabled_ = false;
    // Chunk dimensions, read from the engine in `_ready` rather than copied: a grid drawn at the
    // wrong size is the one thing this helper exists not to be.
    int32_t chunk_size_ = 32;
    godot::Ref<godot::ImmediateMesh> mesh_;
    uint64_t mesh_id_ = 0;
    godot::Ref<godot::StandardMaterial3D> material_;
    // An impossible chunk, so the first build always happens.
    godot::Vector3i built_chunk_ = godot::Vector3i(0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF);
};

#endif // FARLANDS_GODOT_BINDINGS_CHUNK_BORDERS_HPP
