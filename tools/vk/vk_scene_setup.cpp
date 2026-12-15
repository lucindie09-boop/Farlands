// The GPU resource creation/teardown and FPS pacing for a V1 run.
// Split out of vk_scene.cpp at the 500-line cap.

#include "tools/vk/vk_scene_setup.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_window.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

namespace vk1 {
namespace detail {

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
    if (!pipeline.create(context, textures.descriptor_set_layout(),
                         environment.descriptor_set_layout(), shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the chunk pipeline (shaders in '%s'?)\n",
                     shader_dir);
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 4;
    }

    std::string passes_why;
    if (!passes.create(context, textures.descriptor_set_layout(),
                       environment.descriptor_set_layout(), shader_dir, passes_why)) {
        std::fprintf(stderr, "vulkan_v1: %s\n", passes_why.c_str());
        pipeline.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 4;
    }

    if (!overlay.create(context, shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the overlay pipeline\n");
        passes.destroy();
        pipeline.destroy();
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
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    if (!viewmodel.create(context, textures.descriptor_set_layout(), textures.view(),
                          textures.sampler(), shader_dir, environment.descriptor_set_layout())) {
        std::fprintf(stderr, "vulkan_v1: could not create the viewmodel\n");
        sky.destroy();
        overlay.destroy();
        passes.destroy();
        pipeline.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    if (!skins.create(context, textures.view(), textures.sampler(), shader_dir,
                      environment.descriptor_set_layout())) {
        std::fprintf(stderr, "vulkan_v1: could not create the textured body pass\n");
        viewmodel.destroy();
        sky.destroy();
        overlay.destroy();
        passes.destroy();
        pipeline.destroy();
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
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    return 0;
}

void SceneResources::destroy() {
    skins.destroy();
    viewmodel.destroy();
    post.destroy();
    passes.destroy();
    sky.destroy();
    overlay.destroy();
    environment.destroy();
    pipeline.destroy();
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
