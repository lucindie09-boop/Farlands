// The two per-frame facts the world needs that the game's controller would supply.
//
// The camera's eye reaches two places every frame: the updater moves the world's idea of
// the player to it, and the mesh manager re-grows the cull boxes from it. Both of the
// Shaders menu's geometry effects are vertex shaders -- `bend_world` in
// `src/client/render/shaders/environment.glslinc` is V1's copy of the game's world bend -- so the
// boxes that describe where the world is BEFORE the shader moved it are too small at the
// edge of the ring: a chunk the bend pulls into view is culled, and the far edge has a
// hole in it. `MeshManager::update_world_cull` is the game's own compensation (called once
// a frame at `chunk_manager.cpp:196`); with the bend off it returns after one distance
// check, so a run that never squishes pays nothing for the call.

#include "src/client/render/vk_stream_internal.hpp"

namespace vk1 {
namespace detail {

void place_eye(VoxelEngine::WorldUpdater& updater, VoxelEngine::MeshManager& mesh,
               const Camera& camera) {
    const farlands::Vec3 eye{camera.x, camera.y, camera.z};
    updater.set_player_position(eye);
    // Once per block of camera movement, not once per frame: the manager's own rule.
    mesh.update_world_cull(eye);
}

void StreamedWorld::set_world_bend(float amount) {
    if (!impl_) return;
    // The game's own radius and rise (`data/shaders.json`: 256 blocks, 1.0), and the amount
    // clamped the way `Environment::set_bend` clamps it, so the boxes are grown for the
    // curve the shader is actually drawing rather than the one `/squish` was asked for.
    const float bent = amount < 0.0f ? 0.0f : (amount > 1.0f ? 1.0f : amount);
    impl_->mesh.set_world_bend(bent > 0.0f, bent, 256.0f, 1.0f);
}

VoxelEngine::ThreadPool* StreamedWorld::thread_pool() {
    // The pool `start` built, handed out per call the way `PathService::submit` takes it:
    // the pointer is only ever dereferenced while this world is being driven.
    return impl_ ? &impl_->pool : nullptr;
}

} // namespace detail
} // namespace vk1
