// The goblin's body: its lifecycle, the five overrides a mob's body states, the neck and
// the two hands. See goblin_model.hpp for what the port is and what it still needs from
// PlayerModel; the surface split is goblin_model_rig.cpp and the crowd is
// goblin_model_batch.cpp.

#include "godot_bindings/goblin_model.hpp"

#include "godot_bindings/goblin_model_internal.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/object.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace godot;
using namespace GoblinModelDetail;

void GoblinModel::look_at_point(const Vector3& point) {
    look_point_ = point;
    has_look_ = true;
}

void GoblinModel::clear_look() {
    has_look_ = false;
}

void GoblinModel::_ready() {
    // The picture first: the base builds its material from the skin at `native_ready`.
    set_skin_texture(skin_texture());
    build_rig();
    native_ready();
    const Ref<ShaderMaterial> shared = shared_body_material(skin_texture(), get_body_material());
    if (shared.is_valid()) {
        set_body_material(shared);
    }
    // ...and only after the body does anything: the batch draws the body with that
    // material, so the material has to exist before the body joins it.
    init_batch();
}

void GoblinModel::_process(double delta) {
    head_delta_ = delta;
    sync_offhand();
    sync_main_hand();
    native_process(delta);
    push_batch();
}

void GoblinModel::_exit_tree() {
    if (batch_slot_ >= 0 && batch_ != nullptr && ObjectDB::get_instance(batch_id_) != nullptr) {
        batch_->call("unregister", batch_slot_);
    }
    batch_slot_ = -1;
    native_exit_tree();
}

// --- the base's overrides ---------------------------------------------------------------
//
// These five are the whole of what a mob's body changes about the player's body. They are
// written to be the virtual overrides; PlayerModel currently reaches its goblin hooks
// through the attached script and must declare these `virtual` (and call them) for them to
// be dispatched here. Nothing else in this class changes when it does.

String GoblinModel::held_arm_name() const {
    return String(kMainArm);
}

String GoblinModel::inspect_arm() const {
    return String(kMainArm);
}

double GoblinModel::inspect_sign() const {
    return kInspectSign;
}

bool GoblinModel::arms_are_batched() const {
    return batch_slot_ >= 0;
}

void GoblinModel::track_head_look() {
    Node3D* const head = get_head();
    if (head == nullptr) {
        return;
    }
    // With nothing picked, straight ahead IS the rest: the rig's own pose, which is what a
    // mob reads as most of the time. A glance that has run out eases back here rather than
    // staying turned until something else asks.
    Quaternion want;
    if (has_look_) {
        // A head standing out of the tree (a batched body's parts do) has no global
        // transform to ask: its transform is MODEL-space, so its world position is the
        // model's applied to it and the frame its yaw is measured in is the model's own.
        const bool loose = !head->is_inside_tree();
        const Transform3D model_where = get_global_transform();
        const Vector3 head_world =
            loose ? model_where.xform(head->get_position()) : head->get_global_position();
        const Vector3 to = look_point_ - head_world;
        Node3D* const parent = Object::cast_to<Node3D>(head->get_parent());
        if ((loose || parent != nullptr) && to.length_squared() >= 0.01) {
            const Basis frame = loose ? model_where.basis : parent->get_global_transform().basis;
            const Vector3 local = frame.inverse().xform(to);
            // Yaw about the model's own up, then pitch about its own right: two axes, in
            // that order, so a look cannot tilt the head sideways (a roll would be a third
            // and nothing here asks for one).
            // `atan2` is `real_t` (a float in this build) and the limits are doubles, so the
            // angle is widened before it is clamped rather than after.
            const double yaw = std::clamp(static_cast<double>(std::atan2(-local.x, -local.z)),
                                          -kHeadYawLimit, kHeadYawLimit);
            const double flat = static_cast<double>(Vector2(local.x, local.z).length());
            const double pitch = std::clamp(static_cast<double>(std::atan2(local.y, flat)),
                                            -kHeadPitchLimit, kHeadPitchLimit);
            want = Quaternion(Vector3(0.0, 1.0, 0.0), yaw) *
                   Quaternion(Vector3(1.0, 0.0, 0.0), pitch);
        }
    }
    turn_head(want, has_look_ ? kHeadDrawEase : kHeadRestEase);
}

// One frame's worth of neck. The STEP is the tick's: at most HEAD_TURN_PER_TICK per 20 Hz
// tick, about the shortest arc to `want`, which is the game's own limit for a mob's head.
// The drawn quaternion then eases onto that step every frame, so the turn is a turn at 20
// steps a second drawn smoothly rather than a flat crawl at the display's rate.
void GoblinModel::turn_head(const Quaternion& want, double ease_seconds) {
    Node3D* const head = get_head();
    if (head == nullptr) {
        return;
    }
    head_accum_ += head_delta_;
    int steps = 0;
    while (head_accum_ >= kHeadStepSeconds) {
        head_accum_ -= kHeadStepSeconds;
        ++steps;
    }
    if (steps > 0) {
        const double gap = step_q_.angle_to(want);
        const double step = kHeadTurnPerTick * static_cast<double>(steps);
        step_q_ = (gap <= step || gap < 0.0001) ? want : step_q_.slerp(want, step / gap);
    }
    head->set_quaternion(
        head->get_quaternion().slerp(step_q_, 1.0 - std::exp(-head_delta_ / ease_seconds)));
}

// --- the two hands -----------------------------------------------------------------------
//
// The body owns the roll (`offhand_item` / `main_hand_item`), and it is read here rather
// than handed over once at load: a child's `_ready` runs BEFORE its parent's, so a value
// the body sets in `_ready` would be too late for a one-shot read. Reading it lazily is
// also what lets a probe force a hand by writing the field.

void GoblinModel::sync_offhand() {
    const int64_t id = hand_id("offhand_item", "get_offhand_item", reader_off_);
    if (id == offhand_drawn_) {
        return;
    }
    offhand_drawn_ = id;
    hold_offhand(String(kOffhandArm), id, kOffhandFacing);
}

void GoblinModel::sync_main_hand() {
    const int64_t id = hand_id("main_hand_item", "get_main_hand_item", reader_main_);
    if (id == main_drawn_) {
        return;
    }
    main_drawn_ = id;
    hold_main(String(kMainArm), id, kMainFacing);
}

// `has_method` + `call` per hand per frame is four name lookups and four dispatches a frame
// for two ints that are FIELDS of the body. The field is read directly; a host that
// publishes only the getter (a probe's stub) is still answered, which is what the getters
// are for.
int64_t GoblinModel::hand_id(const char* field, const char* getter, int reader) {
    Node* const body = get_parent();
    if (body == nullptr) {
        return 0;
    }
    if (body != hand_body_) {
        hand_body_ = body;
        reader_off_ = reader_for(body, "offhand_item", "get_offhand_item");
        reader_main_ = reader_for(body, "main_hand_item", "get_main_hand_item");
        reader = std::strcmp(field, "offhand_item") == 0 ? reader_off_ : reader_main_;
    }
    if (reader == kReadField) {
        const Variant value = body->get(field);
        return value.get_type() == Variant::NIL ? 0 : static_cast<int64_t>(value);
    }
    if (reader == kReadGetter) {
        const Variant value = body->call(getter);
        return value.get_type() == Variant::NIL ? 0 : static_cast<int64_t>(value);
    }
    return 0;
}

int GoblinModel::reader_for(Node* body, const char* field, const char* getter) const {
    // A field that answers anything but null exists (`var offhand_item := 0` answers 0,
    // which is not null), so this costs one read per host for the whole session.
    if (body->get(field).get_type() != Variant::NIL) {
        return kReadField;
    }
    if (body->has_method(getter)) {
        return kReadGetter;
    }
    return kReadNone;
}

// A hand is being filled: its arm comes back first (a batched body's parts leave the tree),
// then the base seats the item. An empty hand needs nothing.
void GoblinModel::hold_offhand(const String& arm_name, int64_t id, double facing) {
    if (id > 0) {
        restore_part(arm_name);
    }
    PlayerModel::hold_offhand(arm_name, id, facing);
}

void GoblinModel::hold_main(const String& arm_name, int64_t id, double facing) {
    if (id > 0) {
        restore_part(arm_name);
    }
    PlayerModel::hold_main(arm_name, id, facing);
}

// Hand this body's stand-ins and its two hands' nodes to its batch: the pairs the frame
// copies and the four nodes whose `item_light` and materials it owns. Rare -- once per
// hand that changes -- and a no-op for a body that is not in a crowd.
void GoblinModel::push_batch_hands() {
    if (batch_slot_ < 0 || batch_ == nullptr || ObjectDB::get_instance(batch_id_) == nullptr) {
        return;
    }
    const Dictionary offhand = get_offhand();
    const Dictionary main_hand = get_main_hand_item();
    batch_->call("set_slot_hands", batch_slot_, Variant(node_of(offhand, "item")),
                 offhand.get("material", Variant()), Variant(node_of(main_hand, "item")),
                 main_hand.get("material", Variant()));
}

void GoblinModel::_bind_methods() {
    // The base class's hooks, bound so a probe can ask the body what it answers. They are
    // virtual, and a subclass that quietly stopped overriding one would otherwise look
    // fine: the base answers too, just with the player's body.
    ClassDB::bind_method(D_METHOD("held_arm_name"), &GoblinModel::held_arm_name);
    // The crowd frame pass names a hand change `_sync_offhand`/`_sync_main_hand` (the script
    // names they used to have); a batched body runs no `_process`, so these are the only way
    // its hand is read and the item seated on the arm.
    ClassDB::bind_method(D_METHOD("_sync_offhand"), &GoblinModel::sync_offhand);
    ClassDB::bind_method(D_METHOD("_sync_main_hand"), &GoblinModel::sync_main_hand);
    ClassDB::bind_method(D_METHOD("arms_are_batched"), &GoblinModel::arms_are_batched);
    ClassDB::bind_method(D_METHOD("look_at_point", "point"), &GoblinModel::look_at_point);
    ClassDB::bind_method(D_METHOD("clear_look"), &GoblinModel::clear_look);
    ClassDB::bind_method(D_METHOD("hold_offhand", "arm_name", "id", "facing"),
                         &GoblinModel::hold_offhand, DEFVAL(1.0));
    ClassDB::bind_method(D_METHOD("hold_main", "arm_name", "id", "facing"), &GoblinModel::hold_main,
                         DEFVAL(1.0));
    ClassDB::bind_method(D_METHOD("set_source_mesh", "value"), &GoblinModel::set_source_mesh);
    ClassDB::bind_method(D_METHOD("get_source_mesh"), &GoblinModel::get_source_mesh);
    ClassDB::bind_method(D_METHOD("set_batch_slot", "value"), &GoblinModel::set_batch_slot);
    ClassDB::bind_method(D_METHOD("get_batch_slot"), &GoblinModel::get_batch_slot);
    ClassDB::bind_method(D_METHOD("get_batch_material_p"), &GoblinModel::get_batch_material_p);
    ClassDB::bind_method(D_METHOD("get_batch_nodes_p"), &GoblinModel::get_batch_nodes_p);
    ClassDB::bind_method(D_METHOD("set_step_q", "value"), &GoblinModel::set_step_q);
    ClassDB::bind_method(D_METHOD("get_step_q"), &GoblinModel::get_step_q);
    ClassDB::bind_method(D_METHOD("set_head_delta", "value"), &GoblinModel::set_head_delta);
    ClassDB::bind_method(D_METHOD("get_head_delta"), &GoblinModel::get_head_delta);
    ClassDB::bind_method(D_METHOD("set_has_look", "value"), &GoblinModel::set_has_look);
    ClassDB::bind_method(D_METHOD("get_has_look"), &GoblinModel::get_has_look);
    ClassDB::bind_method(D_METHOD("set_look_point", "value"), &GoblinModel::set_look_point);
    ClassDB::bind_method(D_METHOD("get_look_point"), &GoblinModel::get_look_point);
    ClassDB::bind_method(D_METHOD("set_offhand_drawn", "value"), &GoblinModel::set_offhand_drawn);
    ClassDB::bind_method(D_METHOD("get_offhand_drawn"), &GoblinModel::get_offhand_drawn);
    ClassDB::bind_method(D_METHOD("set_main_drawn", "value"), &GoblinModel::set_main_drawn);
    ClassDB::bind_method(D_METHOD("get_main_drawn"), &GoblinModel::get_main_drawn);
    ClassDB::bind_method(D_METHOD("get_node_free"), &GoblinModel::get_node_free);
    ClassDB::bind_method(D_METHOD("get_batch"), &GoblinModel::get_batch);
    ClassDB::bind_method(D_METHOD("get_batch_node_count"), &GoblinModel::get_batch_node_count);
    ClassDB::bind_method(D_METHOD("get_pose_seconds"), &GoblinModel::get_pose_seconds);
    ClassDB::bind_method(D_METHOD("get_body_seconds"), &GoblinModel::get_body_seconds);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "source_mesh", PROPERTY_HINT_RESOURCE_TYPE, "Mesh"),
                 "set_source_mesh", "get_source_mesh");
    // The `_`-named members are bound under the script's own names because probes read and
    // write them.
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_batch_slot"), "set_batch_slot", "get_batch_slot");
    // The crowd this model is drawn by. A probe reads it to key `Bodies.pose_written`/`pose_quat`
    // by the batch it is really in, so the binding is the probe's own accessor, not a copy of state.
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_batch", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "",
                 "get_batch");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_batch_material", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_batch_material_p");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_batch_nodes", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_batch_nodes_p");
    ADD_PROPERTY(PropertyInfo(Variant::QUATERNION, "_step_q"), "set_step_q", "get_step_q");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_head_delta"), "set_head_delta", "get_head_delta");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_has_look"), "set_has_look", "get_has_look");
    // The crowd frame pass reads the batched neck's target off the model by these names.
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "_look_point"), "set_look_point", "get_look_point");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_offhand_drawn"), "set_offhand_drawn",
                 "get_offhand_drawn");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_main_drawn"), "set_main_drawn", "get_main_drawn");
}
