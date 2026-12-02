#ifndef FARLANDS_GODOT_BINDINGS_BODIES_HPP
#define FARLANDS_GODOT_BINDINGS_BODIES_HPP

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

// Body against body, for GDScript: `Bodies.push_pair(feet_a, size_a, feet_b, size_b)` answers
// the two velocity deltas that separate a pair standing in one place. Static methods only, like
// BlockTextures and LootTables, so a script calls the class and nothing is instantiated.
//
// The arithmetic is src/engine/entity_push.cpp, which has no scene in it and is pinned by
// `tests/test_entity_push.cpp`; this class is the Dictionary translation, because a GDScript
// caller wants both halves at once (each one pushed by its own share) and a Vector3 pair is
// cheapest as a two-key Dictionary.
class Bodies : public godot::RefCounted {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Bodies, godot::RefCounted)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // {"a": Vector3, "b": Vector3} — the horizontal velocity to add to each body — or an empty
    // Dictionary when the two boxes do not intersect. A pair sharing a centre is `touching` and
    // both deltas are zero, which is the reference's own answer. Kept as the reference the
    // batched form is checked against (`probes/probe_mob_push.gd`).
    static godot::Dictionary push_pair(const godot::Vector3& feet_a, const godot::Vector3& size_a,
                                       const godot::Vector3& feet_b, const godot::Vector3& size_b);

    // The whole crowd at once: one summed delta per entry, in the same order. `sizes` is either one
    // box for every body (a crowd of goblins) or one per entry. The player is an entry like any
    // other — a caller puts them last — so their delta is the sum of their own pairs, pushed once.
    // Empty when the two arrays cannot be paired up.
    static godot::PackedVector3Array push_pairs(const godot::PackedVector3Array& positions,
                                                const godot::PackedVector3Array& sizes);

    // The whole crowd's every part, drawn from ONE write per part per frame.
    //
    // A body used to write its own six parts (`body_batch.write_parts`): six GDScript-to-native
    // calls plus the script loop around them, a hundred bodies every frame -- ~1,200 calls a frame
    // for what is, in the buffers, six uploads. A MultiMesh buffer is per PART, not per body, so
    // this walks the slots once per part, packs every instance into one `PackedFloat32Array` and
    // hands it over in a single `set_buffer`, which is the upload the renderer wanted anyway.
    //
    // `parts` is the batch's `MultiMeshInstance3D`s in its own part order, `models` one Node3D per
    // slot (null for a free slot), and `nodes` flat: slot `i`'s part `p` is at `i * parts.size() +
    // p`, null where that body has no such part or the slot is free -- a null draws nothing, which
    // is what the slot has to say. Each body's light is read from its model's `_body_light`, once
    // per body rather than once per part, because it is a script property read.
    //
    // Answers the number of instances written, which is `instance_count` per part -- what the
    // slots beyond the crowd cost to blank, not what the crowd costs -- or -1 when the arrays do
    // not agree on a shape.
    //
    // The FLOAT ORDER is not written from the docs: render/multimesh_instance_layout.hpp records
    // that getting it wrong is silent, so the order is LEARNED here, on the first frame, by
    // packing a non-symmetric transform through the engine and reading back which of the two
    // orders it wrote (see `detect_packing` in bodies.cpp). With no renderer to ask -- a headless
    // run keeps no instance data -- it falls back to the per-instance setters, which are always
    // right and only slower.
    // `batch` is the batch node's own `get_instance_id()`: it keys the array the pose writes a LOOSE
    // part's quaternion into (see `crowd_frame`), so the draw composes from it rather than from a
    // node that is no longer in the tree. 0 is a caller that poses its nodes itself.
    static int64_t draw_crowd(const godot::Array& parts, const godot::Array& nodes,
                              const godot::Array& models, int64_t batch);

    // The pose tables one rig's bodies share: a clip sampled at `samples` points of its cycle, as
    // four floats a part a sample.
    //
    // Baking is a GDScript job (it is where the clips and the retarget live) and happens once per
    // rig; this only holds the numbers. `rest` is one constant pose, `run` the walk clip and `idle`
    // the idle EXPERIMENTED as a DELTA from rest (`rest^-1 * key`), because that is how the tree's
    // additive layer is applied -- a multiplication on the right of the blended pose. `rig` is the
    // key the caller bakes under; a body whose held arm halves its swing asks for `rig|half`, so a
    // caller bakes both.
    //
    // Answers the number of floats stored, or -1 when the arrays do not agree on a shape.
    static int64_t set_pose_tables(const godot::String& rig, const godot::PackedStringArray& parts,
                                   const godot::PackedFloat32Array& rest,
                                   const godot::PackedFloat32Array& run,
                                   const godot::PackedFloat32Array& idle,
                                   const godot::PackedByteArray& animated, int64_t samples,
                                   double run_length, double idle_length);

    // The whole of a body's own frame, for the crowd: the walk amount and its two clocks, the cell
    // light and its ease, and the pose -- in one call, whatever the count.
    //
    // This is what is left of `player_model._process` once the AnimationTree has gone: the walk
    // amount is the distance a tick times four, capped and eased; it is the blend weight AND the
    // run clip's cadence (`run_time += delta * swing * rate`), while the idle keeps its own clock.
    // Both clocks live here, per slot, because nothing but this pass reads them. A batched
    // body's `_run_time`/`_idle_time` fields are therefore not authoritative: they exist for
    // the manual `pose_crowd` path and for a caller that seeds them, not as a readback of
    // this frame. The cell light is
    // the OTHER half of the same story: `get_light_at` takes the chunk map's locks, so it is read
    // on a cell crossing or every quarter second (`chunks`, the ChunkManager node), eased over
    // `LIGHT_EASE_TIME` and snapped within half an 8-bit step, then written into the six part
    // nodes -- and back onto the model's `_body_light`, because the hand materials read it.
    //
    // `owners` is one node per slot -- whatever answers `get_velocity` for that body (the goblin
    // itself, `player_model._speed_owner` resolved once at register) -- or null for a slot with no
    // body. The tuning numbers are the body script's own and are handed in rather than copied:
    // `tick_rate`, `full_swing_speed`, `swing_ease` and `cycle_seconds` are `TICK_RATE`,
    // `MC_FULL_SWING_SPEED`, `SWING_EASE` and `MC_CYCLE_SECONDS`.
    //
    // A body that posed itself this frame (`_native_posed` false: frozen, or holding an item up for
    // an inspection) is skipped entirely. Answers the number of part transforms written, or -1 when
    // there are no tables for `rig`.
    // `hands` is 4 entries a slot (offhand item, its material, main hand item, its material) and
    // `options` carries every tuning number and the two hand field names -- see
    // src/godot_bindings/body_pose_frame.cpp. There is no stand-in list any more: a hand item hangs
    // under the arm it is gripped by, so the engine carries it with the pose.
    static int64_t crowd_frame(const godot::String& rig, const godot::Array& nodes,
                               const godot::Array& models, const godot::Array& owners,
                               const godot::Array& hands, godot::Object* chunks,
                               const godot::Dictionary& options, int64_t batch);

    // How many slot states this process has started from scratch. A slot's state is its BATCH's,
    // so two crowds of one rig must each start their own once and then leave the other's alone.
    static int64_t pose_resets();

    // One slot's part quaternion as the pose wrote it, or the ZERO quaternion when it did not
    // write that part: the identity is a real pose (a rest), so a probe reads `pose_written`
    // first. `batch` is the batch node's instance id and `part` its part order's index. A slot
    // that lost its body keeps its LAST pose until another takes it -- the draw skips a null
    // model, so nothing renders wrong -- and a reader asks the slot's model first.
    static godot::Quaternion pose_quat(int64_t batch, int64_t slot, int64_t part);
    static bool pose_written(int64_t batch, int64_t slot, int64_t part);

    // The crowd's pose, composed natively: for each body, `slerp(rest, run, swing) * idle_delta`
    // per part, written onto that part's NODE -- so anything that reads a body's bones (every anim
    // probe, the hand stand-ins, the grip maths) reads exactly what the clips would have made.
    //
    // The inputs are the body's own: `_swing`, `_run_time`, `_idle_time` and `_held_swing_half`,
    // read off the model once each. The sub-pixel truth that made this possible is in
    // `probes/probe_pose_semantics.gd`: this rig's rest pose is the IDENTITY (the mesh carries the
    // pose, not the node rotations) and the idle clip is a delta of a degree or two, which is the
    // case where every reading of `AnimationNodeAdd2`'s multiplication agrees.
    //
    // `nodes` is flat in the batch's part order, slot `i`'s part `p` at `i * parts.size() + p`;
    // `models` holds one model per slot. Answers the number of part transforms written, or -1 when
    // there are no tables for `rig` (the caller then leaves the tree doing the work).
    static int64_t pose_crowd(const godot::String& rig, const godot::Array& nodes,
                              const godot::Array& models);

protected:
    static void _bind_methods();
};

#endif // FARLANDS_GODOT_BINDINGS_BODIES_HPP
