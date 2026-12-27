// The V1 driver: the options, the window's context, the GPU resources and the
// run's teardown. The device, the world, the camera and the frame loop are the
// session's (vk_scene_session_loop.cpp).

#include "src/client/render/vk_scene.hpp"
#include "src/client/app/vk_scene_report.hpp"
#include "src/client/render/vk_scene_stats.hpp"

#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "core/item_registry.hpp"
#include "core/shard_lock.hpp"
#include "src/client/app/vk_capture.hpp"
#include "src/client/platform/vk_clock.hpp"
#include "src/client/app/vk_frame_passes.hpp"
#include "src/client/ui/vk_menu_apply.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/ui/vk_launcher.hpp"
#include "src/client/base/vk_actions.hpp"
#include "src/client/platform/vk_audio.hpp"
#include "src/client/platform/vk_input_script.hpp"
#include "engine/item_drops.hpp"
#include "src/client/makers/vk_liquid.hpp"
#include "src/client/player/vk_look.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/base/vk_options.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/player/vk_paste.hpp"
#include "src/client/render/vk_pipeline.hpp"
#include "src/client/player/vk_player.hpp"
#include "src/client/player/vk_pose_clone.hpp"
#include "src/client/render/vk_render_device.hpp"
#include "src/client/render/vk_sky.hpp"
#include "src/client/base/vk_platform.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/render/vk_pond.hpp"
#include "src/client/app/vk_scene_hand.hpp"
#include "src/client/app/vk_scene_passes.hpp"
#include "src/client/app/vk_scene_setup.hpp"
#include "src/client/ui/vk_crosshair_target.hpp"
#include "src/client/app/vk_debug_marks.hpp"
#include "engine/mobs/nav_trace.hpp"
#include "src/client/app/vk_scene_seed.hpp"
#include "src/client/app/vk_scene_session.hpp"
#include "src/client/app/vk_scene_session_loop.hpp"
#include "src/client/app/vk_scene_title.hpp"
#include "src/client/base/vk_texture_sources.hpp"
#include "src/client/render/vk_water.hpp"

#include "ui/boot_phase.hpp"
#include "src/client/render/vk_stream.hpp"

#include "src/client/base/vk_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace vk1 {

namespace {

using detail::Options;
using detail::parse_options;
// The report lines live beside this file: the frame loop prints
// nothing itself and touches no knob itself.
using detail::present_mode_name;
using detail::print_stats;

// The context is the resize callback's user pointer: no global, no window state.
void on_framebuffer_resized(void* user, uint32_t width, uint32_t height) {
    auto* context = static_cast<Context*>(user);
    if (context != nullptr && width > 0 && height > 0) {
        context->resize(width, height);
    }
}

} // namespace

int run(Window* window, int argc, char** argv) {
    const Options options = parse_options(argc, argv);
    const char* shader_dir = options.shader_dir;
    // Before the texture array is built: a pack's faces win over the shipped ones.
    if (!options.texture_pack.empty()) {
        set_texture_pack(options.texture_pack, options.user_dir + "/packs");
    }
    uint32_t width = 0;
    uint32_t height = 0;
    window->framebuffer_size(width, height);

    Context context;
    // Before create(): the present mode, the validation layer and the pipeline cache path.
    detail::configure_context(context, options);
    if (!context.create(window, width, height)) {
        std::fprintf(stderr, "vulkan_v1: no usable Vulkan device or swapchain\n");
        context.destroy();
        return 2;
    }
    // `--shot` needs each frame copied before present, while the swapchain image is still ours.
    context.set_frame_capture(options.shot != nullptr || options.shot_alt != nullptr ||
                              options.shot_control != nullptr || shot_burst_enabled());
    window->set_resize_callback(on_framebuffer_resized, &context);
    // The mode actually created, not the one asked for: a surface without mailbox stays on fifo.
    std::printf("[v1] device %s; cpu %s; present %s, gpu timestamps %s\n",
                context.device_description().c_str(), detail::cpu_description().c_str(),
                present_mode_name(context.present_mode()), context.has_gpu_timestamps() ? "on" : "off");
    std::fflush(stdout);

    detail::SceneResources resources;
    const int setup_code = resources.create(context, shader_dir);
    if (setup_code != 0) return setup_code;
    resources.post.set_effects(options.effects);
    detail::start_body_skin(resources, options);
    if (options.edit && !options.stream) {
        std::fprintf(stderr, "vulkan_v1: --edit needs --stream: the editor writes into the map\n");
    }
    // `user://` means this directory (src/client/platform/vk_platform.hpp); the save lives under it.
    detail::install(options.user_dir);

    int code = 0;
    uint64_t integrity_drops = 0;
    {
        // The device dies before the objects above it: it holds their pipelines and buffers.
        detail::GameSession session(window, &context, &resources, &options);
        code = session.setup();
        session.run();

        context.wait_frame();
        // After the frame wait: the shot first in the log, and all three in vk_capture.cpp.
        write_run_shots(context, session.frame_passes, session.presented_frames, options.shot,
                        options.shot_alt, options.shot_control, session.streamed.get(),
                        options.clock_pinned);
        // After the loop this still holds the last frame's view-projection.
        detail::print_run_tail(session.streamed.get(), session.inventory, options,
                               session.camera, session.flight->start_x, session.flight->frames,
                               session.total.frames, session.view_projection);
        session.drops.print_summary();
        session.mobs.print_summary(session.mob_draw.goblin_model());
        // The session trace's own file under the `--user` directory; a no-op without a body.
        VoxelEngine::nav_trace::write_session((options.user_dir + "/nav_trace.txt").c_str());
        if (session.body) session.body->print_summary();
        print_stats("ran", session.total, session.bounds, true, &context);
        integrity_drops = session.device->integrity_drops();
    }

    // The device died mid-run: the save above already ran on the CPU's own state,
    // so all that is left is to say so and leave a code a script can tell apart
    // from a normal quit.
    if (context.device_lost()) {
        std::fprintf(stderr,
                     "vulkan_v1: the graphics device was lost during the run; the world "
                     "was saved (%s)\n",
                     context.device_description().c_str());
        if (code == 0) {
            code = 6;
        }
    }

    resources.destroy();
    context.destroy();
    return detail::validation_exit_code(code, options.validation_strict, integrity_drops);
}

} // namespace vk1
