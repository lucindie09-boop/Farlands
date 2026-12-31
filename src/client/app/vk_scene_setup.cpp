// The GPU resource creation/teardown and FPS pacing for a V1 run.
// Split out of vk_scene.cpp at the 500-line cap.

#include "src/client/app/vk_scene_setup.hpp"

#include "mesh/mesh_builder.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_render_device.hpp"
#include "src/client/base/vk_window.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

namespace vk1 {
namespace detail {

void configure_context(Context& context, const Options& options) {
    if (!options.vsync) {
        context.prefer_present_mode(VK_PRESENT_MODE_MAILBOX_KHR);
    }
    configure_validation(context, options.validation, options.validation_strict);
    // The driver's compiled pipelines cached under the run's own user directory: a second run
    // loads what the first one wrote instead of compiling the same shaders again.
    context.set_pipeline_cache_path(options.user_dir + "/pipeline_cache.bin");
    context.set_occlusion_probe(options.occlusion_probe);
}

void configure_device(VulkanRenderDevice& device, const Options& options,
                      HizOcclusion* hiz, bool hiz_occlusion) {
    device.set_draw_tiny(options.draw_tiny);
    device.set_occlusion_probe(options.occlusion_probe);
    // The probe stays on the pull-index path so its numbers remain comparable
    // to the runs that measured the occlusion fraction.
    device.set_indexed_draws(!options.pull_index && !options.occlusion_probe);
    device.set_facing_cull(options.face_cull);
    // Hi-Z is the settings file's `hiz_occlusion` row (default off -- the pyramid
    // costs more than it saves at every reachable render distance, run 266).
    // `--hiz`/`--nohiz` are the run's own A/B and are not written to the file.
    device.set_hiz_occlusion(options.hiz && (hiz_occlusion || options.hiz_force));
    device.set_walk_threads(options.walk_threads);
    device.set_walk_profile(options.walk_profile);
    device.set_hiz(hiz);  // the occlusion pass's verdict source (vk_hiz.hpp)
    // The mesher's merge probe is a process-wide flag the worker threads read
    // per build; it must be set before the stream starts feeding them.
    VoxelEngine::MeshBuilder::set_merge_probe(options.merge_probe);
}

void configure_validation(Context& context, bool enabled, bool strict) {
    // `enabled` already carries the build's default (`Options::validation`: off under NDEBUG,
    // on otherwise); `--validate-strict` forces it on, and `--novalidation` turns it off.
    context.set_validation_enabled(enabled);
    if (strict) {
        context.set_validation_strict(true);
        std::printf("[v1] validation: strict -- synchronization validation on, an error fails the "
                    "run\n");
        std::fflush(stdout);
    }
}

int validation_exit_code(int code, bool strict, uint64_t integrity_drops) {
    if (!strict) return code;
    // The device's own integrity tally, independent of the validation layer: a
    // surface skipped past the slab array or a command dropped past a region's
    // capacity means the frame drew less than the world contains.
    if (integrity_drops > 0) {
        std::fprintf(stderr,
                     "[v1] integrity: %llu draw(s) dropped (slab or command "
                     "capacity) -- failing the run\n",
                     static_cast<unsigned long long>(integrity_drops));
        std::fflush(stderr);
        return code == 0 ? 7 : code;
    }
    if (!validation_layer_present()) {
        std::fprintf(stderr,
                     "[v1] validation: strict was asked for and the layer never loaded -- a pass "
                     "here would be one nothing checked\n");
        std::fflush(stderr);
        return code == 0 ? 8 : code;
    }
    const int32_t errors = validation_error_count();
    if (errors <= 0) return code;
    std::fprintf(stderr, "[v1] validation: %d error(s) -- failing the run\n", errors);
    std::fflush(stderr);
    return code == 0 ? 7 : code;
}

int SceneResources::create(Context& context, const char* shader_dir) {
    if (!textures.create(context)) {
        std::fprintf(stderr, "vulkan_v1: could not create the texture array\n");
        context.destroy();
        return 3;
    }
    if (!environment.create(context)) {
        std::fprintf(stderr, "vulkan_v1: could not create the environment buffer\n");
        textures.destroy();
        context.destroy();
        return 3;
    }
    if (!indirect.create(context)) {
        std::fprintf(stderr, "vulkan_v1: could not create the indirect draw buffer\n");
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 3;
    }
    if (!pipeline.create(context, textures.descriptor_set_layout(),
                         environment.descriptor_set_layout(), indirect.set_layout(),
                         shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the chunk pipeline (shaders in '%s'?)\n",
                     shader_dir);
        indirect.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 4;
    }

    std::string passes_why;
    if (!passes.create(context, textures.descriptor_set_layout(),
                       environment.descriptor_set_layout(), indirect.set_layout(),
                       shader_dir, passes_why)) {
        std::fprintf(stderr, "vulkan_v1: %s\n", passes_why.c_str());
        pipeline.destroy();
        indirect.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 4;
    }

    if (!overlay.create(context, shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the overlay pipeline\n");
        passes.destroy();
        pipeline.destroy();
        indirect.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    if (!sky.create(context, environment.descriptor_set_layout(), shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the sky pipeline\n");
        overlay.destroy();
        passes.destroy();
        pipeline.destroy();
        indirect.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    if (!viewmodel.create(context, textures.descriptor_set_layout(), textures,
                          shader_dir, environment.descriptor_set_layout())) {
        std::fprintf(stderr, "vulkan_v1: could not create the viewmodel\n");
        sky.destroy();
        overlay.destroy();
        passes.destroy();
        pipeline.destroy();
        indirect.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    if (!skins.create(context, textures, shader_dir,
                      environment.descriptor_set_layout())) {
        std::fprintf(stderr, "vulkan_v1: could not create the textured body pass\n");
        viewmodel.destroy();
        sky.destroy();
        overlay.destroy();
        passes.destroy();
        pipeline.destroy();
        indirect.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    std::string post_why;
    if (!post.create(context, shader_dir, post_why)) {
        std::fprintf(stderr, "vulkan_v1: could not create the post chain: %s\n", post_why.c_str());
        sky.destroy();
        overlay.destroy();
        passes.destroy();
        pipeline.destroy();
        indirect.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    // The god rays' heightfield is optional the way Hi-Z is: a device that
    // cannot give it its two small R32F images leaves the pass skipped rather
    // than failing the run.
    if (!heightfield.create(context, post_why)) {
        std::fprintf(stderr,
                     "vulkan_v1: heightfield unavailable, god rays stay off: %s\n",
                     post_why.c_str());
    }
    // Hi-Z occlusion is the run's one optional pass: a device that cannot
    // give it what it needs leaves every drawable drawn rather than failing
    // the run over a cull.
    if (!hiz.create(context, shader_dir)) {
        std::fprintf(stderr,
                     "vulkan_v1: Hi-Z occlusion unavailable, drawing everything\n");
    }
    return 0;
}

void SceneResources::destroy() {
    heightfield.destroy();
    hiz.destroy();
    skins.destroy();
    viewmodel.destroy();
    post.destroy();
    passes.destroy();
    sky.destroy();
    overlay.destroy();
    environment.destroy();
    pipeline.destroy();
    indirect.destroy();
    textures.destroy();
}

void pace_frame(double frame_start_s, int32_t fps_cap, const Window& window) {
    if (fps_cap <= 0) return;
    const double target_s = 1.0 / static_cast<double>(fps_cap);
    const double elapsed_s = window.now() - frame_start_s;
    const double remaining_s = target_s - elapsed_s;
    if (remaining_s > 0.0015) {
        std::this_thread::sleep_for(
            std::chrono::duration<double>(remaining_s - 0.001));
    }
    while (window.now() - frame_start_s < target_s) {
        // Short spin for sub-millisecond accuracy.
    }
}

} // namespace detail
} // namespace vk1
