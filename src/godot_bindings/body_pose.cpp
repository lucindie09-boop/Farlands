// The crowd's POSES: the baked clip tables and the pass that composes a body's parts from them.
// The frame AROUND the pose -- clocks, light, neck, hand lights -- is `body_pose_frame.cpp`; what
// the two share is `body_pose_internal.hpp`. Split out of bodies.cpp when that file passed the
// 500-line cap (AGENTS.md); `draw_crowd`, which owns the MultiMesh buffers, stayed there.
#include "godot_bindings/bodies.hpp"

#include "godot_bindings/body_pose_internal.hpp"

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/variant.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

using namespace godot;

using body_pose::PoseTables;
using body_pose::find;
using body_pose::sample_part;
using body_pose::table_quaternion;
using body_pose::tables;

int64_t Bodies::set_pose_tables(const String& rig, const PackedStringArray& parts,
                                const PackedFloat32Array& rest, const PackedFloat32Array& run,
                                const PackedFloat32Array& idle, const PackedByteArray& animated,
                                int64_t samples, double run_length, double idle_length) {
    const int64_t part_count = parts.size();
    if (part_count <= 0 || samples <= 0) return -1;
    if (animated.size() != part_count) return -1;
    if (rest.size() != part_count * 4) return -1;
    if (run.size() != part_count * samples * 4) return -1;
    if (idle.size() != part_count * samples * 4) return -1;

    PoseTables t;
    t.parts.reserve(static_cast<std::size_t>(part_count));
    for (int64_t i = 0; i < part_count; ++i) {
        t.parts.emplace_back(parts[i].utf8().get_data());
        if (parts[i] == String("head")) t.head_part = static_cast<int>(i);
    }
    t.animated.assign(animated.ptr(), animated.ptr() + animated.size());
    t.rest.assign(rest.ptr(), rest.ptr() + rest.size());
    t.run.assign(run.ptr(), run.ptr() + run.size());
    t.idle.assign(idle.ptr(), idle.ptr() + idle.size());
    t.run_samples = static_cast<int>(samples);
    t.idle_samples = static_cast<int>(samples);
    t.run_length = static_cast<float>(run_length > 0.0 ? run_length : 1.0);
    t.idle_length = static_cast<float>(idle_length > 0.0 ? idle_length : 1.0);
    const int64_t stored = part_count * samples * 8 + part_count * 4;
    // The rig key is the caller's: two rigs (and the halved-swing variant) live side by side, so a
    // crowd of goblins and a body of the player's rig never read each other's clips.
    tables()[std::string(rig.utf8().get_data())] = std::move(t);
    return stored;
}

int64_t Bodies::pose_crowd(const String& rig, const Array& nodes, const Array& models) {
    const int64_t slot_count = models.size();
    if (slot_count <= 0) return 0;

    int64_t posed = 0;
    for (int64_t i = 0; i < slot_count; ++i) {
        Object* model = Object::cast_to<Object>(models[i]);
        if (model == nullptr) continue;
        // A body that posed itself this frame (a frozen clone, one holding an item up for an
        // inspection) is left exactly as it is: the tree wrote it and nothing here should undo it.
        const Variant posed_variant = model->get(StringName("_native_posed"));
        if (posed_variant.get_type() != Variant::BOOL || !static_cast<bool>(posed_variant)) continue;
        const Variant half_variant = model->get(StringName("_held_swing_half"));
        const bool half = half_variant.get_type() == Variant::BOOL && static_cast<bool>(half_variant);
        const PoseTables* chosen = find(rig, half);
        if (chosen == nullptr) return -1;
        const std::size_t part_count = chosen->parts.size();
        if (nodes.size() < static_cast<int64_t>(part_count) * (i + 1)) return -1;

        const Variant swing_variant = model->get(StringName("_swing"));
        const Variant run_variant = model->get(StringName("_run_time"));
        const Variant idle_variant = model->get(StringName("_idle_time"));
        const double swing = static_cast<double>(swing_variant);
        double run_phase = static_cast<double>(run_variant) / static_cast<double>(chosen->run_length);
        double idle_phase =
            static_cast<double>(idle_variant) / static_cast<double>(chosen->idle_length);
        run_phase -= std::floor(run_phase);
        idle_phase -= std::floor(idle_phase);
        const float weight = static_cast<float>(swing < 0.0 ? 0.0 : (swing > 1.0 ? 1.0 : swing));

        for (std::size_t p = 0; p < part_count; ++p) {
            // A part no clip turns (the head) is left exactly where the code put it.
            if (chosen->animated[p] == 0) continue;
            Node3D* node = Object::cast_to<Node3D>(nodes[i * static_cast<int64_t>(part_count) +
                                                         static_cast<int64_t>(p)]);
            if (node == nullptr) continue;
            const Quaternion rest = table_quaternion(chosen->rest, p);
            const Quaternion run =
                sample_part(chosen->run, chosen->run_samples, static_cast<int>(p), run_phase);
            const Quaternion idle =
                sample_part(chosen->idle, chosen->idle_samples, static_cast<int>(p), idle_phase);
            // What the tree does: the walk blended out of the rest pose, then the idle's delta on
            // the RIGHT of it (a multiplication, not a sum -- the two are indistinguishable on a
            // set of small rotations, which is why the probe had to settle it).
            Quaternion pose = rest.slerp(run, weight);
            pose = pose * idle;
            pose.normalize();
            node->set_quaternion(pose);
            ++posed;
        }
    }
    return posed;
}
