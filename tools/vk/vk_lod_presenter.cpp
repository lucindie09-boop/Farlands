// V1's far-field presenter: the clip disc, the water layer and the camera far plane,
// carried from the grid to the pipeline.
//
// This is the half of the seam the game answers with a ShaderMaterial and a Camera3D.
// Two of the three are a push block here (there is no material object to set
// parameters on), and the third is one float on the driver's camera, which is what
// `view_projection` reads when it builds the matrix.

#include "tools/vk/vk_lod_presenter.hpp"

#include "tools/vk/vk_render_device.hpp"

#include <algorithm>

namespace vk1 {

namespace lod = VoxelEngine::lod;

LodPresenter::LodPresenter(VulkanRenderDevice& device, detail::Camera& camera)
    : device_(device), camera_(camera) {
    // The mode may draw before it first pushes a layer (a tile that has no water still
    // carries a layer), and layer 0 with a water layer of 0 would tint terrain as
    // liquid. -1 is not a layer any array has, so the flag starts off.
    params_.water_layer = -1.0f;
    params_.fog_begin_blocks = 512.0f;
    params_.fog_end_blocks = camera_.far_plane;
}

VoxelEngine::render::MaterialId LodPresenter::material_id(
    VoxelEngine::render::RenderDevice& device) {
    // The id belongs to the device, and V1 registers the far field's material once,
    // when its pipeline is installed. Ignoring the argument is deliberate: this
    // presenter draws into exactly one window.
    (void)device;
    return device_.lod_material();
}

void LodPresenter::set_clip(const lod::ClipDisc& disc) {
    params_.clip_center_x = disc.centre_x;
    params_.clip_center_z = disc.centre_z;
    params_.clip_radius_blocks = static_cast<float>(disc.radius_blocks);
    // The far field's own fog starts where the loaded world ends: a fog range tuned to
    // the world's radius would erase the horizon, and one that starts at the camera
    // would fade the world's own edge twice. A disabled clip keeps the default.
    if (disc.radius_blocks > 0) {
        params_.fog_begin_blocks = static_cast<float>(disc.radius_blocks);
    }
    push();
}

void LodPresenter::set_water_layer(int32_t layer) {
    params_.water_layer = static_cast<float>(layer);
    push();
}

void LodPresenter::ensure_far_plane(float blocks) {
    if (!raised_) {
        saved_far_ = camera_.far_plane;
        raised_ = true;
    }
    // Only ever raised while the mode is on: coming back down as the reach shrinks
    // would narrow the depth range for no gain, and the plane is not what a frame
    // costs. The plane the driver had is what `restore_far_plane` puts back.
    camera_.far_plane = std::max(camera_.far_plane, blocks);
    // The fog ends at the horizon the far field reaches, so the last ring fades into
    // the sky rather than ending at a straight edge. The two move together because
    // both are the mode's own reach.
    params_.fog_end_blocks = camera_.far_plane;
    push();
}

void LodPresenter::restore_far_plane() {
    if (!raised_) {
        return;
    }
    camera_.far_plane = saved_far_;
    params_.fog_end_blocks = saved_far_;
    raised_ = false;
    push();
}

void LodPresenter::push() {
    device_.set_lod_params(params_);
}

} // namespace vk1
