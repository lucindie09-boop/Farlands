// `v1_probes`'s entry point: the same platform half `vulkan_v1`'s main has -- the console
// log sink and the working-directory fix -- then the probe dispatch and nothing else. No
// window is created here; a flag that reaches the end of the chain is not a probe, and the
// run says so and exits nonzero rather than silently doing nothing.

#include "src/client/probes/probes.hpp"
#include "src/client/probes/vk_seam_probe.hpp"

#include "src/client/makers/vk_block_maker.hpp"
#include "src/client/makers/vk_block_tools.hpp"
#include "src/client/render/vk_blocks.hpp"
#include "src/client/mobs/vk_crowd.hpp"
#include "src/client/mobs/vk_dummy.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/render/vk_far_hole_camera.hpp"
#include "src/client/ui/vk_hud.hpp"
#include "src/client/platform/vk_launch_dir.hpp"
#include "src/client/ui/vk_launcher.hpp"
#include "src/client/makers/vk_liquid.hpp"
#include "src/client/makers/vk_liquid_lab.hpp"
#include "src/client/makers/vk_liquid_screen.hpp"
#include "src/client/platform/vk_log_sink.hpp"
#include "src/client/player/vk_look.hpp"
#include "src/client/ui/vk_menu.hpp"
#include "src/client/ui/vk_menu_apply.hpp"
#include "src/client/ui/vk_menu_codes.hpp"
#include "src/client/ui/vk_menu_search.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/platform/vk_options.hpp"
#include "src/client/player/vk_paste.hpp"
#include "src/client/player/vk_pose_tools.hpp"
#include "src/client/render/vk_post_shaders.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/render/vk_scene_session.hpp"
#include "src/client/makers/vk_skin.hpp"
#include "src/client/makers/vk_skin_maker.hpp"
#include "src/client/makers/vk_skin_tools.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include <cstdio>
#include <cstring>

namespace {

void usage(const char* argv0) {
    std::fprintf(stderr,
                 "usage: %s <probe> [options]\n"
                 "  headless demos: --look-demo dx,dy --skin-demo --clips-demo "
                 "--seam-probe --ui-rules-demo --brief41-demo --brief42-demo "
                 "--brief43-demo --skin-tools-demo --liquid-lab-demo --pose-tools-demo "
                 "--dummy-demo --skin-maker-demo --liquid-lab-screen-demo "
                 "--block-painter-demo --ui-demo --launcher-demo --settings-demo "
                 "--export-codes --shift-demo --mob-demo --mob-loot-demo "
                 "--parity [--ticks N] [--every N] [--columns N] [--radius N] "
                 "--mine-demo block,tool[,ticks] --kit-demo item --liquid-demo style "
                 "--schematic file --biome x,z --nearest-biome name[,x,z] "
                 "--far-hole-demo\n"
                 "  in-world staging stays in bin/vulkan_v1 (--pond --find-water and the "
                 "rest); --user, --audio and the diagnostic flags are accepted here too\n",
                 argv0 != nullptr ? argv0 : "v1_probes");
}

} // namespace

int main(int argc, char** argv) {
    // The core's own diagnostics, on the console from here on: without a sink they are dropped
    // (`src/core/base_types.hpp`), so a block shape, a recipe or a save line that could not be
    // read said nothing at all. Installed before the first table is read, and before a demo
    // that reads one: the file's own words are part of what the run says.
    vk1::detail::install_console_log_sink();

    // Before anything reads a file: from Explorer the working directory is `bin/`, and every table
    // the probes need is one level up. A run that cannot find them stops here, with the reason
    // still on the screen.
    if (!vk1::detail::enter_game_directory()) {
        std::fprintf(stderr, "[v1] launch: no data/block_definitions.json above %s -- run the exe "
                             "from the Farlands folder (or set the shortcut's Start in to it)\n",
                     argv[0] != nullptr ? argv[0] : "the executable");
        vk1::detail::hold_console_open();
        return 1;
    }

    if (argc < 2) {
        usage(argv[0]);
        return 1;
    }

    // `--parity`: the simulation parity report -- `run_sim_parity`, the same function
    // `bin/parity_sim` and the extension's `sim_parity` run, printed for a three-way
    // diff. Its own flags (`--ticks` and the rest) are `parity_sim`'s, so the scan for
    // it runs before the option parser, which would otherwise eat them.
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--parity") == 0) {
            return vk1::detail::run_parity_probe(argc - i - 1, argv + i + 1);
        }
    }

    const vk1::detail::Options options = vk1::detail::parse_options(argc, argv);

    // `--look-demo dx,dy` is answered before anything platform-shaped exists: the angles come
    // from `core/look.hpp` and from nothing else, so the check runs on a machine with no
    // display and no GPU. It is the same call the captured mouse makes in the frame loop.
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
        return vk1::detail::run_block_maker_demo();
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
        return vk1::detail::run_shift_demo();
    }

    // `--mob-demo`: one goblin's whole loop -- notice, chase, blow, its own death, its loot --
    // on a scripted player, tick by tick, with a hash of the trace. No window, no world, no GPU.
    if (options.mob_demo) {
        vk1::detail::run_mob_demo();
        return 0;
    }

    // `--mob-loot-demo`: one body, one pile at its feet, the take and the throw, printed.
    if (options.mob_loot_demo) {
        return vk1::detail::run_mob_loot_demo();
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

    // The two biome answers and the far-hole camera's arithmetic: one generator and two
    // prints, no window, no world -- the probes' versions of what the frame loop asks.
    if (options.biome_fields == 2 || !options.nearest_biome.empty()) {
        return vk1::detail::run_biome_probe(options);
    }
    if (options.far_hole_demo) {
        return vk1::detail::run_far_hole_demo();
    }

    // Nothing matched: the flag is a game's, not a probe's.
    usage(argv[0]);
    return 1;
}
