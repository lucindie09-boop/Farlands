// The frame's passes, in one order, for the run loop and every capture alike.
// See vk_frame_passes.hpp for why this is one function.

#include "src/client/app/vk_frame_passes.hpp"

#include "core/base_types.hpp"
#include "core/inventory.hpp"
#include "render/render_device.hpp"
#include "src/client/app/vk_break_chips.hpp"
#include "src/client/render/vk_clouds.hpp"
#include "src/client/mobs/vk_dummy.hpp"
#include "src/client/player/vk_pose_clone.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/render/vk_far_hole_pass.hpp"
#include "src/client/render/vk_sun_shadow.hpp"
#include "src/client/app/vk_hud.hpp"
#include "engine/item_drops.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/ui/vk_overlay_marks.hpp"
#include "src/client/render/vk_pipeline.hpp"
#include "src/client/player/vk_player_body.hpp"
#include "src/client/render/vk_post.hpp"
#include "src/client/render/vk_render_device.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/makers/vk_skin_pass.hpp"
#include "src/client/render/vk_sky.hpp"
#include "src/client/player/vk_viewmodel.hpp"
#include "ui/godrays_math.hpp"

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "core/frustum_planes.hpp"
#include "core/shape_resolver.hpp"
#include "engine/tick_bracket.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// A neighbour for the outline's shape claim, read through the map's locked accessor: the
// outline runs outside any map lock, so this is not a _fast variant.
struct OutlineNeighbors {
    const VoxelEngine::ChunkMap* map;
    int32_t x;
    int32_t y;
    int32_t z;
};

VoxelEngine::BlockID outline_neighbor(void* ctx, VoxelEngine::ShapeFace face) {
    const OutlineNeighbors& c = *static_cast<OutlineNeighbors*>(ctx);
    int32_t nx = c.x;
    int32_t ny = c.y;
    int32_t nz = c.z;
    switch (face) {
        case VoxelEngine::ShapeFace::Top:    ny += 1; break;
        case VoxelEngine::ShapeFace::Bottom: ny -= 1; break;
        case VoxelEngine::ShapeFace::Right:  nx += 1; break;
        case VoxelEngine::ShapeFace::Left:   nx -= 1; break;
        case VoxelEngine::ShapeFace::Front:  nz += 1; break;
        case VoxelEngine::ShapeFace::Back:   nz -= 1; break;
    }
    return static_cast<VoxelEngine::BlockID>(c.map->get_block_world(nx, ny, nz));
}

// The aimed block's selection shape at its cell (`get_selection_boxes_at`): a
// shape with parts resolves against its six neighbours, so a fence's arms outline only
// where they are drawn. Empty (no parts) borrows the static list, and a shape with no
// boxes at all is the full cell. Returns how many boxes were written into `out`.
int32_t outline_boxes_at(const VoxelEngine::ChunkMap* map, int32_t block_id, int32_t x,
                         int32_t y, int32_t z, float out[VoxelEngine::ShapeBoxes::kCapacity * 6]) {
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const VoxelEngine::BlockType& bt = registry.get_block(static_cast<VoxelEngine::BlockID>(block_id));
    const VoxelEngine::BlockAABB* boxes = nullptr;
    int32_t count = 0;
    VoxelEngine::ShapeBoxes resolved;
    if (bt.parts.empty() || map == nullptr) {
        boxes = bt.selection_boxes.data();
        count = static_cast<int32_t>(bt.selection_boxes.size());
    } else {
        OutlineNeighbors ctx{map, x, y, z};
        VoxelEngine::resolve_shape_boxes(bt, registry,
                                         VoxelEngine::ShapeNeighborFn{&outline_neighbor, &ctx},
                                         VoxelEngine::ShapeBoxKind::Selection, resolved);
        count = resolved.count();
        for (int32_t i = 0; i < count && i < static_cast<int32_t>(VoxelEngine::ShapeBoxes::kCapacity); ++i) {
            const VoxelEngine::BlockAABB& b = resolved[static_cast<uint8_t>(i)];
            for (int32_t k = 0; k < 3; ++k) {
                out[i * 6 + k] = b.min[k];
                out[i * 6 + 3 + k] = b.max[k];
            }
        }
        if (count <= 0) {
            boxes = nullptr;
            count = 0;
        }
        if (count > 0) return count;
    }
    if (count <= 0) {
        for (int32_t k = 0; k < 3; ++k) {
            out[k] = 0.0f;
            out[3 + k] = 1.0f;
        }
        return 1;
    }
    if (count > static_cast<int32_t>(VoxelEngine::ShapeBoxes::kCapacity)) {
        count = VoxelEngine::ShapeBoxes::kCapacity;
    }
    for (int32_t i = 0; i < count; ++i) {
        for (int32_t k = 0; k < 3; ++k) {
            out[i * 6 + k] = boxes[i].min[k];
            out[i * 6 + 3 + k] = boxes[i].max[k];
        }
    }
    return count;
}

// One line a run, whichever way the answer goes: the fill's band in pixels and the fog colour it
// paints, or that the fill is off. `draw_world_passes` runs twice for a `--shot-alt` frame, and a
// second line would read as a second fill.
bool far_hole_reported = false;

void draw_far_hole(const FramePasses& p) {
    if (!far_hole_enabled()) {
        if (!far_hole_reported) {
            far_hole_reported = true;
            std::printf("[v1] far hole: off\n");
            std::fflush(stdout);
        }
        return;
    }
    if (p.camera == nullptr || p.overlay == nullptr || p.environment == nullptr) {
        return;
    }
    const FrameEnvironment& env = p.environment->last();
    if (!add_far_hole_fill(*p.overlay, *p.camera, p.extent, env.fog_color)) {
        return;
    }
    if (!far_hole_reported) {
        far_hole_reported = true;
        std::printf("[v1] far hole: %d px band filled, far plane %.2f, fog %.2f %.2f %.2f\n",
                    far_hole_rows(p.extent, *p.camera), static_cast<double>(p.camera->far_plane),
                    static_cast<double>(env.fog_color[0]), static_cast<double>(env.fog_color[1]),
                    static_cast<double>(env.fog_color[2]));
        std::fflush(stdout);
    }
}

} // namespace

void draw_world_passes(const FramePasses& p, Context& context, bool cull) {
    p.device->set_culling_enabled(cull);
    // The pass this frame draws into, and its generation, read HERE rather than carried in the
    // bundle. A resize keeps the pass, so these calls are four comparisons an ordinary frame; an
    // MSAA change rebuilds it, and a pipeline still naming the old one is what faulted the driver
    // on CONTINUE (the 11-12 December dumps). Every pipeline built against the pass is in this
    // list: the sky, the clouds, the overlay's two, and the device's chunk, water and far field.
    const VkRenderPass scene_pass = context.scene_pass();
    const uint64_t scene_generation = context.scene_pass_generation();
    if (p.sky != nullptr) p.sky->sync_scene_pass(scene_pass, scene_generation);
    if (p.clouds != nullptr) p.clouds->sync_scene_pass(scene_pass, scene_generation);
    if (p.overlay != nullptr) p.overlay->sync_scene_pass(scene_pass, scene_generation);
    p.device->sync_scene_pass(scene_pass, scene_generation);
    p.device->set_view_projection(p.view_projection);
    // Where the eye is, for the water's back-to-front order (see `VulkanRenderDevice::flush`).
    p.device->set_eye_position(p.camera->x, p.camera->y, p.camera->z);
    // The sky first, as the background: one full-screen triangle, no depth, so the chunks
    // drawn after it are what decides every pixel they cover.
    p.sky->draw(p.cmd, *p.camera, p.extent,
                p.environment->descriptor_set(context.frame_slot()));
    context.record_gpu_pass("scene:sky");
    // The far-hole fill: the quad is queued into the overlay's world batch here, so it is the
    // first triangle of that batch and every mark of the frame comes after it. The batch is drawn
    // after the terrain and the far field, with depth test on and no depth write, so a block or a
    // far tile hides the quad and the marks stay on top of it; only the hole keeps the fog colour.
    draw_far_hole(p);
    // `flush` marks its own sections (scene:far/opaque/water); the interval they
    // leave open closes as `scene:bodies` below.
    p.device->flush();
    // The break chips are world-space marks too, but they wear the block's texture, so they
    // ride the textured pass with the bodies rather than the flat overlay (the chips are
    // `item_shader` particles). Terrain in front of them still hides them.
    // The textured bodies begin here and are drawn after every body has added its triangles. The
    // pass writes depth, so its order inside itself does not matter; it must still go after the
    // terrain, which is where the depth buffer it tests came from.
    if (p.skins != nullptr) {
        p.skins->begin();
        // The cell light every body in the pass takes: the world's packed words, the same
        // ones the terrain's mesher baked into its vertices.
        p.skins->set_light_map(p.world);
        if (p.chips != nullptr) p.chips->draw(*p.skins);
    }
    if (p.third_person != nullptr && p.skins != nullptr) {
        p.third_person->draw(*p.skins, farlands::Vec3{p.camera->x, p.camera->y, p.camera->z});
    }
    // The marks go on after the world, so the outline is hidden by terrain in front of it and
    // the reticle is not occluded by anything. A mob's own parts, in world space, come before
    // the marks that sit over the world.
    // The sky half of a body's light, from this frame's environment: the cell's own light comes
    // from the world map inside `draw_parts`, and without the hour a body at dusk would be lit
    // as at noon (`vk_mobs_shade.cpp`).
    farlands::frustum::Planes mob_planes;
    farlands::frustum::extract(p.view_projection, mob_planes);
    float mob_draw_distance = 0.0f;
    if (p.environment != nullptr) {
        const FrameEnvironment& world_env = p.environment->last();
        p.mob_draw->set_sky_light(world_env.sun_direction[3], world_env.sky_light_color);
        // The fog's own end is the distance past which a body would be drawn over ground the
        // terrain culled anyway: it is the frame's draw distance for the crowd, and 0 (no fog
        // end, an environment still warming up) leaves the distance rule off.
        if (world_env.horizon_color[3] > 0.0f) mob_draw_distance = world_env.horizon_color[3];
    }
    // The crowd's pose, bracketed (`engine/tick_bracket.hpp`'s pattern): the number that matters
    // here is how long a frame spends posing bodies, so it is reported as the mobs' own line
    // rather than folded into the frame's. One sample a frame, a line every 200.
    static VoxelEngine::tick_bracket::Bracket pose_bracket;
    const auto pose_start = std::chrono::steady_clock::now();
    p.mob_draw->draw_parts(*p.mobs, *p.overlay, p.skins,
                       farlands::Vec3{p.camera->x, p.camera->y, p.camera->z}, &mob_planes,
                       mob_draw_distance);
    pose_bracket.add(std::chrono::duration<double, std::milli>(
                         std::chrono::steady_clock::now() - pose_start)
                         .count());
    if (pose_bracket.due()) {
        std::printf("[v1] mobs: %d frames, %.3f ms avg, %.3f ms worst posing the crowd\n",
                    pose_bracket.ticks, pose_bracket.average_ms(), pose_bracket.worst_ms);
        std::fflush(stdout);
        pose_bracket.reset();
    }
    // The dropped piles, in the world and not in the HUD: their boxes go through the same
    // textured pass the mobs' parts do, so a wall in front of a pile hides it. The HUD's
    // `draw_drops` still draws the piles flying to the chest, which are over the eye.
    if (p.drops != nullptr && p.skins != nullptr && p.overlay != nullptr) {
        p.drops->draw_world(*p.overlay, *p.skins, p.world,
                            farlands::Vec3{p.camera->x, p.camera->y, p.camera->z});
    }
    // The two stand-in bodies, world-space like the mobs: the dummy the egg put down and the
    // frozen pose clone, when a run has either. Both are one call from their own files.
    dummy_draw(*p.overlay, farlands::Vec3{p.camera->x, p.camera->y, p.camera->z});
    if (p.skins != nullptr) {
        pose_clone_draw(*p.overlay, *p.skins, farlands::Vec3{p.camera->x, p.camera->y, p.camera->z});
        p.skins->draw(p.cmd, p.view_projection, scene_pass,
                      p.environment->descriptor_set(context.frame_slot()));
    }
    context.record_gpu_pass("scene:bodies");
    // The crack's stage comes from the same `MiningState` the break advances, so the picture
    // on the block and the progress that breaks it cannot disagree. A dead body has no aim to
    // mark and no reticle to place: the death screen replaces the world's marks with its own.
    const bool breaking = p.edit != nullptr && p.edit->has_target && p.edit->mining.active;
    if (p.health > 0) {
        float boxes[VoxelEngine::ShapeBoxes::kCapacity * 6];
        int32_t box_count = 0;
        if (p.aim->hit) {
            box_count = outline_boxes_at(p.world, p.aim->block_id,
                                         static_cast<int32_t>(std::floor(p.aim->position.x)),
                                         static_cast<int32_t>(std::floor(p.aim->position.y)),
                                         static_cast<int32_t>(std::floor(p.aim->position.z)), boxes);
        }
        p.overlay->draw_frame(p.cmd, p.view_projection, p.aim->hit, p.aim->position.x,
                              p.aim->position.y, p.aim->position.z, breaking,
                              p.edit != nullptr ? p.edit->mining.stage : 0, p.seconds, boxes,
                              box_count);
    }
    // The clouds go on after every depth-writing surface -- the cloud layers' order, at
    // render priority 2 and up. A depth prepass lets each layer's own faces occlude
    // each other (a wall behind the top sheet loses) while the colour draw writes no
    // depth; drawing it before the terrain instead let the terrain paint over clouds
    // that were nearer than it.
    if (p.clouds != nullptr) {
        p.clouds->draw(p.cmd, p.view_projection, p.camera->x, p.camera->y, p.camera->z,
                       p.seconds);
    }
    // The hand, last and with depth off: the block in it is never cut by the block it faces.
    // Not over the title: the camera orbits there, so a hand at the eye is the block and the
    // arm laid across the title's right-hand cards.
    // The pass is read here, not carried in `FramePasses`: a resize rebuilds the scene pass,
    // and a handle captured at startup then names a destroyed pass. The hand builds its
    // pipeline on its first draw, so that stale handle crashed the driver on CONTINUE.
    if (p.viewmodel != nullptr && !p.hud->title_up() && p.environment != nullptr) {
        p.viewmodel->draw(p.cmd, p.extent, *p.camera, context.scene_pass(),
                          p.environment->descriptor_set(context.frame_slot()));
    }
}

void draw_hud_passes(const FramePasses& p) {
    // The HUD, last and over everything: the bars, the bar's icons, a pile's marker and
    // the screens themselves.
    // The compass reads the camera the frame was drawn with, not a second copy of the yaw.
    if (p.camera != nullptr) p.hud->set_compass_yaw(p.camera->yaw);
    // The reticle, built before the HUD's own drawing: over the world and under every screen,
    // which is where the HUD canvas puts it. It is built here and not with the world's marks
    // because each of its pixels takes the frame under itself, and the frame is only final here;
    // a screen or the title owns the screen, so a mark under it would be neither.
    if (p.health > 0 && !p.hud->screen_open() && p.overlay != nullptr) {
        build_crosshair_marks(p.overlay->settings(), p.extent);
    }
    // The batch opens first: the hearts and the frame's own drawing share it, so a screen's
    // scrim lands on top of the hearts and they show through dimmed -- the Healthbar is
    // a HUD child like the Hotbar. `begin_frame` is what `frame` used to do itself, and
    // doing it here is what lets the hearts sit under the screens instead of on top.
    p.hud->begin_frame(p.extent);
    p.hud->draw_vitals(p.extent, p.health, p.air, p.max_air);
    // The inventory's player view reads the same skin image the body draws with.
    p.hud->set_inventory_preview(p.third_person != nullptr ? &p.third_person->skin_image()
                                                          : nullptr);
    p.hud->frame(p.extent, *p.inventory);
    p.hud->draw_drops(*p.drops, p.extent, p.view_projection, p.world);
    p.hud->draw(p.cmd, p.textures->descriptor_set());
}

void sun_screen_source(const FramePasses& p, float uv[2], float* visibility,
                       float* smear_visibility) {
    uv[0] = 0.5f;
    uv[1] = 0.5f;
    *visibility = 0.0f;
    *smear_visibility = 0.0f;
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
    // The march is in world space, so the sun needs neither to be on screen nor in front:
    // only its height gates the effect. Where the glow shows is the shader's phase term.
    *visibility = static_cast<float>(VoxelEngine::ray_smoothstep(
        -VoxelEngine::kRayHorizonFade, VoxelEngine::kRayHorizonFade, sun[1]));
    // The smear marches toward the sun's screen position, so it needs the whole old gate:
    // behind the camera there is no position to march to, and off-frame the taps would
    // smear from the frame's edge -- which reads as rays from a second, invisible sun.
    if (clip_w <= 0.0f) {
        return;
    }
    uv[0] = 0.5f + 0.5f * clip_x / clip_w;
    uv[1] = 0.5f + 0.5f * clip_y / clip_w;

    float forward[3];
    camera_forward(*p.camera, forward);
    const double facing = static_cast<double>(forward[0] * sun[0] + forward[1] * sun[1] +
                                              forward[2] * sun[2]);
    const double showing = VoxelEngine::ray_visibility(facing, sun[1], true) *
                           VoxelEngine::ray_edge_fade(uv[0]) * VoxelEngine::ray_edge_fade(uv[1]);
    *smear_visibility = static_cast<float>(showing);
}

void draw_full_frame(Context& context, const FramePasses& p, const FrameTarget& frame,
                     bool cull) {
    // The reticle's contrast: the block of the frame behind it, one frame old, handed to the
    // marks before they draw. A frame with no copy yet keeps the aimed block's colour.
    FrameTile tile;
    if (context.take_frame_tile(tile)) {
        set_crosshair_frame(tile.bytes, tile.width, tile.height, tile.origin_x, tile.origin_y,
                            tile.rgba_order);
    }
    draw_world_passes(p, context, cull);
    // The marks, clouds and hand after `scene:bodies` close the scene pass as its tail.
    context.end_scene_pass("scene:tail");
    // Hi-Z occlusion: the depth is final now, so the pyramid build and the
    // visibility test record here, outside every render pass. The verdicts it
    // writes are the draw walk's cull input a frame or two from now.
    if (p.device != nullptr) {
        p.device->record_hiz(frame.cmd);
    }
    context.record_frame_tile(frame.cmd);
    VkImageView source = context.scene_color_view();
    if (p.post != nullptr) {
        p.post->ensure_size(frame.extent);
        PostChain::Frame post_frame;
        post_frame.extent = frame.extent;
        post_frame.seconds = p.seconds;
        // The depth the post passes unproject is the one this frame's camera wrote:
        // the far field's presenter can have raised the plane above the default.
        post_frame.far_plane = p.camera->far_plane;
        sun_screen_source(p, post_frame.sun_uv, &post_frame.sun_visibility,
                          &post_frame.sun_smear_visibility);
        if (p.sun_direction != nullptr) {
            for (int32_t i = 0; i < 3; ++i) post_frame.sun_direction[i] = p.sun_direction[i];
        }
        // The world-space march's inputs: the projection that unprojects depth, the eye the
        // rays start from, and the shadow map's matrix rows -- filled by the sun shadow
        // pass's own record below.
        for (int32_t i = 0; i < 16; ++i) post_frame.view_projection[i] = p.view_projection[i];
        post_frame.camera_position[0] = p.camera->x;
        post_frame.camera_position[1] = p.camera->y;
        post_frame.camera_position[2] = p.camera->z;
        if (p.sun_shadow != nullptr && p.sun_shadow->view() != VK_NULL_HANDLE
            && p.device != nullptr && p.sun_direction != nullptr
            && post_frame.sun_visibility > 0.02f && p.post->has_pass("godrays")
            && context.scene_depth_view() != VK_NULL_HANDLE) {
            p.sun_shadow->record(frame.cmd, *p.device, post_frame.camera_position,
                                 p.sun_direction, post_frame.light_rows);
            p.post->set_shadow_map(p.sun_shadow->view());
        } else {
            p.post->set_shadow_map(VK_NULL_HANDLE);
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
