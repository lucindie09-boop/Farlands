#include "godot_bindings/mob_lights.hpp"

#include "godot_bindings/goblin.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/plane.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/typed_array.hpp>

#include <array>

using namespace godot;

namespace {

const godot::StringName& goblin_group() {
    static const godot::StringName name("goblin");
    return name;
}

const godot::StringName& set_entity_lights_name() {
    static const godot::StringName name("set_entity_lights");
    return name;
}

const godot::StringName& hand_field_main() {
    static const godot::StringName name("main_hand_item");
    return name;
}

const godot::StringName& hand_field_off() {
    static const godot::StringName name("offhand_item");
    return name;
}

const godot::StringName& getter_main() {
    static const godot::StringName name("get_main_hand_item");
    return name;
}

const godot::StringName& getter_off() {
    static const godot::StringName name("get_offhand_item");
    return name;
}

const godot::StringName& at_main() {
    static const godot::StringName name("get_main_hand_position");
    return name;
}

const godot::StringName& at_off() {
    static const godot::StringName name("get_offhand_position");
    return name;
}

} // namespace

void MobLights::process_lights(double delta) {
    Node* manager = chunk_manager();
    if (manager == nullptr || !manager->has_method(set_entity_lights_name())) {
        return;
    }

    rescan_ -= delta;
    if (!bodies_valid_ || rescan_ <= 0.0) {
        if (!bodies_valid_) {
            rebuild_bodies();
        }
        refresh_carriers();
        rescan_ = kRescanSeconds;
    }

    // Nothing can emit: the camera is not even touched, and the empty set is
    // pushed once and then left alone.
    if (carrier_ids_.empty()) {
        frustum_pass_ = 0;
        frustum_seen_ = 0;
        if (pushed_ && positions_.is_empty()) {
            return;
        }
        positions_.clear();
        ids_.clear();
        remember(positions_, ids_);
        pushed_ = true;
        send(positions_, ids_);
        return;
    }

    Camera3D* camera = get_viewport() != nullptr ? get_viewport()->get_camera_3d() : nullptr;
    if (camera == nullptr) {
        return;
    }
    const TypedArray<Plane> frustum = camera->get_frustum();
    frustum_planes_.resize(static_cast<std::size_t>(frustum.size()));
    for (int64_t i = 0; i < frustum.size(); ++i) {
        frustum_planes_[static_cast<std::size_t>(i)] = frustum[i];
    }
    const Vector3 cam_at = camera->get_global_position();

    // The nearest four, held in fixed arrays and copied into the packed send
    // buffers once. The old per-entry Packed* insert() called into the engine
    // for every shift; the list is four long, so shifting it here is cheaper
    // than crossing that border at all.
    std::array<Vector3, kMaxEntityLights> best_at{};
    std::array<int32_t, kMaxEntityLights> best_id{};
    std::array<real_t, kMaxEntityLights> best_gap{};
    int32_t best_count = 0;

    int32_t in_view = 0;
    const int32_t carrier_count = static_cast<int32_t>(carrier_ids_.size());
    for (int32_t index = 0; index < carrier_count; ++index) {
        Node3D* node = Object::cast_to<Node3D>(ObjectDB::get_instance(carrier_ids_[index]));
        if (node == nullptr) {
            // A carrier freed between rescans: rebuild both lists next frame.
            bodies_valid_ = false;
            rescan_ = 0.0;
            break;
        }
        const Vector3 feet = node->get_global_position();
        if (!light_in_frustum_planes(frustum_planes_, feet, kEntityLightRadius + kHandReach)) {
            continue;
        }
        ++in_view;
        if (best_count >= kMaxEntityLights &&
            feet.distance_to(cam_at) - kHandReach >= best_gap[best_count - 1]) {
            continue;
        }
        // Both hands, main first only because it is the rarer light. One goblin
        // contributing two is legal, and the cap trims the whole list nearest
        // first.
        for (int hand = 0; hand < 2; ++hand) {
            const int32_t id = hand == 0 ? carrier_main_[index] : carrier_off_[index];
            if (id <= 0) {
                continue;
            }
            Vector3 at;
            if (Goblin* goblin = Object::cast_to<Goblin>(node)) {
                at = hand == 0 ? goblin->get_main_hand_position()
                               : goblin->get_offhand_position();
            } else {
                const StringName at_method = hand == 0 ? at_main() : at_off();
                if (!node->has_method(at_method)) {
                    continue;
                }
                at = node->call(at_method);
            }
            if (!light_in_frustum_planes(frustum_planes_, at, kEntityLightRadius)) {
                continue;
            }
            const real_t gap = at.distance_to(cam_at);
            if (best_count >= kMaxEntityLights && gap >= best_gap[best_count - 1]) {
                continue;
            }
            int32_t at_index = best_count;
            while (at_index > 0 && best_gap[at_index - 1] > gap) {
                --at_index;
            }
            if (best_count < kMaxEntityLights) {
                ++best_count;
            }
            for (int32_t move = best_count - 1; move > at_index; --move) {
                best_gap[move] = best_gap[move - 1];
                best_at[move] = best_at[move - 1];
                best_id[move] = best_id[move - 1];
            }
            best_gap[at_index] = gap;
            best_at[at_index] = at;
            best_id[at_index] = id;
        }
    }

    frustum_pass_ = in_view;
    frustum_seen_ = static_cast<int32_t>(carrier_ids_.size());
    positions_.resize(best_count);
    ids_.resize(best_count);
    for (int32_t i = 0; i < best_count; ++i) {
        positions_[i] = best_at[i];
        ids_[i] = best_id[i];
    }
    if (pushed_ && positions_ == last_positions_ && ids_ == last_ids_) {
        return;
    }
    pushed_ = true;
    remember(positions_, ids_);
    send(positions_, ids_);
}

void MobLights::rebuild_bodies() {
    body_ids_.clear();
    SceneTree* tree = get_tree();
    if (tree == nullptr) {
        bodies_valid_ = true;
        return;
    }
    const Array nodes = tree->get_nodes_in_group(goblin_group());
    for (int64_t i = 0; i < nodes.size(); ++i) {
        Node3D* body = Object::cast_to<Node3D>(nodes[i]);
        if (body != nullptr && !body->is_queued_for_deletion()) {
            body_ids_.push_back(body->get_instance_id());
        }
    }
    bodies_valid_ = true;
}

void MobLights::refresh_carriers() {
    carrier_ids_.clear();
    carrier_main_.clear();
    carrier_off_.clear();
    for (const std::uint64_t id : body_ids_) {
        Node3D* node = Object::cast_to<Node3D>(ObjectDB::get_instance(id));
        if (node == nullptr) {
            // Freed without a signal we saw: rebuild both lists next frame.
            bodies_valid_ = false;
            return;
        }
        int32_t main_id = 0;
        int32_t off_id = 0;
        if (Goblin* goblin = Object::cast_to<Goblin>(node)) {
            main_id = goblin->get_main_hand_item();
            off_id = goblin->get_offhand_item();
        } else {
            main_id = hand_id(node, hand_field_main(), getter_main());
            off_id = hand_id(node, hand_field_off(), getter_off());
        }
        if (main_id > 0 || off_id > 0) {
            carrier_ids_.push_back(id);
            carrier_main_.push_back(main_id);
            carrier_off_.push_back(off_id);
        }
    }
}

bool MobLights::light_in_frustum(const godot::Array& planes, const godot::Vector3& at,
                                 double radius) const {
    for (int64_t i = 0; i < planes.size(); ++i) {
        const Plane plane = planes[i];
        if (plane.distance_to(at) > radius) {
            return false;
        }
    }
    return true;
}

bool MobLights::light_in_frustum_planes(const std::vector<godot::Plane>& planes,
                                        const godot::Vector3& at, double radius) const {
    for (const Plane& plane : planes) {
        if (plane.distance_to(at) > radius) {
            return false;
        }
    }
    return true;
}

int32_t MobLights::hand_id(godot::Node3D* node, const godot::StringName& field,
                           const godot::StringName& getter) const {
    if (node == nullptr) {
        return 0;
    }
    const Variant value = node->get(field);
    if (value.get_type() != Variant::NIL) {
        return static_cast<int32_t>(value);
    }
    if (node->has_method(getter)) {
        return static_cast<int32_t>(node->call(getter));
    }
    return 0;
}

void MobLights::remember(const godot::PackedVector3Array& positions,
                         const godot::PackedInt32Array& ids) {
    last_positions_ = positions;
    last_ids_ = ids;
}

void MobLights::send(const godot::PackedVector3Array& positions,
                     const godot::PackedInt32Array& ids) {
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        return;
    }
    const int64_t started = Time::get_singleton()->get_ticks_usec();
    manager->call(set_entity_lights_name(), positions, ids);
    push_usec_ += Time::get_singleton()->get_ticks_usec() - started;
}
