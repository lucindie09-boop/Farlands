#include "godot_bindings/goblin_spawn.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/goblin.hpp"
#include "godot_bindings/goblin_model.hpp"
#include "godot_bindings/mobs.hpp"
#include "godot_bindings/zombie_model.hpp"

#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <cmath>
#include <string>

using namespace godot;

namespace {

// One entry per mob: the mesh it wears, the model class that splits it, and the shift that
// centres that mesh's body on the body's origin. The key is the mob's data/mobs.json name --
// the spawner writes it on the body as `mob_type`, and that is what picks its attributes, its
// behaviour profile and its loot table. It is also the body's own group (`_make_mob`).
//
// The shift is a plain triple rather than a Vector3 because a Vector3 in a namespace-scope
// table is a godot type constructed at DLL load, which is before the interface table exists
// (AGENTS.md): the struct holds only doubles and pointers, and the Vector3 is built where it
// is used.
struct MobSpec {
    const char* name;
    const char* model_path;
    const char* model_class;
    double offset_x;
    double offset_y;
    double offset_z;
};

// Its body (torso and legs) is centred on x -0.031, z -0.094: shift it onto the origin instead
// of half a shoulder off the box the click is tested against. The zombie's limbs are centred on
// x 0, z 0.094, and its head sits forward of them.
constexpr MobSpec kMobs[] = {
    {"goblin", "res://assets/models/Goblin.obj", "GoblinModel", 0.031, 0.0, 0.094},
    {"zombie", "res://assets/models/zombie.obj", "ZombieModel", 0.0, 0.0, -0.094},
};

const MobSpec* find_spec(const std::string& mob) {
    for (const MobSpec& spec : kMobs) {
        if (mob == spec.name) {
            return &spec;
        }
    }
    return nullptr;
}

// The names a refusal names, in the table's order: "goblin, zombie".
String known_names() {
    String out;
    for (const MobSpec& spec : kMobs) {
        if (!out.is_empty()) {
            out += ", ";
        }
        out += String(spec.name);
    }
    return out;
}

// The model a spec names, or null for a class name this build does not have -- which is the
// refusal `_load_mob` already made, so it is unreachable in practice.
Node3D* make_model(const std::string& model_class) {
    if (model_class == "ZombieModel") {
        return memnew(ZombieModel);
    }
    if (model_class == "GoblinModel") {
        return memnew(GoblinModel);
    }
    return nullptr;
}

// The world's aim ray. The typed path is the real world; every probe that stubs the world hangs
// a script on a plain Node named ChunkManager (probes/goblin_probe_world.gd), so the call is the
// fallback rather than the exception.
Dictionary ray_hit(Node* chunks, double reach) {
    if (auto* typed = Object::cast_to<VoxelEngine::ChunkManager>(chunks)) {
        return typed->raycast_from_camera(reach);
    }
    if (chunks == nullptr) {
        return Dictionary();
    }
    return chunks->call("raycast_from_camera", reach);
}

// One cell of the world, by the same two paths: typed where the world is real, by call where a
// probe handed over a stub.
int32_t block_at(Node* chunks, int32_t x, int32_t y, int32_t z) {
    if (auto* typed = Object::cast_to<VoxelEngine::ChunkManager>(chunks)) {
        return typed->get_block(x, y, z);
    }
    if (chunks == nullptr) {
        return 0;
    }
    return static_cast<int32_t>(int64_t(chunks->call("get_block", x, y, z)));
}

} // namespace

void GoblinSpawn::_bind_methods() {
    ClassDB::bind_method(D_METHOD("spawn", "mob"), &GoblinSpawn::spawn, DEFVAL(String("goblin")));
    ClassDB::bind_method(D_METHOD("spawn_many", "count", "mob"), &GoblinSpawn::spawn_many,
                         DEFVAL(String("goblin")));
    ClassDB::bind_method(D_METHOD("_load_mob", "mob"), &GoblinSpawn::_load_mob);
    ClassDB::bind_method(D_METHOD("_ring", "ring"), &GoblinSpawn::_ring);
    ClassDB::bind_method(D_METHOD("_occupied", "scene_root", "x", "z"), &GoblinSpawn::_occupied);
    ClassDB::bind_method(D_METHOD("_ground_y", "chunks", "x", "z", "feet_y"),
                         &GoblinSpawn::_ground_y);
    ClassDB::bind_method(D_METHOD("_make_mob", "scene_root", "at", "yaw", "mob"),
                         &GoblinSpawn::_make_mob);
    ClassDB::bind_method(D_METHOD("_yaw_facing_player", "scene_root", "at"),
                         &GoblinSpawn::_yaw_facing_player);
    ClassDB::bind_method(D_METHOD("get_mobs"), &GoblinSpawn::get_mobs);
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "MOBS"), "", "get_mobs");
}

Dictionary GoblinSpawn::get_mobs() const {
    Dictionary out;
    for (const MobSpec& spec : kMobs) {
        Dictionary entry;
        entry["model"] = String(spec.model_path);
        entry["model_class"] = String(spec.model_class);
        entry["offset"] = Vector3(spec.offset_x, spec.offset_y, spec.offset_z);
        out[String(spec.name)] = entry;
    }
    return out;
}

bool GoblinSpawn::_load_mob(const String& mob) {
    const std::string key(mob.utf8().get_data());
    const auto cached = meshes_.find(key);
    if (cached != meshes_.end()) {
        const auto known = model_classes_.find(key);
        const bool has_class =
            known != model_classes_.end() && ClassDB::class_exists(StringName(known->second.c_str()));
        return cached->second.is_valid() && has_class;
    }
    const MobSpec* spec = find_spec(key);
    if (spec == nullptr) {
        UtilityFunctions::push_error(String("Mob spawner: \"") + mob + String("\" is not one of ") +
                                     known_names());
        return false;
    }
    // The other half of the pair: a model with no data entry would still build -- the body would
    // fall back to the goblin's numbers and roll an empty table -- so it is refused here, where
    // the name is known, rather than spawn a mob that is not one. A host that loaded no mobs at
    // all (a probe's stub world) is not evidence against the name, so it falls through to the
    // body's own fallback constants; the game always has the registry loaded.
    const Dictionary attrs = Mobs::attributes(mob);
    if (attrs.is_empty() && !Mobs::attributes(String(kFallbackMob)).is_empty()) {
        UtilityFunctions::push_error(String("Mob spawner: \"") + mob +
                                     String("\" has no entry in data/mobs.json"));
        return false;
    }
    // The obj names an .mtl that is not in the tree, so the imported mesh carries no material:
    // the drawn body's own material is the whole look (the model class).
    const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(String(spec->model_path));
    const Ref<Mesh> mesh = Ref<Mesh>(Object::cast_to<Mesh>(loaded.ptr()));
    meshes_[key] = mesh;
    model_classes_[key] = std::string(spec->model_class);
    return mesh.is_valid() && ClassDB::class_exists(StringName(spec->model_class));
}

void GoblinSpawn::spawn(const String& mob) {
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    if (scene_root == nullptr) {
        return;
    }
    Node* chunks = scene_root->get_node_or_null(NodePath("ChunkManager"));
    if (chunks == nullptr || !chunks->has_method("raycast_from_camera")) {
        return;
    }
    // This is already the EYE ray along the look (it falls back to the camera only where there
    // is no player), so third person points where first person does.
    const Dictionary hit = ray_hit(chunks, kReach);
    if (!bool(hit.get("success", false))) {
        UtilityFunctions::print(mob.capitalize() + String(": nothing within ") +
                                String::num_int64(static_cast<int64_t>(kReach)) +
                                String(" blocks to stand on"));
        return;
    }
    if (!_load_mob(mob)) {
        UtilityFunctions::push_error(mob.capitalize() + String(": the mesh or model for \"") + mob +
                                     String("\" did not load"));
        return;
    }
    // place_position is the cell a block would go into, so the feet land on the aimed face: on
    // top when looking down at a block, beside it when looking at a side. The cell's CENTRE:
    // `place_position` is a block's integer cell, and a body dropped on the corner stands on the
    // seam between four cells with its box half inside a wall (it would be pinned there, unable
    // to be knocked anywhere).
    const Vector3 cell = hit.get("place_position", Vector3());
    const Vector3 at(cell.x + 0.5, cell.y, cell.z + 0.5);
    _make_mob(scene_root, at, _yaw_facing_player(scene_root, at), mob);
    UtilityFunctions::print(mob.capitalize() + String(" spawned at ") + UtilityFunctions::str(at) +
                            String(" (in the cell the crosshair would place a block in)"));
}

int32_t GoblinSpawn::spawn_many(int32_t count, const String& mob) {
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    if (scene_root == nullptr || count <= 0) {
        return 0;
    }
    Node* chunks = scene_root->get_node_or_null(NodePath("ChunkManager"));
    Node3D* player = Object::cast_to<Node3D>(scene_root->get_node_or_null(NodePath("Player")));
    if (chunks == nullptr || player == nullptr || !chunks->has_method("get_block")) {
        return 0;
    }
    if (!_load_mob(mob)) {
        UtilityFunctions::push_error(mob.capitalize() + String(": the mesh or model for \"") + mob +
                                     String("\" did not load"));
        return 0;
    }
    const Vector3 origin = player->get_global_position();
    int32_t made = 0;
    // Rings outward from the player, not a fixed square: a summon on a ledge, a pier or the rim
    // of a cliff has most of its near columns over nothing, and a square the size of the crowd
    // would give up there. Each ring is one block wider, and the walk stops the moment the crowd
    // is made.
    for (int32_t ring = 0; ring <= kSummonRings; ++ring) {
        if (made >= count) {
            break;
        }
        const Array cells = _ring(ring);
        for (int64_t i = 0; i < cells.size(); ++i) {
            if (made >= count) {
                break;
            }
            const Vector2i cell = cells[i];
            const double x = origin.x + static_cast<double>(cell.x) * kSpacing;
            const double z = origin.z + static_cast<double>(cell.y) * kSpacing;
            // Not on the player, and not on a body already standing there: a second /summon is a
            // crowd that spreads, not two goblins in one skin.
            if (Vector2(x - origin.x, z - origin.z).length() < kPlayerRadius) {
                continue;
            }
            if (_occupied(scene_root, x, z)) {
                continue;
            }
            const int32_t ground = _ground_y(chunks, x, z, origin.y);
            if (ground == kNoGround) {
                continue;
            }
            const Vector3 at(x, static_cast<double>(ground) + 1.0, z);
            _make_mob(scene_root, at, _yaw_facing_player(scene_root, at), mob);
            ++made;
        }
    }
    return made;
}

Array GoblinSpawn::_ring(int32_t ring) const {
    Array out;
    if (ring <= 0) {
        return out;
    }
    for (int32_t dx = -ring; dx <= ring; ++dx) {
        out.append(Vector2i(dx, -ring));
        out.append(Vector2i(dx, ring));
    }
    for (int32_t dz = -ring + 1; dz < ring; ++dz) {
        out.append(Vector2i(-ring, dz));
        out.append(Vector2i(ring, dz));
    }
    return out;
}

bool GoblinSpawn::_occupied(Node* scene_root, double x, double z) {
    SceneTree* tree = get_tree();
    if (tree == nullptr || scene_root == nullptr) {
        return false;
    }
    const TypedArray<Node> mobs = tree->get_nodes_in_group(StringName(kMobGroup));
    for (int64_t i = 0; i < mobs.size(); ++i) {
        Node* node = Object::cast_to<Node>(mobs[i]);
        if (node == nullptr || !scene_root->is_ancestor_of(node)) {
            continue;
        }
        Node3D* at3 = Object::cast_to<Node3D>(node);
        if (at3 == nullptr) {
            continue;
        }
        const Vector3 at = at3->get_global_position();
        if (Vector2(at.x - x, at.z - z).length() < kOccupiedRadius) {
            return true;
        }
    }
    return false;
}

int32_t GoblinSpawn::_ground_y(Node* chunks, double x, double z, double feet_y) {
    const int32_t cx = static_cast<int32_t>(std::floor(x));
    const int32_t cz = static_cast<int32_t>(std::floor(z));
    const int32_t feet = static_cast<int32_t>(std::floor(feet_y));
    const int32_t top = feet + kGroundUp;
    const int32_t bottom = feet - kGroundDown;
    for (int32_t y = top; y >= bottom; --y) {
        if (block_at(chunks, cx, y, cz) == 0) {
            continue;
        }
        if (block_at(chunks, cx, y + 1, cz) != 0) {
            return kNoGround; // solid above it: a roof, not a floor
        }
        if (block_at(chunks, cx, y + 2, cz) != 0) {
            return kNoGround;
        }
        return y;
    }
    return kNoGround;
}

Node3D* GoblinSpawn::_make_mob(Node* scene_root, const Vector3& at, double yaw, const String& mob) {
    if (scene_root == nullptr) {
        return nullptr;
    }
    const MobSpec* spec = find_spec(std::string(mob.utf8().get_data()));
    if (spec == nullptr) {
        return nullptr;
    }
    Goblin* body = memnew(Goblin);
    body->set_name(StringName(mob.capitalize()));
    // The mob it IS, before it enters the tree: that is when the body reads its attributes, its
    // behaviour profile and its loot table, all by this one name. (The property's setter is
    // private to the body, exactly as the script's `set("mob_type", mob)` reached it.)
    body->set(StringName("mob_type"), mob);
    // The K dummy's group: PlayerController punches the body in it that is nearest along the aim
    // ray, and calls `apply_knockback` on it. The mob's own group lets a probe find one kind
    // without walking the other.
    body->add_to_group(StringName(kPunchableGroup));
    body->add_to_group(StringName(kMobGroup));
    body->add_to_group(StringName(mob));
    // Positioned BEFORE add_child: the body's `_ready` snapshots this as its tick position, and
    // its interpolation then renders around it every frame.
    body->set_position(at);
    scene_root->add_child(body);

    // The model rides the body: the child's own offset centres the mesh on the box the punch is
    // tested against, and the yaw only ever turns the picture, never the body, so the physics
    // stays axis-aligned. The model is a native class of its own now (GoblinModel, or
    // ZombieModel under it), which is what a model script used to be: it extends the player's
    // body, so it carries the same clips and rig pivots.
    Node3D* model = make_model(std::string(spec->model_class));
    if (model == nullptr) {
        return body;
    }
    model->set_name(StringName("Model"));
    // Handed over before the body enters the tree: the model builds its rig from this mesh at
    // `_ready`, and captures each part's rest rotation there.
    auto* goblin_model = Object::cast_to<GoblinModel>(model);
    const auto mesh = meshes_.find(std::string(mob.utf8().get_data()));
    if (goblin_model != nullptr && mesh != meshes_.end()) {
        goblin_model->set_source_mesh(mesh->second);
    }
    model->set_position(Vector3(spec->offset_x, spec->offset_y, spec->offset_z));
    model->set_rotation(Vector3(0.0, yaw, 0.0));
    body->add_child(model);
    return body;
}

double GoblinSpawn::_yaw_facing_player(Node* scene_root, const Vector3& at) const {
    if (scene_root == nullptr) {
        return 0.0;
    }
    Node3D* player = Object::cast_to<Node3D>(scene_root->get_node_or_null(NodePath("Player")));
    if (player == nullptr) {
        return 0.0;
    }
    const Vector3 dir = player->get_global_position() - at;
    return std::atan2(-dir.x, -dir.z);
}
