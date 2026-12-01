#include "godot_bindings/mob_lights.hpp"

#include "godot_bindings/mob_lights_internal.hpp"

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/node_path.hpp>

using namespace godot;

void MobLights::_bind_methods() {
    using namespace godot;
    ClassDB::bind_method(D_METHOD("_process_lights", "delta"), &MobLights::process_lights);
    ClassDB::bind_method(D_METHOD("_rebuild_bodies"), &MobLights::rebuild_bodies);
    ClassDB::bind_method(D_METHOD("_refresh_carriers"), &MobLights::refresh_carriers);
    ClassDB::bind_method(D_METHOD("_light_in_frustum", "planes", "at", "radius"),
                         &MobLights::light_in_frustum);
    ClassDB::bind_method(D_METHOD("_hand_id", "node", "field", "getter"), &MobLights::hand_id);
    ClassDB::bind_method(D_METHOD("_remember", "positions", "ids"), &MobLights::remember);
    ClassDB::bind_method(D_METHOD("_send", "positions", "ids"), &MobLights::send);

    ClassDB::bind_method(D_METHOD("_get_process_usec"), &MobLights::get_process_usec);
    ClassDB::bind_method(D_METHOD("_get_process_frames"), &MobLights::get_process_frames);
    ClassDB::bind_method(D_METHOD("_get_push_usec"), &MobLights::get_push_usec);
    ClassDB::bind_method(D_METHOD("_get_push_count"), &MobLights::get_push_count);
    ClassDB::bind_method(D_METHOD("_get_frustum_pass"), &MobLights::get_frustum_pass);
    ClassDB::bind_method(D_METHOD("_get_frustum_seen"), &MobLights::get_frustum_seen);
    ClassDB::bind_method(D_METHOD("_get_last_positions"), &MobLights::get_last_positions);
    ClassDB::bind_method(D_METHOD("_get_last_ids"), &MobLights::get_last_ids);
    ClassDB::bind_method(D_METHOD("_get_pushed"), &MobLights::get_pushed);

    ADD_PROPERTY(PropertyInfo(Variant::INT, "process_usec"), "", "_get_process_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "process_frames"), "", "_get_process_frames");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "push_usec"), "", "_get_push_usec");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "push_count"), "", "_get_push_count");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "frustum_pass"), "", "_get_frustum_pass");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "frustum_seen"), "", "_get_frustum_seen");
    ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "_last_positions"), "",
                 "_get_last_positions");
    ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "_last_ids"), "", "_get_last_ids");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_pushed"), "", "_get_pushed");

    ClassDB::bind_integer_constant(get_class_static(), "", "MAX_ENTITY_LIGHTS",
                                   kMaxEntityLights);
    ClassDB::bind_integer_constant(get_class_static(), "", "GATHER_PRIORITY",
                                   kGatherPriority);
}

void MobLights::_ready() {
    set_process_priority(kGatherPriority);
    Node* manager = get_node_or_null(NodePath("/root/Main/ChunkManager"));
    if (manager != nullptr) {
        chunk_id_ = manager->get_instance_id();
    }
    SceneTree* tree = get_tree();
    if (tree != nullptr) {
        tree->connect("node_added", callable_mp(this, &MobLights::on_node_added));
        tree->connect("node_removed", callable_mp(this, &MobLights::on_node_removed));
    }
}

void MobLights::_process(double delta) {
    const int64_t started = godot::Time::get_singleton()->get_ticks_usec();
    wait_ -= delta;
    // Throttled, unlike the rest of the node: a torch that moved 3 cm does not
    // need a material push sooner than an eighth of a second.
    if (wait_ <= 0.0) {
        wait_ = 1.0 / kLightHz;
        process_lights(delta);
    }
    process_usec_ += godot::Time::get_singleton()->get_ticks_usec() - started;
    ++process_frames_;
}

void MobLights::on_node_added(godot::Node* node) {
    if (node != nullptr && node->is_in_group(MobLightsDetail::goblin_group())) {
        bodies_valid_ = false;
    }
}

void MobLights::on_node_removed(godot::Node* node) {
    if (node != nullptr && node->is_in_group(MobLightsDetail::goblin_group())) {
        bodies_valid_ = false;
    }
}

godot::Node* MobLights::chunk_manager() const {
    if (chunk_id_ == 0) {
        return nullptr;
    }
    return godot::Object::cast_to<godot::Node>(godot::ObjectDB::get_instance(chunk_id_));
}
