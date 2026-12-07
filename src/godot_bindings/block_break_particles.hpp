#ifndef FARLANDS_GODOT_BINDINGS_BLOCK_BREAK_PARTICLES_HPP
#define FARLANDS_GODOT_BINDINGS_BLOCK_BREAK_PARTICLES_HPP

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/curve.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector3i.hpp>

#include <vector>

// The chips a broken block throws, native. Replaces scripts/block_break_particles.gd.
//
// The break itself is engine-side and used to have no visible aftermath; this puts
// something in the air at that instant. It listens for the player's `block_broken`
// signal and spawns one short burst of tiny cubes at the cell, wearing the block's
// OWN side texture on every face -- which is why the signal carries the block id and
// not just the position. The chips are lit by the cell they came out of, through the
// item shader, as one INSTANCE uniform per burst.
//
// Nothing is pooled: a burst is a one-shot CPUParticles3D that frees itself on its
// own `finished`, and kMaxBursts keeps a chain of breaks from stacking emitters.
class BlockBreakParticles : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(BlockBreakParticles, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // How many chips one block sheds.
    static constexpr int32_t kChipCount = 16;
    // Seconds a chip lives.
    static constexpr double kChipLifetime = 0.5;
    // The cube a chip is drawn as, in blocks -- a splinter, not a mini-block.
    static constexpr double kChipSize = 0.08;
    // Emitters allowed alive at once. Past this the OLDEST is dropped.
    static constexpr int32_t kMaxBursts = 16;

    BlockBreakParticles();
    ~BlockBreakParticles() override = default;

    static void _bind_methods();

    void _ready() override;

    // One block's worth of debris, at `block` (its integer cell) in `block_id`'s
    // texture. Public so a probe can ask for a burst without mining anything.
    void burst(int32_t block_id, const godot::Vector3i& block);
    void on_block_broken(int32_t block_id, const godot::Vector3i& block);
    void on_burst_finished(godot::Node* chips);

    // `block_id`'s material, built on first use and cached: the block's side texture.
    // Null where the block has none, so nothing is drawn with an untextured chip.
    godot::Ref<godot::ShaderMaterial> material_for(int32_t block_id);

    godot::Node* get_player() const { return player_; }
    godot::Node* get_chunk_manager() const { return chunk_manager_; }
    int32_t get_burst_count() const { return static_cast<int32_t>(bursts_.size()); }

private:
    godot::Node* player_ = nullptr;
    godot::Node* chunk_manager_ = nullptr;
    godot::Ref<godot::BoxMesh> chip_mesh_;
    godot::Ref<godot::Shader> chip_shader_;
    // The shrink the chips are drawn with: one curve for every burst, because the
    // shape is a constant and a Curve is not mutated by being assigned.
    godot::Ref<godot::Curve> shrink_curve_;
    // block id -> its ShaderMaterial, or a nil Variant where the block has no texture.
    godot::Dictionary materials_;
    // Live emitters, oldest first, so the cap knows what to drop. A plain vector of
    // nodes: the array of a Variant container cannot hold a pointer without wrapping
    // it, and every reader here wants the node itself.
    std::vector<godot::Node*> bursts_;
};

#endif // FARLANDS_GODOT_BINDINGS_BLOCK_BREAK_PARTICLES_HPP
