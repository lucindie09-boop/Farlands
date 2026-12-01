// The first-person arm: the glb part, its pivot at the shoulder, the sleeve UV fix and
// the skin material. Ported from scripts/viewmodel.gd's `_ready` arm block,
// `_flip_arm_mesh_uvs` and `_apply_skin`.

#include "godot_bindings/viewmodel.hpp"

#include "godot_bindings/viewmodel_internal.hpp"

#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <vector>

using namespace godot;

using namespace viewmodel;

void Viewmodel::build_arm() {
    // --- Arm: a limb aligned from shoulder to grip. ---
    Node3D* arm_root = memnew(Node3D);
    hand_bob_->add_child(arm_root);
    arm_root->set_name("ArmRoot");
    arm_root->set_position(Vector3(arm_position_x_, arm_position_y_, arm_position_z_));
    arm_root_ = arm_root;

    const Ref<Resource> res =
        ResourceLoader::get_singleton()->load("res://assets/models/player.glb");
    const Ref<PackedScene> model = Object::cast_to<PackedScene>(res.ptr());
    Node3D* arm_node = nullptr;
    if (model.is_valid()) {
        Node* scene_root = model->instantiate();
        if (scene_root != nullptr) {
            if (arm_index_ >= 0 && arm_index_ < scene_root->get_child_count()) {
                arm_node = Object::cast_to<Node3D>(scene_root->get_child(arm_index_));
            }
            if (arm_node != nullptr) {
                scene_root->remove_child(arm_node);
            }
            // The script frees the rest of the model immediately (`mdl.free()`); the arm
            // was removed first, so it survives.
            memdelete(scene_root);
        }
    }
    if (arm_node == nullptr) {
        // The script assumed the part exists and would have crashed on a broken glb;
        // this node stays usable (no arm) instead.
        UtilityFunctions::push_error("Viewmodel: player.glb has no arm part at arm_index ",
                                     arm_index_);
        return;
    }
    arm_pivot_ = memnew(Node3D);
    arm_root->add_child(arm_pivot_);
    arm_pivot_->add_child(arm_node);
    // Scale only the mesh, not the node position, to preserve pivot alignment.
    arm_node->set_position(Vector3(0, -12.0, 0) * kModelScale);
    arm_node->set_rotation_degrees(Vector3());
    // The glb part node IS the MeshInstance3D (no child meshes), so the scale multiplies
    // the node's own: its origin is the shoulder pivot, so it grows from the joint.
    arm_node->set_scale(Vector3(1, 1, 1) * kModelScale * arm_scale_);
    arm_pivot_->set_basis(mc_arm_basis());

    flip_arm_mesh_uvs(arm_node);
    apply_skin(arm_node);
    arm_ = arm_node;
    update_arm_rotation();
}

void Viewmodel::flip_arm_mesh_uvs(Node3D* arm) {
    std::vector<MeshInstance3D*> list;
    list.push_back(Object::cast_to<MeshInstance3D>(arm));
    const Array kids = arm->find_children("", "MeshInstance3D", true, false);
    for (int64_t i = 0; i < kids.size(); ++i) {
        list.push_back(Object::cast_to<MeshInstance3D>(kids[i]));
    }
    for (MeshInstance3D* mi : list) {
        if (mi == nullptr || !mi->get_mesh().is_valid()) {
            continue;
        }
        const Ref<ArrayMesh> old_mesh = Object::cast_to<ArrayMesh>(mi->get_mesh().ptr());
        if (old_mesh.is_null()) {
            continue;
        }
        Ref<ArrayMesh> new_mesh;
        new_mesh.instantiate();
        for (int s = 0; s < old_mesh->get_surface_count(); ++s) {
            Array arrays = old_mesh->surface_get_arrays(s);
            PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
            const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
            const PackedVector3Array positions = arrays[Mesh::ARRAY_VERTEX];

            std::vector<int32_t> top_indices;
            std::vector<int32_t> bot_indices;
            for (int32_t i = 0; i < uvs.size(); ++i) {
                const Vector3 norm = normals[i];
                if (norm.y > 0.5) {
                    top_indices.push_back(i);
                } else if (norm.y < -0.5) {
                    bot_indices.push_back(i);
                } else {
                    // Side faces: vertically invert V along the sleeve (span 20..32 px).
                    uvs[i].y = (52.0 / 64.0) - uvs[i].y;
                }
            }
            // Swap the top face's and the bottom face's UVs by matching XZ positions.
            for (const int32_t ti : top_indices) {
                const Vector3 tp = positions[ti];
                for (const int32_t bi : bot_indices) {
                    const Vector3 bp = positions[bi];
                    if (Math::is_equal_approx(tp.x, bp.x) && Math::is_equal_approx(tp.z, bp.z)) {
                        const Vector2 temp = uvs[ti];
                        uvs[ti] = uvs[bi];
                        uvs[bi] = temp;
                        break;
                    }
                }
            }
            arrays[Mesh::ARRAY_TEX_UV] = uvs;
            new_mesh->add_surface_from_arrays(old_mesh->surface_get_primitive_type(s), arrays);
        }
        mi->set_mesh(new_mesh);
    }
}

void Viewmodel::apply_skin(Node3D* arm) {
    Node* mgr = get_node_or_null(NodePath("/root/SkinManager"));
    Ref<Texture2D> tex;
    if (mgr != nullptr) {
        tex = mgr->call("get_texture");
    }
    const Ref<Resource> res =
        ResourceLoader::get_singleton()->load("res://assets/shaders/viewmodel_shader.gdshader");
    const Ref<Shader> arm_shader = Object::cast_to<Shader>(res.ptr());

    std::vector<MeshInstance3D*> list;
    list.push_back(Object::cast_to<MeshInstance3D>(arm));
    const Array kids = arm->find_children("", "MeshInstance3D", true, false);
    for (int64_t i = 0; i < kids.size(); ++i) {
        list.push_back(Object::cast_to<MeshInstance3D>(kids[i]));
    }
    for (MeshInstance3D* mi : list) {
        if (mi == nullptr || !mi->get_mesh().is_valid()) {
            continue;
        }
        mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
        // The arm is lit by the world's own light model, not the engine's, and is drawn
        // over the world like the rest of the viewmodel.
        Ref<ShaderMaterial> arm_material;
        arm_material.instantiate();
        arm_material->set_shader(arm_shader);
        arm_material->set_render_priority(5);
        if (tex.is_valid()) {
            arm_material->set_shader_parameter("albedo_texture", tex);
        }
        const Ref<Mesh> mesh = mi->get_mesh();
        for (int s = 0; s < mesh->get_surface_count(); ++s) {
            mi->set_surface_override_material(s, arm_material);
        }
        arm_instances_.push_back(mi);
        arm_materials_.push_back(arm_material);
    }
}
