// The crowd's POSES and the frame around them: the baked clip tables, the per-slot clocks and
// light, and the two entry points a batch calls (`pose_crowd` for the pose alone, `crowd_frame`
// for a body's whole frame). Split out of bodies.cpp when that file passed the 500-line cap
// (AGENTS.md); `draw_crowd`, which owns the MultiMesh buffers, stayed behind.
#include "godot_bindings/bodies.hpp"

#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

using namespace godot;

namespace {

// One rig's baked clips. std containers only and built on first use: a godot-cpp type at namespace
// scope would run its constructor at DLL load, before the engine has handed us the interface
// table (see AGENTS.md).
// What this pass accumulates for one slot: the two clocks, the eased light and the cell it last
// read. Plain C types only -- no godot-cpp value lives in a static container (AGENTS.md).
struct BodyState {
    double run_time = 0.0;
    double idle_time = 0.0;
    double light_clock = 0.0;
    float cell[3] = {0.0F, 0.0F, 0.0F};
    bool height_known = false;
    bool light_ready = false;
    float light[4] = {0.0F, 0.0F, 0.0F, 0.0F};
    float light_target[4] = {0.0F, 0.0F, 0.0F, 0.0F};
    float pushed[4] = {-1.0F, -1.0F, -1.0F, -1.0F};
    float body_height = 0.9F;
};

struct PoseTables {
    std::vector<std::string> parts;
    std::vector<std::uint8_t> animated;  // parts: 1 where the clips turn it at all
    std::vector<BodyState> state;        // per slot
    std::vector<float> rest;             // parts * 4
    std::vector<float> run;   // parts * samples * 4
    std::vector<float> idle;  // parts * samples * 4
    int run_samples = 0;
    int idle_samples = 0;
    float run_length = 1.0F;
    float idle_length = 1.0F;
};

std::unordered_map<std::string, PoseTables>& pose_tables() {
    static std::unordered_map<std::string, PoseTables> map;
    return map;
}

Quaternion table_quaternion(const std::vector<float>& table, std::size_t index) {
    const float* at = table.data() + index * 4;
    return Quaternion(at[0], at[1], at[2], at[3]);
}

// The clip's pose for part `p` at `phase` in [0, 1): slerp between the two samples it falls
// between, wrapping the cycle, so the table never shows its own sampling rate.
Quaternion sample_part(const std::vector<float>& table, int samples, int part, double phase) {
    double cycle = phase - std::floor(phase);
    const double scaled = cycle * static_cast<double>(samples);
    const int index = static_cast<int>(scaled) % samples;
    const int next = (index + 1) % samples;
    const float frac = static_cast<float>(scaled - std::floor(scaled));
    const Quaternion a = table_quaternion(
        table, static_cast<std::size_t>(part) * static_cast<std::size_t>(samples) +
                   static_cast<std::size_t>(index));
    const Quaternion b = table_quaternion(
        table, static_cast<std::size_t>(part) * static_cast<std::size_t>(samples) +
                   static_cast<std::size_t>(next));
    return a.slerp(b, frac);
}

const PoseTables* find_tables(const String& rig, bool half) {
    auto& map = pose_tables();
    const std::string base(rig.utf8().get_data());
    if (half) {
        const auto it = map.find(base + "|half");
        if (it != map.end()) return &it->second;
    }
    const auto it = map.find(base);
    return it == map.end() ? nullptr : &it->second;
}

}  // namespace

int64_t Bodies::set_pose_tables(const String& rig, const PackedStringArray& parts,
                                const PackedFloat32Array& rest, const PackedFloat32Array& run,
                                const PackedFloat32Array& idle, const PackedByteArray& animated,
                                int64_t samples, double run_length, double idle_length) {
    const int64_t part_count = parts.size();
    if (part_count <= 0 || samples <= 0) return -1;
    if (animated.size() != part_count) return -1;
    if (rest.size() != part_count * 4) return -1;
    if (run.size() != part_count * samples * 4) return -1;
    if (idle.size() != part_count * samples * 4) return -1;

    PoseTables t;
    t.parts.reserve(static_cast<std::size_t>(part_count));
    for (int64_t i = 0; i < part_count; ++i) t.parts.emplace_back(parts[i].utf8().get_data());
    t.animated.assign(animated.ptr(), animated.ptr() + animated.size());
    t.rest.assign(rest.ptr(), rest.ptr() + rest.size());
    t.run.assign(run.ptr(), run.ptr() + run.size());
    t.idle.assign(idle.ptr(), idle.ptr() + idle.size());
    t.run_samples = static_cast<int>(samples);
    t.idle_samples = static_cast<int>(samples);
    t.run_length = static_cast<float>(run_length > 0.0 ? run_length : 1.0);
    t.idle_length = static_cast<float>(idle_length > 0.0 ? idle_length : 1.0);
    const int64_t stored = part_count * samples * 8 + part_count * 4;
    // The rig key is the caller's: two rigs (and the halved-swing variant) live side by side, so a
    // crowd of goblins and a body of the player's rig never read each other's clips.
    pose_tables()[std::string(rig.utf8().get_data())] = std::move(t);
    return stored;
}

int64_t Bodies::pose_crowd(const String& rig, const Array& nodes, const Array& models) {
    const int64_t slot_count = models.size();
    if (slot_count <= 0) return 0;

    int64_t posed = 0;
    for (int64_t i = 0; i < slot_count; ++i) {
        Object* model = Object::cast_to<Object>(models[i]);
        if (model == nullptr) continue;
        // A body that posed itself this frame (a frozen clone, one holding an item up for an
        // inspection) is left exactly as it is: the tree wrote it and nothing here should undo it.
        const Variant posed_variant = model->get(StringName("_native_posed"));
        if (posed_variant.get_type() != Variant::BOOL || !static_cast<bool>(posed_variant)) continue;
        const Variant half_variant = model->get(StringName("_held_swing_half"));
        const bool half = half_variant.get_type() == Variant::BOOL && static_cast<bool>(half_variant);
        const PoseTables* tables = find_tables(rig, half);
        if (tables == nullptr) return -1;
        const std::size_t part_count = tables->parts.size();
        if (nodes.size() < static_cast<int64_t>(part_count) * (i + 1)) return -1;

        const Variant swing_variant = model->get(StringName("_swing"));
        const Variant run_variant = model->get(StringName("_run_time"));
        const Variant idle_variant = model->get(StringName("_idle_time"));
        const double swing = static_cast<double>(swing_variant);
        double run_phase = static_cast<double>(run_variant) / static_cast<double>(tables->run_length);
        double idle_phase = static_cast<double>(idle_variant) / static_cast<double>(tables->idle_length);
        run_phase -= std::floor(run_phase);
        idle_phase -= std::floor(idle_phase);
        const float weight = static_cast<float>(swing < 0.0 ? 0.0 : (swing > 1.0 ? 1.0 : swing));

        for (std::size_t p = 0; p < part_count; ++p) {
            // A part no clip turns (the head) is left exactly where the code put it.
            if (tables->animated[p] == 0) continue;
            Node3D* node = Object::cast_to<Node3D>(nodes[i * static_cast<int64_t>(part_count) +
                                                         static_cast<int64_t>(p)]);
            if (node == nullptr) continue;
            const Quaternion rest = table_quaternion(tables->rest, p);
            const Quaternion run =
                sample_part(tables->run, tables->run_samples, static_cast<int>(p), run_phase);
            const Quaternion idle =
                sample_part(tables->idle, tables->idle_samples, static_cast<int>(p), idle_phase);
            // What the tree does: the walk blended out of the rest pose, then the idle's delta on
            // the RIGHT of it (a multiplication, not a sum -- the two are indistinguishable on a
            // set of small rotations, which is why the probe had to settle it).
            Quaternion pose = rest.slerp(run, weight);
            pose = pose * idle;
            pose.normalize();
            node->set_quaternion(pose);
            ++posed;
        }
    }
    return posed;
}

int64_t Bodies::crowd_frame(const String& rig, const Array& nodes, const Array& models,
                            const Array& owners, Object* chunks, double delta, double tick_rate,
                            double full_swing_speed, double swing_ease, double cycle_seconds) {
    const int64_t slot_count = models.size();
    if (slot_count <= 0) return 0;
    PoseTables* found = nullptr;
    {
        auto& map = pose_tables();
        const std::string base(rig.utf8().get_data());
        const auto it = map.find(base);
        if (it != map.end()) found = &it->second;
    }
    if (found == nullptr) return -1;
    PoseTables& tables = *found;
    const std::size_t part_count = tables.parts.size();
    if (tables.state.size() < static_cast<std::size_t>(slot_count)) {
        tables.state.resize(static_cast<std::size_t>(slot_count));
    }

    int64_t posed = 0;
    for (int64_t i = 0; i < slot_count; ++i) {
        Object* model = Object::cast_to<Object>(models[i]);
        if (model == nullptr) continue;
        const Variant posed_variant = model->get(StringName("_native_posed"));
        if (posed_variant.get_type() != Variant::BOOL || !static_cast<bool>(posed_variant)) continue;
        // The held arm halves the run clip's swing: one more table, chosen per body.
        const Variant half_variant = model->get(StringName("_held_swing_half"));
        bool half = half_variant.get_type() == Variant::BOOL && static_cast<bool>(half_variant);
        const PoseTables* chosen = &tables;
        if (half) {
            auto& map = pose_tables();
            const std::string key(std::string(rig.utf8().get_data()) + "|half");
            const auto it = map.find(key);
            if (it != map.end()) chosen = &it->second;
        }
        BodyState& state = tables.state[static_cast<std::size_t>(i)];

        // --- the walk amount: the distance a tick times four, capped, eased -------------------
        double speed = 0.0;
        if (i < owners.size()) {
            Node* owner = Object::cast_to<Node>(owners[i]);
            if (owner != nullptr) {
                const Variant velocity = owner->call(StringName("get_velocity"));
                if (velocity.get_type() == Variant::VECTOR3) {
                    const Vector3 v = velocity;
                    speed = Vector2(v.x, v.z).length() * tick_rate;
                }
            }
        }
        const Variant swing_variant = model->get(StringName("_swing"));
        double swing = static_cast<double>(swing_variant);
        const double target = std::clamp(speed / (full_swing_speed > 0.0 ? full_swing_speed : 1.0),
                                         0.0, 1.0);
        swing += (target - swing) * (1.0 - std::pow(1.0 - swing_ease, delta * tick_rate));
        if (swing < 0.002) swing = 0.0;
        // Written back only when it moved: a standing body's 0 is not a value worth a call.
        if (swing != static_cast<double>(swing_variant)) model->set(StringName("_swing"), swing);

        const double rate = cycle_seconds > 0.0
                                ? static_cast<double>(chosen->run_length) / cycle_seconds
                                : 1.0;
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
        const Node3D* model_3d = Object::cast_to<Node3D>(model);
        const Vector3 origin = model_3d != nullptr ? model_3d->get_global_transform().origin : Vector3();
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
            state.light_clock = 0.25;
            const Variant read = chunks->call(StringName("get_light_at"),
                                             static_cast<int64_t>(cell[0]),
                                             static_cast<int64_t>(cell[1]),
                                             static_cast<int64_t>(cell[2]));
            if (read.get_type() == Variant::VECTOR4) {
                const Vector4 light = read;
                state.light_target[0] = light.x;
                state.light_target[1] = light.y;
                state.light_target[2] = light.z;
                state.light_target[3] = light.w;
            }
        }
        constexpr double kLightEaseTime = 0.15;  // player_model.LIGHT_EASE_TIME
        constexpr float kLightSnap = 1.0F / 512.0F;
        if (!state.light_ready) {
            // Nothing to ease FROM on the first frame: land on the cell's own value rather than
            // fading in from a black that was never on screen (player_model._body_light_ready).
            for (int c = 0; c < 4; ++c) state.light[c] = state.light_target[c];
            state.light_ready = true;
        }
        const double blend = 1.0 - std::exp(-delta / kLightEaseTime);
        bool lit = false;
        for (int c = 0; c < 4; ++c) {
            state.light[c] += static_cast<float>(
                (static_cast<double>(state.light_target[c]) - static_cast<double>(state.light[c])) *
                blend);
            if (std::fabs(state.light[c] - state.light_target[c]) < kLightSnap) {
                state.light[c] = state.light_target[c];
            }
        }
        if (state.light[0] != state.pushed[0] || state.light[1] != state.pushed[1] ||
            state.light[2] != state.pushed[2] || state.light[3] != state.pushed[3]) {
            for (int c = 0; c < 4; ++c) state.pushed[c] = state.light[c];
            lit = true;
        }

        // --- the pose, and the two per-body writes that read it -----------------------------
        double run_phase = state.run_time / static_cast<double>(chosen->run_length);
        double idle_phase = state.idle_time / static_cast<double>(chosen->idle_length);
        run_phase -= std::floor(run_phase);
        idle_phase -= std::floor(idle_phase);
        const float weight = static_cast<float>(swing);
        for (std::size_t p = 0; p < part_count; ++p) {
            Node3D* node = Object::cast_to<Node3D>(
                nodes[i * static_cast<int64_t>(part_count) + static_cast<int64_t>(p)]);
            if (node == nullptr) continue;
            if (lit) {
                GeometryInstance3D* geometry_node = Object::cast_to<GeometryInstance3D>(node);
                // A Vector4, not a Color: the shader reads vec4 either way, but a reader on the
                // script side is handed back whatever was STORED -- `probe_goblin_drawcalls` reads
                // this uniform as a Vector4 (the type `player_model` writes), and a Color here made
                // its read fail with a type error rather than a wrong number.
                if (geometry_node != nullptr) geometry_node->set_instance_shader_parameter(
                        StringName("item_light"),
                        Vector4(state.light[0], state.light[1], state.light[2], state.light[3]));
            }
            if (tables.animated[p] == 0) continue;
            const Quaternion rest = table_quaternion(tables.rest, p);
            const Quaternion run =
                sample_part(chosen->run, chosen->run_samples, static_cast<int>(p), run_phase);
            const Quaternion idle =
                sample_part(chosen->idle, chosen->idle_samples, static_cast<int>(p), idle_phase);
            Quaternion pose = rest.slerp(run, weight) * idle;
            pose.normalize();
            node->set_quaternion(pose);
            ++posed;
        }
        if (lit) {
            // The hand materials read this off the model every frame they are fed.
            model->set(StringName("_body_light"),
                       Vector4(state.light[0], state.light[1], state.light[2], state.light[3]));
        }
    }
    return posed;
}

