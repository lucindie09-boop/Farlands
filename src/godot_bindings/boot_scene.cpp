// The first scene of a launch: an empty stage for the title screen, and the world
// loaded on a thread behind it.

#include "godot_bindings/boot_scene.hpp"

#include "godot_bindings/goblin_model.hpp"

#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

void BootScene::_bind_methods() {
    ClassDB::bind_method(D_METHOD("is_loading"), &BootScene::is_loading);
    ClassDB::bind_method(D_METHOD("get_phase"), &BootScene::get_phase);
}

void BootScene::_ready() {
    add_to_group("boot_scene");
    // One loader thread: a sub-threaded load can deadlock on a preload.
    const Error error =
        ResourceLoader::get_singleton()->load_threaded_request(kWorldScene, "PackedScene", false);
    if (error != OK) {
        UtilityFunctions::push_error(String("BootScene: could not start loading ") + kWorldScene +
                                     " (error " + String::num_int64(error) + ")");
        return;
    }
    loading_ = true;
    // The title's own frame comes first, so the warm-up's cost lands behind it.
    phase_ = 1;
    warm_frames_ = 2;
}

void BootScene::_process(double delta) {
    (void)delta;
    if (phase_ == 1) {
        --warm_frames_;
        if (warm_frames_ <= 0) {
            warm_deferred_autoloads();
            phase_ = 0;
        }
    }
    if (phase_ == 2) {
        // The world is in and the layer has been told; its frame comes first.
        phase_ = 3;
        return;
    }
    if (phase_ == 3) {
        warm_goblin(pending_world_);
        phase_ = 4;
        return;
    }
    if (phase_ == 4) {
        phase_ = 0;
        queue_free();
        return;
    }
    if (!loading_) {
        return;
    }
    const ResourceLoader::ThreadLoadStatus status =
        ResourceLoader::get_singleton()->load_threaded_get_status(kWorldScene);
    if (status == ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
        return;
    }
    loading_ = false;
    if (status != ResourceLoader::THREAD_LOAD_LOADED) {
        UtilityFunctions::push_error(String("BootScene: ") + kWorldScene + " failed to load " +
                                     "(status " + String::num_int64(status) + ")");
        return;
    }
    const Ref<Resource> loaded = ResourceLoader::get_singleton()->load_threaded_get(kWorldScene);
    PackedScene* const packed = Object::cast_to<PackedScene>(loaded.ptr());
    if (packed == nullptr) {
        UtilityFunctions::push_error(String("BootScene: ") + kWorldScene +
                                     " did not load a PackedScene");
        return;
    }
    // The world's own nodes look these up in `_ready`; make them now if the load
    // somehow beat the deferred warm-up.
    ensure_lazy_autoloads();
    Node* const world = packed->instantiate();
    SceneTree* const tree = get_tree();
    if (world == nullptr || tree == nullptr || !is_inside_tree()) {
        return;
    }
    tree->get_root()->add_child(world);
    tree->set_current_scene(world);
    // Bind in this frame: the layer would otherwise see the new scene on its next
    // `_process`, which is one frame of HUD and a captured mouse behind the title.
    Node* const menu = get_node_or_null("/root/MenuLayer");
    if (menu != nullptr) {
        menu->call("_try_boot");
    }
    // The title has had its frame; the goblin's one-time cost goes into the next
    // one, still behind it.
    pending_world_ = world;
    phase_ = 2;
}

void BootScene::warm_deferred_autoloads() {
    if (!is_inside_tree()) {
        return;
    }
    ensure_lazy_autoloads();
}

void BootScene::ensure_lazy_autoloads() {
    Node* const loader = get_node_or_null("/root/ToolLoader");
    if (loader != nullptr && loader->has_method("ensure_lazy_autoloads")) {
        loader->call("ensure_lazy_autoloads");
    }
}

// The first goblin's one-time cost, paid here while the title is up rather than in
// a fight: the obj's split into the six parts it is drawn as, the walk's clips
// fitted to vanilla's amplitudes (cached for every body after the first), and the
// body's shader compiled.
//
// Nothing here spawns a goblin — a live one joins the `goblin` group and asks the
// world for a movement sim. What is built is a goblin's MODEL on no body: it fills
// the shared rig, the clips and the material, and is freed before the next frame
// draws.
void BootScene::warm_goblin(Node* world) {
    if (world == nullptr ||
        !UtilityFunctions::is_instance_id_valid(world->get_instance_id())) {
        pending_world_ = nullptr;
        return;
    }
    ResourceLoader* const loader = ResourceLoader::get_singleton();
    const Ref<Resource> mesh_resource = loader->load(kGoblinMesh);
    // Both the body and its model are native classes now, registered at load:
    // there is no script to parse here, and nothing for a warm-up to save but the
    // mesh, the texture and the rig built from them.
    loader->load(kGoblinTexture);
    Mesh* const mesh = Object::cast_to<Mesh>(mesh_resource.ptr());
    if (mesh == nullptr) {
        pending_world_ = nullptr;
        return;
    }
    GoblinModel* const warm = memnew(GoblinModel);
    warm->set_name("GoblinPrewarm");
    warm->set_source_mesh(Ref<Mesh>(mesh));
    warm->set_visible(false);
    world->add_child(warm);
    warm->queue_free();
    pending_world_ = nullptr;
}
