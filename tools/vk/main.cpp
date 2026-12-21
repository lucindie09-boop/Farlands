// V1's entry point: the platform half, and nothing else. The window is created
// here because it is the one object in this program that is not Vulkan's to own;
// the driver in vk_scene.cpp borrows it and does not destroy it.
//
// Which library makes the window is the seam's business (vk_window.hpp): this
// file does not name one, and the backend is the only file that does.

#include "tools/vk/vk_block_painter.hpp"
#include "tools/vk/vk_block_tools.hpp"
#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_liquid_screen.hpp"
#include "tools/vk/vk_skin_maker.hpp"
#include "tools/vk/vk_crowd.hpp"
#include "tools/vk/vk_dummy.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_hud.hpp"
#include "tools/vk/vk_launcher.hpp"
#include "tools/vk/vk_liquid.hpp"
#include "tools/vk/vk_look.hpp"
#include "tools/vk/vk_menu.hpp"
#include "tools/vk/vk_menu_apply.hpp"
#include "tools/vk/vk_menu_codes.hpp"
#include "tools/vk/vk_mobs.hpp"
#include "tools/vk/vk_options.hpp"
#include "tools/vk/vk_liquid_lab.hpp"
#include "tools/vk/vk_log_sink.hpp"
#include "tools/vk/vk_menu_search.hpp"
#include "tools/vk/vk_pose_tools.hpp"
#include "tools/vk/vk_skin_tools.hpp"
#include "tools/vk/vk_paste.hpp"
#include "tools/vk/vk_post_shaders.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_seam_probe.hpp"
#include "tools/vk/vk_skin.hpp"
#include "tools/vk/vk_widgets.hpp"
#include "tools/vk/vk_window.hpp"

#include <cstdio>

#if defined(_WIN32)
#include <windows.h>
#endif

#include <filesystem>
#include <string>
#include <system_error>

namespace {

// The game reads `data/` and its SPIR-V from `bin/vk`, both from the WORKING DIRECTORY. A
// double-click starts the exe in its own folder (`bin/`), so the repository is one level up from
// there and every table lookup missed: the run printed its reasons into a console that closed
// with it. This puts the working directory on the folder that holds
// `data/block_definitions.json`, found from the exe's own path, so Explorer and a shell agree.
bool enter_game_directory() {
    std::error_code ec;
    const std::filesystem::path data_file = std::filesystem::path("data") /
                                            "block_definitions.json";
    if (std::filesystem::is_regular_file(data_file, ec)) {
        return true;
    }
    std::filesystem::path start = std::filesystem::current_path(ec);
    if (ec) {
        return false;
    }
#if defined(_WIN32)
    // The exe's own folder: `GetModuleFileNameA` is the one call that answers it with no
    // handle to the process, and the exe is where a double-click's working directory is.
    char module[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, module, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
        start = std::filesystem::path(std::string(module, length)).parent_path();
    }
#endif
    for (int up = 0; up < 4; ++up) {
        if (std::filesystem::is_regular_file(start / data_file, ec)) {
            std::filesystem::current_path(start, ec);
            if (!ec) {
                std::printf("[v1] launch: working directory set to %s\n", start.string().c_str());
                std::fflush(stdout);
                return true;
            }
            return false;
        }
        if (!start.has_parent_path() || start.parent_path() == start) {
            break;
        }
        start = start.parent_path();
    }
    return false;
}

// A double-click's console closes with the process, so a start that cannot find the game says why
// and waits: a message nobody can read is not a message.
void hold_console_open() {
    std::fputs("Press Enter to close.\n", stdout);
    std::fflush(stdout);
    char line[8];
    (void)std::fgets(line, sizeof(line), stdin);
}

} // namespace

int main(int argc, char** argv) {
    // The core's own diagnostics, on the console from here on: without a sink they are dropped
    // (`src/core/base_types.hpp`), so a block shape, a recipe or a save line that could not be
    // read said nothing at all. Installed before the first table is read, and before a demo
    // that reads one: the file's own words are part of what the run says.
    vk1::detail::install_console_log_sink();

    // Before anything reads a file: from Explorer the working directory is `bin/`, and every table
    // the game needs is one level up. A run that cannot find them stops here, with the reason
    // still on the screen.
    if (!enter_game_directory()) {
        std::fprintf(stderr, "[v1] launch: no data/block_definitions.json above %s -- run the exe "
                             "from the Farlands folder (or set the shortcut's Start in to it)\n",
                     argv[0] != nullptr ? argv[0] : "the executable");
        hold_console_open();
        return 1;
    }

    // A bare double-click is the game, not a probe: every probe and every measurement run
    // passes its own flags, so argc == 1 means nobody asked for one. It gets the documented
    // play run's flags (`docs/cutover-verification.md`: --launcher --player --edit) rather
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

    // `--look-demo dx,dy` is answered before anything platform-shaped exists: the angles come
    // from `core/look.hpp` and from nothing else, so the check runs on a machine with no
    // display and no GPU. It is the same call the captured mouse makes in the frame loop.
    const vk1::detail::Options options = vk1::detail::parse_options(effective_argc, effective_argv);
    if (options.look_demo_fields == 2) {
        // From zero, so the printed angles are the sum of this one movement and a reader can
        // check them against the rule by hand.
        vk1::detail::Camera camera;
        vk1::detail::look_from_delta(camera, options.look_demo[0], options.look_demo[1],
                                     vk1::detail::kDefaultLookSensitivity);
        constexpr double kToDegrees = 57.29577951308232;
        std::printf("[v1] look-demo: dx=%.0f dy=%.0f sensitivity=%.3f -> yaw %.4f rad "
                    "(%.2f deg), pitch %.4f rad (%.2f deg), clamped at %.1f deg\n",
                    options.look_demo[0], options.look_demo[1],
                    static_cast<double>(vk1::detail::kDefaultLookSensitivity),
                    static_cast<double>(camera.yaw), static_cast<double>(camera.yaw) * kToDegrees,
                    static_cast<double>(camera.pitch),
                    static_cast<double>(camera.pitch) * kToDegrees,
                    static_cast<double>(farlands::look::kMaxPitchDegrees));
        return 0;
    }

    // `--skin-demo`: the skin this install would wear, the file, its size and the four
    // colours its body takes -- with no window, no GPU and no world.
    if (options.skin_demo) {
        return vk1::detail::run_skin_demo(options.skin);
    }

    // `--clips-demo`: the baked tables, the retargeted tracks and the blend tree's weights,
    // printed with no window and no world.
    if (options.clips_demo) {
        return vk1::detail::run_clips_demo();
    }

    // `--seam-probe`: one chunk's surface built twice through the mesher, compared by count and
    // by the upload path's own content hash. Headless: no window and no GPU.
    if (options.seam_probe) {
        return vk1::detail::run_seam_probe();
    }

    // `--ui-rules-demo`: the compass, the tooltip's box, the curtain's lattice, a burst of
    // shards, the reticle card and the plate's wind -- printed, with no window and no GPU.
    if (options.ui_rules_demo) {
        return vk1::detail::run_ui_rules_demo();
    }

    // The three briefs after it: the settings filter and rail, the last-tier shaders, and the
    // block tools. Headless, like the demo above.
    if (options.brief41_demo) {
        return vk1::detail::run_brief41_demo();
    }
    if (options.brief42_demo) {
        return vk1::detail::run_brief42_demo();
    }
    if (options.brief43_demo) {
        return vk1::detail::run_brief43_demo();
    }
    if (options.skin_tools_demo) {
        return vk1::detail::run_skin_tools_demo();
    }
    if (options.liquid_lab_demo) {
        return vk1::detail::run_liquid_lab_demo();
    }
    if (options.pose_tools_demo) {
        return vk1::detail::run_pose_tools_demo();
    }
    if (options.dummy_demo) {
        return vk1::detail::run_dummy_demo();
    }
    // The three makers' own rules, headless: a painted skin, a painted block face and the liquid
    // panel, each saved and read back. The block painter needs the registry, so its table loads
    // here, before there is a window to draw into.
    if (options.skin_maker_demo) {
        return vk1::detail::run_skin_maker_demo();
    }
    if (options.liquid_lab_screen_demo) {
        return vk1::detail::run_liquid_lab_screen_demo();
    }
    if (options.block_painter_demo) {
        vk1::detail::load_block_table();
        return vk1::detail::run_block_painter_demo();
    }

    // `--ui-demo`: the pointer script through the menu's own entry point, with no window
    // and no GPU. The panel is laid out at the game's default 1152x648, the size a run
    // otherwise opens at.
    if (options.ui_demo) {
        vk1::detail::Menu menu;
        // The demo answers 0 only when every step matched its hand-worked prediction, so a
        // check in a script is the exit code.
        return vk1::detail::run_ui_demo(menu, VkExtent2D{1152, 648});
    }

    // `--launcher-demo`: the title's pointer and key script, with no window and no GPU. It
    // is the same `Launcher::update` the frame loop calls, so a click can be checked on a
    // machine with no display.
    if (options.launcher_demo) {
        vk1::detail::run_launcher_demo();
        return 0;
    }

    // `--settings-demo`: three rows through V1's settings file and the apply table, printed.
    if (options.settings_demo) {
        vk1::detail::run_settings_demo();
        return 0;
    }

    // `--export-codes`: the crosshair's and the outline's share codes, each imported back.
    if (options.export_codes) {
        vk1::detail::run_codes_demo();
        return 0;
    }

    // `--shift-demo`: one shift-click and one shift-drag through the pack's own rule.
    if (options.shift_demo) {
        // The block table first: a stack's name comes out of the registry, and it is empty
        // until the table is read.
        vk1::detail::load_block_table();
        VoxelEngine::Inventory inventory;
        vk1::detail::Hud::seed(inventory);
        int32_t held_block = VoxelEngine::BlockIDs::STONE;
        vk1::detail::Hud hud;
        hud.shift_demo(inventory, held_block);
        return 0;
    }

    // `--mob-demo`: one goblin's whole loop -- notice, chase, blow, its own death, its loot --
    // on a scripted player, tick by tick, with a hash of the trace. No window, no world, no GPU.
    if (options.mob_demo) {
        vk1::detail::run_mob_demo();
        return 0;
    }

    // `--mob-loot-demo`: one body, one pile at its feet, the take and the throw, printed.
    if (options.mob_loot_demo) {
        return vk1::detail::Mobs::run_loot_demo();
    }

    // `--mine-demo block,tool[,ticks]`: the hold-to-break rule on a named block, printed a
    // tick at a time. It loads the game's block and item tables and nothing else, so it
    // runs before there is a window to draw into.
    if (!options.mine_block.empty()) {
        vk1::detail::run_mine_demo(options.mine_block.c_str(), options.mine_tool.c_str(),
                                   options.mine_ticks);
        return 0;
    }

    // `--kit-demo <item>`: the use/tool/pose entries of one item, printed. Headless.
    if (!options.kit_item.empty()) {
        vk1::detail::run_kit_demo(options.kit_item.c_str());
        return 0;
    }

    // `--liquid-demo <style>`: one liquid preset's strip generated, saved and played back
    // through the animator, printed. Headless, like the other table demos.
    if (!options.liquid_demo.empty()) {
        return vk1::detail::run_liquid_demo(options.liquid_demo.c_str(), options.user_dir);
    }

    // `--schematic <file>`: one block file decoded, translated and planned, printed. It
    // needs the platform (for `res://`) and the block table, and nothing else.
    if (!options.schematic_path.empty()) {
        return vk1::detail::run_schematic_probe(options);
    }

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
