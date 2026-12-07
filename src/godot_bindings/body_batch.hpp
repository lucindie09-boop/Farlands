#ifndef FARLANDS_GODOT_BINDINGS_BODY_BATCH_HPP
#define FARLANDS_GODOT_BINDINGS_BODY_BATCH_HPP

#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <cstdint>

// One MultiMesh per rig part, drawn for every body of that rig at once.
//
// Forward+ does instance MeshInstance3D nodes that share a mesh and a material, and that is what
// makes a crowd of goblins cheap at all -- but only up to a batch's own limit. Past it the renderer
// starts another draw, and a hundred goblins measure ~30 draws instead of six, with no project
// setting to raise it (probes/probe_goblin_drawcalls.gd counts it: ten bodies are one draw per
// part, a hundred are five). A MultiMesh has no such ladder: one draw per part, however many
// bodies, which is the "flat with the crowd" the body is meant to cost. What that costs is no
// per-instance frustum culling (the batch is culled as one AABB) and no instance uniforms, so each
// body's cell light rides the per-instance CUSTOM DATA, read by
// assets/shaders/body_batch.gdshader (docs/rendering-notes.md).
//
// A body registers once and takes a slot: this node owns the buffers and the slots, not the bodies.
// It is parented to the root, at identity, because the instance transforms are WORLD transforms --
// a batch under any node with a transform would draw the crowd somewhere else.
//
// Ported from scripts/body_batch.gd, and the API is that script's: every call site in the extension
// reaches these methods through `call("register", ...)` and friends, and the probes read the slot
// buffers back by part name, so the names, the field shapes and the property names they read
// (`_draw`, `_slot_nodes`, `_slot_model`, `_pose_options`, `_pose_rig`, `_chunks`) are unchanged.
// Two things were dropped with the script: `_native`/`_frame_native` are answered by the class
// itself now (they existed to detect an extension older than the script), and the per-part write is
// no longer the frame's path -- `_process` hands the whole crowd to `Bodies::crowd_frame` and
// `Bodies::draw_crowd`, six native calls a frame for any crowd.
class BodyBatch : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(BodyBatch, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // Instance slots grown at a time. `instance_count` is a high-water mark that reallocates the
    // buffers, so it is grown in steps rather than per body; `visible_instance_count` is what the
    // frame actually draws.
    static constexpr int32_t kSlotChunk = 32;

    BodyBatch() = default;
    ~BodyBatch() override = default;

    static void _bind_methods();

    // A slot for one body, drawing the rig `meshes` (part name -> ArrayMesh) with `material`. The
    // first registration builds the MultiMeshInstance3Ds; every later one takes a slot.
    int64_t register_rig(const godot::Dictionary& meshes, const godot::Ref<godot::Material>& material);
    void unregister(int64_t slot);

    // The body in a slot, registered after its part nodes are known (`register` cannot be handed
    // them: the batch's part order exists only from its first registration on).
    void set_slot_body(int64_t slot, godot::Node3D* model, const godot::Array& nodes);
    void set_slot_owner(int64_t slot, godot::Node* who);
    // A slot's hand items and their materials (which only change when a hand or the rig does).
    void set_slot_hands(int64_t slot, godot::Node* off_item, const godot::Ref<godot::Material>& off_material,
                        godot::Node* main_item, const godot::Ref<godot::Material>& main_material);

    // The rig whose pose tables the crowd is composed from, or empty when the bodies pose themselves
    // with their own trees. `options` is the body script's tuning and state names, handed over
    // rather than copied -- every number `crowd_frame` uses comes from it.
    void set_pose_rig(const godot::String& rig, const godot::Dictionary& options, godot::Node* chunks = nullptr);

    // Whether a body draws itself (`draws_natively`) and whether its whole frame is this batch's
    // (`frames_natively`): a body that hears yes must not write its own parts or ease its own
    // light. Both are always true in this build -- the calls exist.
    [[nodiscard]] bool draws_natively() const { return true; }
    [[nodiscard]] bool frames_natively() const { return frame_native_; }

    // The crowd's frame clock, cumulative like `ChunkManager.get_process_clock`: a reader diffs two
    // readings and divides by the frames between them.
    [[nodiscard]] godot::Dictionary get_crowd_clock() const;

    // One part of one body, this frame: where it is in the world, and the light it is seen in.
    void write(int64_t slot, const godot::String& part, const godot::Transform3D& where,
               const godot::Vector4& light);
    // One whole body in one call: every part, at its node's world transform, in the batch's order.
    void write_parts(int64_t slot, const godot::Array& nodes, const godot::Vector4& light);
    [[nodiscard]] godot::Array part_order() const;
    [[nodiscard]] int64_t used_slots() const { return used_; }
    [[nodiscard]] godot::Variant read_transform(int64_t slot, const godot::String& part) const;
    [[nodiscard]] godot::Variant read_light(int64_t slot, const godot::String& part) const;

    // The probe-visible state, under the script's own names.
    [[nodiscard]] godot::Array get_draw_p() const { return draw_; }
    [[nodiscard]] godot::Array get_slot_nodes_p() const { return slot_nodes_; }
    [[nodiscard]] godot::Array get_slot_model_p() const { return slot_model_; }
    [[nodiscard]] godot::Dictionary get_pose_options_p() const { return pose_options_; }
    [[nodiscard]] godot::String get_pose_rig_p() const { return pose_rig_; }
    [[nodiscard]] godot::Node* get_chunks_p() const;
    [[nodiscard]] godot::Array get_slot_hands_p() const { return slot_hands_; }
    [[nodiscard]] godot::Array get_slot_owner_p() const { return slot_owner_; }

    void _ready() override;
    void _process(double delta) override;

private:
    void ensure_capacity(int32_t count);
    void blank(int32_t slot);
    void show();

    // Part name -> the MultiMeshInstance3D drawing it. Empty until the first body registers, and
    // then the rig is FIXED: a batch belongs to one rig and one material.
    godot::Dictionary parts_;
    // The same parts in the order they were built, and as the array the frame calls take.
    godot::Array order_;
    godot::Array draw_;
    godot::Ref<godot::Material> material_;

    // Slots handed out: `used_` is one past the highest, and `free_` is the holes below it.
    int32_t used_ = 0;
    int32_t capacity_ = 0;
    godot::Array free_;

    // One model per slot, null where the slot is free: `Bodies::crowd_frame` reads each body's own
    // `_body_light` off it rather than being handed the light once per body per frame.
    godot::Array slot_model_;
    // The slots' part nodes, FLAT: slot `i`'s part `p` is at `i * draw_.size() + p`.
    godot::Array slot_nodes_;
    // One slot's hands, FLAT, 4 entries a slot: the offhand item and its material, then the main
    // hand's.
    godot::Array slot_hands_;
    // Whatever answers for a slot's body, resolved by the body once at register.
    godot::Array slot_owner_;

    godot::String pose_rig_;
    godot::Dictionary pose_options_;
    // The world's cells, for the light a body is seen in, held by id: the node can be freed while
    // the batch is still processing (a probe reloads its world, the game leaves a level), and a raw
    // pointer to it is a crash the frame after.
    godot::ObjectID chunks_id_;
    // This frame's delta, for the one call `_process` makes.
    double delta_ = 0.0;
    bool frame_native_ = true;

    uint64_t crowd_us_ = 0;
    int32_t crowd_frames_ = 0;
    uint64_t pose_us_ = 0;
    uint64_t draw_us_ = 0;
};

#endif // FARLANDS_GODOT_BINDINGS_BODY_BATCH_HPP
