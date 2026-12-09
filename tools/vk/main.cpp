// V1's entry point: the platform half, and nothing else. The window is created
// here because it is the one object in this program that is not Vulkan's to own;
// the driver in vk_scene.cpp borrows it and does not destroy it.
//
// Which library makes the window is the seam's business (vk_window.hpp): this
// file does not name one, and the backend is the only file that does.

#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_window.hpp"

int main(int argc, char** argv) {
    // The block table first, before any window or driver exists: the texture array is
    // built from it and the recipes name its blocks, so both have to read the same
    // table -- the game's data/block_definitions.json.
    vk1::detail::load_block_table();
    // 1152x648 is the game's own default resolution, which is what the Godot baseline
    // was taken at: two runs at different pixel counts are not the same renderer under
    // the same load, and the comparison would credit V1 for rendering fewer pixels.
    vk1::Window window;
    if (!window.create(1152, 648, "Farlands V1 -- Vulkan, no Godot")) {
        return 1;
    }

    const int code = vk1::run(&window, argc, argv);

    window.destroy();
    return code;
}
