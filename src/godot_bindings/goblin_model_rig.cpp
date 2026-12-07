// The goblin's rig: one export of many surfaces, split back into the six parts the
// player's clips turn, and the caches that make a crowd pay for it once.
//
// A surface cannot be turned on its own, so each part is a MeshInstance3D whose vertices
// are moved so its OWN pivot is the node's origin, standing at that pivot: turning the
// node then swings the box about the joint instead of about the model's feet (which is
// what a whole-mesh rotation does). The meshes are shared per (class, source mesh); the
// nodes are the body's, because the clips turn them.

#include "godot_bindings/goblin_model.hpp"

#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

struct RigPart {
    Ref<ArrayMesh> mesh;
    Vector3 pivot;
};

using RigParts = std::unordered_map<std::string, RigPart>;

struct RigEntry {
    // The source is held, not just its id: an instance id can be reused once the mesh it
    // named is freed, and this table must not answer a new mesh with an old crowd.
    Ref<Mesh> source;
    RigParts parts;
};

// Function-local so it is built on first use: a godot type at namespace scope would run
// its constructor at DLL load, before the extension interface exists.
std::unordered_map<std::string, RigEntry>& rig_cache() {
    static std::unordered_map<std::string, RigEntry> cache;
    return cache;
}

Ref<Texture2D> load_texture(const char* path) {
    const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(path);
    return Ref<Texture2D>(Object::cast_to<Texture2D>(loaded.ptr()));
}

} // namespace

// The goblin's own split, in the export's order: Goblin.obj is eleven surfaces authored
// as eleven boxes, and the ears, chin and nose are the head's.
std::vector<GoblinPart> GoblinModel::body_parts() const {
    return {
        {"leg", {0}, {}},
        {"leg2", {1}, {}},
        {"torso", {2}, {}},
        {"arm", {3}, {}},
        {"arm2", {4}, {}},
        {"head", {5, 6, 7, 8, 9, 10}, {5}},
    };
}

Ref<Texture2D> GoblinModel::skin_texture() const {
    // One texture for all eleven surfaces: the obj's .mtl is not in the tree, so this is
    // the whole look.
    static const Ref<Texture2D> skin = load_texture("res://assets/models/Goblin.png");
    return skin;
}

String GoblinModel::cache_key() const {
    if (!source_mesh_.is_valid()) {
        return String();
    }
    // Per class as well as per mesh: the split and the skin are the class's, so two models
    // that wore one mesh must not share the first class's parts.
    return String::num_int64(source_mesh_->get_instance_id()) + String("|") + get_class();
}

AABB GoblinModel::surfaces_box(const std::vector<int32_t>& surfaces) const {
    AABB box;
    bool any = false;
    if (!source_mesh_.is_valid()) {
        return box;
    }
    for (const int32_t surface : surfaces) {
        if (surface < 0 || surface >= source_mesh_->get_surface_count()) {
            continue;
        }
        const Array arrays = source_mesh_->surface_get_arrays(surface);
        if (arrays.size() <= Mesh::ARRAY_VERTEX ||
            arrays[Mesh::ARRAY_VERTEX].get_type() == Variant::NIL) {
            continue;
        }
        const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
        for (int64_t i = 0; i < verts.size(); ++i) {
            const Vector3 vertex = verts[i];
            box = any ? box.expand(vertex) : AABB(vertex, Vector3());
            any = true;
        }
    }
    return box;
}

// Where a part hangs from, read off its own box so a re-modelled mob keeps its joints: a
// leg turns at the top of its box (the hip), an arm at the top on the side the torso is
// (the shoulder -- the arms hang OUTSIDE the torso, so the inner edge is the body's side),
// and the torso and head at their own bottom centre -- for the head that is the neck.
Vector3 GoblinModel::part_pivot(const std::string& part, const AABB& box) const {
    const Vector3 centre = box.get_center();
    const Vector3 end = box.get_end();
    if (part == "leg" || part == "leg2") {
        return Vector3(centre.x, end.y, centre.z);
    }
    if (part == "arm") {
        return Vector3(end.x, end.y, centre.z);
    }
    if (part == "arm2") {
        return Vector3(box.position.x, end.y, centre.z);
    }
    return Vector3(centre.x, box.position.y, centre.z);
}

void GoblinModel::build_rig() {
    if (!source_mesh_.is_valid()) {
        UtilityFunctions::push_error(
            "goblin_model: no source_mesh (the spawn tool hands over the mob's obj)");
        return;
    }
    const std::string key(cache_key().utf8().get_data());
    auto& cache = rig_cache();
    auto found = cache.find(key);
    if (found == cache.end()) {
        RigParts parts;
        for (const GoblinPart& part : body_parts()) {
            const AABB box = surfaces_box(part.surfaces);
            if (!box.has_volume()) {
                continue;
            }
            // The joint comes from the part's own box, or from the boxes named for it when
            // something rides on the part.
            const std::vector<int32_t>& joint =
                part.joint_surfaces.empty() ? part.surfaces : part.joint_surfaces;
            RigPart built;
            built.pivot = part_pivot(part.name, surfaces_box(joint));
            built.mesh = part_mesh(part.surfaces, built.pivot);
            parts[part.name] = built;
        }
        RigEntry entry;
        entry.source = source_mesh_;
        entry.parts = std::move(parts);
        found = cache.emplace(key, std::move(entry)).first;
    }
    // The parts have to exist before the native body does anything: it captures their rest
    // rotations to build the clips from, and lights every MeshInstance3D it can find.
    for (const auto& entry : found->second.parts) {
        MeshInstance3D* const mi = memnew(MeshInstance3D);
        mi->set_name(String(entry.first.c_str()));
        mi->set_mesh(entry.second.mesh);
        mi->set_position(entry.second.pivot);
        add_child(mi);
    }
}

// One part's surfaces as ONE surface of its own, with the pivot taken out of its vertices
// so the node can stand AT the pivot. Nothing else changes: the normals, tangents and uvs
// are the export's, which is what keeps the texture where it was drawn.
//
// The part's source surfaces are MERGED rather than added one per source surface, and
// that is most of the body's draw calls: a mesh draws once per surface, so the head --
// six boxes with the ears, chin and nose riding on it -- was six draws and a goblin
// eleven. Merged, a mob is six, and six shared meshes is what the renderer can instance.
Ref<ArrayMesh> GoblinModel::part_mesh(const std::vector<int32_t>& surfaces, const Vector3& pivot) {
    Ref<ArrayMesh> out;
    out.instantiate();
    if (!source_mesh_.is_valid()) {
        return out;
    }
    std::vector<Array> pieces;
    // An attribute only some of the part's boxes carry cannot be merged: it would have to
    // be invented for the others, which is a guess about their shading.
    bool have_normals = true;
    bool have_tangents = true;
    bool have_uvs = true;
    for (const int32_t surface : surfaces) {
        if (surface < 0 || surface >= source_mesh_->get_surface_count()) {
            continue;
        }
        Array arrays = source_mesh_->surface_get_arrays(surface);
        if (arrays.size() <= Mesh::ARRAY_VERTEX ||
            arrays[Mesh::ARRAY_VERTEX].get_type() == Variant::NIL) {
            continue;
        }
        PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
        for (int64_t i = 0; i < verts.size(); ++i) {
            verts.set(i, verts[i] - pivot);
        }
        arrays[Mesh::ARRAY_VERTEX] = verts;
        have_normals = have_normals && arrays[Mesh::ARRAY_NORMAL].get_type() != Variant::NIL;
        have_tangents = have_tangents && arrays[Mesh::ARRAY_TANGENT].get_type() != Variant::NIL;
        have_uvs = have_uvs && arrays[Mesh::ARRAY_TEX_UV].get_type() != Variant::NIL;
        pieces.push_back(arrays);
    }
    if (pieces.empty()) {
        return out;
    }

    Array merged;
    merged.resize(Mesh::ARRAY_MAX);
    PackedVector3Array verts_out;
    PackedVector3Array normals_out;
    PackedFloat32Array tangents_out;
    PackedVector2Array uvs_out;
    PackedInt32Array indices_out;
    int32_t offset = 0;
    for (const Array& arrays : pieces) {
        const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
        verts_out.append_array(verts);
        if (have_normals) {
            const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
            normals_out.append_array(normals);
        }
        if (have_tangents) {
            const PackedFloat32Array tangents = arrays[Mesh::ARRAY_TANGENT];
            tangents_out.append_array(tangents);
        }
        if (have_uvs) {
            const PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
            uvs_out.append_array(uvs);
        }
        PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
        if (indices.is_empty()) {
            // A non-indexed box, appended as its own triangle list.
            indices.resize(verts.size());
            for (int64_t i = 0; i < verts.size(); ++i) {
                indices.set(i, static_cast<int32_t>(i));
            }
        }
        for (int64_t i = 0; i < indices.size(); ++i) {
            indices.set(i, indices[i] + offset);
        }
        indices_out.append_array(indices);
        offset += static_cast<int32_t>(verts.size());
    }
    merged[Mesh::ARRAY_VERTEX] = verts_out;
    merged[Mesh::ARRAY_INDEX] = indices_out;
    if (have_normals) {
        merged[Mesh::ARRAY_NORMAL] = normals_out;
    }
    if (have_tangents) {
        merged[Mesh::ARRAY_TANGENT] = tangents_out;
    }
    if (have_uvs) {
        merged[Mesh::ARRAY_TEX_UV] = uvs_out;
    }
    out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, merged);
    return out;
}
