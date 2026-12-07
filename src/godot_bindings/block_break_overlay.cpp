#include "godot_bindings/block_break_overlay.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/player_controller.hpp"
#include "godot_bindings/viewmodel_meshes.hpp"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr const char* kCrackDirectory = "res://assets/textures/animated/";
constexpr int32_t kCrackCount = 10;
constexpr const char* kPlayerPath = "/root/Main/Player";
constexpr const char* kChunkManagerPath = "/root/Main/ChunkManager";
// A hair over the box on every axis, so a crack face sits just in front of the block's
// own face instead of z-fighting with it.
constexpr double kFaceLift = 1.002;

} // namespace

void BlockBreakOverlay::_ready() {
    material_.instantiate();
    material_->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    material_->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
    material_->set_cull_mode(BaseMaterial3D::CULL_BACK);
    material_->set_render_priority(12);
    // 16x16 crack textures stay crisp when scaled up over a block face.
    material_->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
    cube_ = build_cube_mesh();

    for (int32_t i = 0; i < kCrackCount; ++i) {
        const String path = String(kCrackDirectory) + "l0_sprite_" +
                            String::num_int64(i + 1).pad_zeros(2) + ".png";
        const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(path);
        cracks_.push_back(Ref<Texture2D>(Object::cast_to<Texture2D>(loaded.ptr())));
    }

    player_ = get_node_or_null(kPlayerPath);
    player_state_ =
        player_ == nullptr ? nullptr : Object::cast_to<::PlayerController>(player_);
    Node* const world = get_node_or_null(kChunkManagerPath);
    world_ = world == nullptr ? nullptr : Object::cast_to<VoxelEngine::ChunkManager>(world);
}

Ref<ArrayMesh> BlockBreakOverlay::build_cube_mesh() {
    // Shared cube geometry (the ViewmodelMeshes binding): texture-top is world-top on
    // every face, so the crack pattern is centred and oriented identically across all
    // six faces — a BoxMesh rotates the top and bottom UVs.
    const Dictionary data = ViewmodelMeshes::build_cube_mesh();
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    if (!data.is_empty()) {
        arrays[Mesh::ARRAY_VERTEX] = data.get("verts", PackedVector3Array());
        arrays[Mesh::ARRAY_TEX_UV] = data.get("uvs", PackedVector2Array());
        arrays[Mesh::ARRAY_NORMAL] = data.get("normals", PackedVector3Array());
        arrays[Mesh::ARRAY_INDEX] = data.get("indices", PackedInt32Array());
    }
    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    if (!data.is_empty()) {
        mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    }
    return mesh;
}

void BlockBreakOverlay::_process(double delta) {
    (void)delta;
    if (player_state_ == nullptr || world_ == nullptr) {
        set_parts_visible(false);
        return;
    }
    const Dictionary state = player_state_->get_break_state();
    if (!static_cast<bool>(state.get("active", false))) {
        set_parts_visible(false);
        return;
    }

    const Vector3i cell(static_cast<int32_t>(state.get("x", 0)),
                        static_cast<int32_t>(state.get("y", 0)),
                        static_cast<int32_t>(state.get("z", 0)));
    const int32_t block_id = world_->get_block(cell.x, cell.y, cell.z);
    const Array boxes = world_->get_selection_boxes_at(block_id, cell.x, cell.y, cell.z);
    if (!built_ || cell != cell_ || block_id != block_id_ || !same_boxes(boxes)) {
        rebuild(cell, block_id, boxes);
    }

    const int32_t stage = static_cast<int32_t>(state.get("stage", 0));
    if (stage >= 0 && stage < static_cast<int32_t>(cracks_.size()) && cracks_[stage].is_valid()) {
        material_->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, cracks_[stage]);
    }
    set_parts_visible(true);
}

// One unit cube per box, scaled to the box and centred on it: the shared cube is a unit
// block centred on its origin, so a box is a scale and the box's own centre, with no
// per-shape geometry to build. Boxes are local to the cell (0..1), the form every shape
// registry path produces.
void BlockBreakOverlay::rebuild(const Vector3i& cell, int32_t block_id, const Array& boxes) {
    cell_ = cell;
    block_id_ = block_id;
    boxes_ = boxes.duplicate();
    built_ = true;
    for (MeshInstance3D* part : parts_) {
        part->queue_free();
    }
    parts_.clear();

    for (int64_t i = 0; i < boxes.size(); ++i) {
        const PackedFloat32Array box = boxes[i];
        if (box.size() < 6) {
            continue;
        }
        const Vector3 low(box[0], box[1], box[2]);
        const Vector3 high(box[3], box[4], box[5]);
        const Vector3 size = high - low;
        if (size.x <= 0.0 || size.y <= 0.0 || size.z <= 0.0) {
            continue;
        }
        MeshInstance3D* part = memnew(MeshInstance3D);
        part->set_mesh(cube_);
        part->set_material_override(material_);
        part->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
        part->set_scale(size * kFaceLift);
        part->set_position(Vector3(cell) + (low + high) * 0.5);
        add_child(part);
        parts_.push_back(part);
    }
}

bool BlockBreakOverlay::same_boxes(const Array& boxes) const {
    if (boxes.size() != boxes_.size()) {
        return false;
    }
    for (int64_t i = 0; i < boxes.size(); ++i) {
        const PackedFloat32Array a = boxes[i];
        const PackedFloat32Array b = boxes_[i];
        if (a.size() != b.size()) {
            return false;
        }
        for (int64_t j = 0; j < a.size(); ++j) {
            // Packed arrays compare by value; the closeness is the shape's own float
            // rounding, which must not read as a new target.
            if (std::abs(a[j] - b[j]) > 1e-5F) {
                return false;
            }
        }
    }
    return true;
}

void BlockBreakOverlay::set_parts_visible(bool on) {
    for (MeshInstance3D* part : parts_) {
        part->set_visible(on);
    }
}

void BlockBreakOverlay::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &BlockBreakOverlay::step);
    ClassDB::bind_method(D_METHOD("get_part_count"), &BlockBreakOverlay::get_part_count);
}
