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

double DroppedItems::body_reach(const Array& boxes, const Vector3& centre) const {
    double reach = 0.0;
    for (int64_t i = 0; i < boxes.size(); ++i) {
        const Dictionary box = boxes[i];
        const Vector3 lo = box["lo"];
        const Vector3 hi = box["hi"];
        const Vector3 box_centre = (lo + hi) * 0.5 - centre;
        const Vector3 half = (hi - lo) * 0.5;
        reach = dmax(reach, box_centre.length() + half.length());
    }
    return reach;
}

// A body's points: every box's surface laid out kSurfacePoints to an axis, in the
// body's own space. Only the shell -- the inside of a box never touches anything.
Array DroppedItems::body_points(const Array& boxes, const Vector3& centre) const {
    Array out;
    const int32_t n = kSurfacePoints;
    for (int64_t b = 0; b < boxes.size(); ++b) {
        const Dictionary box = boxes[b];
        const Vector3 lo = box["lo"];
        const Vector3 hi = box["hi"];
        const Vector3 box_centre = (lo + hi) * 0.5 - centre;
        const Vector3 half = (hi - lo) * 0.5;
        for (int32_t ix = 0; ix < n; ++ix) {
            for (int32_t iy = 0; iy < n; ++iy) {
                for (int32_t iz = 0; iz < n; ++iz) {
                    if (ix != 0 && ix != n - 1 && iy != 0 && iy != n - 1 && iz != 0
                        && iz != n - 1) {
                        continue;
                    }
                    const double span = static_cast<double>(n - 1);
                    const double fx = static_cast<double>(ix) / span * 2.0 - 1.0;
                    const double fy = static_cast<double>(iy) / span * 2.0 - 1.0;
                    const double fz = static_cast<double>(iz) / span * 2.0 - 1.0;
                    out.append(box_centre + Vector3(half.x * fx, half.y * fy, half.z * fz));
                }
            }
        }
    }
    return out;
}

// The body's inertia tensor about its own origin, as a diagonal in its own space:
// each box's own formula moved out to where that box sits (the parallel axis
// theorem), summed and divided by the volume. Unit mass, not volume, because the
// solve's impulse denominator has already taken 1/m to be 1.
Vector3 DroppedItems::inertia_of(const Array& boxes, const Vector3& centre) const {
    Vector3 total;
    double volume = 0.0;
    for (int64_t i = 0; i < boxes.size(); ++i) {
        const Dictionary box = boxes[i];
        const Vector3 lo = box["lo"];
        const Vector3 hi = box["hi"];
        const Vector3 box_centre = (lo + hi) * 0.5 - centre;
        const Vector3 half = (hi - lo) * 0.5;
        const double m = dmax(half.x * half.y * half.z * 8.0, 0.0001);
        volume += m;
        total.x += m * (half.y * half.y + half.z * half.z) / 3.0
            + m * (box_centre.y * box_centre.y + box_centre.z * box_centre.z);
        total.y += m * (half.x * half.x + half.z * half.z) / 3.0
            + m * (box_centre.x * box_centre.x + box_centre.z * box_centre.z);
        total.z += m * (half.x * half.x + half.y * half.y) / 3.0
            + m * (box_centre.x * box_centre.x + box_centre.y * box_centre.y);
    }
    total = total / dmax(volume, 0.0001);
    // A numerical floor per axis, as a share of the body's own largest one: a very
    // thin axis would otherwise take a contact the way a bare rod does and drill.
    const double floor_m = dmax(total.x, dmax(total.y, total.z)) * 0.1;
    return Vector3(dmax(total.x, floor_m), dmax(total.y, floor_m), dmax(total.z, floor_m));
}

// The boxes a body is drawn and solved as, at `body_scale`: the block's OWN shape
// boxes, so a slab is a half block and a stair is its two. An item is its own mesh's
// bounds -- the sprite's silhouette at the width its mesh was extruded to.
Array DroppedItems::boxes_of(int32_t block_id, double body_scale) const {
    Array out;
    if (BlockTextures::is_item(block_id)) {
        const Ref<ArrayMesh> mesh = mesh_of(block_id, BlockTextures::get_texture(block_id));
        Vector3 size(1, 1, 1);
        if (mesh.is_valid()) {
            size = mesh->get_aabb().size;
        }
        size = Vector3(dmax(size.x, kItemThickness), dmax(size.y, kItemThickness),
                       dmax(size.z, kItemThickness));
        const Vector3 half = size * 0.5;
        Dictionary box;
        box["lo"] = -half;
        box["hi"] = half;
        out.append(box);
        return scaled_boxes(out, body_scale);
    }
    if (chunks_ != nullptr) {
        const Array boxes = chunks_->get_selection_boxes(block_id);
        for (int64_t i = 0; i < boxes.size(); ++i) {
            const PackedFloat32Array b = boxes[i];
            if (b.size() < 6) {
                continue;
            }
            Dictionary box;
            box["lo"] = Vector3(b[0], b[1], b[2]);
            box["hi"] = Vector3(b[3], b[4], b[5]);
            out.append(box);
        }
    }
    if (out.is_empty()) {
        Dictionary box;
        box["lo"] = Vector3();
        box["hi"] = Vector3(1, 1, 1);
        out.append(box);
    }
    return scaled_boxes(out, body_scale);
}

// A shape's own boxes at `body_scale`, shrunk about the centre of their bounds: the
// node's origin IS that centre and the mesh is drawn about it too, so the drawn
// thing and the solved thing stay one box in one place whatever the factor is.
Array DroppedItems::scaled_boxes(const Array& boxes, double body_scale) const {
    const Vector3 centre = body_centre(boxes);
    Array out;
    for (int64_t i = 0; i < boxes.size(); ++i) {
        const Dictionary box = boxes[i];
        const Vector3 lo = box["lo"];
        const Vector3 hi = box["hi"];
        Dictionary scaled;
        scaled["lo"] = centre + (lo - centre) * body_scale;
        scaled["hi"] = centre + (hi - centre) * body_scale;
        out.append(scaled);
    }
    return out;
}

// The factor a stack of `count` is drawn at, on top of the base: a single item is 1,
// and a pile grows by the step per doubling of the count, up to the cap.
double DroppedItems::merge_scale(int32_t count) const {
    if (count <= 1) {
        return 1.0;
    }
    const double log2_count = std::log(static_cast<double>(count)) / std::log(2.0);
    const double grown = 1.0 + kMergeScaleStep * log2_count;
    return grown < kMergeScaleMax ? grown : kMergeScaleMax;
}

void DroppedItems::bounds(const Array& boxes, Vector3& lo, Vector3& hi) {
    const Dictionary first = boxes[0];
    lo = first["lo"];
    hi = first["hi"];
    for (int64_t i = 0; i < boxes.size(); ++i) {
        const Dictionary box = boxes[i];
        lo = lo.min(static_cast<Vector3>(box["lo"]));
        hi = hi.max(static_cast<Vector3>(box["hi"]));
    }
}

Vector3 DroppedItems::body_centre(const Array& boxes) const {
    Vector3 lo;
    Vector3 hi;
    bounds(boxes, lo, hi);
    return (lo + hi) * 0.5;
}

Vector3 DroppedItems::body_size(const Array& boxes) const {
    Vector3 lo;
    Vector3 hi;
    bounds(boxes, lo, hi);
    return (hi - lo).abs().max(Vector3(0.01, 0.01, 0.01));
}

void DroppedItems::rebuild_body(Dictionary item, int32_t block_id, int32_t count) {
    const double body_scale = kBaseScale * merge_scale(count);
    const Array boxes = boxes_of(block_id, body_scale);
    const Vector3 centre = body_centre(boxes);
    item["size"] = body_size(boxes);
    item["half"] = static_cast<Vector3>(item["size"]) * 0.5;
    item["inertia"] = inertia_of(boxes, centre);
    item["radius"] = body_reach(boxes, centre);
    // The body's shape in the table the solver is handed: its boxes and points,
    // flattened once for every block id at every count.
    item["shape"] = shape_row(block_id, count, box_offsets(boxes, centre), box_halves(boxes),
                              body_points(boxes, centre));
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

Array DroppedItems::box_offsets(const Array& boxes, const Vector3& centre) const {
    Array out;
    for (int64_t i = 0; i < boxes.size(); ++i) {
        const Dictionary box = boxes[i];
        const Vector3 lo = box["lo"];
        const Vector3 hi = box["hi"];
        out.append((lo + hi) * 0.5 - centre);
    }
    return out;
}

Array DroppedItems::box_halves(const Array& boxes) const {
    Array out;
    for (int64_t i = 0; i < boxes.size(); ++i) {
        const Dictionary box = boxes[i];
        const Vector3 lo = box["lo"];
        const Vector3 hi = box["hi"];
        out.append(((hi - lo) * 0.5).max(Vector3(0.01, 0.01, 0.01)));
    }
    return out;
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
    double fade = 1.0;
    const double left = kLifetime - static_cast<double>(item["age"]);
    if (left < kFadeTime) {
        fade = (left / kFadeTime < 0.0 ? 0.0 : (left / kFadeTime > 1.0 ? 1.0 : left / kFadeTime));
    }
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
