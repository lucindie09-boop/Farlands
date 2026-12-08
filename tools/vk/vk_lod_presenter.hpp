#ifndef FARLANDS_VK_LOD_PRESENTER_HPP
#define FARLANDS_VK_LOD_PRESENTER_HPP

// V1's side of the far field's presenter seam (`src/lod/lod_presenter.hpp`).
//
// The seam exists because the game and V1 answer the same three questions with
// different things: what the merged levels are drawn with, where the clip disc is,
// and how far the camera can see. For Godot that is a ShaderMaterial and a Camera3D
// (`src/godot_bindings/lod_grid_presenter.cpp`); here it is a pipeline id and the
// driver's own `Camera` struct, which is the whole difference between the two
// engines once the far field's own code is shared.
//
// Nothing in this class samples, merges or decides reach: the grid owns all of that
// and calls in on a change only, which is the contract the seam states.

#include "lod/lod_presenter.hpp"
#include "tools/vk/vk_lod_pipeline.hpp"
#include "tools/vk/vk_scene.hpp"

#include <cstdint>

namespace vk1 {

class VulkanRenderDevice;

// A presenter lives as long as the run that turned the far field on: the grid holds
// a raw pointer to it, so it has to outlive the grid (both are members of the
// streaming world, declared in that order).
class LodPresenter final : public VoxelEngine::lod::Presenter {
public:
    LodPresenter(VulkanRenderDevice& device, detail::Camera& camera);

    // The device's own id for the far field's material. The argument is the device
    // the grid resolved, which is this one in V1 -- the id is taken from the device
    // the presenter was built with, because that is the only device here and a
    // second one would be a second window.
    [[nodiscard]] VoxelEngine::render::MaterialId material_id(
        VoxelEngine::render::RenderDevice& device) override;

    void set_clip(const VoxelEngine::lod::ClipDisc& disc) override;
    void set_water_layer(int32_t layer) override;
    void ensure_far_plane(float blocks) override;
    void restore_far_plane() override;

private:
    // The push block is written once and read by every far-field draw of the frame,
    // so a change is a field write plus this call. The device holds the block; the
    // draw is what pushes it, because a draw is the only place that knows which
    // pipeline it is recording.
    void push();

    VulkanRenderDevice& device_;
    detail::Camera& camera_;
    LodDrawParams params_{};
    // The plane the camera had before the far field raised it, and whether this
    // presenter is the one that raised it. Only the raise that CHANGES the plane is
    // remembered, which is what makes `restore_far_plane` put back the driver's own
    // value rather than a value the mode left behind.
    float saved_far_ = 0.0f;
    bool raised_ = false;
};

} // namespace vk1

#endif // FARLANDS_VK_LOD_PRESENTER_HPP
