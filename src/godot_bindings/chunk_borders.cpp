#include "godot_bindings/chunk_borders.hpp"

#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {
const Color kGridColor(0.35F, 0.85F, 1.0F, 0.42F);
const Color kPlayerChunkColor(1.0F, 0.8F, 0.15F, 0.95F);
} // namespace

void ChunkBorders::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_enabled", "on"), &ChunkBorders::set_enabled);
    ClassDB::bind_method(D_METHOD("is_enabled"), &ChunkBorders::is_enabled);
    ClassDB::bind_method(D_METHOD("get_built_chunk"), &ChunkBorders::get_built_chunk);
    ClassDB::bind_method(D_METHOD("get_mesh_instance"), &ChunkBorders::get_mesh_instance);
    ClassDB::bind_method(D_METHOD("get_chunk_size"), &ChunkBorders::get_chunk_size);

    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3I, "built_chunk"), "", "get_built_chunk");
}

void ChunkBorders::_ready() {
    material_.instantiate();
    material_->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    material_->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
    material_->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
    // See the header: an overlay that hides inside terrain cannot show a seam.
    material_->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
    Node* engine = get_node_or_null(NodePath("/root/Main/ChunkManager"));
    if (engine != nullptr && engine->has_method("get_chunk_size")) {
        const int64_t size = engine->call("get_chunk_size");
        if (size > 0) chunk_size_ = static_cast<int32_t>(size);
    }
}

void ChunkBorders::_unhandled_input(const Ref<InputEvent>& event) {
    if (!event.is_valid() || !event->is_action_pressed(StringName(kToggleAction), false) ||
        event->is_echo()) {
        return;
    }
    // The combo is F3+B: the action stays bound to B alone because the InputMap cannot hold a
    // modifier key in an event, so the debug key has to be held for B on its own to do nothing.
    Input* input = Input::get_singleton();
    if (input == nullptr || !input->is_key_pressed(Key::KEY_F3)) return;
    // Gameplay only, like the other debug keys: with the mouse released (chat, inventory, a menu)
    // the key belongs to whatever is open.
    if (input->get_mouse_mode() != Input::MOUSE_MODE_CAPTURED) return;
    set_enabled(!enabled_);
}

void ChunkBorders::_process(double /*delta*/) {
    if (!enabled_) return;
    Node3D* body = player();
    if (body == nullptr) return;
    const Vector3i chunk = chunk_of(body->get_global_position());
    if (chunk == built_chunk_) return;
    build(chunk);
}

void ChunkBorders::set_enabled(bool on) {
    enabled_ = on;
    if (!on) {
        if (MeshInstance3D* node = instance()) {
            node->set_visible(false);
        }
        // Re-enabling redraws even if the player has not moved: a scene reload and a chunk-size
        // change both land here.
        built_chunk_ = Vector3i(0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF);
        return;
    }
    ensure_instance();
    if (MeshInstance3D* node = instance()) {
        apply_material();
        node->set_visible(true);
        built_chunk_ = Vector3i(0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF);
    }
}

void ChunkBorders::build(const Vector3i& chunk) {
    built_chunk_ = chunk;
    ensure_instance();
    MeshInstance3D* node = instance();
    if (node == nullptr) return;
    if (!mesh_.is_valid()) {
        mesh_.instantiate();
        node->set_mesh(mesh_);
    }

    const int32_t x_lo = chunk.x - kRadiusChunks;
    const int32_t x_hi = chunk.x + kRadiusChunks;
    const int32_t z_lo = chunk.z - kRadiusChunks;
    const int32_t z_hi = chunk.z + kRadiusChunks;
    const double y_lo = static_cast<double>(chunk.y * chunk_size_) - kVerticalSpan;
    const double y_hi = static_cast<double>((chunk.y + 1) * chunk_size_) + kVerticalSpan;

    mesh_->clear_surfaces();
    mesh_->surface_begin(Mesh::PRIMITIVE_LINES, material_);

    // Verticals at every grid intersection, i.e. at every chunk corner. The four around the
    // player's own chunk are the bright colour: they are the two boundaries (x and z) a seam in
    // front of the player actually lies on.
    for (int32_t gx = x_lo; gx <= x_hi + 1; ++gx) {
        for (int32_t gz = z_lo; gz <= z_hi + 1; ++gz) {
            const bool own = gx >= chunk.x && gx <= chunk.x + 1 && gz >= chunk.z &&
                             gz <= chunk.z + 1;
            const Color color = own ? kPlayerChunkColor : kGridColor;
            const double x = static_cast<double>(gx * chunk_size_);
            const double z = static_cast<double>(gz * chunk_size_);
            line(Vector3(x, y_lo, z), Vector3(x, y_hi, z), color);
        }
    }

    // The floor and ceiling of the player's chunk slice, one square per chunk. Both planes are what
    // makes a chunk's height readable; only their corners meet the verticals.
    const int32_t floor_y = chunk.y * chunk_size_;
    const int32_t ceil_y = (chunk.y + 1) * chunk_size_;
    for (int32_t cx = x_lo; cx <= x_hi; ++cx) {
        for (int32_t cz = z_lo; cz <= z_hi; ++cz) {
            const bool own = cx == chunk.x && cz == chunk.z;
            const Color color = own ? kPlayerChunkColor : kGridColor;
            square(cx, floor_y, cz, color);
            square(cx, ceil_y, cz, color);
        }
    }

    mesh_->surface_end();
    node->set_visible(true);
}

void ChunkBorders::square(int32_t cx, int32_t plane_y, int32_t cz, const Color& color) {
    const double x = static_cast<double>(cx * chunk_size_);
    const double z = static_cast<double>(cz * chunk_size_);
    const double y = static_cast<double>(plane_y);
    const double side = static_cast<double>(chunk_size_);
    const Vector3 p00(x, y, z);
    const Vector3 p10(x + side, y, z);
    const Vector3 p11(x + side, y, z + side);
    const Vector3 p01(x, y, z + side);
    line(p00, p10, color);
    line(p10, p11, color);
    line(p11, p01, color);
    line(p01, p00, color);
}

void ChunkBorders::line(const Vector3& a, const Vector3& b, const Color& color) {
    // ImmediateMesh takes a colour per vertex; both ends carry the same one.
    mesh_->surface_set_color(color);
    mesh_->surface_add_vertex(a);
    mesh_->surface_set_color(color);
    mesh_->surface_add_vertex(b);
}

void ChunkBorders::ensure_instance() {
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    if (scene_root == nullptr) return;
    MeshInstance3D* node = instance();
    if (node != nullptr && node->get_parent() == scene_root) return;
    if (node != nullptr) {
        node->queue_free();
        mesh_id_ = 0;
    }
    if (!mesh_.is_valid()) mesh_.instantiate();
    node = memnew(MeshInstance3D);
    node->set_name(StringName("ChunkBorders"));
    node->set_mesh(mesh_);
    node->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    node->set_visible(false);
    node->set_material_override(material_);
    scene_root->add_child(node);
    mesh_id_ = node->get_instance_id();
}

void ChunkBorders::apply_material() {
    if (MeshInstance3D* node = instance()) {
        node->set_material_override(material_);
    }
}

MeshInstance3D* ChunkBorders::instance() {
    if (mesh_id_ == 0) return nullptr;
    MeshInstance3D* node = Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(mesh_id_));
    if (node == nullptr) mesh_id_ = 0;
    return node;
}

Node3D* ChunkBorders::player() const {
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    if (scene_root == nullptr) return nullptr;
    return Object::cast_to<Node3D>(scene_root->get_node_or_null(NodePath("Player")));
}

Vector3i ChunkBorders::chunk_of(const Vector3& at) const {
    const double size = static_cast<double>(chunk_size_);
    return Vector3i(static_cast<int32_t>(std::floor(at.x / size)),
                    static_cast<int32_t>(std::floor(at.y / size)),
                    static_cast<int32_t>(std::floor(at.z / size)));
}
