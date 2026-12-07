#include "godot_bindings/body_batch.hpp"

#include "godot_bindings/bodies.hpp"
#include "godot_bindings/variant_util.hpp"

#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/object_id.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

// --------------------------------------------------------------------------
// Bindings
// --------------------------------------------------------------------------

void BodyBatch::_bind_methods() {
    // The script's own names: every body in the extension and every probe reaches the batch by
    // `call("<name>", ...)`, so these are not renamed on the way over.
    ClassDB::bind_method(D_METHOD("register", "meshes", "material"), &BodyBatch::register_rig);
    ClassDB::bind_method(D_METHOD("unregister", "slot"), &BodyBatch::unregister);
    ClassDB::bind_method(D_METHOD("set_slot_body", "slot", "model", "nodes"), &BodyBatch::set_slot_body);
    ClassDB::bind_method(D_METHOD("set_slot_owner", "slot", "who"), &BodyBatch::set_slot_owner);
    ClassDB::bind_method(D_METHOD("set_slot_hands", "slot", "off_item", "off_material", "main_item",
                                  "main_material"),
                         &BodyBatch::set_slot_hands);
    ClassDB::bind_method(D_METHOD("set_pose_rig", "rig", "options", "chunks"), &BodyBatch::set_pose_rig,
                         DEFVAL(Dictionary()), DEFVAL(Variant()));
    ClassDB::bind_method(D_METHOD("draws_natively"), &BodyBatch::draws_natively);
    ClassDB::bind_method(D_METHOD("frames_natively"), &BodyBatch::frames_natively);
    ClassDB::bind_method(D_METHOD("get_crowd_clock"), &BodyBatch::get_crowd_clock);
    ClassDB::bind_method(D_METHOD("write", "slot", "part", "where", "light"), &BodyBatch::write);
    ClassDB::bind_method(D_METHOD("write_parts", "slot", "nodes", "light"), &BodyBatch::write_parts);
    ClassDB::bind_method(D_METHOD("part_order"), &BodyBatch::part_order);
    ClassDB::bind_method(D_METHOD("used_slots"), &BodyBatch::used_slots);
    ClassDB::bind_method(D_METHOD("read_transform", "slot", "part"), &BodyBatch::read_transform);
    ClassDB::bind_method(D_METHOD("read_light", "slot", "part"), &BodyBatch::read_light);

    // The probes' accessors, bound before the properties below name them: an `ADD_PROPERTY` whose
    // getter is not in ClassDB answers Nil, which reads as "the batch has no rig" rather than an
    // error.
    ClassDB::bind_method(D_METHOD("get_draw_p"), &BodyBatch::get_draw_p);
    ClassDB::bind_method(D_METHOD("get_slot_nodes_p"), &BodyBatch::get_slot_nodes_p);
    ClassDB::bind_method(D_METHOD("get_slot_model_p"), &BodyBatch::get_slot_model_p);
    ClassDB::bind_method(D_METHOD("get_pose_options_p"), &BodyBatch::get_pose_options_p);
    ClassDB::bind_method(D_METHOD("get_pose_rig_p"), &BodyBatch::get_pose_rig_p);
    ClassDB::bind_method(D_METHOD("get_chunks_p"), &BodyBatch::get_chunks_p);
    ClassDB::bind_method(D_METHOD("get_slot_hands_p"), &BodyBatch::get_slot_hands_p);
    ClassDB::bind_method(D_METHOD("get_slot_owner_p"), &BodyBatch::get_slot_owner_p);

    // What the probes and the debug screen read back, under the script's field names.
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_draw", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "",
                 "get_draw_p");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_slot_nodes", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_slot_nodes_p");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_slot_model", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_slot_model_p");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_pose_options", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_pose_options_p");
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "_pose_rig", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_pose_rig_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_chunks", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "",
                 "get_chunks_p");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_slot_hands", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_slot_hands_p");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_slot_owner", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_slot_owner_p");
}

// --------------------------------------------------------------------------
// Lifecycle and the crowd's frame
// --------------------------------------------------------------------------

void BodyBatch::_ready() {
    // After every body's own `_process`: the draw reads the transforms and the light this frame put
    // there, not last frame's.
    set_process_priority(1000);
}

void BodyBatch::set_pose_rig(const String& rig, const Dictionary& options, Node* chunks) {
    pose_rig_ = rig;
    pose_options_ = options;
    chunks_id_ = chunks != nullptr ? chunks->get_instance_id() : ObjectID();
    // Always true in this build: the script asked the class because its batch's own `_ready` may
    // not have run when a body handed its rig over, and a native class has nothing to wait for.
    frame_native_ = true;
}

Dictionary BodyBatch::get_crowd_clock() const {
    // The two halves apart as well as together: the pose call (an ease, a light, two clocks and the
    // part quaternions) and the draw (the per-part packing and upload) are different costs.
    Dictionary clock;
    clock["total_us"] = static_cast<int64_t>(crowd_us_);
    clock["count"] = crowd_frames_;
    clock["pose_us"] = static_cast<int64_t>(pose_us_);
    clock["draw_us"] = static_cast<int64_t>(draw_us_);
    return clock;
}

Node* BodyBatch::get_chunks_p() const {
    return Object::cast_to<Node>(ObjectDB::get_instance(chunks_id_));
}

void BodyBatch::_process(double delta) {
    delta_ = delta;
    if (used_ <= 0 || draw_.is_empty()) {
        return;
    }
    // The crowd's own frame, timed from here: the pose call and the draw together are what a body
    // costs this batch, and the F3 screen reads this to price the body pass against the goblins'
    // own AI.
    const uint64_t started_us = Time::get_singleton()->get_ticks_usec();
    // The crowd's ONE material gets the world's light model -- the sky's brightness and tint, the
    // player's glow, the moving torches -- once a frame, here. The pass's own 10 Hz hand feed
    // feeds the body material and the hands' materials, never this one. Counted in the pose half,
    // which is where it is timed from.
    Node* const chunks = get_chunks_p();
    if (frame_native_ && chunks != nullptr && material_.is_valid()) {
        chunks->call("apply_item_lighting", material_);
    }
    // Pose first: the draw reads each part's world transform, and the pose is what puts it there.
    if (!pose_rig_.is_empty()) {
        if (frame_native_ && !pose_options_.is_empty()) {
            // A body's whole frame in one call, whatever the count: the walk amount from its
            // velocity, its two clocks, its cell light eased and pushed, and the pose those clocks
            // are a function of.
            pose_options_["delta"] = delta_;
            Bodies::crowd_frame(pose_rig_, slot_nodes_, slot_model_, slot_owner_, slot_hands_, chunks,
                                pose_options_, get_instance_id());
        } else {
            Bodies::pose_crowd(pose_rig_, slot_nodes_, slot_model_);
        }
    }
    // The id is the key the pose wrote a loose part's quaternion under: the draw composes from that
    // array rather than from a node that is no longer in the tree.
    const uint64_t draw_started = Time::get_singleton()->get_ticks_usec();
    pose_us_ += draw_started - started_us;
    Bodies::draw_crowd(draw_, slot_nodes_, slot_model_, get_instance_id());
    const uint64_t now_us = Time::get_singleton()->get_ticks_usec();
    draw_us_ += now_us - draw_started;
    crowd_us_ += now_us - started_us;
    ++crowd_frames_;
}
