// What a dropped item is: the boxes it is solved as, the points a contact turns it
// by, its inertia, the shape row the native solver is handed, the mesh and material
// it is drawn with, and one frame of that draw. Split from dropped_items.cpp so the
// frame stays readable and neither file passes the size cap.

#include "godot_bindings/dropped_items.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/dropped_items_internal.hpp"
#include "godot_bindings/viewmodel_meshes.hpp"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <cmath>

using namespace godot;

using namespace dropped_items;

// The shape row for a block id at a count, added to the table the first time that
// kind of block is dropped with that many in its pile. A shape never moves, so every
// item of the same kind and count shares one row.
int64_t DroppedItems::shape_row(int32_t block_id, int32_t count, const Array& offsets,
                                const Array& halves, const Array& points) {
    const Vector2i key(block_id, count);
    if (shape_rows_.has(key)) {
        return static_cast<int64_t>(shape_rows_[key]);
    }
    const int64_t row = shape_box_count_.size();
    shape_rows_[key] = row;
    shape_box_start_.append(static_cast<int32_t>(shape_box_offsets_.size()));
    shape_box_count_.append(static_cast<int32_t>(offsets.size()));
    for (int64_t i = 0; i < offsets.size(); ++i) {
        shape_box_offsets_.append(offsets[i]);
    }
    for (int64_t i = 0; i < halves.size(); ++i) {
        shape_box_halves_.append(halves[i]);
    }
    shape_point_start_.append(static_cast<int32_t>(shape_points_.size()));
    shape_point_count_.append(static_cast<int32_t>(points.size()));
    for (int64_t i = 0; i < points.size(); ++i) {
        shape_points_.append(points[i]);
    }
    return row;
}

// The factor a stack of `count` is drawn at, on top of the base: a single item is 1,
// and a pile grows by the step per doubling of the count, up to the cap.
//
// The rule itself is `core/item_body_shape.hpp`'s, because V1 solves the same body and
// two copies of this arithmetic would let the drawn pile and the solved one drift.
double DroppedItems::merge_scale(int32_t count) const {
    return static_cast<double>(VoxelEngine::item_body::merge_scale(count));
}

// Which boxes a block drops with, in cell space: the block's own shape boxes from the
// world's registry, or -- for an item, a stick or a torch -- its mesh's bounds, floored
// so a plane still has volume. Unscaled: the scaling is the core rule's.
std::vector<VoxelEngine::item_body::Box> DroppedItems::raw_boxes(int32_t block_id) const {
    std::vector<VoxelEngine::item_body::Box> out;
    if (BlockTextures::is_item(block_id)) {
        const Ref<ArrayMesh> mesh = mesh_of(block_id, BlockTextures::get_texture(block_id));
        Vector3 size(1, 1, 1);
        if (mesh.is_valid()) {
            size = mesh->get_aabb().size;
        }
        const double floor = kItemThickness;
        const Vector3 half(dmax(size.x, floor) * 0.5, dmax(size.y, floor) * 0.5,
                           dmax(size.z, floor) * 0.5);
        out.push_back(VoxelEngine::item_body::Box{
            farlands::Vec3{static_cast<float>(-half.x), static_cast<float>(-half.y),
                           static_cast<float>(-half.z)},
            farlands::Vec3{static_cast<float>(half.x), static_cast<float>(half.y),
                           static_cast<float>(half.z)}});
        return out;
    }
    if (chunks_ != nullptr) {
        const Array boxes = chunks_->get_selection_boxes(block_id);
        for (int64_t i = 0; i < boxes.size(); ++i) {
            const PackedFloat32Array b = boxes[i];
            if (b.size() < 6) {
                continue;
            }
            out.push_back(VoxelEngine::item_body::Box{
                farlands::Vec3{static_cast<float>(b[0]), static_cast<float>(b[1]),
                               static_cast<float>(b[2])},
                farlands::Vec3{static_cast<float>(b[3]), static_cast<float>(b[4]),
                               static_cast<float>(b[5])}});
        }
    }
    if (out.empty()) {
        // No world to ask, or a block with no boxes at all: a full cube is what the
        // registry answers with too.
        out.push_back(VoxelEngine::item_body::Box{farlands::Vec3{0.0f, 0.0f, 0.0f},
                                                 farlands::Vec3{1.0f, 1.0f, 1.0f}});
    }
    return out;
}

void DroppedItems::rebuild_body(Dictionary item, int32_t block_id, int32_t count) {
    // The body itself is the core's rule now (src/core/item_body_shape.*), the same one
    // V1 solves: this gathers the boxes a block drops with and turns the answer back into
    // the records the node and its probes read. Nothing here decides a size or a mass.
    const double body_scale = VoxelEngine::item_body::body_scale(count);
    const VoxelEngine::item_body::Shape body =
        VoxelEngine::item_body::build(raw_boxes(block_id),
                                     static_cast<float>(body_scale));
    item["size"] = Vector3(body.size.x, body.size.y, body.size.z);
    item["half"] = Vector3(body.half.x, body.half.y, body.half.z);
    item["inertia"] = Vector3(body.inertia.x, body.inertia.y, body.inertia.z);
    item["radius"] = static_cast<double>(body.reach);
    // The body's shape in the table the solver is handed: its boxes and points,
    // flattened once for every block id at every count.
    Array offsets;
    Array halves;
    Array points;
    for (const farlands::Vec3& offset : body.offsets) {
        offsets.append(Vector3(offset.x, offset.y, offset.z));
    }
    for (const farlands::Vec3& half : body.halves) {
        halves.append(Vector3(half.x, half.y, half.z));
    }
    for (const farlands::Vec3& point : body.points) {
        points.append(Vector3(point.x, point.y, point.z));
    }
    item["shape"] = shape_row(block_id, count, offsets, halves, points);
    Node3D* node = live_node(item);
    if (node == nullptr) {
        return;
    }
    MeshInstance3D* mesh_instance = child_mesh(node);
    if (mesh_instance == nullptr) {
        return;
    }
    // A node's transform scales its vertices and THEN translates them, so the
    // centring offset is the scaled one; without that a slab or a stair would drift
    // off the origin by the shrink and be drawn beside the box it is solved as.
    mesh_instance->set_scale(Vector3(1, 1, 1) * body_scale);
    mesh_instance->set_position(-mesh_centre(block_id) * body_scale);
}

// The mesh a block drops as: its own shape, built once per block id. An item -- a
// stick, a torch -- has no boxes to speak of and is drawn as the flat sprite mesh
// the viewmodel uses for it.
Ref<ArrayMesh> DroppedItems::mesh_of(int32_t block_id, const Ref<Texture2D>& tex) const {
    if (meshes_.has(block_id)) {
        return meshes_[block_id];
    }
    Ref<ArrayMesh> mesh;
    if (BlockTextures::is_item(block_id)) {
        mesh = mesh_from(ViewmodelMeshes::build_item_mesh(tex));
    } else {
        Array boxes;
        if (chunks_ != nullptr) {
            const Array selection = chunks_->get_selection_boxes(block_id);
            for (int64_t i = 0; i < selection.size(); ++i) {
                const PackedFloat32Array box = selection[i];
                PackedFloat32Array six;
                for (int64_t c = 0; c < box.size() && c < 6; ++c) {
                    six.append(box[c]);
                }
                if (six.size() == 6) {
                    boxes.append(six);
                }
            }
        }
        if (boxes.is_empty()) {
            // No world to ask, or a block with no boxes at all: a full cube is what
            // the registry answers with too.
            PackedFloat32Array cube;
            cube.append(0.0);
            cube.append(0.0);
            cube.append(0.0);
            cube.append(1.0);
            cube.append(1.0);
            cube.append(1.0);
            boxes.append(cube);
        }
        mesh = mesh_from(ViewmodelMeshes::build_shaped_mesh(boxes));
    }
    meshes_[block_id] = mesh;
    return mesh;
}

Ref<ArrayMesh> DroppedItems::mesh_from(const Dictionary& data) const {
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

Vector3 DroppedItems::mesh_centre(int32_t block_id) const {
    const Ref<ArrayMesh> mesh = mesh_of(block_id, BlockTextures::get_texture(block_id));
    return mesh.is_valid() ? mesh->get_aabb().get_center() : Vector3();
}

// The block's own texture, running the world's light model instead of the engine's:
// a dropped item has to look like the ground it lands on at noon, at midnight and in
// a cave, and Godot's sky/ambient know about none of those. The day/night half is
// pushed into the material once a frame; the light of the cell an item lies in is
// per item, set in draw_item.
Ref<ShaderMaterial> DroppedItems::material_of(int32_t block_id, const Ref<Texture2D>& tex) const {
    if (materials_.has(block_id)) {
        return materials_[block_id];
    }
    // A function-local static: the load happens on the first material, not at DLL
    // load, and the shader is one resource for every block id.
    static const Ref<Shader> item_shader = ResourceLoader::get_singleton()->load(
        "res://assets/shaders/item_shader.gdshader");
    Ref<ShaderMaterial> mat;
    mat.instantiate();
    mat->set_shader(item_shader);
    mat->set_shader_parameter("albedo_texture", tex);
    // An item's sprite mesh needs its transparent texels cut away; a block's
    // textures are fully opaque and the scissor can only punch holes in them where a
    // UV rounds onto a texel boundary.
    mat->set_shader_parameter("alpha_scissor", BlockTextures::is_item(block_id) ? 0.5 : 0.0);
    materials_[block_id] = mat;
    return mat;
}

double DroppedItems::pop_growth(int32_t count) const {
    if (merge_scale(count) >= kMergeScaleMax - 0.001) {
        return kPopGrowth * kPopGrowthAtMax;
    }
    return kPopGrowth;
}

// Put the node where the body is, and draw it: the body's own size times the pop a
// merge is playing, the fade of its last seconds, and the eased light of the cell
// it lies in.
void DroppedItems::draw_item(Dictionary item, double delta) {
    Node3D* node = live_node(item);
    if (node == nullptr) {
        return;
    }
    node->set_global_position(Vector3(item["position"]));
    // Its own age is its opacity, on the core's curve (`item_body::fade_of`): a pile fades
    // over the same last seconds here and in V1, because both ask the one function.
    const double fade = static_cast<double>(
        VoxelEngine::item_body::fade_of(static_cast<double>(item["age"])));
    // The cell the body is in, eased rather than taken raw: the cell light is a step
    // function of position, so a body rolling across a boundary would otherwise
    // change brightness in one frame. The eased value lives on the item, like the fade.
    const Vector4 cell_light = light_at(Vector3(item["position"]));
    Vector4 light = item.get("light", cell_light);
    light = ease_light(light, cell_light, delta);
    item["light"] = light;
    MeshInstance3D* mesh_instance = child_mesh(node);
    if (mesh_instance != nullptr) {
        const int32_t count = static_cast<int32_t>(static_cast<int64_t>(item["count"]));
        double draw_scale = kBaseScale * merge_scale(count);
        double pop = static_cast<double>(item.get("pop", 0.0));
        if (pop > 0.0) {
            pop = dmax(pop - delta, 0.0);
            item["pop"] = pop;
            draw_scale *= 1.0 + pop_growth(count) * std::sin(Math_PI * (1.0 - pop / kPopTime));
        }
        mesh_instance->set_scale(Vector3(1, 1, 1) * draw_scale);
        // Per instance, not per material: every dropped block of one kind shares one
        // material, and each item's fade and the cell it lies in are its own.
        mesh_instance->set_instance_shader_parameter("item_fade", fade);
        mesh_instance->set_instance_shader_parameter("item_light", light);
    }
}
