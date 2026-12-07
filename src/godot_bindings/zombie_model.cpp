#include "godot_bindings/zombie_model.hpp"

#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace {

Ref<Texture2D> load_zombie_skin() {
    const Ref<Resource> loaded = ResourceLoader::get_singleton()->load("res://assets/models/zombie.png");
    return Ref<Texture2D>(Object::cast_to<Texture2D>(loaded.ptr()));
}

} // namespace

// One texture for all six surfaces: the obj's .mtl is not in the tree, so this is the whole
// look.
Ref<Texture2D> ZombieModel::skin_texture() const {
    static const Ref<Texture2D> skin = load_zombie_skin();
    return skin;
}

// The zombie export's own order, one surface per `o` block. The names are the clips' own
// (`arm`/`leg` on -x, `arm2`/`leg2` on +x), as in the goblin's split, so a clip's tracks
// find them without a remap.
std::vector<GoblinPart> ZombieModel::body_parts() const {
    return {
        {"leg", {0}, {}},
        {"leg2", {1}, {}},
        {"torso", {2}, {}},
        {"arm", {3}, {}},
        {"arm2", {4}, {}},
        // The head is one box, so its joint is its own box.
        {"head", {5}, {5}},
    };
}

void ZombieModel::_bind_methods() {}
