// V1's entry point: the platform half, and nothing else. The window is created
// here because it is the one object in this program that is not Vulkan's to own;
// the driver in vk_scene.cpp borrows it and does not destroy it.
//
// Which library makes the window is the seam's business (vk_window.hpp): this
// file does not name one, and the backend is the only file that does.
//
// The headless demos and probes live in `bin/v1_probes` (src/client/probes/main.cpp):
// this binary plays the game and runs the in-world diagnostics, and nothing here
// checks a result and exits.

#include "src/client/render/vk_blocks.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/platform/vk_launch_dir.hpp"
#include "src/client/platform/vk_log_sink.hpp"
#include "src/client/platform/vk_options.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/platform/vk_window.hpp"

#include <cstdio>

#include <string>

int main(int argc, char** argv) {
    // The core's own diagnostics, on the console from here on: without a sink they are dropped
    // (`src/core/base_types.hpp`), so a block shape, a recipe or a save line that could not be
    // read said nothing at all. Installed before the first table is read.
    vk1::detail::install_console_log_sink();

    // Before anything reads a file: from Explorer the working directory is `bin/`, and every table
    // the game needs is one level up. A run that cannot find them stops here, with the reason
    // still on the screen.
    if (!vk1::detail::enter_game_directory()) {
        std::fprintf(stderr, "[v1] launch: no data/block_definitions.json above %s -- run the exe "
                             "from the Farlands folder (or set the shortcut's Start in to it)\n",
                     argv[0] != nullptr ? argv[0] : "the executable");
        vk1::detail::hold_console_open();
        return 1;
    }

    // A bare double-click is the game, not a probe: every probe and every measurement run
    // passes its own flags, so argc == 1 means nobody asked for one. It gets the documented
    // play run's flags (`docs/archive/cutover-verification.md`: --launcher --player --edit) rather
    // than the fixed-region default, which streams no world at all.
    // Function-local statics of plain char arrays: `parse_options` and `run` take `char**`,
    // and string literals are const, so the defaults get writable storage of their own.
    static char game_arg0[] = "vulkan_v1";
    static char game_arg1[] = "--launcher";
    static char game_arg2[] = "--player";
    static char game_arg3[] = "--edit";
    char* game_argv[] = {game_arg0, game_arg1, game_arg2, game_arg3};
    char** effective_argv = argv;
    int effective_argc = argc;
    if (argc == 1) {
        effective_argv = game_argv;
        effective_argc = 4;
        std::printf("[v1] launch: no arguments -- playing (--launcher --player --edit)\n");
        std::fflush(stdout);
    }

    const vk1::detail::Options options = vk1::detail::parse_options(effective_argc, effective_argv);

    // The block table first, before any window or driver exists: the texture array is
    // built from it and the recipes name its blocks, so both have to read the same
    // table -- the game's data/block_definitions.json.
    vk1::detail::load_block_table();
    // The item table too: a `use` action is the item registry's, and the fill path and the
    // hand both ask it. A missing file is said once and the run goes on without items.
    {
        std::string items_error;
        if (!vk1::detail::ensure_item_table(items_error)) {
            std::fprintf(stderr, "[v1] items: %s\n", items_error.c_str());
        }
    }
    // 1152x648 is the game's own default resolution, which is what the Godot baseline
    // was taken at: two runs at different pixel counts are not the same renderer under
    // the same load, and the comparison would credit V1 for rendering fewer pixels.
    vk1::Window window;
    if (!window.create(options.window_w, options.window_h,
                       "Farlands V1 -- Vulkan, no Godot", options.borderless)) {
        return 1;
    }

    const int code = vk1::run(&window, effective_argc, effective_argv);

    window.destroy();
    return code;
}
