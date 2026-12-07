#include "godot_bindings/block_icon_renderer.hpp"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

// The unit cube's faces, in the engine's own face order: +X, -X, +Y, -Y, +Z, -Z. Each
// face is written counter-clockwise from outside, with texture-top at the world top,
// and gets its own surface so a full block can carry one texture per face.
struct Face {
    Vector3 normal;
    Vector3 verts[4];
};

// `const`, not `constexpr`: a `Vector3` is built by a constructor the compiler cannot
// fold, so the table is constant-initialized at load instead. It holds no interface
// pointer, so a namespace-scope table is safe here (the godot-type ban is about
// containers whose constructor reaches the gdextension function table).
const Face kFaces[6] = {
    {Vector3(1, 0, 0),
     {Vector3(0.5, -0.5, 0.5), Vector3(0.5, 0.5, 0.5), Vector3(0.5, 0.5, -0.5),
      Vector3(0.5, -0.5, -0.5)}},
    {Vector3(-1, 0, 0),
     {Vector3(-0.5, -0.5, -0.5), Vector3(-0.5, 0.5, -0.5), Vector3(-0.5, 0.5, 0.5),
      Vector3(-0.5, -0.5, 0.5)}},
    {Vector3(0, 1, 0),
     {Vector3(-0.5, 0.5, -0.5), Vector3(0.5, 0.5, -0.5), Vector3(0.5, 0.5, 0.5),
      Vector3(-0.5, 0.5, 0.5)}},
    {Vector3(0, -1, 0),
     {Vector3(-0.5, -0.5, 0.5), Vector3(0.5, -0.5, 0.5), Vector3(0.5, -0.5, -0.5),
      Vector3(-0.5, -0.5, -0.5)}},
    {Vector3(0, 0, 1),
     {Vector3(-0.5, -0.5, 0.5), Vector3(-0.5, 0.5, 0.5), Vector3(0.5, 0.5, 0.5),
      Vector3(0.5, -0.5, 0.5)}},
    {Vector3(0, 0, -1),
     {Vector3(0.5, -0.5, -0.5), Vector3(0.5, 0.5, -0.5), Vector3(-0.5, 0.5, -0.5),
      Vector3(-0.5, -0.5, -0.5)}},
};

// Texture-top is the world top on every face, which is the UV order the icon art and
// the block textures are authored in.
void append_face(const Face& face, PackedVector3Array& verts, PackedVector2Array& uvs,
                 PackedVector3Array& normals, PackedInt32Array& indices, int32_t base) {
    for (int32_t i = 0; i < 4; ++i) {
        verts.push_back(face.verts[i]);
        normals.push_back(face.normal);
    }
    uvs.push_back(Vector2(0.0, 1.0));
    uvs.push_back(Vector2(0.0, 0.0));
    uvs.push_back(Vector2(1.0, 0.0));
    uvs.push_back(Vector2(1.0, 1.0));
    indices.push_back(base + 0);
    indices.push_back(base + 1);
    indices.push_back(base + 2);
    indices.push_back(base + 0);
    indices.push_back(base + 2);
    indices.push_back(base + 3);
}

} // namespace

Ref<ArrayMesh> BlockIconRenderer::build_block_mesh(const Dictionary& definition) {
    const String shape = definition.get("shape", String());
    if (!shape.is_empty()) {
        return build_shaped_mesh(shape);
    }

    const Array visible_faces = definition.get("visible_faces", Array());
    bool any_visible = false;
    for (int32_t i = 0; i < 6; ++i) {
        if (i >= visible_faces.size() || static_cast<bool>(visible_faces[i])) {
            any_visible = true;
            break;
        }
    }
    if (!any_visible) {
        return Ref<ArrayMesh>();
    }

    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    for (int32_t i = 0; i < 6; ++i) {
        if (i < visible_faces.size() && !static_cast<bool>(visible_faces[i])) {
            continue;
        }
        Array arrays;
        arrays.resize(Mesh::ARRAY_MAX);
        PackedVector3Array verts;
        PackedVector2Array uvs;
        PackedVector3Array normals;
        PackedInt32Array indices;
        append_face(kFaces[i], verts, uvs, normals, indices, 0);
        arrays[Mesh::ARRAY_VERTEX] = verts;
        arrays[Mesh::ARRAY_TEX_UV] = uvs;
        arrays[Mesh::ARRAY_NORMAL] = normals;
        arrays[Mesh::ARRAY_INDEX] = indices;
        mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    }
    return mesh;
}

// A shaped block (slab, stair, wall, pole) is one surface holding a unit cube per
// selection box of its resolved shape: the icon's silhouette is the block's own
// collision, which is what a player recognises. Boxes are local to the cell (0..1), the
// form every shape registry path produces.
Ref<ArrayMesh> BlockIconRenderer::build_shaped_mesh(const String& shape) {
    const PackedStringArray parts = shape.split("/");
    const String shape_type = parts.size() > 0 ? parts[0] : shape;
    const String shape_variant = parts.size() >= 2 ? parts[1] : String();

    if (!block_shapes_.has(shape_type)) {
        UtilityFunctions::print(String("Shape type not found: ") + shape_type);
        return Ref<ArrayMesh>();
    }
    Variant variant_data = block_shapes_[shape_type];
    if (!shape_variant.is_empty()) {
        const Dictionary shapes = variant_data;
        if (!shapes.has(shape_variant)) {
            UtilityFunctions::print(String("Shape variant not found: ") + shape_variant);
            return Ref<ArrayMesh>();
        }
        variant_data = shapes[shape_variant];
    }
    const Dictionary data = variant_data;
    const Array boxes = data.get("selection_boxes", Array());
    if (boxes.is_empty()) {
        UtilityFunctions::print("No selection boxes for shape");
        return Ref<ArrayMesh>();
    }

    PackedVector3Array all_verts;
    PackedVector2Array all_uvs;
    PackedVector3Array all_normals;
    PackedInt32Array all_indices;
    int32_t offset = 0;
    for (int32_t b = 0; b < boxes.size(); ++b) {
        const Array box = boxes[b];
        if (box.size() < 6) {
            continue;
        }
        const double min_x = box[0];
        const double min_y = box[1];
        const double min_z = box[2];
        const double max_x = box[3];
        const double max_y = box[4];
        const double max_z = box[5];
        const Face faces[6] = {
            {Vector3(1, 0, 0),
             {Vector3(max_x, min_y, max_z), Vector3(max_x, max_y, max_z),
              Vector3(max_x, max_y, min_z), Vector3(max_x, min_y, min_z)}},
            {Vector3(-1, 0, 0),
             {Vector3(min_x, min_y, max_z), Vector3(min_x, max_y, max_z),
              Vector3(min_x, max_y, min_z), Vector3(min_x, min_y, min_z)}},
            {Vector3(0, 1, 0),
             {Vector3(min_x, max_y, min_z), Vector3(max_x, max_y, min_z),
              Vector3(max_x, max_y, max_z), Vector3(min_x, max_y, max_z)}},
            {Vector3(0, -1, 0),
             {Vector3(min_x, min_y, min_z), Vector3(max_x, min_y, min_z),
              Vector3(max_x, min_y, max_z), Vector3(min_x, min_y, max_z)}},
            {Vector3(0, 0, 1),
             {Vector3(min_x, min_y, min_z), Vector3(min_x, max_y, min_z),
              Vector3(max_x, max_y, min_z), Vector3(max_x, min_y, min_z)}},
            {Vector3(0, 0, -1),
             {Vector3(min_x, min_y, max_z), Vector3(min_x, max_y, max_z),
              Vector3(max_x, max_y, max_z), Vector3(max_x, min_y, max_z)}},
        };
        for (const Face& face : faces) {
            append_face(face, all_verts, all_uvs, all_normals, all_indices, offset);
            offset += 4;
        }
    }

    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = all_verts;
    arrays[Mesh::ARRAY_TEX_UV] = all_uvs;
    arrays[Mesh::ARRAY_NORMAL] = all_normals;
    arrays[Mesh::ARRAY_INDEX] = all_indices;
    mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    return mesh;
}
