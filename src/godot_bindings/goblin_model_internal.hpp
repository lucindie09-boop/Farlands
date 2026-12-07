#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_MODEL_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_MODEL_INTERNAL_HPP

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/variant.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>

// What the goblin's body and its batch pass both need, in one place: the neck's limits (the
// batch's own pose tables carry them), the two hand field names, and the caches.
//
// Every helper is `inline` and every cache is a function-local static: a godot type at
// namespace scope would run its constructor at DLL load, before the extension interface
// exists.
namespace GoblinModelDetail {

// How far a neck turns: 75 degrees either side of where the body faces, and 40 up or down.
// Past that a mob would be looking out of the back of its head, and the game clamps a mob's
// look the same way rather than letting a goal spin a head round.
inline constexpr double kHeadYawLimit = 1.309;
inline constexpr double kHeadPitchLimit = 0.698;
// How fast: 10 degrees a TICK of the game's own 20 Hz -- a whole 75-degree turn takes 7.5
// ticks, about a third of a second. A RATE and not an ease: an ease races off the mark and
// creeps into the finish, which reads as a camera settling rather than a neck turning.
inline constexpr double kHeadTurnPerTick = 0.1745;
inline constexpr double kHeadStepSeconds = 0.05;
// The drawn head closes on the tick's step in 0.02 s, and eases back to straight ahead in
// 0.12: a glance ending is a head turning back, and at the tracking ease a 40-degree return
// landed in two frames, which reads as a snap.
inline constexpr double kHeadDrawEase = 0.02;
inline constexpr double kHeadRestEase = 0.12;

// The two arms a hand can fill. `arm` is the -x side: the mesh looks down its own -Z, so
// with up +Y its right is cross(-Z, +Y) = +X, which makes `arm2` the mob's RIGHT hand and
// `arm` its LEFT -- the hand an offhand belongs in.
inline constexpr const char* kOffhandArm = "arm";
inline constexpr const char* kMainArm = "arm2";
// The goblin faces -Z where the player's rig faces +Z, so the seat and the sprite's turn
// are mirrored, and the inspection raises the main hand round the opposite way.
inline constexpr double kOffhandFacing = -1.0;
inline constexpr double kMainFacing = -1.0;
inline constexpr double kInspectSign = 1.0;

// The hand readers: a field of the body, its getter, or nothing at all.
inline constexpr int kReadNone = 0;
inline constexpr int kReadField = 1;
inline constexpr int kReadGetter = 2;

// How often a batched body's part quaternions are written, in seconds: 150 Hz, a write
// every three or four frames at five hundred-odd fps. 30 Hz holds a limb still for eight
// frames and then moves it a 33 ms step.
inline constexpr double kPoseSeconds = 1.0 / 150.0;

inline bool env_is(const char* name, const char* value) {
    return godot::OS::get_singleton()->get_environment(name) == godot::String(value);
}

inline double env_seconds(const char* name, double fallback) {
    const godot::String override = godot::OS::get_singleton()->get_environment(name);
    if (override.is_empty()) {
        return fallback;
    }
    return std::max(static_cast<double>(override.to_float()), 0.0);
}

inline godot::MeshInstance3D* mesh_of(const godot::Array& meshes, int64_t index) {
    return godot::Object::cast_to<godot::MeshInstance3D>(meshes[index]);
}

inline godot::Node* node_of(const godot::Dictionary& dict, const char* key) {
    const godot::Variant value = dict.get(key, godot::Variant());
    if (value.get_type() == godot::Variant::NIL) {
        return nullptr;
    }
    godot::Object* const object = value;
    return godot::Object::cast_to<godot::Node>(object);
}

// The material each mob's body is drawn with, made once PER SKIN: one material RID for
// every body of one mob is one instanced draw per part instead of one per body. Nothing
// about a mob's look is per-body, and the light each one is seen in rides the instance's
// own custom data rather than the material.
inline godot::Ref<godot::ShaderMaterial> shared_body_material(
    const godot::Ref<godot::Texture2D>& skin, const godot::Ref<godot::ShaderMaterial>& built) {
    static std::unordered_map<int64_t, godot::Ref<godot::ShaderMaterial>> cache;
    const int64_t key = skin.is_valid() ? skin->get_instance_id() : 0;
    const auto found = cache.find(key);
    if (found != cache.end() && found->second.is_valid()) {
        return found->second;
    }
    cache[key] = built;
    return built;
}

// The crowd every mob of one (class, source mesh) is drawn through. BodyBatch stays
// GDScript: it owns the MultiMeshes and the slots, and the native crowd pass behind it
// writes their buffers.
struct BatchBranch {
    godot::Ref<godot::Mesh> source;
    godot::Node3D* node = nullptr;
    godot::Ref<godot::ShaderMaterial> material;
};

inline std::unordered_map<std::string, BatchBranch>& branch_cache() {
    static std::unordered_map<std::string, BatchBranch> cache;
    return cache;
}

inline godot::Ref<godot::Script> body_batch_script() {
    static const godot::Ref<godot::Script> script = []() {
        const godot::Ref<godot::Resource> loaded =
            godot::ResourceLoader::get_singleton()->load("res://scripts/body_batch.gd");
        return godot::Ref<godot::Script>(godot::Object::cast_to<godot::Script>(loaded.ptr()));
    }();
    return script;
}

inline godot::Ref<godot::Shader> batch_shader() {
    static const godot::Ref<godot::Shader> shader = []() {
        const godot::Ref<godot::Resource> loaded = godot::ResourceLoader::get_singleton()->load(
            "res://assets/shaders/body_batch.gdshader");
        return godot::Ref<godot::Shader>(godot::Object::cast_to<godot::Shader>(loaded.ptr()));
    }();
    return shader;
}

} // namespace GoblinModelDetail

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_MODEL_INTERNAL_HPP
