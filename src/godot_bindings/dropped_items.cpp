// The native DroppedItems node (scripts/dropped_items.gd, deleted in the same
// commit): the frame, the spawn, and the gather/read-back the native item solver is
// fed from. The body maths, the merge and the mesh live in the sibling TUs.

#include "godot_bindings/dropped_items.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/chunk_manager.hpp"

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/packed_vector4_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

// How far along the aim a thrown item starts, and how far below the eye.
constexpr double kSpawnForward = 0.45;
constexpr double kSpawnDown = 0.12;
// The throw, at full strength.
constexpr double kThrowSpeed = 6.0;
constexpr double kThrowVary = 0.20;
constexpr double kThrowUp = 0.35;
// How big a dropped item is, as a fraction of the cell its shape was authored in.
constexpr double kBaseScale = 0.5;
// How long an item lies there, and the last stretch of that spent fading out.
constexpr double kLifetime = 300.0;
constexpr double kFadeTime = 8.0;
// A body is stepped in slices this long at most, so a fast throw cannot pass
// through a block between two frames.
constexpr double kMaxSubstep = 1.0 / 120.0;
// The least thickness an item is collided with, in blocks.
constexpr double kItemThickness = 0.01;
// How long an item's light takes to play out, in seconds: the cell light is a step
// function of position, so a body rolling across a boundary would otherwise change
// brightness in one frame. 0 disables it.
constexpr double kLightEaseTime = 0.15;

inline double dmax(double a, double b) { return a > b ? a : b; }

} // namespace

void DroppedItems::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_chunk_manager_path", "path"),
                         &DroppedItems::set_chunk_manager_path);
    ClassDB::bind_method(D_METHOD("get_chunk_manager_path"), &DroppedItems::get_chunk_manager_path);
    ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "chunk_manager_path"), "set_chunk_manager_path",
                 "get_chunk_manager_path");

    ClassDB::bind_method(D_METHOD("spawn", "block_id", "count", "from_eye", "direction"),
                         &DroppedItems::spawn);
    ClassDB::bind_method(D_METHOD("spawn_at", "block_id", "count", "at", "scatter"),
                         &DroppedItems::spawn_at, DEFVAL(1.1));
    ClassDB::bind_method(D_METHOD("merge_pass"), &DroppedItems::merge_pass);
    ClassDB::bind_method(D_METHOD("get_items"), &DroppedItems::get_items);
    ClassDB::bind_method(D_METHOD("nearest_item", "at", "radius", "max_dy"),
                         &DroppedItems::nearest_item);
    ClassDB::bind_method(D_METHOD("item_position", "id"), &DroppedItems::item_position);
    ClassDB::bind_method(D_METHOD("take_one", "at", "radius", "max_dy", "only_id"),
                         &DroppedItems::take_one, DEFVAL(0));
    // Probe surface: the list, and a row taken out by index.
    ClassDB::bind_method(D_METHOD("_get_items"), &DroppedItems::get_items_array);
    ClassDB::bind_method(D_METHOD("_remove", "index"), &DroppedItems::remove_item);
    // The draw step is probe surface too: probe_item_merge drives it directly to
    // measure the merge pop.
    ClassDB::bind_method(D_METHOD("_draw_item", "item", "delta"), &DroppedItems::draw_item);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_items"), "", "_get_items");
}

void DroppedItems::set_chunk_manager_path(const NodePath& path) { chunk_manager_path_ = path; }

void DroppedItems::_ready() {
    chunk_node_ = get_node_or_null(chunk_manager_path_);
    chunks_ = Object::cast_to<VoxelEngine::ChunkManager>(chunk_node_);
    player_ = Object::cast_to<Node3D>(get_node_or_null(NodePath("../Player")));
    body_solve_available_ = chunks_ != nullptr;
}

void DroppedItems::spawn(int32_t block_id, int32_t count, const Vector3& from_eye,
                         const Vector3& direction) {
    Vector3 dir = direction.normalized();
    if (dir.length_squared() < 0.5) {
        dir = Vector3(0, 0, -1);
    }
    // Out of the hand, which is below the eye and a little ahead of it.
    const Vector3 from = from_eye + Vector3(0, -kSpawnDown, 0) + dir * kSpawnForward;
    const double speed = kThrowSpeed * UtilityFunctions::randf_range(1.0 - kThrowVary, 1.0 + kThrowVary);
    const Vector3 vel = dir * speed + Vector3(0, speed * kThrowUp, 0);
    // The spin is what the throw does to the body: the hand is below and behind the
    // centre by `from - from_eye`, so that offset is the lever arm.
    const Vector3 lever = from - from_eye;
    add_item(block_id, count, from, vel, lever.cross(vel) / dmax(lever.length_squared(), 0.04));
}

void DroppedItems::spawn_at(int32_t block_id, int32_t count, const Vector3& at, double scatter) {
    if (block_id <= 0 || count <= 0) {
        return;
    }
    const double angle = UtilityFunctions::randf() * Math_TAU;
    const Vector2 away = Vector2(std::cos(angle), std::sin(angle))
        * UtilityFunctions::randf_range(0.2, 1.0) * scatter;
    const Vector3 vel(away.x, UtilityFunctions::randf_range(0.8, 1.8), away.y);
    const Vector3 spin(UtilityFunctions::randf_range(-5.0, 5.0),
                       UtilityFunctions::randf_range(-5.0, 5.0),
                       UtilityFunctions::randf_range(-5.0, 5.0));
    add_item(block_id, count, at, vel, spin);
}

void DroppedItems::add_item(int32_t block_id, int32_t count, const Vector3& from,
                            const Vector3& vel, const Vector3& spin) {
    if (block_id <= 0 || count <= 0) {
        return;
    }
    const Ref<Texture2D> tex = BlockTextures::get_texture(block_id);
    if (tex.is_null()) {
        return;
    }
    // The pile's own size: the size every dropped item is, times the count's merge
    // factor. It goes on the body's boxes as well as on the mesh, so the thing drawn
    // and the thing solved are one box at every count.
    const double body_scale = kBaseScale * merge_scale(count);
    const Array boxes = boxes_of(block_id, body_scale);
    const Vector3 centre = body_centre(boxes);
    const Vector3 size = body_size(boxes);
    const Array offsets = box_offsets(boxes, centre);
    const Array halves = box_halves(boxes);
    const Array points = body_points(boxes, centre);
    Node3D* node = memnew(Node3D);
    node->set_name("Drop");
    node->add_to_group("dropped_item");
    MeshInstance3D* mesh_instance = memnew(MeshInstance3D);
    mesh_instance->set_mesh(mesh_of(block_id, tex));
    mesh_instance->set_material_override(material_of(block_id, tex));
    mesh_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_ON);
    // The mesh's own centre sits at the node's origin, so the node turns the item
    // about the middle of the box it draws. A node's transform scales its vertices
    // and THEN translates them, so the centring offset is the scaled one.
    mesh_instance->set_scale(Vector3(1, 1, 1) * body_scale);
    mesh_instance->set_position(-mesh_centre(block_id) * body_scale);
    node->add_child(mesh_instance);
    add_child(node);

    Dictionary item;
    item["id"] = next_item_id_++;
    item["block_id"] = block_id;
    item["count"] = count;
    item["node"] = node;
    // Kept beside the node so validity is a lookup and not a read of a possibly
    // freed pointer after queue_free().
    item["node_id"] = static_cast<int64_t>(node->get_instance_id());
    item["size"] = size;
    item["half"] = size * 0.5;
    item["inertia"] = inertia_of(boxes, centre);
    item["radius"] = body_reach(boxes, centre);
    // The body's shape in the table the solver is handed: its boxes and points,
    // flattened once for every block id at every count.
    item["shape"] = shape_row(block_id, count, offsets, halves, points);
    // World space. `position` is the CENTRE of the box, which is also the node's origin.
    item["position"] = from;
    item["velocity"] = vel;
    item["spin"] = spin;
    item["age"] = 0.0;
    item["grounded"] = false;
    item["asleep"] = false;
    // Seconds of merge pop still owed to the drawn size.
    item["pop"] = 0.0;
    items_.append(item);
    bodies_static_dirty_ = true;
}

void DroppedItems::_process(double delta) {
    push_world_lighting();
    // Age and expire first, then move every body, then collect and draw. The pair
    // solve needs the whole set before anything is taken out of it, and an item
    // picked up this frame must not also be pushed around by one beside it.
    for (int64_t i = items_.size() - 1; i >= 0; --i) {
        Dictionary item = items_[i];
        const double age = static_cast<double>(item["age"]) + delta;
        item["age"] = age;
        if (age >= kLifetime) {
            remove_at(i);
        }
    }
    step_all(delta);
    advance_collect(delta);
    // The merges come after the move, where the pairs actually are, and before the
    // pickup, so walking over a pair that has just met collects one pile and not two.
    merge_pass();
    for (int64_t i = items_.size() - 1; i >= 0; --i) {
        const Dictionary item = items_[i];
        if (try_pickup(item)) {
            begin_collect(i);
            continue;
        }
        draw_item(item, delta);
    }
}

void DroppedItems::step_all(double delta) {
    if (items_.is_empty()) {
        return;
    }
    const int64_t slices = std::max<int64_t>(1, static_cast<int64_t>(std::ceil(delta / kMaxSubstep)));
    const double slice = delta / static_cast<double>(slices);
    for (int64_t i = 0; i < slices; ++i) {
        step_items(slice);
    }
}

// One slice of every body, solved natively in one call (ChunkManager::
// solve_item_bodies): the gravity and the damping, the turn and the move, the
// world's contacts and the impulses that answer them, the exact guard and its
// push-out, then the bodies against each other, then one rest decision per body.
// This function is the gather and the read-back, and nothing else.
void DroppedItems::step_items(double delta) {
    if (!body_solve_available_) {
        return;
    }
    const int64_t count = items_.size();
    if (count == 0) {
        return;
    }
    // A pile that is entirely asleep has nothing to solve -- and it is the common
    // case, so it does not pay for the gather below.
    bool awake = false;
    for (int64_t i = 0; i < count; ++i) {
        const Dictionary item = items_[i];
        if (!static_cast<bool>(item["asleep"])) {
            awake = true;
            break;
        }
    }
    if (!awake) {
        return;
    }
    if (bodies_static_dirty_) {
        gather_static_bodies();
    }
    for (int64_t i = 0; i < count; ++i) {
        const Dictionary item = items_[i];
        const Node3D* node = live_node(item);
        body_positions_[i] = item["position"];
        // The body's orientation is the node's: the solver turns it and this is
        // where its own rotation is kept between substeps.
        if (node != nullptr) {
            const Quaternion q = node->get_quaternion();
            body_rotations_[i] = Vector4(q.x, q.y, q.z, q.w);
        }
        body_velocities_[i] = item["velocity"];
        body_spins_[i] = item["spin"];
        body_asleep_[i] = static_cast<bool>(item["asleep"]) ? 1 : 0;
    }
    Dictionary state;
    state["positions"] = body_positions_;
    state["rotations"] = body_rotations_;
    state["velocities"] = body_velocities_;
    state["spins"] = body_spins_;
    state["inertia"] = body_inertia_;
    state["reach"] = body_reaches_;
    state["shapes"] = body_shapes_;
    state["asleep"] = body_asleep_;
    state["rest"] = body_rest_;
    state["box_offsets"] = shape_box_offsets_;
    state["box_halves"] = shape_box_halves_;
    state["box_start"] = shape_box_start_;
    state["box_count"] = shape_box_count_;
    state["points"] = shape_points_;
    state["point_start"] = shape_point_start_;
    state["point_count"] = shape_point_count_;
    chunks_->solve_item_bodies(state, static_cast<float>(delta));
    // The solved arrays come back as NEW ones (the native pass writes its own
    // copies of what it is handed), so they are read from the dictionary.
    body_positions_ = state["positions"];
    body_rotations_ = state["rotations"];
    body_velocities_ = state["velocities"];
    body_spins_ = state["spins"];
    body_asleep_ = state["asleep"];
    body_rest_ = state["rest"];
    body_grounded_ = state["grounded"];
    for (int64_t i = 0; i < count; ++i) {
        Dictionary item = items_[i];
        Node3D* node = live_node(item);
        item["position"] = body_positions_[i];
        item["velocity"] = body_velocities_[i];
        item["spin"] = body_spins_[i];
        item["asleep"] = body_asleep_[i] != 0;
        item["grounded"] = body_grounded_[i] != 0;
        if (node != nullptr) {
            const Vector4 r = body_rotations_[i];
            node->set_quaternion(Quaternion(r.x, r.y, r.z, r.w));
        }
    }
}

// The half of the body state that does not move -- inertia, reach, shape row --
// gathered when the item list changes, and one of the places the live half is
// SIZED: the gather in step_items fills by index and does not resize.
void DroppedItems::gather_static_bodies() {
    const int64_t count = items_.size();
    body_positions_.resize(count);
    body_rotations_.resize(count);
    body_velocities_.resize(count);
    body_spins_.resize(count);
    body_asleep_.resize(count);
    body_rest_.resize(count);
    body_inertia_.resize(count);
    body_reaches_.resize(count);
    body_shapes_.resize(count);
    for (int64_t i = 0; i < count; ++i) {
        const Dictionary item = items_[i];
        body_rest_[i] = 0.0f;
        body_inertia_[i] = item["inertia"];
        body_reaches_[i] = static_cast<float>(static_cast<double>(item["radius"]));
        body_shapes_[i] = item["shape"];
    }
    bodies_static_dirty_ = false;
}

void DroppedItems::remove_at(int64_t index) {
    if (index < 0 || index >= items_.size()) {
        return;
    }
    const Dictionary item = items_[index];
    Node3D* node = live_node(item);
    if (node != nullptr) {
        node->queue_free();
    }
    items_.remove_at(index);
    // The body arrays are indexed like items_, so the row that just left has to be
    // gathered again before the next pair solve.
    bodies_static_dirty_ = true;
}

Node3D* DroppedItems::live_node(const Dictionary& record, const char* key) {
    if (!record.has(key)) {
        return nullptr;
    }
    const uint64_t id = static_cast<uint64_t>(static_cast<int64_t>(record["node_id"]));
    return Object::cast_to<Node3D>(ObjectDB::get_instance(id));
}

MeshInstance3D* DroppedItems::child_mesh(const Node3D* node) {
    if (node == nullptr || node->get_child_count() == 0) {
        return nullptr;
    }
    return Object::cast_to<MeshInstance3D>(node->get_child(0));
}

Array DroppedItems::get_items() const {
    Array out;
    for (int64_t i = 0; i < items_.size(); ++i) {
        const Dictionary item = items_[i];
        Dictionary entry;
        entry["id"] = item["id"];
        entry["block_id"] = item["block_id"];
        entry["count"] = item["count"];
        entry["position"] = item["position"];
        entry["velocity"] = item["velocity"];
        entry["spin"] = item["spin"];
        entry["grounded"] = item["grounded"];
        entry["asleep"] = item["asleep"];
        entry["age"] = item["age"];
        out.append(entry);
    }
    return out;
}

Vector4 DroppedItems::ease_light(const Vector4& current, const Vector4& target, double delta) {
    if (kLightEaseTime <= 0.0) {
        return target;
    }
    return current.lerp(target, 1.0 - std::exp(-delta / kLightEaseTime));
}

void DroppedItems::push_world_lighting() {
    if (chunks_ == nullptr || materials_.is_empty()) {
        return;
    }
    const Array keys = materials_.keys();
    for (int64_t i = 0; i < keys.size(); ++i) {
        chunks_->apply_item_lighting(materials_[keys[i]]);
    }
}

Vector4 DroppedItems::light_at(const Vector3& at) const {
    if (chunks_ == nullptr) {
        return Vector4(0, 0, 0, 1);
    }
    return chunks_->get_light_at(static_cast<int32_t>(std::floor(at.x)),
                                 static_cast<int32_t>(std::floor(at.y)),
                                 static_cast<int32_t>(std::floor(at.z)));
}
