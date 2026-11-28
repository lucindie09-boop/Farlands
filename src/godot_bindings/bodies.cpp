#include "godot_bindings/bodies.hpp"

#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "engine/entity_push.hpp"

using namespace godot;
using namespace VoxelEngine;

Dictionary Bodies::push_pair(const Vector3& feet_a, const Vector3& size_a,
                            const Vector3& feet_b, const Vector3& size_b) {
    Dictionary out;
    const PushPair pair = push_apart(PushBody{feet_a, size_a}, PushBody{feet_b, size_b});
    if (!pair.touching) return out;
    out["a"] = pair.a;
    out["b"] = pair.b;
    return out;
}

PackedVector3Array Bodies::push_pairs(const PackedVector3Array& positions,
                                      const PackedVector3Array& sizes) {
    PackedVector3Array out;
    const int64_t count = positions.size();
    if (count <= 0) return out;
    // One size is shorthand for "every body is the same box" -- the crowd's own case, and the one
    // where building a parallel array of 100 identical vectors would be pure waste.
    if (sizes.size() != count && sizes.size() != 1) return out;

    std::vector<PushBody> bodies(static_cast<size_t>(count));
    for (int64_t i = 0; i < count; ++i) {
        bodies[static_cast<size_t>(i)] =
            PushBody{positions[i], sizes[sizes.size() == 1 ? 0 : i]};
    }
    std::vector<Vector3> deltas(static_cast<size_t>(count));
    push_apart_all(bodies.data(), bodies.size(), deltas.data(), deltas.size());

    out.resize(count);
    for (int64_t i = 0; i < count; ++i) out.set(i, deltas[static_cast<size_t>(i)]);
    return out;
}

namespace {

// The float order of one MultiMesh instance, as the ENGINE writes it.
//
// render/multimesh_instance_layout.hpp is emphatic that a wrong order fails SILENTLY (a
// degenerate transform, an object drawn mangled off screen, nothing in the log), and its evidence
// -- `1,0,0,11, 0,1,0,22, 0,0,1,33` -- cannot tell the two candidate orders apart, because an
// identity basis is symmetric. So this is measured instead: a non-symmetric transform is packed
// through the engine's own setter on the first frame, the buffer is read back, and whichever
// order reproduces those sixteen floats is the one every later frame uses.
enum class Packing : int {
    Unknown = 0,  // no buffers allocated yet, or no renderer to ask: try again next frame
    Setters = 1,  // the buffer could not be learned: the per-instance setters, always correct
    Columns = 2,  // basis columns interleaved with the origin's components
    Rows = 3,     // basis rows, each followed by its origin component
};

Packing g_packing = Packing::Unknown;

// Basis COLUMNS interleaved with origin components: what Godot's renderer stores.
void pack_columns(float* out, const Transform3D& t) {
    const Basis& b = t.basis;
    out[0] = b.rows[0][0];
    out[1] = b.rows[1][0];
    out[2] = b.rows[2][0];
    out[3] = t.origin.x;
    out[4] = b.rows[0][1];
    out[5] = b.rows[1][1];
    out[6] = b.rows[2][1];
    out[7] = t.origin.y;
    out[8] = b.rows[0][2];
    out[9] = b.rows[1][2];
    out[10] = b.rows[2][2];
    out[11] = t.origin.z;
}

// Basis ROWS, each followed by its origin component: the other candidate, checked because the
// measurement above is the only thing that decides it.
void pack_rows(float* out, const Transform3D& t) {
    const Basis& b = t.basis;
    out[0] = b.rows[0][0];
    out[1] = b.rows[0][1];
    out[2] = b.rows[0][2];
    out[3] = t.origin.x;
    out[4] = b.rows[1][0];
    out[5] = b.rows[1][1];
    out[6] = b.rows[1][2];
    out[7] = t.origin.y;
    out[8] = b.rows[2][0];
    out[9] = b.rows[2][1];
    out[10] = b.rows[2][2];
    out[11] = t.origin.z;
}

bool same(const float* a, const float* b, int count) {
    for (int i = 0; i < count; ++i) {
        if (a[i] != b[i]) return false;
    }
    return true;
}

// Asks the engine which order it wrote, once. Leaves `g_packing` Unknown while there is nothing to
// ask (no instance allocated yet, or a renderer that keeps no data) so a later frame can try.
void detect_packing(MultiMesh* multi) {
    if (multi == nullptr) {
        g_packing = Packing::Setters;
        return;
    }
    const int capacity = multi->get_instance_count();
    if (capacity <= 0) return;
    // Every number different, so no order can reproduce another by symmetry.
    const Transform3D probe(Basis(Vector3(1, 2, 3), Vector3(4, 5, 6), Vector3(7, 8, 9)),
                            Vector3(11, 22, 33));
    const Color tint(0.5F, 0.25F, 0.125F, 0.0625F);
    multi->set_instance_transform(0, probe);
    multi->set_instance_custom_data(0, tint);
    const PackedFloat32Array written = multi->get_buffer();
    // Sixteen floats an instance is TRANSFORM_3D plus custom data and no colours. Anything else is
    // a buffer this packing does not describe, and the setters are the answer rather than a guess.
    if (written.size() != capacity * 16) {
        g_packing = Packing::Setters;
        return;
    }
    float columns[16];
    float rows[16];
    pack_columns(columns, probe);
    pack_rows(rows, probe);
    for (int i = 0; i < 4; ++i) {
        columns[12 + i] = tint.components[i];
        rows[12 + i] = tint.components[i];
    }
    const float* engine = written.ptr();
    if (same(columns, engine, 16)) {
        g_packing = Packing::Columns;
    } else if (same(rows, engine, 16)) {
        g_packing = Packing::Rows;
    } else {
        g_packing = Packing::Setters;
    }
}

}  // namespace

int64_t Bodies::draw_crowd(const Array& parts, const Array& nodes, const Array& models) {
    const int64_t part_count = parts.size();
    const int64_t slot_count = models.size();
    if (part_count <= 0 || slot_count <= 0) return 0;
    if (nodes.size() < slot_count * part_count) return -1;

    // The light once per BODY, not once per part: it is a script property read, and the same body
    // is written into all six parts.
    std::vector<Vector4> lights(static_cast<size_t>(slot_count));
    for (int64_t i = 0; i < slot_count; ++i) {
        Object* model = Object::cast_to<Object>(models[i]);
        if (model == nullptr) continue;
        const Variant light = model->get(StringName("_body_light"));
        if (light.get_type() == Variant::VECTOR4) lights[static_cast<size_t>(i)] = light;
    }

    if (g_packing == Packing::Unknown) {
        MultiMeshInstance3D* first = Object::cast_to<MultiMeshInstance3D>(parts[0]);
        detect_packing(first == nullptr ? nullptr : first->get_multimesh().ptr());
    }

    int64_t written = 0;
    for (int64_t p = 0; p < part_count; ++p) {
        MultiMeshInstance3D* drawn = Object::cast_to<MultiMeshInstance3D>(parts[p]);
        if (drawn == nullptr) continue;
        Ref<MultiMesh> multi_ref = drawn->get_multimesh();
        if (multi_ref.is_null()) continue;
        MultiMesh* multi = multi_ref.ptr();
        const int capacity = multi->get_instance_count();
        if (capacity <= 0) continue;

        if (g_packing == Packing::Columns || g_packing == Packing::Rows) {
            PackedFloat32Array buffer;
            buffer.resize(capacity * 16);
            float* out = buffer.ptrw();
            // A slot with no body draws nothing: zeroed is a degenerate transform, the same
            // blank the batch writes when it grows (body_batch._blank).
            std::memset(out, 0, static_cast<size_t>(capacity) * 16 * sizeof(float));
            const bool columns = g_packing == Packing::Columns;
            for (int i = 0; i < capacity && i < slot_count; ++i) {
                Node3D* node = Object::cast_to<Node3D>(nodes[i * part_count + p]);
                if (node == nullptr) continue;
                float* cell = out + static_cast<std::ptrdiff_t>(i) * 16;
                const Transform3D where = node->get_global_transform();
                if (columns) {
                    pack_columns(cell, where);
                } else {
                    pack_rows(cell, where);
                }
                const Vector4& light = lights[static_cast<size_t>(i)];
                cell[12] = light.x;
                cell[13] = light.y;
                cell[14] = light.z;
                cell[15] = light.w;
            }
            // One upload for the whole part, whatever the crowd.
            multi->set_buffer(buffer);
            written += capacity;
            continue;
        }

        for (int i = 0; i < capacity && i < slot_count; ++i) {
            Node3D* node = Object::cast_to<Node3D>(nodes[i * part_count + p]);
            if (node == nullptr) continue;
            const Vector4& light = lights[static_cast<size_t>(i)];
            multi->set_instance_transform(i, node->get_global_transform());
            multi->set_instance_custom_data(i, Color(light.x, light.y, light.z, light.w));
            ++written;
        }
    }
    return written;
}

namespace {

// One rig's baked clips. std containers only and built on first use: a godot-cpp type at namespace
// scope would run its constructor at DLL load, before the engine has handed us the interface
// table (see AGENTS.md).
struct PoseTables {
    std::vector<std::string> parts;
    std::vector<std::uint8_t> animated;  // parts: 1 where the clips turn it at all
    std::vector<float> rest;             // parts * 4
    std::vector<float> run;   // parts * samples * 4
    std::vector<float> idle;  // parts * samples * 4
    int run_samples = 0;
    int idle_samples = 0;
    float run_length = 1.0F;
    float idle_length = 1.0F;
};

std::unordered_map<std::string, PoseTables>& pose_tables() {
    static std::unordered_map<std::string, PoseTables> map;
    return map;
}

Quaternion table_quaternion(const std::vector<float>& table, std::size_t index) {
    const float* at = table.data() + index * 4;
    return Quaternion(at[0], at[1], at[2], at[3]);
}

// The clip's pose for part `p` at `phase` in [0, 1): slerp between the two samples it falls
// between, wrapping the cycle, so the table never shows its own sampling rate.
Quaternion sample_part(const std::vector<float>& table, int samples, int part, double phase) {
    double cycle = phase - std::floor(phase);
    const double scaled = cycle * static_cast<double>(samples);
    const int index = static_cast<int>(scaled) % samples;
    const int next = (index + 1) % samples;
    const float frac = static_cast<float>(scaled - std::floor(scaled));
    const Quaternion a = table_quaternion(
        table, static_cast<std::size_t>(part) * static_cast<std::size_t>(samples) +
                   static_cast<std::size_t>(index));
    const Quaternion b = table_quaternion(
        table, static_cast<std::size_t>(part) * static_cast<std::size_t>(samples) +
                   static_cast<std::size_t>(next));
    return a.slerp(b, frac);
}

const PoseTables* find_tables(const String& rig, bool half) {
    auto& map = pose_tables();
    const std::string base(rig.utf8().get_data());
    if (half) {
        const auto it = map.find(base + "|half");
        if (it != map.end()) return &it->second;
    }
    const auto it = map.find(base);
    return it == map.end() ? nullptr : &it->second;
}

}  // namespace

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
    for (int64_t i = 0; i < part_count; ++i) t.parts.emplace_back(parts[i].utf8().get_data());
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
    pose_tables()[std::string(rig.utf8().get_data())] = std::move(t);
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
        const PoseTables* tables = find_tables(rig, half);
        if (tables == nullptr) return -1;
        const std::size_t part_count = tables->parts.size();
        if (nodes.size() < static_cast<int64_t>(part_count) * (i + 1)) return -1;

        const Variant swing_variant = model->get(StringName("_swing"));
        const Variant run_variant = model->get(StringName("_run_time"));
        const Variant idle_variant = model->get(StringName("_idle_time"));
        const double swing = static_cast<double>(swing_variant);
        double run_phase = static_cast<double>(run_variant) / static_cast<double>(tables->run_length);
        double idle_phase = static_cast<double>(idle_variant) / static_cast<double>(tables->idle_length);
        run_phase -= std::floor(run_phase);
        idle_phase -= std::floor(idle_phase);
        const float weight = static_cast<float>(swing < 0.0 ? 0.0 : (swing > 1.0 ? 1.0 : swing));

        for (std::size_t p = 0; p < part_count; ++p) {
            // A part no clip turns (the head) is left exactly where the code put it.
            if (tables->animated[p] == 0) continue;
            Node3D* node = Object::cast_to<Node3D>(nodes[i * static_cast<int64_t>(part_count) +
                                                         static_cast<int64_t>(p)]);
            if (node == nullptr) continue;
            const Quaternion rest = table_quaternion(tables->rest, p);
            const Quaternion run =
                sample_part(tables->run, tables->run_samples, static_cast<int>(p), run_phase);
            const Quaternion idle =
                sample_part(tables->idle, tables->idle_samples, static_cast<int>(p), idle_phase);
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

void Bodies::_bind_methods() {
    ClassDB::bind_static_method("Bodies", D_METHOD("push_pair", "feet_a", "size_a", "feet_b", "size_b"),
                                &Bodies::push_pair);
    ClassDB::bind_static_method("Bodies", D_METHOD("push_pairs", "positions", "sizes"),
                                &Bodies::push_pairs);
    ClassDB::bind_static_method("Bodies", D_METHOD("draw_crowd", "parts", "nodes", "models"),
                                &Bodies::draw_crowd);
    ClassDB::bind_static_method("Bodies", D_METHOD("set_pose_tables", "rig", "parts", "rest", "run",
                                                   "idle", "animated", "samples", "run_length",
                                                   "idle_length"),
                                &Bodies::set_pose_tables);
    ClassDB::bind_static_method("Bodies", D_METHOD("pose_crowd", "rig", "nodes", "models"),
                                &Bodies::pose_crowd);
}
