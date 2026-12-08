#include "godot_bindings/bodies.hpp"

#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "engine/entity_push.hpp"
#include "godot_bindings/body_pose_internal.hpp"
#include "godot_bindings/convert.hpp"

using namespace godot;
using namespace VoxelEngine;

Dictionary Bodies::push_pair(const Vector3& feet_a, const Vector3& size_a,
                            const Vector3& feet_b, const Vector3& size_b) {
    Dictionary out;
    // The push arithmetic is core-typed: the engine's vectors convert here, once on the way in
    // and once on the way out, and nothing between the two knows what a Godot vector is.
    const PushPair pair = push_apart(PushBody{convert::to_farlands(feet_a), convert::to_farlands(size_a)},
                                     PushBody{convert::to_farlands(feet_b), convert::to_farlands(size_b)});
    if (!pair.touching) return out;
    out["a"] = convert::to_godot(pair.a);
    out["b"] = convert::to_godot(pair.b);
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
        const Vector3 size = sizes[sizes.size() == 1 ? 0 : i];
        bodies[static_cast<size_t>(i)] =
            PushBody{convert::to_farlands(positions[i]), convert::to_farlands(size)};
    }
    std::vector<farlands::Vec3> deltas(static_cast<size_t>(count));
    push_apart_all(bodies.data(), bodies.size(), deltas.data(), deltas.size());

    out.resize(count);
    for (int64_t i = 0; i < count; ++i) {
        out.set(i, convert::to_godot(deltas[static_cast<size_t>(i)]));
    }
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
enum class Packing : std::uint8_t {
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
    if (written.size() != static_cast<int64_t>(capacity) * 16) {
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

// What a part was last drawn with, keyed by its MultiMesh's instance id: the packed buffer is kept
// between frames so a body that did not move is not repacked and a frame that changed nothing
// uploads nothing. Half a crowd is asleep at any moment and an asleep goblin does not move, so most
// of the work this removes is work that recomputed the same numbers.
//
// Function-local (AGENTS.md: a godot-cpp static at namespace scope is constructed at DLL load, before
// the extension exists). One batch in practice, so the map holds six entries.
struct PartCache {
    PackedFloat32Array buffer;
    std::vector<Transform3D> last;
    std::vector<Vector4> last_light;
    std::vector<bool> known;
};

std::unordered_map<uint64_t, PartCache>& part_caches() {
    static std::unordered_map<uint64_t, PartCache> caches;
    return caches;
}

}  // namespace

int64_t Bodies::pose_resets() {
    return static_cast<int64_t>(body_pose::pose_resets());
}

Quaternion Bodies::pose_quat(int64_t batch, int64_t slot, int64_t part) {
    const body_pose::PoseStore* store = body_pose::find_store(static_cast<uint64_t>(batch));
    if (store == nullptr || slot < 0 || part < 0) return Quaternion(0.0F, 0.0F, 0.0F, 0.0F);
    // The bounds are checked, not trusted: without them `pose_quat(batch, slot, 6)` on a
    // six-part rig answers slot+1's first part, which looks like a valid pose of a part that
    // does not exist.
    if (slot >= store->slots || part >= store->parts) return Quaternion(0.0F, 0.0F, 0.0F, 0.0F);
    const int64_t at = slot * store->parts + part;
    if (at >= static_cast<int64_t>(store->quat.size())) return Quaternion(0.0F, 0.0F, 0.0F, 0.0F);
    return store->quat[static_cast<std::size_t>(at)];
}

bool Bodies::pose_written(int64_t batch, int64_t slot, int64_t part) {
    const body_pose::PoseStore* store = body_pose::find_store(static_cast<uint64_t>(batch));
    if (store == nullptr || slot < 0 || part < 0) return false;
    if (slot >= store->slots || part >= store->parts) return false;
    const int64_t at = slot * store->parts + part;
    if (at >= static_cast<int64_t>(store->written.size())) return false;
    return store->written[static_cast<std::size_t>(at)] != 0;
}

int64_t Bodies::draw_crowd(const Array& parts, const Array& nodes, const Array& models,
                           int64_t batch) {
    const int64_t part_count = parts.size();
    const int64_t slot_count = models.size();
    if (part_count <= 0 || slot_count <= 0) return 0;
    if (nodes.size() < slot_count * part_count) return -1;

    // The light and the body's own transform, once per BODY rather than once per part.
    //
    // The transform is here because a batched body's parts can stand OUT of the tree (see
    // `goblin_model._free_part_nodes`): such a part keeps its MODEL-SPACE transform -- the rig's
    // own offset with the pose's rotation in it, which is exactly what `body_pose` writes -- and its
    // world transform is the model's applied to it, which is what a child of the model would have
    // computed for itself. Same numbers either way; one multiply, and no node for the engine to
    // visit, propagate or instance.
    std::vector<Vector4> lights(static_cast<size_t>(slot_count));
    std::vector<Transform3D> body_where(static_cast<size_t>(slot_count));
    for (int64_t i = 0; i < slot_count; ++i) {
        Object* model = Object::cast_to<Object>(models[i]);
        if (model == nullptr) continue;
        const Variant light = model->get(StringName("_body_light"));
        if (light.get_type() == Variant::VECTOR4) lights[static_cast<size_t>(i)] = light;
        Node3D* model_3d = Object::cast_to<Node3D>(model);
        if (model_3d != nullptr) body_where[static_cast<size_t>(i)] = model_3d->get_global_transform();
    }
    // A loose part's rotation is the batch's own array, not the node's: the pose writes there
    // (`body_pose::PoseStore`) so that six hundred writes a frame cost no transform notification.
    // The origin is still the node's -- the rig's offset never moves -- and a part nobody has
    // written (one the rig does not animate) keeps the basis it was installed with.
    body_pose::PoseStore& store =
        body_pose::pose_store(static_cast<uint64_t>(batch), slot_count, part_count);
    auto part_where = [&](Node3D* node, int64_t slot, int64_t part) -> Transform3D {
        if (node == nullptr) return Transform3D();
        if (node->get_parent() != nullptr) return node->get_global_transform();
        const std::size_t at = static_cast<std::size_t>(slot * part_count + part);
        const Transform3D local =
            at < store.written.size() && store.written[at] != 0
                ? Transform3D(Basis(store.quat[at]), node->get_position())
                : node->get_transform();
        return body_where[static_cast<size_t>(slot)] * local;
    };

    if (g_packing == Packing::Unknown) {
        MultiMeshInstance3D* first = Object::cast_to<MultiMeshInstance3D>(parts[0]);
        detect_packing(first == nullptr ? nullptr : first->get_multimesh().ptr());
    }
    // A batch lives as long as the world it was made in, so a reload leaves its six caches behind:
    // drop them rather than grow for the life of the process. One frame of repacking after.
    if (part_caches().size() > 64) part_caches().clear();
    if (body_pose::pose_stores().size() > 64) body_pose::pose_stores().clear();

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
            PartCache& cache = part_caches()[multi->get_instance_id()];
            const std::size_t slots = static_cast<std::size_t>(capacity);
            const std::size_t cells = slots * 16;
            if (cache.buffer.size() != cells || cache.last.size() != slots) {
                cache.buffer.resize(cells);
                cache.last.assign(slots, Transform3D());
                cache.last_light.assign(slots, Vector4());
                cache.known.assign(slots, false);
                float* fresh = cache.buffer.ptrw();
                std::memset(fresh, 0, slots * 16 * sizeof(float));
            }
            float* out = cache.buffer.ptrw();
            const bool columns = g_packing == Packing::Columns;
            bool dirty = false;
            for (int i = 0; i < capacity && i < slot_count; ++i) {
                Node3D* node = Object::cast_to<Node3D>(nodes[i * part_count + p]);
                const std::size_t slot = static_cast<std::size_t>(i);
                // A slot with no body draws nothing: zeroed is a degenerate transform, the same
                // blank the batch writes when it grows (body_batch._blank).
                const Transform3D where =
                    node == nullptr ? Transform3D() : part_where(node, i, p);
                const Vector4 light = node == nullptr ? Vector4() : lights[slot];
                if (cache.known[slot] && cache.last[slot] == where && cache.last_light[slot] == light) {
                    continue;  // an asleep body: same transform, same light, one comparison
                }
                float* cell = out + static_cast<std::ptrdiff_t>(slot) * 16;
                if (node == nullptr) {
                    std::memset(cell, 0, 16 * sizeof(float));
                } else if (columns) {
                    pack_columns(cell, where);
                } else {
                    pack_rows(cell, where);
                }
                if (node != nullptr) {
                    cell[12] = light.x;
                    cell[13] = light.y;
                    cell[14] = light.z;
                    cell[15] = light.w;
                }
                cache.last[slot] = where;
                cache.last_light[slot] = light;
                cache.known[slot] = true;
                dirty = true;
            }
            // One upload for the whole part, and none at all when the crowd stood still.
            if (dirty) multi->set_buffer(cache.buffer);
            written += capacity;
            continue;
        }

        for (int i = 0; i < capacity && i < slot_count; ++i) {
            Node3D* node = Object::cast_to<Node3D>(nodes[i * part_count + p]);
            if (node == nullptr) continue;
            const Vector4& light = lights[static_cast<size_t>(i)];
            multi->set_instance_transform(i, part_where(node, i, p));
            multi->set_instance_custom_data(i, Color(light.x, light.y, light.z, light.w));
            ++written;
        }
    }
    return written;
}

void Bodies::_bind_methods() {
    ClassDB::bind_static_method("Bodies", D_METHOD("push_pair", "feet_a", "size_a", "feet_b", "size_b"),
                                &Bodies::push_pair);
    ClassDB::bind_static_method("Bodies", D_METHOD("push_pairs", "positions", "sizes"),
                                &Bodies::push_pairs);
    ClassDB::bind_static_method("Bodies", D_METHOD("draw_crowd", "parts", "nodes", "models", "batch"),
                                &Bodies::draw_crowd);
    ClassDB::bind_static_method("Bodies", D_METHOD("set_pose_tables", "rig", "parts", "rest", "run",
                                                   "idle", "animated", "samples", "run_length",
                                                   "idle_length"),
                                &Bodies::set_pose_tables);
    ClassDB::bind_static_method("Bodies", D_METHOD("pose_crowd", "rig", "nodes", "models"),
                                &Bodies::pose_crowd);
    ClassDB::bind_static_method("Bodies", D_METHOD("crowd_frame", "rig", "nodes", "models",
                                                   "owners", "hands", "chunks", "options", "batch"),
                                &Bodies::crowd_frame);
    ClassDB::bind_static_method("Bodies", D_METHOD("pose_resets"), &Bodies::pose_resets);
    ClassDB::bind_static_method("Bodies", D_METHOD("pose_quat", "batch", "slot", "part"),
                                &Bodies::pose_quat);
    ClassDB::bind_static_method("Bodies", D_METHOD("pose_written", "batch", "slot", "part"),
                                &Bodies::pose_written);
}
