// The held item, and the held block: the node that carries it, the mesh caches, the
// two data files the shaped blocks come from, the item poses, and the two transforms
// that place it. Ported from scripts/viewmodel.gd's `_ready` item block,
// `_refresh_held_item`, `_update_item_transform`, `_update_block_transform`,
// `_build_cube_mesh`, `_generate_item_mesh`, `_build_shaped_block_mesh`,
// `_load_block_definitions`, `_load_block_shapes`, `_load_item_poses` and
// `_remap_shape_for_viewmodel`.

#include "godot_bindings/viewmodel.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/player_controller.hpp"
#include "godot_bindings/viewmodel_internal.hpp"
#include "godot_bindings/viewmodel_meshes.hpp"
#include "godot_bindings/viewmodel_pose.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

using namespace viewmodel;

void Viewmodel::build_item() {
    // The punch/swing must pivot about the SHOULDER (matching the arm's pivot), not
    // about the hand, or the held block spins about its own centre instead of arcing
    // the way a real arm held at the shoulder would.
    const Vector3 shoulder(arm_position_x_, arm_position_y_, arm_position_z_);

    Node3D* swing_pivot = memnew(Node3D);
    hand_bob_->add_child(swing_pivot);
    swing_pivot->set_name("SwingPivot");
    swing_pivot->set_position(shoulder);
    swing_node_ = swing_pivot;

    Node3D* item_root = memnew(Node3D);
    swing_pivot->add_child(item_root);
    item_root->set_name("ItemRoot");
    item_root->set_position(Vector3(hold_from_.x - shoulder.x,
                                    hold_from_.y - shoulder.y - 0.15,
                                    hold_from_.z - shoulder.z));

    Node3D* var45 = memnew(Node3D);
    item_root->add_child(var45);
    var45->set_rotation_degrees(Vector3(0.0, 45.0, 0.0));

    Node3D* scale04 = memnew(Node3D);
    var45->add_child(scale04);
    scale04->set_scale(Vector3(1, 1, 1) * 0.4);

    item_scale_node_ = memnew(Node3D);
    scale04->add_child(item_scale_node_);

    // The held item/block is an unshaded item-shader mesh: the engine's sky and ambient
    // must not touch it, and the world's own light model is pushed in every frame.
    // Depth testing stays ON, so a wall cannot be seen through the held block.
    const Ref<Resource> res =
        ResourceLoader::get_singleton()->load("res://assets/shaders/item_shader.gdshader");
    Ref<ShaderMaterial> hand_mat;
    hand_mat.instantiate();
    hand_mat->set_shader(Object::cast_to<Shader>(res.ptr()));
    hand_mat->set_render_priority(5);
    material_ = hand_mat;

    cube_mesh_ = build_cube_mesh();

    item_ = memnew(MeshInstance3D);
    item_->set_material_override(material_);
    item_->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    item_scale_node_->add_child(item_);
}

void Viewmodel::refresh_held_item() {
    if (player_ == nullptr || item_ == nullptr) {
        return;
    }
    const int64_t slot = player_->get_selected_hotbar_slot();
    const int32_t id = player_->get_hotbar_slot_block_id(static_cast<int32_t>(slot));
    // Consumed here, whatever happens below, and only for the slot it names: a swap
    // raised while the hand was hidden must not land on an unrelated change later.
    const bool instant = instant_swap_slot_ == slot;
    instant_swap_slot_ = -1;

    if (id != block_id_) {
        prev_block_id_ = block_id_;
        block_id_ = id;
        if (instant) {
            // Same item, other state: no equip, and nothing drawn from the old id.
            equip_ = 1.0;
            is_swapping_ = false;
        } else {
            equip_ = 0.0; // start equip animation
            is_swapping_ = prev_block_id_ != -2; // only swap if we had a previous item
        }
    }
    // Reset the swap flag when the animation completes.
    if (equip_ >= 1.0) {
        is_swapping_ = false;
    }

    // Which item is shown follows the equip progress, and is remembered: the pose and
    // transform below follow what is DRAWN, not what is being swapped in.
    int32_t current_display_id = id;
    if (is_swapping_ && equip_ < 0.5) {
        current_display_id = prev_block_id_;
    }
    display_id_ = current_display_id;

    if (current_display_id <= 0) {
        item_->set_visible(false);
        return;
    }

    const Ref<Texture2D> tex = BlockTextures::get_texture(current_display_id);
    if (tex.is_null()) {
        item_->set_visible(false);
        return;
    }

    material_->set_shader_parameter("albedo_texture", tex);
    // Blocks use fully-opaque textures, so the alpha scissor is pure downside: it can
    // only discard edge pixels whose UV rounds onto a texel boundary, which reads as
    // see-through cracks. Items keep it for their sprite silhouette.
    material_->set_shader_parameter("alpha_scissor",
                                    BlockTextures::is_item(current_display_id) ? 0.5 : 0.0);

    item_->set_visible(true);
    if (BlockTextures::is_item(current_display_id)) {
        if (!item_meshes_.has(current_display_id)) {
            const Ref<Texture2D> item_tex = BlockTextures::get_texture(current_display_id);
            if (item_tex.is_valid()) {
                item_meshes_[current_display_id] = generate_item_mesh(item_tex);
            }
        }
        if (item_meshes_.has(current_display_id)) {
            item_->set_mesh(item_meshes_[current_display_id]);
        } else {
            item_->set_mesh(cube_mesh_); // fallback
        }
        const Dictionary pose = item_poses_[item_pose_for(display_id_)];
        item_scale_node_->set_scale(Vector3(1, 1, 1) * static_cast<double>(pose["scale"]));
        update_item_transform();
        return;
    }

    // A block: check for a custom shape.
    Dictionary block_def;
    if (current_display_id >= 0 && current_display_id < block_defs_.size()) {
        const Variant entry = block_defs_[current_display_id];
        if (entry.get_type() == Variant::DICTIONARY) {
            block_def = entry;
        }
    }
    const String shape = block_def.get("shape", String());
    if (!shape.is_empty()) {
        // Remap the shape variant to face towards the camera for the viewmodel.
        const String viewmodel_shape = remap_shape_for_viewmodel(shape);
        if (!shaped_block_meshes_.has(viewmodel_shape)) {
            const Ref<ArrayMesh> shape_mesh = build_shaped_block_mesh(viewmodel_shape);
            if (shape_mesh.is_valid()) {
                shaped_block_meshes_[viewmodel_shape] = shape_mesh;
            }
        }
        if (shaped_block_meshes_.has(viewmodel_shape)) {
            item_->set_mesh(shaped_block_meshes_[viewmodel_shape]);
        } else {
            item_->set_mesh(cube_mesh_);
        }
    } else {
        item_->set_mesh(cube_mesh_); // 0.4 total scale from the parent
    }
    item_scale_node_->set_scale(Vector3(1, 1, 1) * block_scale_);
    item_->set_rotation(Vector3());
    update_block_transform();
}

void Viewmodel::update_item_transform() {
    if (item_scale_node_ == nullptr || display_id_ <= 0 ||
        !BlockTextures::is_item(display_id_)) {
        return;
    }
    // Interpolate the item resting position toward its tuned peak on the same 's'
    // curve as the arm, plus a perpendicular arc (sin(angle) two-sided). Applied in
    // F12 ITEM space, so at s=1 the item reaches the peak pose exactly.
    const Dictionary pose = item_poses_[item_pose_for(display_id_)];
    const Vector3 rot = pose["rot"];
    const Vector3 pos = pose["pos"];
    const Dictionary tf = ViewmodelPose::compute_swing_transform(
        swing_s_, swing_angle_, pos.x, pos.y, pos.z, rot.x, rot.y, rot.z, pose["peak_pos"],
        pose["peak_rot"]);
    item_scale_node_->set_position(tf["position"]);
    item_scale_node_->set_rotation_degrees(tf["rotation_degrees"]);
    item_scale_node_->set_scale(Vector3(1, 1, 1) * static_cast<double>(pose["scale"]));
}

void Viewmodel::update_block_transform() {
    if (item_scale_node_ == nullptr || display_id_ <= 0 ||
        BlockTextures::is_item(display_id_)) {
        return;
    }
    // Mirror the held-item swing: interpolate the block's resting pose toward its
    // tuned peak on the same curve, plus the same two-sided perpendicular arc.
    const Dictionary tf = ViewmodelPose::compute_swing_transform(
        swing_s_, swing_angle_, block_position_x_, block_position_y_, block_position_z_,
        block_rotation_x_, block_rotation_y_, block_rotation_z_, peak_pos_block(),
        peak_rot_block());
    item_scale_node_->set_position(tf["position"]);
    item_scale_node_->set_rotation_degrees(tf["rotation_degrees"]);
    item_scale_node_->set_scale(Vector3(1, 1, 1) * block_scale_);
}

Ref<ArrayMesh> Viewmodel::mesh_from(const Dictionary& data) {
    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    if (data.is_empty()) {
        return mesh;
    }
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = data["verts"];
    arrays[Mesh::ARRAY_TEX_UV] = data["uvs"];
    arrays[Mesh::ARRAY_NORMAL] = data["normals"];
    arrays[Mesh::ARRAY_INDEX] = data["indices"];
    mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    return mesh;
}

Ref<ArrayMesh> Viewmodel::build_cube_mesh() const {
    // Same layout as the Block Maker / block-break overlay cube: texture-top is
    // world-top on every face. The geometry lives in ViewmodelMeshes.
    return mesh_from(ViewmodelMeshes::build_cube_mesh());
}

Ref<ArrayMesh> Viewmodel::generate_item_mesh(const Ref<Texture2D>& texture) const {
    // Extruded-sprite geometry (front/back faces + silhouette rims) is built in C++
    // from the texture's alpha field.
    return mesh_from(ViewmodelMeshes::build_item_mesh(texture));
}

String Viewmodel::remap_shape_for_viewmodel(const String& shape) {
    const PackedStringArray parts = shape.split("/");
    if (parts.size() < 2) {
        return shape;
    }
    // Stairs face east (towards the camera); slabs, walls and poles need no remap.
    if (parts[0] == "stair") {
        return "stair/e";
    }
    return shape;
}

Ref<ArrayMesh> Viewmodel::build_shaped_block_mesh(const String& shape_key) const {
    // Parse shape type and variant (e.g. "slab/bottom" -> type="slab", variant="bottom").
    const PackedStringArray parts = shape_key.split("/");
    const String& shape_type = parts[0];
    const String shape_variant = parts.size() > 1 ? parts[1] : String();
    if (!block_shapes_.has(shape_type)) {
        UtilityFunctions::print("Shape type not found: ", shape_type);
        return Ref<ArrayMesh>();
    }
    const Dictionary shape_data = block_shapes_[shape_type];
    Dictionary variant_data;
    if (shape_variant.is_empty()) {
        variant_data = shape_data;
    } else {
        if (!shape_data.has(shape_variant)) {
            UtilityFunctions::print("Shape variant not found: ", shape_variant, " for type: ",
                                    shape_type);
            return Ref<ArrayMesh>();
        }
        variant_data = shape_data[shape_variant];
    }
    const Array selection_boxes = variant_data.get("selection_boxes", Array());
    if (selection_boxes.is_empty()) {
        UtilityFunctions::print("No selection boxes for shape: ", shape_type);
        return Ref<ArrayMesh>();
    }
    // Matches the ViewmodelMeshes binding: one PackedFloat32Array per box, six 0..1
    // floats each (min x/y/z then max x/y/z).
    Array boxes;
    for (int64_t i = 0; i < selection_boxes.size(); ++i) {
        const Array box = selection_boxes[i];
        if (box.size() < 6) {
            continue;
        }
        PackedFloat32Array six;
        for (int c = 0; c < 6; ++c) {
            six.append(static_cast<double>(box[c]));
        }
        boxes.append(six);
    }
    // The script returned null for empty mesh data so the caller fell back to the cube;
    // mesh_from would hand back a non-null empty ArrayMesh and draw nothing.
    const Dictionary data = ViewmodelMeshes::build_shaped_mesh(boxes);
    if (data.is_empty()) {
        return Ref<ArrayMesh>();
    }
    return mesh_from(data);
}

void Viewmodel::load_block_definitions() {
    const Ref<FileAccess> file =
        FileAccess::open("res://data/block_definitions.json", FileAccess::READ);
    if (file.is_null()) {
        UtilityFunctions::print("Failed to load block_definitions.json");
        return;
    }
    const String json_text = file->get_as_text();
    file->close();
    Ref<JSON> json;
    json.instantiate();
    if (json->parse(json_text) != OK) {
        UtilityFunctions::print("Failed to parse block_definitions.json: ",
                                json->get_error_message());
        return;
    }
    block_defs_ = json->get_data();
}

void Viewmodel::load_block_shapes() {
    const Ref<FileAccess> file =
        FileAccess::open("res://data/block_shapes.json", FileAccess::READ);
    if (file.is_null()) {
        UtilityFunctions::print("Failed to load block_shapes.json");
        return;
    }
    const String json_text = file->get_as_text();
    file->close();
    Ref<JSON> json;
    json.instantiate();
    if (json->parse(json_text) != OK) {
        UtilityFunctions::print("Failed to parse block_shapes.json: ", json->get_error_message());
        return;
    }
    const Variant data = json->get_data();
    if (data.get_type() == Variant::DICTIONARY) {
        block_shapes_ = data;
    }
}

void Viewmodel::load_item_poses() {
    // The optional "pose" field each item names (data/items.json), resolved to its item
    // id by scripts/item_poses.gd -- the one reader this and player_model.gd share, so
    // the two hands cannot disagree about which pose an item names.
    const Ref<Resource> reader =
        ResourceLoader::get_singleton()->load("res://scripts/item_poses.gd");
    if (reader.is_null()) {
        UtilityFunctions::print("items.json: scripts/item_poses.gd did not load");
        return;
    }
    const Variant poses_v = reader->call("by_id");
    if (poses_v.get_type() != Variant::DICTIONARY) {
        return;
    }
    const Dictionary poses = poses_v;
    const Array ids = poses.keys();
    for (int64_t i = 0; i < ids.size(); ++i) {
        const Variant& id = ids[i];
        const Dictionary entry = poses[id];
        const String pose = entry["pose"];
        if (!item_poses_.has(pose)) {
            UtilityFunctions::print("items.json: '", UtilityFunctions::str(entry.get("name", "?")),
                                    "' asks for unknown pose '", pose, "'; known are ",
                                    UtilityFunctions::str(item_poses_.keys()));
            continue;
        }
        item_pose_by_id_[id] = pose;
    }
}
