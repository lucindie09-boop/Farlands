#include "godot_bindings/hitbox_overlay.hpp"

#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
const Color kPlayerColor(0.4F, 1.0F, 0.45F, 0.95F);
const Color kMobColor(1.0F, 0.3F, 0.3F, 0.85F);
// The groups a body can be found in. Anything that joins one of these is drawn with a mob's box; a
// new mob joins a group and is listed here, exactly like the Entities row's own list in the debug
// screen.
const char* const kMobGroups[] = {"goblin"};
} // namespace

void HitboxOverlay::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_enabled", "on"), &HitboxOverlay::set_enabled);
    ClassDB::bind_method(D_METHOD("is_enabled"), &HitboxOverlay::is_enabled);
    ClassDB::bind_method(D_METHOD("get_mesh_instance"), &HitboxOverlay::get_mesh_instance);
    ClassDB::bind_method(D_METHOD("get_drawn_boxes"), &HitboxOverlay::get_drawn_boxes);

    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
}

void HitboxOverlay::_ready() {
    material_.instantiate();
    material_->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    material_->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
    material_->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
    // See the header: a body inside a wall or under a liquid is one of the boxes worth seeing, and
    // a box clipped by terrain cannot show it.
    material_->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
}

void HitboxOverlay::_unhandled_input(const Ref<InputEvent>& event) {
    if (!event.is_valid() || !event->is_action_pressed(StringName(kToggleAction), false) ||
        event->is_echo()) {
        return;
    }
    // The combo is F3+H: the action stays bound to H alone because the InputMap cannot hold a
    // modifier key in an event. Same rule as the chunk grid's F3+B.
    Input* input = Input::get_singleton();
    if (input == nullptr || !input->is_key_pressed(Key::KEY_F3)) return;
    if (input->get_mouse_mode() != Input::MOUSE_MODE_CAPTURED) return;
    set_enabled(!enabled_);
}

void HitboxOverlay::_process(double /*delta*/) {
    if (!enabled_) return;
    build();
}

void HitboxOverlay::set_enabled(bool on) {
    enabled_ = on;
    if (!on) {
        if (MeshInstance3D* node = instance()) {
            node->set_visible(false);
        }
        return;
    }
    ensure_instance();
    if (MeshInstance3D* node = instance()) {
        apply_material();
        node->set_visible(true);
        build();
    }
}

void HitboxOverlay::build() {
    drawn_.clear();
    ensure_instance();
    MeshInstance3D* instance_node = instance();
    if (instance_node == nullptr) return;
    SceneTree* tree = get_tree();
    if (tree == nullptr) return;

    const Vector3 standing(kStandingX, kStandingY, kStandingX);
    Node3D* body_node = player();
    const Vector3 focus = body_node != nullptr ? body_node->get_global_position() : Vector3();
    if (body_node != nullptr) {
        const Vector3 size = size_of(body_node, standing);
        Dictionary box;
        box["centre"] = body_centre(focus, size);
        box["size"] = size;
        box["kind"] = String("player");
        drawn_.push_back(box);
    }

    for (const char* group : kMobGroups) {
        const Array nodes = tree->get_nodes_in_group(StringName(group));
        for (int64_t i = 0; i < nodes.size(); ++i) {
            if (drawn_.size() >= kMaxBodies) break;
            Node* node = Object::cast_to<Node>(nodes[i]);
            Node3D* body = Object::cast_to<Node3D>(node);
            if (body == nullptr) continue;
            // The node is the centre of the footprint, and the box stands on its feet.
            const Vector3 at = body->get_global_position();
            if (body_node != nullptr && at.distance_to(focus) > kRadius) continue;
            const Vector3 size = size_of(body, standing);
            Dictionary box;
            box["centre"] = body_centre(at, size);
            box["size"] = size;
            box["kind"] = String("mob");
            drawn_.push_back(box);
        }
    }

    if (!mesh_.is_valid()) {
        mesh_.instantiate();
        instance_node->set_mesh(mesh_);
    }
    mesh_->clear_surfaces();
    mesh_->surface_begin(Mesh::PRIMITIVE_LINES, material_);
    for (int64_t i = 0; i < drawn_.size(); ++i) {
        const Dictionary box = drawn_[i];
        const Vector3 centre = box["centre"];
        const Vector3 size = box["size"];
        const String kind = box["kind"];
        cube(centre, size, kind == String("player") ? kPlayerColor : kMobColor);
    }
    mesh_->surface_end();
    instance_node->set_visible(true);
}

Vector3 HitboxOverlay::body_centre(const Vector3& at, const Vector3& size) const {
    // Half a body above the node's feet, and ON the node in x and z.
    return at + Vector3(0.0, size.y * 0.5, 0.0);
}

Vector3 HitboxOverlay::size_of(Node* body, const Vector3& standing) const {
    if (body == nullptr) return standing;
    if (body->has_method("body_size")) return body->call("body_size");
    if (!body->has_method("is_sneaking")) return standing;
    const bool sneaking = body->call("is_sneaking");
    return sneaking ? Vector3(kStandingX, kSneakingY, kStandingX) : standing;
}

void HitboxOverlay::cube(const Vector3& centre, const Vector3& size, const Color& color) {
    const Vector3 half = size * 0.5;
    Vector3 corners[8];
    for (int32_t i = 0; i < 8; ++i) {
        corners[i] = centre + Vector3((i & 1) != 0 ? half.x : -half.x,
                                      (i & 2) != 0 ? half.y : -half.y,
                                      (i & 4) != 0 ? half.z : -half.z);
    }
    static const int32_t pairs[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3},
                                         {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& pair : pairs) {
        line(corners[pair[0]], corners[pair[1]], color);
    }
}

void HitboxOverlay::line(const Vector3& a, const Vector3& b, const Color& color) {
    mesh_->surface_set_color(color);
    mesh_->surface_add_vertex(a);
    mesh_->surface_set_color(color);
    mesh_->surface_add_vertex(b);
}

void HitboxOverlay::ensure_instance() {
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
    node->set_name(StringName("Hitboxes"));
    node->set_mesh(mesh_);
    node->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    node->set_visible(false);
    node->set_material_override(material_);
    scene_root->add_child(node);
    mesh_id_ = node->get_instance_id();
}

void HitboxOverlay::apply_material() {
    if (MeshInstance3D* node = instance()) {
        node->set_material_override(material_);
    }
}

MeshInstance3D* HitboxOverlay::instance() {
    if (mesh_id_ == 0) return nullptr;
    MeshInstance3D* node = Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(mesh_id_));
    if (node == nullptr) mesh_id_ = 0;
    return node;
}

Node3D* HitboxOverlay::player() const {
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    if (scene_root == nullptr) return nullptr;
    return Object::cast_to<Node3D>(scene_root->get_node_or_null(NodePath("Player")));
}
