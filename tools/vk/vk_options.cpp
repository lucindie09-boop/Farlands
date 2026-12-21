// The command line, in one place. See vk_options.hpp for why it is its own file.

#include "tools/vk/vk_options.hpp"

#include "tools/vk/vk_far_hole_pass.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vk1 {
namespace detail {

Options parse_options(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        // Kept out of the else-if chain below: MSVC's nesting limit is already
        // reached there (C1061).
        if (std::strcmp(arg, "--merge-probe") == 0) {
            options.merge_probe = true;
            continue;
        }
        if (std::strcmp(arg, "--far2-distance") == 0 && i + 1 < argc) {
            options.far2_distance = std::atoi(argv[++i]);
            continue;
        }
        if (std::strcmp(arg, "--far2-detail") == 0 && i + 1 < argc) {
            options.far2_detail = std::strtof(argv[++i], nullptr);
            continue;
        }
        if (std::strcmp(arg, "--borderless") == 0) {
            options.borderless = true;
            continue;
        }
        if (std::strcmp(arg, "--walk-threads") == 0 && i + 1 < argc) {
            options.walk_threads = std::atoi(argv[++i]);
        }
        if (std::strcmp(arg, "--walk-profile") == 0) {
            options.walk_profile = true;
        }
        // Standalone: the else-if chain is at the compiler's nesting limit.
        if (std::strcmp(arg, "--hiz") == 0) {
            options.hiz = true;
            options.hiz_force = true;
            continue;
        }
        if (std::strcmp(arg, "--novsync") == 0) {
            options.vsync = false;
        } else if (std::strcmp(arg, "--vsync") == 0) {
            options.vsync = true;
        } else if (std::strcmp(arg, "--chunks") == 0 && i + 1 < argc) {
            options.columns = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--frames") == 0 && i + 1 < argc) {
            options.frames = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--novalidation") == 0) {
            options.validation = false;
        } else if (std::strcmp(arg, "--validate-strict") == 0) {
            options.validation = true;
            options.validation_strict = true;
        } else if (std::strcmp(arg, "--draw-tiny") == 0) {
            options.draw_tiny = true;
        } else if (std::strcmp(arg, "--occlusion") == 0) {
            options.occlusion_probe = true;
        } else if (std::strcmp(arg, "--pull-index") == 0) {
            options.pull_index = true;
        } else if (std::strcmp(arg, "--face-cull") == 0) {
            options.face_cull = true;
        } else if (std::strcmp(arg, "--no-face-cull") == 0) {
            options.face_cull = false;
        } else if (std::strcmp(arg, "--nohiz") == 0) {
            options.hiz = false;
        } else if (std::strcmp(arg, "--stream") == 0) {
            options.stream = true;
        } else if (std::strcmp(arg, "--region-size") == 0 && i + 1 < argc) {
            options.region_size = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--lod0-distance") == 0 && i + 1 < argc) {
            options.lod0_distance = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--fly") == 0) {
            options.fly = true;
        } else if (std::strcmp(arg, "--fly-seconds") == 0 && i + 1 < argc) {
            const double seconds = std::atof(argv[++i]);
            if (seconds > 0.0) {
                options.fly = true;
                options.fly_seconds = seconds;
            } else {
                std::fprintf(stderr, "vulkan_v1: --fly-seconds wants a positive number, got '%s'\n",
                             argv[i]);
            }
        } else if (std::strcmp(arg, "--player") == 0) {
            options.player = true;
        } else if (std::strcmp(arg, "--player-demo") == 0) {
            options.player = true;
            options.player_demo = true;
        } else if (std::strcmp(arg, "--demo-yaw") == 0 && i + 1 < argc) {
            options.demo_yaw = static_cast<float>(std::atof(argv[++i]));
        } else if (std::strcmp(arg, "--edit") == 0) {
            options.edit = true;
        } else if (std::strcmp(arg, "--held") == 0 && i + 1 < argc) {
            options.held = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--find-water") == 0) {
            options.find_water = true;
        } else if (std::strcmp(arg, "--pond") == 0 && i + 1 < argc) {
            options.pond = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--drop") == 0 && i + 1 < argc) {
            const char* text = argv[++i];
            options.drop_block = static_cast<int32_t>(std::strtol(text, nullptr, 10));
            const char* comma = std::strchr(text, ',');
            options.drop_count =
                comma != nullptr ? static_cast<int32_t>(std::strtol(comma + 1, nullptr, 10)) : 1;
        } else if (std::strcmp(arg, "--drop2") == 0 && i + 1 < argc) {
            const char* text = argv[++i];
            options.drop2_block = static_cast<int32_t>(std::strtol(text, nullptr, 10));
            const char* comma = std::strchr(text, ',');
            options.drop2_count =
                comma != nullptr ? static_cast<int32_t>(std::strtol(comma + 1, nullptr, 10)) : 1;
        } else if (std::strcmp(arg, "--audio") == 0) {
            options.audio = true;
        } else if (std::strcmp(arg, "--audio-play") == 0) {
            options.audio_play = true;
        } else if (std::strcmp(arg, "--audio-probe") == 0) {
            options.audio_probe = true;
        } else if (std::strcmp(arg, "--table") == 0) {
            options.table = true;
        } else if (std::strcmp(arg, "--air") == 0 && i + 1 < argc) {
            options.player_air = static_cast<int32_t>(std::strtol(argv[++i], nullptr, 10));
        } else if (std::strcmp(arg, "--hurt") == 0 && i + 1 < argc) {
            options.player_hurt = static_cast<float>(std::strtod(argv[++i], nullptr));
        } else if (std::strcmp(arg, "--mob") == 0 && i + 1 < argc) {
            options.mob = argv[++i];
        } else if (std::strcmp(arg, "--mob-walk") == 0 && i + 1 < argc) {
            const char* text = argv[++i];
            const char* comma = std::strchr(text, ',');
            const float dx = static_cast<float>(std::strtod(text, nullptr));
            const float dz = comma != nullptr ? static_cast<float>(std::strtod(comma + 1, nullptr)) : 0.0f;
            const float length = std::sqrt(dx * dx + dz * dz);
            if (length > 0.0f) {
                options.mob_walk = farlands::Vec3{dx / length, 0.0f, dz / length};
            }
        } else if (std::strcmp(arg, "--age") == 0 && i + 1 < argc) {
            options.drop_age = std::strtod(argv[++i], nullptr);
        } else if (std::strcmp(arg, "--block") == 0 && i + 1 < argc) {
            std::sscanf(argv[++i], "%d,%d,%d", &options.block_at[0], &options.block_at[1],
                        &options.block_at[2]);
        } else if (std::strcmp(arg, "--set") == 0 && i + 1 < argc) {
            const char* text = argv[++i];
            const char* equals = std::strchr(text, '=');
            if (equals != nullptr && equals != text) {
                Options::SettingEdit edit;
                edit.key.assign(text, static_cast<size_t>(equals - text));
                edit.value = std::strtod(equals + 1, nullptr);
                edit.text.assign(equals + 1);
                options.settings.push_back(edit);
            } else {
                std::fprintf(stderr, "vulkan_v1: --set wants key=value, got '%s'\n", text);
            }
        } else if (std::strcmp(arg, "--bind") == 0 && i + 1 < argc) {
            options.binds.emplace_back(argv[++i]);
        } else if (std::strcmp(arg, "--shot-control") == 0 && i + 1 < argc) {
            options.shot_control = argv[++i];
        } else if (std::strcmp(arg, "--clock") == 0 && i + 1 < argc) {
            options.clock_seconds = std::atof(argv[++i]);
            options.clock_pinned = true;
        } else if (std::strcmp(arg, "--press") == 0 && i + 1 < argc) {
            options.press.emplace_back(argv[++i]);
        } else if (std::strcmp(arg, "--input") == 0 && i + 1 < argc) {
            options.inputs.emplace_back(argv[++i]);
        } else if (std::strcmp(arg, "--pointer") == 0 && i + 1 < argc) {
            options.pointers.emplace_back(argv[++i]);
        } else if (std::strcmp(arg, "--effect") == 0 && i + 1 < argc) {
            options.effects.emplace_back(argv[++i]);
        } else if (std::strcmp(arg, "--far-hole-demo") == 0) {
            options.far_hole_demo = true;
        } else if (std::strcmp(arg, "--far-hole") == 0) {
            options.far_hole = true;
        } else if (std::strcmp(arg, "--user") == 0 && i + 1 < argc) {
            options.user_dir = argv[++i];
        } else if (std::strcmp(arg, "--menu") == 0) {
            options.menu = true;
        } else if (std::strcmp(arg, "--menu-page") == 0 && i + 1 < argc) {
            options.menu_page = static_cast<int32_t>(std::atoi(argv[++i]));
        } else if (std::strcmp(arg, "--menu-hover") == 0 && i + 1 < argc) {
            options.menu_hover = static_cast<int32_t>(std::atoi(argv[++i]));
        } else if (std::strcmp(arg, "--menu-scroll") == 0 && i + 1 < argc) {
            options.menu_scroll = static_cast<float>(std::atof(argv[++i]));
        } else if (std::strcmp(arg, "--menu-select") == 0 && i + 1 < argc) {
            options.menu_select = static_cast<int32_t>(std::atoi(argv[++i]));
        } else if (std::strcmp(arg, "--menu-shader") == 0 && i + 1 < argc) {
            options.menu_shader = static_cast<int32_t>(std::atoi(argv[++i]));
        } else if (std::strcmp(arg, "--window") == 0 && i + 1 < argc) {
            int width = 0;
            int height = 0;
            if (std::sscanf(argv[++i], "%dx%d", &width, &height) == 2 && width > 0 &&
                height > 0) {
                options.window_w = width;
                options.window_h = height;
            } else {
                std::fprintf(stderr, "vulkan_v1: --window wants WxH, got '%s'\n", argv[i]);
            }
        } else if (std::strcmp(arg, "--resize-after") == 0 && i + 1 < argc) {
            options.resize_after = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--pause") == 0) {
            options.pause = true;
        } else if (std::strcmp(arg, "--respawn-after") == 0 && i + 1 < argc) {
            options.respawn_after_ticks = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--ui-demo") == 0) {
            options.ui_demo = true;
        } else if (std::strcmp(arg, "--launcher") == 0) {
            options.launcher = true;
        } else if (std::strcmp(arg, "--launcher-demo") == 0) {
            options.launcher_demo = true;
        } else if (std::strcmp(arg, "--launcher-start") == 0) {
            options.launcher_start = true;
            // The wait is optional: `--launcher-start 300` presses after 300 frames.
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                options.launcher_start_frames = std::atoi(argv[++i]);
            }
        } else if (std::strcmp(arg, "--third-person") == 0) {
            options.third_person = true;
        } else if (std::strcmp(arg, "--skin") == 0 && i + 1 < argc) {
            options.skin = argv[++i];
        } else if (std::strcmp(arg, "--skin-demo") == 0) {
            options.skin_demo = true;
            // The name is optional: `--skin-demo alex` prints Alex's skin.
            if (i + 1 < argc && argv[i + 1][0] != '-') options.skin = argv[++i];
        } else if (std::strcmp(arg, "--skin-preview") == 0) {
            options.skin_preview = true;
        } else if (std::strcmp(arg, "--ui-rules-demo") == 0) {
            options.ui_rules_demo = true;
        } else if (std::strcmp(arg, "--brief41-demo") == 0) {
            options.brief41_demo = true;
        } else if (std::strcmp(arg, "--brief42-demo") == 0) {
            options.brief42_demo = true;
        } else if (std::strcmp(arg, "--brief43-demo") == 0) {
            options.brief43_demo = true;
        } else if (std::strcmp(arg, "--skin-tools-demo") == 0) {
            options.skin_tools_demo = true;
        } else if (std::strcmp(arg, "--liquid-lab-demo") == 0) {
            options.liquid_lab_demo = true;
        } else if (std::strcmp(arg, "--pose-tools-demo") == 0) {
            options.pose_tools_demo = true;
        } else if (std::strcmp(arg, "--pose-clone") == 0) {
            options.pose_clone = true;
        } else if (std::strcmp(arg, "--dummy-demo") == 0) {
            options.dummy_demo = true;
        } else if (std::strcmp(arg, "--dummy") == 0) {
            options.dummy_ahead = true;
        } else if (std::strcmp(arg, "--block-maker") == 0) {
            options.maker_screen = 1;
        } else if (std::strcmp(arg, "--skin-maker") == 0) {
            options.maker_screen = 2;
        } else if (std::strcmp(arg, "--liquid-lab") == 0) {
            options.maker_screen = 3;
        } else if (std::strcmp(arg, "--tools-page") == 0) {
            options.maker_screen = 4;
        } else if (std::strcmp(arg, "--skin-maker-demo") == 0) {
            options.skin_maker_demo = true;
        } else if (std::strcmp(arg, "--block-painter-demo") == 0) {
            options.block_painter_demo = true;
        } else if (std::strcmp(arg, "--liquid-lab-screen-demo") == 0) {
            options.liquid_lab_screen_demo = true;
        } else if (std::strcmp(arg, "--clips-demo") == 0) {
            options.clips_demo = true;
        } else if (std::strcmp(arg, "--texturepack") == 0 && i + 1 < argc) {
            options.texture_pack = argv[++i];
        } else if (std::strcmp(arg, "--biome") == 0 && i + 1 < argc) {
            options.biome_fields = std::sscanf(argv[++i], "%f,%f", &options.biome_at[0],
                                               &options.biome_at[1]);
        } else if (std::strcmp(arg, "--mob-roll") == 0 && i + 1 < argc) {
            options.mob_roll = static_cast<float>(std::strtod(argv[++i], nullptr));
        } else if (std::strcmp(arg, "--mob-kill") == 0) {
            options.mob_kill = true;
        } else if (std::strcmp(arg, "--mob-loot-demo") == 0) {
            options.mob_loot_demo = true;
        } else if (std::strcmp(arg, "--mob-spawn") == 0) {
            options.mob_spawn = true;
        } else if (std::strcmp(arg, "--debug-screen") == 0) {
            options.debug_screen = true;
        } else if (std::strcmp(arg, "--chunk-borders") == 0) {
            options.chunk_borders = true;
        } else if (std::strcmp(arg, "--hitboxes") == 0) {
            options.hitboxes = true;
        } else if (std::strcmp(arg, "--seam-probe") == 0) {
            options.seam_probe = true;
        } else if (std::strcmp(arg, "--chat-line") == 0 && i + 1 < argc) {
            options.chat_lines.emplace_back(argv[++i]);
        } else if (std::strcmp(arg, "--chat-tab") == 0 && i + 1 < argc) {
            options.chat_tabs.emplace_back(argv[++i]);
        } else if (std::strcmp(arg, "--chat-after") == 0 && i + 1 < argc) {
            options.chat_after = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--nearest-biome") == 0 && i + 1 < argc) {
            options.nearest_biome = argv[++i];
        } else if (std::strcmp(arg, "--settings-demo") == 0) {
            options.settings_demo = true;
        } else if (std::strcmp(arg, "--export-codes") == 0) {
            options.export_codes = true;
        } else if (std::strcmp(arg, "--shift-demo") == 0) {
            options.shift_demo = true;
        } else if (std::strcmp(arg, "--code") == 0 && i + 1 < argc) {
            options.share_code = argv[++i];
        } else if (std::strcmp(arg, "--mob-demo") == 0) {
            options.mob_demo = true;
        } else if (std::strcmp(arg, "--kit-demo") == 0 && i + 1 < argc) {
            options.kit_item = argv[++i];
        } else if (std::strcmp(arg, "--liquid-demo") == 0 && i + 1 < argc) {
            options.liquid_demo = argv[++i];
        } else if (std::strcmp(arg, "--fill-demo") == 0) {
            options.fill_demo = true;
        } else if (std::strcmp(arg, "--schematic") == 0 && i + 1 < argc) {
            options.schematic_path = argv[++i];
        } else if (std::strcmp(arg, "--paste") == 0 && i + 1 < argc) {
            options.paste_path = argv[++i];
        } else if (std::strcmp(arg, "--paste-at") == 0 && i + 1 < argc) {
            options.paste_at_given = std::sscanf(argv[++i], "%d,%d,%d", &options.paste_at[0],
                                                 &options.paste_at[1], &options.paste_at[2]) == 3;
        } else if (std::strcmp(arg, "--paste-dry-run") == 0) {
            options.paste_dry_run = true;
        } else if (std::strcmp(arg, "--paste-undo") == 0) {
            options.paste_undo = true;
        } else if (std::strcmp(arg, "--mine-demo") == 0 && i + 1 < argc) {
            const char* text = argv[++i];
            const char* comma = std::strchr(text, ',');
            options.mine_block.assign(text, comma != nullptr ? static_cast<size_t>(comma - text)
                                                             : std::strlen(text));
            if (comma != nullptr) {
                const char* ticks = std::strchr(comma + 1, ',');
                options.mine_tool.assign(comma + 1, ticks != nullptr
                                                       ? static_cast<size_t>(ticks - comma - 1)
                                                       : std::strlen(comma + 1));
                if (ticks != nullptr) {
                    options.mine_ticks = std::atoi(ticks + 1);
                }
            }
        } else if (std::strcmp(arg, "--chat") == 0) {
            options.chat = true;
        } else if (std::strcmp(arg, "--inventory") == 0) {
            options.inventory = true;
        } else if (std::strcmp(arg, "--noise") == 0 && i + 1 < argc) {
            options.noise = static_cast<float>(std::atof(argv[++i]));
        } else if (std::strcmp(arg, "--nocull") == 0) {
            options.cull = false;
        } else if (std::strcmp(arg, "--cull-fault") == 0) {
            options.cull_fault = true;
        } else if (std::strcmp(arg, "--look-demo") == 0 && i + 1 < argc) {
            options.look_demo_fields = std::sscanf(argv[++i], "%lf,%lf", &options.look_demo[0],
                                                   &options.look_demo[1]);
        } else if (std::strcmp(arg, "--cam") == 0 && i + 1 < argc) {
            options.cam_fields = std::sscanf(argv[++i], "%f,%f,%f,%f,%f", &options.cam[0],
                                             &options.cam[1], &options.cam[2], &options.cam[3],
                                             &options.cam[4]);
        } else if (std::strcmp(arg, "--shot") == 0 && i + 1 < argc) {
            options.shot = argv[++i];
        } else if (std::strcmp(arg, "--shot-alt") == 0 && i + 1 < argc) {
            options.shot_alt = argv[++i];
        } else if (arg[0] != '-') {
            options.shader_dir = arg;
        }
    }
    // The title sits over the running world, so it needs one: `--launcher` is `--stream`
    // with a title in front of it, not a third shape of run.
    if (options.launcher) {
        options.stream = true;
    }
    // `--far-hole` asks for the fill and nothing else turns it on. Set here because
    // `FramePasses` has no bitmap switch.
    set_far_hole_enabled(options.far_hole);
    return options;
}

} // namespace detail
} // namespace vk1
