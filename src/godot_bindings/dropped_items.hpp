#ifndef FARLANDS_GODOT_BINDINGS_DROPPED_ITEMS_HPP
#define FARLANDS_GODOT_BINDINGS_DROPPED_ITEMS_HPP

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <cstdint>

#include "godot_bindings/mob_body.hpp" // Ref<MobBody> member: complete type required.

namespace VoxelEngine {
class ChunkManager;
}

// Items that have been thrown out of the inventory, in the world, ported from
// scripts/dropped_items.gd (deleted in the same commit).
//
// A dropped item is a RIGID BODY solved natively: one substep is
// ChunkManager::solve_item_bodies over every body at once (the gravity and the
// damping, the turn and the move, the world's contacts and their impulses, the exact
// guard, the pairs, and the rest decision). This node is the glue, and only the glue:
// it builds the mesh and the material a block drops as, gathers the bodies into the
// packed arrays the solver reads, puts the solved state back on the nodes, merges
// piles of one kind, collects a pile the player walks over, and answers a mob's loot
// errand (nearest_item / item_position / take_one).
//
// The item records stay Dictionaries, exactly as the script kept them, because probes
// drive the list directly: probes/probe_item_merge.gd writes `_items[i]["position"]`
// and reads it back, and that only works if the record it holds is the one this node
// simulates. What moved to C++ is the interpretation -- the loops, the maths and the
// per-frame work -- not the shape of the data.
class DroppedItems : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(DroppedItems, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    DroppedItems() = default;

    void set_chunk_manager_path(const godot::NodePath& path);
    [[nodiscard]] godot::NodePath get_chunk_manager_path() const { return chunk_manager_path_; }

    // `_items` and `_remove` are probe surface (they were private script members, and
    // probes/probe_drop_swing.gd reads the list and takes rows out by index). Both are
    // bound under their script names so no probe has to change.
    [[nodiscard]] godot::Array get_items_array() const { return items_; }
    [[nodiscard]] godot::Array get_collecting_array() const { return collecting_; }
    void remove_item(int64_t index) { remove_at(index); }

    // Throw `count` of `block_id` out of a hand at `from_eye` along `direction`.
    void spawn(int32_t block_id, int32_t count, const godot::Vector3& from_eye,
               const godot::Vector3& direction);
    // Put `count` of `block_id` into the world AT `at`, where something broke or died.
    void spawn_at(int32_t block_id, int32_t count, const godot::Vector3& at, double scatter = 1.1);
    // The frame's merges. Public because a probe sets two items down and asks for this
    // one step alone (probes/probe_item_merge.gd).
    void merge_pass();
    // Everything on the ground, one entry per pile.
    [[nodiscard]] godot::Array get_items() const;
    // The nearest pile a body could take from, dry ground only.
    [[nodiscard]] godot::Dictionary nearest_item(const godot::Vector3& at, double radius,
                                                 double max_dy) const;
    // Where one named pile is right now, or {} when it is gone.
    [[nodiscard]] godot::Dictionary item_position(int32_t id) const;
    // Take exactly one item out of the nearest pile, or out of `only_id` when given.
    godot::Dictionary take_one(const godot::Vector3& at, double radius, double max_dy,
                               int32_t only_id = 0);

    // Public: godot-cpp's Node forwards notifications to these through the class's
    // own vtable, and its bindings reach them from outside the class.
    void _ready() override;
    void _process(double delta) override;

protected:
    static void _bind_methods();

private:
    // --- construction ---------------------------------------------------------------
    void add_item(int32_t block_id, int32_t count, const godot::Vector3& from,
                  const godot::Vector3& vel, const godot::Vector3& spin);
    // The pile's body from its count: boxes, centre, size, inertia, reach, shape row
    // and the mesh's scale and centring. The ONE place that rule lives -- a drop and
    // a merge have to answer with the same body at the same count, and two copies of
    // this would let the drawn pile and the solved one drift apart.
    void rebuild_body(godot::Dictionary item, int32_t block_id, int32_t count);
    // --- the frame ------------------------------------------------------------------
    void step_all(double delta);
    void step_items(double delta);
    void gather_static_bodies();
    void draw_item(godot::Dictionary item, double delta);
    void remove_at(int64_t index);
    // --- the body a pile is ---------------------------------------------------------
    [[nodiscard]] int64_t shape_row(int32_t block_id, int32_t count, const godot::Array& offsets,
                                    const godot::Array& halves, const godot::Array& points);
    [[nodiscard]] double body_reach(const godot::Array& boxes,
                                    const godot::Vector3& centre) const;
    [[nodiscard]] godot::Array body_points(const godot::Array& boxes,
                                           const godot::Vector3& centre) const;
    [[nodiscard]] godot::Vector3 inertia_of(const godot::Array& boxes,
                                            const godot::Vector3& centre) const;
    [[nodiscard]] godot::Array boxes_of(int32_t block_id, double body_scale) const;
    [[nodiscard]] godot::Array scaled_boxes(const godot::Array& boxes, double body_scale) const;
    [[nodiscard]] double merge_scale(int32_t count) const;
    static void bounds(const godot::Array& boxes, godot::Vector3& lo, godot::Vector3& hi);
    [[nodiscard]] godot::Vector3 body_centre(const godot::Array& boxes) const;
    [[nodiscard]] godot::Vector3 body_size(const godot::Array& boxes) const;
    [[nodiscard]] godot::Array box_offsets(const godot::Array& boxes,
                                           const godot::Vector3& centre) const;
    [[nodiscard]] godot::Array box_halves(const godot::Array& boxes) const;
    // --- what it is drawn as --------------------------------------------------------
    [[nodiscard]] godot::Ref<godot::ArrayMesh> mesh_of(
        int32_t block_id, const godot::Ref<godot::Texture2D>& tex) const;
    [[nodiscard]] godot::Ref<godot::ArrayMesh> mesh_from(const godot::Dictionary& data) const;
    [[nodiscard]] godot::Vector3 mesh_centre(int32_t block_id) const;
    [[nodiscard]] godot::Ref<godot::ShaderMaterial> material_of(
        int32_t block_id, const godot::Ref<godot::Texture2D>& tex) const;
    void push_world_lighting();
    [[nodiscard]] godot::Vector4 light_at(const godot::Vector3& at) const;
    [[nodiscard]] static godot::Vector4 ease_light(const godot::Vector4& current,
                                                   const godot::Vector4& target, double delta);
    // --- merging --------------------------------------------------------------------
    [[nodiscard]] bool can_merge(const godot::Dictionary& a, const godot::Dictionary& b) const;
    [[nodiscard]] static bool is_more(const godot::Dictionary& a, const godot::Dictionary& b);
    void join(godot::Dictionary survivor, godot::Dictionary joining);
    void set_count(godot::Dictionary item, int32_t count);
    static void combine_motion(godot::Dictionary survivor, godot::Dictionary joining);
    [[nodiscard]] double pop_growth(int32_t count) const;
    // --- collecting -----------------------------------------------------------------
    [[nodiscard]] bool try_pickup(const godot::Dictionary& item) const;
    void begin_collect(int64_t index);
    void advance_collect(double delta);
    [[nodiscard]] godot::Vector3 collect_target(const godot::Vector3& at) const;
    // --- queries --------------------------------------------------------------------
    [[nodiscard]] int64_t nearest_index(const godot::Vector3& at, double radius, double max_dy,
                                        int32_t only_id) const;
    [[nodiscard]] bool in_liquid(const godot::Vector3& at) const;
    [[nodiscard]] static godot::MeshInstance3D* child_mesh(const godot::Node3D* node);
    [[nodiscard]] static godot::Node3D* live_node(const godot::Dictionary& record);
    // The four keys every query answers with, so nearest_item and item_position cannot
    // disagree about what a pile's summary is.
    [[nodiscard]] static godot::Dictionary summary(const godot::Dictionary& item);

    godot::NodePath chunk_manager_path_ = godot::NodePath("../ChunkManager");
    godot::Node* chunk_node_ = nullptr;
    VoxelEngine::ChunkManager* chunks_ = nullptr;
    mutable godot::Node3D* player_ = nullptr;
    bool body_solve_available_ = false;
    mutable godot::Ref<MobBody> cells_;

    godot::Array items_;
    int32_t next_item_id_ = 1;
    godot::Array collecting_;
    mutable godot::Dictionary meshes_;
    mutable godot::Dictionary materials_;
    // Block id and count -> shape row (Vector2i key), and the rows flattened.
    godot::Dictionary shape_rows_;
    godot::PackedVector3Array shape_box_offsets_;
    godot::PackedVector3Array shape_box_halves_;
    godot::PackedInt32Array shape_box_start_;
    godot::PackedInt32Array shape_box_count_;
    godot::PackedVector3Array shape_points_;
    godot::PackedInt32Array shape_point_start_;
    godot::PackedInt32Array shape_point_count_;

    // One substep's bodies, in _items' order: the arrays the solver is handed.
    bool bodies_static_dirty_ = true;
    godot::PackedVector3Array body_positions_;
    godot::PackedVector4Array body_rotations_;
    godot::PackedVector3Array body_velocities_;
    godot::PackedVector3Array body_spins_;
    godot::PackedVector3Array body_inertia_;
    godot::PackedFloat32Array body_reaches_;
    godot::PackedInt32Array body_shapes_;
    godot::PackedByteArray body_asleep_;
    godot::PackedFloat32Array body_rest_;
    godot::PackedByteArray body_grounded_;
};

#endif // FARLANDS_GODOT_BINDINGS_DROPPED_ITEMS_HPP
