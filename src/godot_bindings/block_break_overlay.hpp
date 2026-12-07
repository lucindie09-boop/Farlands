#ifndef FARLANDS_GODOT_BINDINGS_BLOCK_BREAK_OVERLAY_HPP
#define FARLANDS_GODOT_BINDINGS_BLOCK_BREAK_OVERLAY_HPP

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/vector3i.hpp>

#include <cstdint>
#include <vector>

class PlayerController;

namespace VoxelEngine {
class ChunkManager;
} // namespace VoxelEngine

// The ten-stage crack overlay on the block being mined, native. Replaces
// scripts/block_break_overlay.gd.
//
// It draws one cube per SELECTION BOX of the block's resolved shape — the same boxes the
// outline and the collision use — so what cracks is exactly what the player sees and can
// hit; a single cube over the cell hung in the air over a slab's missing half. The boxes
// are resolved against the world rather than read from the block alone, because a fence
// post inside a run has arms: the set can change without the block id changing. They are
// compared each frame and the parts rebuilt only when the set really differs.
class BlockBreakOverlay : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(BlockBreakOverlay, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    BlockBreakOverlay() = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    // Probe surface: how many boxes the current target resolved to.
    int32_t get_part_count() const { return static_cast<int32_t>(parts_.size()); }

private:
    void rebuild(const godot::Vector3i& cell, int32_t block_id, const godot::Array& boxes);
    [[nodiscard]] bool same_boxes(const godot::Array& boxes) const;
    void set_parts_visible(bool on);
    godot::Ref<godot::ArrayMesh> build_cube_mesh();

    godot::Node* player_ = nullptr;
    // The same node typed, so the break state is a call and not a Variant lookup.
    ::PlayerController* player_state_ = nullptr;
    VoxelEngine::ChunkManager* world_ = nullptr;
    godot::Ref<godot::StandardMaterial3D> material_;
    godot::Ref<godot::ArrayMesh> cube_;
    std::vector<godot::Ref<godot::Texture2D>> cracks_;
    std::vector<godot::MeshInstance3D*> parts_;
    // What the parts were built for, so an unchanged target rebuilds nothing.
    bool built_ = false;
    godot::Vector3i cell_;
    int32_t block_id_ = -1;
    godot::Array boxes_;
};

#endif // FARLANDS_GODOT_BINDINGS_BLOCK_BREAK_OVERLAY_HPP
