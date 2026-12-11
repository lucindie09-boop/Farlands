// The frame's passes, in one order, for the run loop and every capture alike.
// See vk_frame_passes.hpp for why this is one function.

#include "tools/vk/vk_frame_passes.hpp"

#include "core/base_types.hpp"
#include "core/inventory.hpp"
#include "render/render_device.hpp"
#include "tools/vk/vk_break_chips.hpp"
#include "tools/vk/vk_clouds.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_hud.hpp"
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_mobs.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_player_body.hpp"
#include "tools/vk/vk_post.hpp"
#include "tools/vk/vk_render_device.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_sky.hpp"
#include "tools/vk/vk_viewmodel.hpp"
#include "ui/godrays_math.hpp"

#include <cmath>

namespace vk1 {
namespace detail {

void draw_world_passes(const FramePasses& p, bool cull) {
    p.device->set_culling_enabled(cull);
    p.device->set_view_projection(p.view_projection);
    // The sky first, as the background: one full-screen triangle, no depth, so the chunks
    // drawn after it are what decides every pixel they cover.
    p.sky->draw(p.cmd, *p.camera, p.extent, p.environment->descriptor_set());
    // The clouds go on next, and the terrain after them: the sheet writes no depth, so
    // whatever is nearer -- a hill -- draws over it.
    p.clouds->draw(p.cmd, p.view_projection, p.camera->x, p.camera->y, p.camera->z, p.seconds);
    p.device->flush();
    // The break chips and the third-person body are world-space marks: terrain in front of
    // them hides them, as it should.
    if (p.chips != nullptr) p.chips->draw(*p.overlay);
    if (p.third_person != nullptr) p.third_person->draw(*p.overlay);
    // The marks go on after the world, so the outline is hidden by terrain in front of it and
    // the reticle is not occluded by anything. A mob's own parts, in world space, come before
    // the marks that sit over the world.
    p.mobs->draw_parts(*p.overlay, farlands::Vec3{p.camera->x, p.camera->y, p.camera->z});
    // The crack's stage comes from the same `MiningState` the break advances, so the picture
    // on the block and the progress that breaks it cannot disagree. A dead body has no aim to
    // mark and no reticle to place: the death screen replaces the world's marks with its own.
    const bool breaking = p.edit != nullptr && p.edit->has_target && p.edit->mining.active;
    if (p.health > 0) {
        p.overlay->draw_frame(p.cmd, p.view_projection, p.extent, p.aim->hit, p.aim->position.x,
                              p.aim->position.y, p.aim->position.z, breaking,
                              p.edit != nullptr ? p.edit->mining.stage : 0,
                              !p.hud->screen_open(), p.seconds);
    }
    // The hand, last and with depth off: the block in it is never cut by the block it faces.
    if (p.viewmodel != nullptr) {
        p.viewmodel->draw(p.cmd, p.extent, *p.camera, p.scene_pass);
    }
}

void draw_hud_passes(const FramePasses& p) {
    // The HUD, last and over everything: the bars, the bar's icons, a pile's marker and
    // the screens themselves.
    // The compass reads the camera the frame was drawn with, not a second copy of the yaw.
    if (p.camera != nullptr) p.hud->set_compass_yaw(p.camera->yaw);
    p.hud->frame(p.extent, *p.inventory);
    p.hud->draw_vitals(p.health, p.air, p.max_air);
    p.hud->draw_drops(*p.drops, p.extent, p.view_projection, p.world);
    p.hud->draw(p.cmd, p.textures->descriptor_set());
}

void sun_screen_source(const FramePasses& p, float uv[2], float* visibility) {
    uv[0] = 0.5f;
    uv[1] = 0.5f;
    *visibility = 0.0f;
    if (p.environment == nullptr || p.camera == nullptr || p.view_projection == nullptr) {
        return;
    }
    const float* sun = p.sun_direction;
    if (sun == nullptr) {
        return;
    }
    // A direction at infinity, so the projection's translation is what is left out: with
    // w = 0 the sun lands where its direction points, not where the eye is.
    const float* m = p.view_projection;
    const float clip_x = m[0] * sun[0] + m[4] * sun[1] + m[8] * sun[2];
    const float clip_y = m[1] * sun[0] + m[5] * sun[1] + m[9] * sun[2];
    const float clip_w = m[3] * sun[0] + m[7] * sun[1] + m[11] * sun[2];
    if (clip_w <= 0.0f) {
        return;  // behind the camera: the rays would march away from the frame
    }
    uv[0] = 0.5f + 0.5f * clip_x / clip_w;
    uv[1] = 0.5f + 0.5f * clip_y / clip_w;

    float forward[3];
    camera_forward(*p.camera, forward);
    const double facing = static_cast<double>(forward[0] * sun[0] + forward[1] * sun[1] +
                                              forward[2] * sun[2]);
    const double showing = VoxelEngine::ray_visibility(facing, sun[1], true) *
                           VoxelEngine::ray_edge_fade(uv[0]) * VoxelEngine::ray_edge_fade(uv[1]);
    *visibility = static_cast<float>(showing);
}

void draw_full_frame(Context& context, const FramePasses& p, const FrameTarget& frame,
                     bool cull) {
    draw_world_passes(p, cull);
    context.end_scene_pass();
    VkImageView source = context.scene_color_view();
    if (p.post != nullptr) {
        p.post->ensure_size(frame.extent);
        PostChain::Frame post_frame;
        post_frame.extent = frame.extent;
        post_frame.seconds = p.seconds;
        sun_screen_source(p, post_frame.sun_uv, &post_frame.sun_visibility);
        if (p.sun_direction != nullptr) {
            for (int32_t i = 0; i < 3; ++i) post_frame.sun_direction[i] = p.sun_direction[i];
        }
        source = p.post->run(frame.cmd, post_frame);
    }
    context.begin_present_pass(frame);
    if (p.post != nullptr) {
        p.post->composite(frame.cmd, frame.extent, source);
    }
    draw_hud_passes(p);
}

} // namespace detail
} // namespace vk1
