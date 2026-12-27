// The streaming LOD tiers and the settings rows, in one place.
//
// The values are the game's own: `Main.tscn` sets `lod_distance = 6`, and the other
// three are the mesh manager's defaults (`lod_detail_level 0.5`, `far_lod_distance
// 16`, `far_lod_detail_level 0.25`). Past 6 chunks a chunk is meshed at the mid
// detail level, past 16 at the far one, and every reduced chunk is merged into one
// region surface -- 4x4 chunks at the mid tier, 8x8 at the far one.
//
// They are set on the updater rather than the mesh manager because the updater owns
// them: it pushes all four to the manager whenever the player's chunk changes
// (`world_updater.cpp`), which the first tick already is.
//
// The fourth tier is a tuning knob, not one of the game's own: it lives in
// mesh/far2_lod.hpp, which the mesh manager reads on every rebuild decision
// and the updater never touches, so the value set here is the one every later
// chunk-change keeps.

#include "world/world_session_internal.hpp"

#include "mesh/far2_lod.hpp"
#include "mesh/mesh_manager.hpp"
#include "world/world_updater.hpp"

#include <cstdio>

namespace VoxelEngine {

void apply_game_lod(MeshManager& mesh, WorldUpdater& updater, int32_t render_distance) {
    mesh.set_mesh_render_distance(render_distance);
    updater.set_lod_distance(6);
    updater.set_lod_detail_level(0.5f);
    updater.set_far_lod_distance(16);
    updater.set_far_lod_detail_level(0.25f);
    mesh.set_lod_distance(6);
    mesh.set_lod_detail_level(0.5f);
    mesh.set_far_lod_distance(16);
    mesh.set_far_lod_detail_level(0.25f);
    // One line, because a ladder that cannot reduce (LOD distance past the render distance, or a
    // detail level of 1) looks exactly like a ladder that is broken. These are the DEFAULTS: a
    // saved row is applied a moment later and prints its own line, which is the one to read.
    std::printf("[v1] lod defaults: distance %d chunks, detail %.2f, far %d, far detail %.2f, "
                "render distance %d%s\n",
                6, 0.5, 16, 0.25, render_distance,
                6 >= render_distance ? " -- no chunk is far enough to be reduced" : "");
    std::fflush(stdout);
}

void apply_far2_lod(MeshManager& mesh, int32_t distance, float detail) {
    set_far2_lod(distance, detail);
    if (distance > mesh.get_far_lod_distance()) {
        std::printf("[v1] lod: far2 tier from %d chunks at detail %.3f\n",
                    distance, static_cast<double>(detail));
        std::fflush(stdout);
    }
}

// The four LOD tiers and the smooth-lighting switch change how a chunk is MESHED, and the mesh
// manager keeps the surface it built until the chunk is dirty again. A value written to the
// manager alone therefore reaches the chunks that stream in later and leaves every resident chunk
// at its old tier, which reads as a row that does nothing. `mark_all_chunks_dirty` rebuilds them,
// once a value that really moved -- a drag delivers a change a frame and the queue dedups, but a
// repeat of the value already in force has nothing to rebuild.
void WorldSession::set_smooth_lighting(bool on) {
    if (!impl_) return;
    if (impl_->mesh.is_smooth_lighting_enabled() == on) return;
    impl_->mesh.set_smooth_lighting(on);
    impl_->mesh.mark_all_chunks_dirty();
    std::printf("[v1] settings: smooth lighting %s\n", on ? "on" : "off");
    std::fflush(stdout);
}

void WorldSession::set_lod_distance(int32_t chunks) {
    if (!impl_ || chunks < 0) return;
    impl_->updater.set_lod_distance(chunks);
    if (impl_->mesh.get_lod_distance() == chunks) return;
    impl_->mesh.set_lod_distance(chunks);
    impl_->mesh.mark_all_chunks_dirty();
    std::printf("[v1] settings: LOD distance %d chunks\n", chunks);
    std::fflush(stdout);
}

void WorldSession::set_lod_detail_level(float level) {
    if (!impl_) return;
    impl_->updater.set_lod_detail_level(level);
    if (impl_->mesh.get_lod_detail_level() == level) return;
    impl_->mesh.set_lod_detail_level(level);
    impl_->mesh.mark_all_chunks_dirty();
    std::printf("[v1] settings: LOD detail level %.3f\n", static_cast<double>(level));
    std::fflush(stdout);
}

void WorldSession::set_far_lod_distance(int32_t chunks) {
    if (!impl_ || chunks < 0) return;
    impl_->updater.set_far_lod_distance(chunks);
    if (impl_->mesh.get_far_lod_distance() == chunks) return;
    impl_->mesh.set_far_lod_distance(chunks);
    impl_->mesh.mark_all_chunks_dirty();
    std::printf("[v1] settings: far LOD distance %d chunks\n", chunks);
    std::fflush(stdout);
}

void WorldSession::set_far_lod_detail_level(float level) {
    if (!impl_) return;
    impl_->updater.set_far_lod_detail_level(level);
    if (impl_->mesh.get_far_lod_detail_level() == level) return;
    impl_->mesh.set_far_lod_detail_level(level);
    impl_->mesh.mark_all_chunks_dirty();
    std::printf("[v1] settings: far LOD detail level %.3f\n", static_cast<double>(level));
    std::fflush(stdout);
}

void WorldSession::set_far2_lod_distance(int32_t chunks) {
    if (!impl_ || chunks < 0 || chunks == impl_->far2_distance) return;
    impl_->far2_distance = chunks;
    set_far2_lod(chunks, impl_->far2_detail);
    impl_->mesh.mark_all_chunks_dirty();
    std::printf("[v1] settings: far2 LOD distance %d chunks\n", chunks);
    std::fflush(stdout);
}

void WorldSession::set_far2_lod_detail_level(float level) {
    if (!impl_ || level == impl_->far2_detail) return;
    impl_->far2_detail = level;
    set_far2_lod(impl_->far2_distance, level);
    impl_->mesh.mark_all_chunks_dirty();
    std::printf("[v1] settings: far2 LOD detail level %.3f\n", static_cast<double>(level));
    std::fflush(stdout);
}

void WorldSession::set_world_bend(float amount) {
    if (!impl_) return;
    // The game's own radius and rise (`data/shaders.json`: 256 blocks, 1.0), and the amount
    // clamped the way `Environment::set_bend` clamps it, so the boxes are grown for the
    // curve the shader is actually drawing rather than the one `/squish` was asked for.
    const float bent = amount < 0.0f ? 0.0f : (amount > 1.0f ? 1.0f : amount);
    impl_->mesh.set_world_bend(bent > 0.0f, bent, 256.0f, 1.0f);
}

} // namespace VoxelEngine
