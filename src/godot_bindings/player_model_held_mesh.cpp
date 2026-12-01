// The meshes a hand holds: a block's own boxes, or an item's flat sprite.

#include "godot_bindings/player_model.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/viewmodel_meshes.hpp"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <algorithm>

using namespace godot;

Ref<ArrayMesh> PlayerModel::held_mesh_of(int64_t id, const Ref<Texture2D>& tex) {
    if (held_meshes_.has(id)) {
        return held_meshes_.get(id, Variant());
    }
    Ref<ArrayMesh> mesh;
    if (BlockTextures::is_item(static_cast<int32_t>(id))) {
        mesh = mesh_from(ViewmodelMeshes::build_item_mesh(tex));
    } else {
        Array boxes;
        if (chunk_manager_ != nullptr && chunk_manager_->has_method("get_selection_boxes")) {
            const Array selection = chunk_manager_->call("get_selection_boxes", id);
            for (int64_t i = 0; i < selection.size(); ++i) {
                const PackedFloat32Array box = selection[i];
                PackedFloat32Array kept;
                for (int32_t j = 0; j < std::min<int32_t>(box.size(), 6); ++j) {
                    kept.push_back(box[j]);
                }
                if (kept.size() == 6) {
                    boxes.push_back(kept);
                }
            }
        }
        if (boxes.is_empty()) {
            PackedFloat32Array cube;
            cube.push_back(0.0);
            cube.push_back(0.0);
            cube.push_back(0.0);
            cube.push_back(1.0);
            cube.push_back(1.0);
            cube.push_back(1.0);
            boxes.push_back(cube);
        }
        mesh = mesh_from(ViewmodelMeshes::build_shaped_mesh(boxes));
    }
    if (mesh.is_valid()) {
        held_meshes_[id] = mesh;
    }
    return mesh;
}

Ref<ArrayMesh> PlayerModel::mesh_from(const Dictionary& data) const {
    if (data.is_empty()) {
        return Ref<ArrayMesh>();
    }
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = data["verts"];
    arrays[Mesh::ARRAY_TEX_UV] = data["uvs"];
    arrays[Mesh::ARRAY_NORMAL] = data["normals"];
    arrays[Mesh::ARRAY_INDEX] = data["indices"];
    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    return mesh->get_surface_count() > 0 ? mesh : Ref<ArrayMesh>();
}
