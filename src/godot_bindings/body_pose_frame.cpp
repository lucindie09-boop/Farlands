// A batched body's WHOLE frame, for the crowd: pose, clocks, cell light, neck, hand stand-ins and
// the hand materials' feed -- in one call, whatever the number of bodies. The pose itself and the
// tables live in `body_pose.cpp`.
//
// This exists because the same twenty-odd lines ran in EVERY batched body's `_process`, a hundred
// times a frame, in GDScript: the walk amount, the two clocks, the light read and ease, the neck,
// the two hand stand-ins' transforms, the hand items' `item_light`, and two hand-id reads whose
// whole purpose was to notice that nothing had changed. Once the pose was native, that frame was
// all that was left of the cost, so the crowd's `_process` is now OFF (`player_model._native_frame`
// calls `set_process(false)`) and this pass does the work. What any one body needs that is NOT a
// per-frame fact -- a hand changing, an inspection raising an arm, a swing -- is still the script's,
// and a body that says `_scripted_frame` gets its own `_process(delta)` called from here for as long
// as that lasts. That is the design, not a compromise: a crowd costs what the common case costs, and
// the rare frame costs a script call.
//
// Every tuning number comes from the body script in `options`, so none of them is copied here:
// `delta`, `tick_rate`, `full_swing_speed`, `swing_ease`, `cycle_seconds`, `light_ease`,
// `light_refresh`, `light_snap`, `head_yaw`, `head_pitch`, `head_turn`, `head_step`, `head_ease`,
// `off_field`, `main_field`, `feed_seconds`.
#include "godot_bindings/bodies.hpp"

#include "godot_bindings/body_pose_internal.hpp"
#include "godot_bindings/mob_body.hpp"

#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

using namespace godot;

using body_pose::BodyState;
using body_pose::PoseStore;
using body_pose::PoseTables;
using body_pose::find;
using body_pose::pose_resets;
using body_pose::pose_store;
using body_pose::quaternion_gap;
using body_pose::sample_part;
using body_pose::table_quaternion;

namespace {

double number(const Dictionary& options, const char* key, double fallback) {
    const Variant value = options.get(StringName(key), fallback);
    return static_cast<double>(value);
}

// One slot's hands, as the batch was told them: 4 entries a slot -- the offhand item and its
// material, then the main hand's.
Node3D* hand_node(const Array& hands, int64_t slot, int64_t which) {
    const int64_t at = slot * 4 + which;
    if (at < 0 || at >= hands.size()) return nullptr;
    return Object::cast_to<Node3D>(hands[at]);
}

}  // namespace

int64_t Bodies::crowd_frame(const String& rig, const Array& nodes, const Array& models,
                            const Array& owners, const Array& hands, Object* chunks,
                            const Dictionary& options, int64_t batch) {
    const int64_t slot_count = models.size();
    if (slot_count <= 0) return 0;
    // The rig's tables, resolved ONCE per call. `find` turns the rig's String into a `std::string`
    // (one `CharString` and one heap string, plus a third for the `|half` key) and does a map lookup,
    // and the loop below used to do all of that per BODY per frame -- 100 bodies, 100 strings, at
    // 390 fps. `find` already falls back to the base table when there is no halved one, so the two
    // pointers are the whole answer and a body only chooses between them.
    const PoseTables* const posed_full = find(rig, false);
    if (posed_full == nullptr) return -1;
    const PoseTables* const posed_half = find(rig, true);
    const std::size_t part_count = posed_full->parts.size();
    // The batch's OWN store, before the slots: its quaternions and its slot states are the
    // batch's, not the rig's, and two crowds of one rig are two batches of the same tables
    // (see `PoseStore::state`).
    PoseStore& store = pose_store(static_cast<uint64_t>(batch), slot_count,
                                  static_cast<int64_t>(part_count));

    // Read once, for the whole call. The body script owns all of them.
    const double frame_delta = number(options, "delta", 0.0);
    // How often a body's heavy pass runs, in seconds; 0 is every frame, which is what it always was.
    // The limbs were already written at `pose_seconds`, but the property reads, the light, the swing
    // ease, the neck and the hand-id reads ran every render frame for every body -- awake or parked --
    // to produce the same numbers 17 frames in 18.
    const double body_seconds = number(options, "body_seconds", 0.0);
    const double tick_rate = number(options, "tick_rate", 20.0);
    const double full_swing_speed = number(options, "full_swing_speed", 5.0);
    const double swing_ease = number(options, "swing_ease", 0.4);
    const double cycle_seconds = number(options, "cycle_seconds", 0.4716);
    const double light_ease = number(options, "light_ease", 0.15);
    const double light_refresh = number(options, "light_refresh", 0.25);
    const double light_snap = number(options, "light_snap", 1.0 / 512.0);
    const double head_yaw = number(options, "head_yaw", 1.309);
    const double head_pitch = number(options, "head_pitch", 0.698);
    const double head_turn = number(options, "head_turn", 0.1745);
    const double head_step = number(options, "head_step", 0.05);
    const double head_ease = number(options, "head_ease", 0.02);
    // The ease back to rest (`kHeadRestEase`): a glance ending turns the head back over 0.12 s
    // rather than at the tracking ease, which landed a 40-degree return in two frames.
    const double head_rest_ease = number(options, "head_rest_ease", 0.12);
    const double feed_seconds = number(options, "feed_seconds", 0.1);
    // How often a body's PART quaternions are written, in seconds. 0 (the default) is every frame,
    // which is what every body did until this existed; anything longer is a step rate, and the
    // limbs hold their last written pose in between. Everything else in the frame -- the clocks,
    // the light, the neck, the hands -- keeps its own cadence either way, because those are not
    // what the lever is testing.
    const double pose_seconds = number(options, "pose_seconds", 0.0);
    const String off_field = options.get(StringName("off_field"), String());
    const String main_field = options.get(StringName("main_field"), String());
    if (frame_delta <= 0.0) return 0;

    // A part standing out of the scene graph takes its quaternion HERE instead of on its node: no
    // transform notification, no RenderingServer instance update, no change signal -- around 590 of
    // them a frame for a crowd. A part still in a tree is written the way it always was, because its
    // children (a hand item hanging under an arm) ride that transform.
    auto pose_cell = [&](int64_t slot, int64_t part) -> std::size_t {
        return static_cast<std::size_t>(slot * static_cast<int64_t>(part_count) + part);
    };
    auto read_pose = [&](Node3D* node, int64_t slot, int64_t part) -> Quaternion {
        if (node->get_parent() != nullptr) return node->get_quaternion();
        const std::size_t at = pose_cell(slot, part);
        if (at < store.written.size() && store.written[at] != 0) return store.quat[at];
        return node->get_quaternion();
    };
    auto write_pose = [&](Node3D* node, int64_t slot, int64_t part, const Quaternion& pose) {
        if (node->get_parent() != nullptr) {
            node->set_quaternion(pose);
            return;
        }
        const std::size_t at = pose_cell(slot, part);
        if (at < store.quat.size()) {
            store.quat[at] = pose;
            store.written[at] = 1;
        }
    };

    int64_t posed = 0;
    for (int64_t i = 0; i < slot_count; ++i) {
        Object* model = Object::cast_to<Object>(models[i]);
        BodyState& state = store.state[static_cast<std::size_t>(i)];
        // A slot that changed hands starts clean, and the SLOT'S MODEL ID is what says so. The null
        // model is not a reliable signal: `BodyBatch._process` runs at priority 1000, after every
        // body's `_process`, so a goblin dying and another spawning between two frames frees the
        // slot and takes it again (`_free.pop_back()`) without this loop ever seeing it empty -- and
        // the cached `sim` would then be the dead body's. Everything else this struct holds (the
        // clocks, the eased light, the neck, the hand ids, the speed) is the same body's state and
        // leaks the same way, so the reset is the whole struct.
        const uint64_t model_id = model != nullptr ? model->get_instance_id() : 0;
        if (model_id != state.model_id) {
            ++body_pose::pose_resets();
            state = BodyState();
            state.model_id = model_id;
        }
        if (model == nullptr) continue;
        // This body's lane: owed time accumulates every frame; the heavy pass below runs when it is
        // due, with all of it as its delta. A body that has not run once yet (`light_ready`) always
        // runs, so a new slot is lit and posed on its first frame.
        state.lane_since += frame_delta;
        if (body_seconds > 0.0 && state.light_ready && state.lane_since < state.lane_due) continue;
        const double delta = state.lane_since;
        state.lane_since = 0.0;
        if (!state.lane_seeded) {
            state.lane_seeded = true;
            state.lane_due = body_seconds * (0.25 + 0.75 * std::fmod(static_cast<double>(i) * 0.6180339887, 1.0));
        } else {
            state.lane_due = body_seconds;
        }
        const Variant posed_variant = model->get(StringName("_native_posed"));
        if (posed_variant.get_type() != Variant::BOOL || !static_cast<bool>(posed_variant)) continue;
        // The held arm halves the run clip's swing: one more table, chosen per body.
        const Variant half_variant = model->get(StringName("_held_swing_half"));
        const bool half = half_variant.get_type() == Variant::BOOL && static_cast<bool>(half_variant);
        const PoseTables* chosen = half ? posed_half : posed_full;
        if (chosen == nullptr) return -1;

        // --- the walk amount: the distance a tick times four, capped, eased -------------------
        // The speed the walk amount is made of: from the SIM, not the script. `get_velocity` used to
        // be a `call()` into the body's GDScript -- which called `MobBody::get_velocity` itself -- on
        // every body every render frame. A slot resolves its sim once, and a sim's velocity only
        // moves on a tick, so the value is read when the tick count changes and kept in between: no
        // cross-language call at all on the frames that changed nothing.
        double speed = 0.0;
        if (i < owners.size()) {
            Node* owner = Object::cast_to<Node>(owners[i]);
            if (owner != nullptr) {
                if (state.sim == nullptr) {
                    const Variant sim_variant = owner->get(StringName("_sim"));
                    state.sim = Object::cast_to<MobBody>(Object::cast_to<Object>(sim_variant));
                }
                if (state.sim != nullptr) {
                    const int64_t tick = state.sim->get_tick_count();
                    if (tick != state.speed_tick) {
                        const Vector3 v = state.sim->get_velocity();
                        state.speed = Vector2(v.x, v.z).length();
                        state.speed_tick = tick;
                    }
                    speed = state.speed * tick_rate;
                } else {
                    const Variant velocity = owner->call(StringName("get_velocity"));
                    if (velocity.get_type() == Variant::VECTOR3) {
                        const Vector3 v = velocity;
                        speed = Vector2(v.x, v.z).length() * tick_rate;
                    }
                }
            }
        }
        const Variant swing_variant = model->get(StringName("_swing"));
        double swing = static_cast<double>(swing_variant);
        const double target =
            std::clamp(speed / (full_swing_speed > 0.0 ? full_swing_speed : 1.0), 0.0, 1.0);
        swing += (target - swing) * (1.0 - std::pow(1.0 - swing_ease, delta * tick_rate));
        if (swing < 0.002) swing = 0.0;
        // Written back only when it moved: a standing body's 0 is not a value worth a call.
        if (swing != static_cast<double>(swing_variant)) model->set(StringName("_swing"), swing);

        const double rate =
            cycle_seconds > 0.0 ? static_cast<double>(chosen->run_length) / cycle_seconds : 1.0;
        state.idle_time += delta;
        state.run_time += delta * swing * rate;

        // --- the cell light: read on a crossing or a quarter second, then eased -------------
        if (!state.height_known) {
            const Variant height = model->get(StringName("_body_height"));
            if (height.get_type() == Variant::FLOAT || height.get_type() == Variant::INT) {
                state.body_height = static_cast<float>(static_cast<double>(height));
            }
            state.height_known = true;
        }
        // The body's own world transform, read ONCE. The light's cell needs its origin and the neck
        // needs the whole thing (twice, for a loose head), and each of those used to be its own
        // `get_global_transform()` per body per frame; it is the same value `draw_crowd` reads again
        // a moment later, since `_process` has just written `global_position`.
        const Node3D* model_3d = Object::cast_to<Node3D>(model);
        Transform3D model_where;
        Vector3 origin;
        if (model_3d != nullptr) {
            model_where = model_3d->get_global_transform();
            origin = model_where.origin;
        }
        const double at[3] = {origin.x, origin.y + static_cast<double>(state.body_height), origin.z};
        float cell[3];
        for (int axis = 0; axis < 3; ++axis) cell[axis] = std::floor(static_cast<float>(at[axis]));
        state.light_clock -= delta;
        const bool moved_cell =
            cell[0] != state.cell[0] || cell[1] != state.cell[1] || cell[2] != state.cell[2];
        if (chunks != nullptr && (!state.light_ready || moved_cell || state.light_clock <= 0.0)) {
            state.cell[0] = cell[0];
            state.cell[1] = cell[1];
            state.cell[2] = cell[2];
            state.light_clock = light_refresh;
            const Variant read =
                chunks->call(StringName("get_light_at"), static_cast<int64_t>(cell[0]),
                             static_cast<int64_t>(cell[1]), static_cast<int64_t>(cell[2]));
            if (read.get_type() == Variant::VECTOR4) {
                const Vector4 light = read;
                state.light_target[0] = light.x;
                state.light_target[1] = light.y;
                state.light_target[2] = light.z;
                state.light_target[3] = light.w;
            }
        }
        if (!state.light_ready) {
            // Nothing to ease FROM on the first frame: land on the cell's own value rather than
            // fading in from a black that was never on screen (player_model._body_light_ready).
            for (int c = 0; c < 4; ++c) state.light[c] = state.light_target[c];
            state.light_ready = true;
        }
        const double blend = 1.0 - std::exp(-delta / light_ease);
        for (int c = 0; c < 4; ++c) {
            state.light[c] += static_cast<float>(
                (static_cast<double>(state.light_target[c]) - static_cast<double>(state.light[c])) *
                blend);
            if (std::fabs(state.light[c] - state.light_target[c]) <
                static_cast<float>(light_snap)) {
                state.light[c] = state.light_target[c];
            }
        }
        bool lit = false;
        for (int c = 0; c < 4; ++c) {
            if (state.light[c] != state.pushed[c]) {
                lit = true;
                break;
            }
        }
        const Vector4 light_value(state.light[0], state.light[1], state.light[2], state.light[3]);

        // --- the pose, and the six part uniforms that read the light -------------------------
        double run_phase = state.run_time / static_cast<double>(chosen->run_length);
        double idle_phase = state.idle_time / static_cast<double>(chosen->idle_length);
        run_phase -= std::floor(run_phase);
        idle_phase -= std::floor(idle_phase);
        const float weight = static_cast<float>(swing);
        // `pose_seconds` 0 writes every frame; a longer interval holds the limbs at their last
        // written pose between writes, which is the lever this exists to measure.
        state.pose_clock -= delta;
        const bool pose_now = pose_seconds <= 0.0 || state.pose_clock <= 0.0;
        if (pose_now) state.pose_clock = pose_seconds;
        for (std::size_t p = 0; p < part_count; ++p) {
            Node3D* node = Object::cast_to<Node3D>(
                nodes[i * static_cast<int64_t>(part_count) + static_cast<int64_t>(p)]);
            if (node == nullptr) continue;
            if (lit) {
                // A Vector4, not a Color: the shader reads vec4 either way, but a reader on the
                // script side is handed back whatever was STORED -- `probe_goblin_drawcalls` reads
                // this uniform as a Vector4 (the type `player_model` writes), and a Color here made
                // its read fail with a type error rather than a wrong number.
                GeometryInstance3D* geometry = Object::cast_to<GeometryInstance3D>(node);
                if (geometry != nullptr) {
                    geometry->set_instance_shader_parameter(StringName("item_light"), light_value);
                }
            }
            if (chosen->animated[p] == 0 || !pose_now) continue;
            const Quaternion rest = table_quaternion(chosen->rest, p);
            const Quaternion run =
                sample_part(chosen->run, chosen->run_samples, static_cast<int>(p), run_phase);
            const Quaternion idle =
                sample_part(chosen->idle, chosen->idle_samples, static_cast<int>(p), idle_phase);
            Quaternion pose = rest.slerp(run, weight) * idle;
            pose.normalize();
            write_pose(node, i, static_cast<int64_t>(p), pose);
            ++posed;
        }
        if (lit) {
            for (int c = 0; c < 4; ++c) state.pushed[c] = state.light[c];
            // The hand materials and the hand items read this off the model.
            model->set(StringName("_body_light"), light_value);
        }

        // --- a body in a state the common frame cannot carry ----------------------------------
        // An inspection raising its arm, a swing, a frozen pose: its own `_process` knows what to do
        // with that, and it says so. Called for as long as the state lasts, and nothing else here
        // touches the neck or the hands for that body this frame.
        const Variant scripted = model->get(StringName("_scripted_frame"));
        if (scripted.get_type() == Variant::BOOL && static_cast<bool>(scripted)) {
            // A body posing itself writes its NODES, so its cells must stop answering for it: the
            // draw falls back to the node, which is now the script's own pose.
            for (int64_t part = 0; part < static_cast<int64_t>(part_count); ++part) {
                const std::size_t at = pose_cell(i, part);
                if (at < store.written.size()) store.written[at] = 0;
            }
            model->call(StringName("_process"), delta);
            continue;
        }

        // --- the neck -------------------------------------------------------------------------
        if (chosen->head_part >= 0 && head_step > 0.0) {
            Node3D* head = Object::cast_to<Node3D>(
                nodes[i * static_cast<int64_t>(part_count) + chosen->head_part]);
            if (head != nullptr) {
                state.head_accum += delta;
                int steps = 0;
                while (state.head_accum >= head_step) {
                    state.head_accum -= head_step;
                    ++steps;
                }
                // Identity, not `Quaternion()`: the default is the ZERO quaternion in godot-cpp,
                // and slerping toward it poisons the neck with NaN.
                Quaternion want(0.0F, 0.0F, 0.0F, 1.0F);
                const Variant has_look = model->get(StringName("_has_look"));
                if (has_look.get_type() == Variant::BOOL && static_cast<bool>(has_look)) {
                    const Vector3 point = model->get(StringName("_look_point"));
                    // A part standing OUT of the tree (`goblin_model._free_part_nodes`) keeps its
                    // MODEL-SPACE transform: its world position is the body's applied to it, and the
                    // frame its yaw is measured in is the body's own. Same numbers as the parent
                    // chain would have given it, without the node existing.
                    const bool loose = head->get_parent() == nullptr && model_3d != nullptr;
                    const Vector3 head_world =
                        loose ? model_where.xform(head->get_position()) : head->get_global_position();
                    const Vector3 to = point - head_world;
                    Node3D* parent = Object::cast_to<Node3D>(head->get_parent());
                    if ((loose || parent != nullptr) && to.length_squared() >= 0.01) {
                        // `xform`, not `basis * vector`: the free operator is not declared in
                        // every godot-cpp header set, and this is the same multiply.
                        const Vector3 local =
                            (loose ? model_where.basis : parent->get_global_transform().basis)
                                .inverse()
                                .xform(to);
                        const double yaw = std::clamp(
                            static_cast<double>(std::atan2(-local.x, -local.z)), -head_yaw,
                            head_yaw);
                        const double pitch = std::clamp(
                            static_cast<double>(std::atan2(
                                local.y, static_cast<double>(Vector2(local.x, local.z).length()))),
                            -head_pitch, head_pitch);
                        want = Quaternion(Vector3(0.0, 1.0, 0.0), yaw) *
                               Quaternion(Vector3(1.0, 0.0, 0.0), pitch);
                    }
                }
                if (steps > 0) {
                    const double gap = quaternion_gap(state.step_q, want);
                    const double step = head_turn * static_cast<double>(steps);
                    state.step_q = (gap <= step || gap < 0.0001) ? want
                                                               : state.step_q.slerp(want, step / gap);
                }
                // `read_pose`, not `head->get_quaternion()`: a loose head's node was never written,
                // so its own quaternion is the rest pose and the ease would start from there every
                // frame instead of from the pose it held.
                const bool held = has_look.get_type() == Variant::BOOL && static_cast<bool>(has_look);
                write_pose(head, i, chosen->head_part,
                           read_pose(head, i, chosen->head_part)
                               .slerp(state.step_q,
                                      1.0 - std::exp(-delta / (held ? head_ease : head_rest_ease))));
            }
        }

        // --- the hand stand-ins and the hand items --------------------------------------------
        if (lit) {
            for (int64_t which = 0; which < 3; which += 2) {
                Node3D* item = hand_node(hands, i, which);
                if (item == nullptr) continue;
                GeometryInstance3D* geometry = Object::cast_to<GeometryInstance3D>(item);
                if (geometry != nullptr) {
                    geometry->set_instance_shader_parameter(StringName("item_light"), light_value);
                }
            }
        }
        // A hand that CHANGED is the script's (it seats the item and halves the walk swing); the
        // read that notices it is two property reads, and the seat itself is rare.
        Node* model_node = Object::cast_to<Node>(model);
        Node* body = model_node != nullptr ? model_node->get_parent() : nullptr;
        if (body != nullptr) {
            if (!off_field.is_empty()) {
                const int64_t id = static_cast<int64_t>(body->get(StringName(off_field)));
                if (id != state.off_id) {
                    state.off_id = id;
                    model->call(StringName("_sync_offhand"));
                }
            }
            if (!main_field.is_empty()) {
                const int64_t id = static_cast<int64_t>(body->get(StringName(main_field)));
                if (id != state.main_id) {
                    state.main_id = id;
                    model->call(StringName("_sync_main_hand"));
                }
            }
        }
        // The world light's fifteen uniforms, for whichever hands are full: a tenth of a second,
        // which is what `HAND_FEED_SECONDS` was and is now the pass's clock.
        state.feed_clock -= delta;
        if (state.feed_clock <= 0.0) {
            state.feed_clock = feed_seconds;
            model->call(StringName("_feed_hands"));
        }
    }
    return posed;
}
