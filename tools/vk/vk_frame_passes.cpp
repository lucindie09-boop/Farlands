// The frame's passes, in one order, for the normal frame and the cull A/B alike.
// See vk_frame_passes.hpp for why this is one function.

#include "tools/vk/vk_frame_passes.hpp"

#include "core/base_types.hpp"
#include "core/inventory.hpp"
#include "render/render_device.hpp"
#include "tools/vk/vk_clouds.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_hud.hpp"
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_mobs.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_render_device.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_sky.hpp"

namespace vk1 {
namespace detail {

void draw_frame_passes(const FramePasses& p, bool cull) {
    p.device->set_culling_enabled(cull);
    p.device->set_view_projection(p.view_projection);
    // The sky first, as the background: one full-screen triangle, no depth, so the chunks
    // drawn after it are what decides every pixel they cover.
    p.sky->draw(p.cmd, *p.camera, p.extent, p.environment->descriptor_set());
    // The clouds go on next, and the terrain after them: the sheet writes no depth, so
    // whatever is nearer -- a hill -- draws over it.
    p.clouds->draw(p.cmd, p.view_projection, p.camera->x, p.camera->y, p.camera->z, p.seconds);
    p.device->flush();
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
    // Then the HUD, last and over everything: the bars, the bar's icons, a pile's marker and
    // the screens themselves.
    p.hud->frame(p.extent, *p.inventory);
    p.hud->draw_vitals(p.health, p.air, p.max_air);
    p.hud->draw_drops(*p.drops, p.extent, p.view_projection);
    p.hud->draw(p.cmd, p.textures->descriptor_set());
}

} // namespace detail
} // namespace vk1
