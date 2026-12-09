// V1's entry point: the platform half, and nothing else. GLFW is initialised and
// terminated here because a window is the one object in this program that is not
// Vulkan's to own; the driver in vk_scene.cpp borrows it.
//
// GLFW_NO_API is what makes this a Vulkan window: no OpenGL context is created,
// so the surface is the only thing linking the window to the renderer.

#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_scene.hpp"

#include <GLFW/glfw3.h>

#include <cstdio>

namespace {

void report_glfw_error(int code, const char* description) {
    std::fprintf(stderr, "vulkan_v1: GLFW error %d: %s\n", code, description);
}

} // namespace

int main(int argc, char** argv) {
    // The block table first, before any window or driver exists: the texture array is
    // built from it and the recipes name its blocks, so both have to read the same
    // table -- the game's data/block_definitions.json.
    vk1::detail::load_block_table();
    glfwSetErrorCallback(report_glfw_error);
    if (glfwInit() != GLFW_TRUE) {
        std::fprintf(stderr, "vulkan_v1: glfwInit failed (no display?)\n");
        return 1;
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    // 1152x648 is the game's own default resolution, which is what the Godot baseline
    // was taken at: two runs at different pixel counts are not the same renderer under
    // the same load, and the comparison would credit V1 for rendering fewer pixels.
    GLFWwindow* window =
        glfwCreateWindow(1152, 648, "Farlands V1 -- Vulkan, no Godot", nullptr, nullptr);
    if (window == nullptr) {
        std::fprintf(stderr, "vulkan_v1: glfwCreateWindow failed (no Vulkan-capable display?)\n");
        glfwTerminate();
        return 1;
    }

    const int code = vk1::run(window, argc, argv);

    glfwDestroyWindow(window);
    glfwTerminate();
    return code;
}
