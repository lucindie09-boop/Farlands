// The command line, in one place. See vk_options.hpp for why it is its own file.

#include "src/client/base/vk_options.hpp"

#include "src/client/render/vk_far_hole_pass.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vk1 {
namespace detail {
namespace {

// One row per flag. `offset` is `offsetof(Options, field)` for the kinds that
// write a single field; `parse` is the custom reader for the flags that consume
// or set more than one thing. The conversion each row applies is the one the
// flag always had (atof vs strtof vs sscanf differ), so behaviour is unchanged.
enum class Kind : std::uint8_t {
    True,
    False,
    Int,
    Int32,
    Strtol32,
    FloatAtof,
    FloatStrtof,
    FloatStrtod,
    DoubleStrtod,
    CStr,
    Str,
    StrVec,
    Int32Const,
    Custom
};

using ParseFn = void (*)(Options&, int& i, char** argv, int argc);

struct Spec {
    const char* flag;
    Kind kind;
    size_t offset = 0;
    ParseFn parse = nullptr;
    int32_t number = 0;
};

template <typename T>
T* field(Options& options, size_t offset) {
    return reinterpret_cast<T*>(reinterpret_cast<char*>(&options) + offset);
}

void parse_hiz(Options& options, int&, char**, int) {
    options.hiz = true;
    options.hiz_force = true;
}

void parse_validate_strict(Options& options, int&, char**, int) {
    options.validation = true;
    options.validation_strict = true;
}

void parse_player_demo(Options& options, int&, char**, int) {
    options.player = true;
    options.player_demo = true;
}

void parse_fly_seconds(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    const char* text = argv[++i];
    const double seconds = std::atof(text);
    if (seconds > 0.0) {
        options.fly = true;
        options.fly_seconds = seconds;
    } else {
        std::fprintf(stderr, "vulkan_v1: --fly-seconds wants a positive number, got '%s'\n", text);
    }
}

void parse_window(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    int width = 0;
    int height = 0;
    const char* text = argv[++i];
    if (std::sscanf(text, "%dx%d", &width, &height) == 2 && width > 0 && height > 0) {
        options.window_w = width;
        options.window_h = height;
    } else {
        std::fprintf(stderr, "vulkan_v1: --window wants WxH, got '%s'\n", text);
    }
}

void parse_set(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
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
}

void parse_drop_fields(int& i, char** argv, int argc, int32_t& block,
                       int32_t& count) {
    if (i + 1 >= argc) {
        return;
    }
    const char* text = argv[++i];
    block = static_cast<int32_t>(std::strtol(text, nullptr, 10));
    const char* comma = std::strchr(text, ',');
    count =
        comma != nullptr ? static_cast<int32_t>(std::strtol(comma + 1, nullptr, 10)) : 1;
}

void parse_drop(Options& options, int& i, char** argv, int argc) {
    parse_drop_fields(i, argv, argc, options.drop_block, options.drop_count);
}

void parse_drop2(Options& options, int& i, char** argv, int argc) {
    parse_drop_fields(i, argv, argc, options.drop2_block, options.drop2_count);
}

void parse_mob_walk(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    const char* text = argv[++i];
    const char* comma = std::strchr(text, ',');
    const float dx = static_cast<float>(std::strtod(text, nullptr));
    const float dz =
        comma != nullptr ? static_cast<float>(std::strtod(comma + 1, nullptr)) : 0.0f;
    const float length = std::sqrt(dx * dx + dz * dz);
    if (length > 0.0f) {
        options.mob_walk = farlands::Vec3{dx / length, 0.0f, dz / length};
    }
}

void parse_block(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    std::sscanf(argv[++i], "%d,%d,%d", &options.block_at[0], &options.block_at[1],
                &options.block_at[2]);
}

void parse_clock(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    options.clock_seconds = std::atof(argv[++i]);
    options.clock_pinned = true;
}

void parse_launcher_start(Options& options, int& i, char** argv, int argc) {
    options.launcher_start = true;
    // The wait is optional: `--launcher-start 300` presses after 300 frames.
    if (i + 1 < argc && argv[i + 1][0] != '-') {
        options.launcher_start_frames = std::atoi(argv[++i]);
    }
}

void parse_skin_demo(Options& options, int& i, char** argv, int argc) {
    options.skin_demo = true;
    // The name is optional: `--skin-demo alex` prints Alex's skin.
    if (i + 1 < argc && argv[i + 1][0] != '-') options.skin = argv[++i];
}

void parse_biome(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    options.biome_fields = std::sscanf(argv[++i], "%f,%f", &options.biome_at[0],
                                       &options.biome_at[1]);
}

void parse_paste_at(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    options.paste_at_given =
        std::sscanf(argv[++i], "%d,%d,%d", &options.paste_at[0], &options.paste_at[1],
                    &options.paste_at[2]) == 3;
}

void parse_mine_demo(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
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
}

void parse_look_demo(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    options.look_demo_fields = std::sscanf(argv[++i], "%lf,%lf", &options.look_demo[0],
                                           &options.look_demo[1]);
}

void parse_cam(Options& options, int& i, char** argv, int argc) {
    if (i + 1 >= argc) {
        return;
    }
    options.cam_fields =
        std::sscanf(argv[++i], "%f,%f,%f,%f,%f", &options.cam[0], &options.cam[1],
                    &options.cam[2], &options.cam[3], &options.cam[4]);
}

void assign_value(Options& options, const Spec& spec, const char* value) {
    switch (spec.kind) {
    case Kind::Int:
        *field<int>(options, spec.offset) = std::atoi(value);
        break;
    case Kind::Int32:
        *field<int32_t>(options, spec.offset) = static_cast<int32_t>(std::atoi(value));
        break;
    case Kind::Strtol32:
        *field<int32_t>(options, spec.offset) =
            static_cast<int32_t>(std::strtol(value, nullptr, 10));
        break;
    case Kind::FloatAtof:
        *field<float>(options, spec.offset) = static_cast<float>(std::atof(value));
        break;
    case Kind::FloatStrtof:
        *field<float>(options, spec.offset) = std::strtof(value, nullptr);
        break;
    case Kind::FloatStrtod:
        *field<float>(options, spec.offset) = static_cast<float>(std::strtod(value, nullptr));
        break;
    case Kind::DoubleStrtod:
        *field<double>(options, spec.offset) = std::strtod(value, nullptr);
        break;
    case Kind::Str:
    case Kind::StrVec:
        if (spec.kind == Kind::Str) {
            *field<std::string>(options, spec.offset) = value;
        } else {
            std::vector<std::string>* list =
                field<std::vector<std::string>>(options, spec.offset);
            list->emplace_back(value);
        }
        break;
    case Kind::CStr:
        *field<const char*>(options, spec.offset) = value;
        break;
    default:
        break;
    }
}

constexpr Spec kSpecs[] = {
    {"--merge-probe", Kind::True, offsetof(Options, merge_probe)},
    {"--far2-distance", Kind::Int32, offsetof(Options, far2_distance)},
    {"--far2-detail", Kind::FloatStrtof, offsetof(Options, far2_detail)},
    {"--borderless", Kind::True, offsetof(Options, borderless)},
    {"--walk-threads", Kind::Int, offsetof(Options, walk_threads)},
    {"--walk-profile", Kind::True, offsetof(Options, walk_profile)},
    {"--hiz", Kind::Custom, 0, &parse_hiz},
    {"--novsync", Kind::False, offsetof(Options, vsync)},
    {"--vsync", Kind::True, offsetof(Options, vsync)},
    {"--chunks", Kind::Int32, offsetof(Options, columns)},
    {"--frames", Kind::Int32, offsetof(Options, frames)},
    {"--novalidation", Kind::False, offsetof(Options, validation)},
    {"--validate-strict", Kind::Custom, 0, &parse_validate_strict},
    {"--draw-tiny", Kind::True, offsetof(Options, draw_tiny)},
    {"--occlusion", Kind::True, offsetof(Options, occlusion_probe)},
    {"--pull-index", Kind::True, offsetof(Options, pull_index)},
    {"--face-cull", Kind::True, offsetof(Options, face_cull)},
    {"--no-face-cull", Kind::False, offsetof(Options, face_cull)},
    {"--nohiz", Kind::False, offsetof(Options, hiz)},
    {"--stream", Kind::True, offsetof(Options, stream)},
    {"--region-size", Kind::Int32, offsetof(Options, region_size)},
    {"--lod0-distance", Kind::Int32, offsetof(Options, lod0_distance)},
    {"--fly", Kind::True, offsetof(Options, fly)},
    {"--fly-seconds", Kind::Custom, 0, &parse_fly_seconds},
    {"--player", Kind::True, offsetof(Options, player)},
    {"--player-demo", Kind::Custom, 0, &parse_player_demo},
    {"--demo-yaw", Kind::FloatAtof, offsetof(Options, demo_yaw)},
    {"--edit", Kind::True, offsetof(Options, edit)},
    {"--held", Kind::Int32, offsetof(Options, held)},
    {"--find-water", Kind::True, offsetof(Options, find_water)},
    {"--pond", Kind::Int32, offsetof(Options, pond)},
    {"--drop", Kind::Custom, 0, &parse_drop},
    {"--drop2", Kind::Custom, 0, &parse_drop2},
    {"--audio", Kind::True, offsetof(Options, audio)},
    {"--audio-play", Kind::True, offsetof(Options, audio_play)},
    {"--audio-probe", Kind::True, offsetof(Options, audio_probe)},
    {"--table", Kind::True, offsetof(Options, table)},
    {"--air", Kind::Strtol32, offsetof(Options, player_air)},
    {"--hurt", Kind::FloatStrtod, offsetof(Options, player_hurt)},
    {"--mob", Kind::Str, offsetof(Options, mob)},
    {"--mob-walk", Kind::Custom, 0, &parse_mob_walk},
    {"--age", Kind::DoubleStrtod, offsetof(Options, drop_age)},
    {"--block", Kind::Custom, 0, &parse_block},
    {"--set", Kind::Custom, 0, &parse_set},
    {"--bind", Kind::StrVec, offsetof(Options, binds)},
    {"--shot-control", Kind::CStr, offsetof(Options, shot_control)},
    {"--clock", Kind::Custom, 0, &parse_clock},
    {"--press", Kind::StrVec, offsetof(Options, press)},
    {"--input", Kind::StrVec, offsetof(Options, inputs)},
    {"--pointer", Kind::StrVec, offsetof(Options, pointers)},
    {"--effect", Kind::StrVec, offsetof(Options, effects)},
    {"--far-hole-demo", Kind::True, offsetof(Options, far_hole_demo)},
    {"--far-hole", Kind::True, offsetof(Options, far_hole)},
    {"--user", Kind::Str, offsetof(Options, user_dir)},
    {"--menu", Kind::True, offsetof(Options, menu)},
    {"--menu-page", Kind::Int32, offsetof(Options, menu_page)},
    {"--menu-hover", Kind::Int32, offsetof(Options, menu_hover)},
    {"--menu-scroll", Kind::FloatAtof, offsetof(Options, menu_scroll)},
    {"--menu-select", Kind::Int32, offsetof(Options, menu_select)},
    {"--menu-shader", Kind::Int32, offsetof(Options, menu_shader)},
    {"--window", Kind::Custom, 0, &parse_window},
    {"--resize-after", Kind::Int32, offsetof(Options, resize_after)},
    {"--pause", Kind::True, offsetof(Options, pause)},
    {"--respawn-after", Kind::Int32, offsetof(Options, respawn_after_ticks)},
    {"--lose-device", Kind::Int32, offsetof(Options, lose_device)},
    {"--ui-demo", Kind::True, offsetof(Options, ui_demo)},
    {"--launcher", Kind::True, offsetof(Options, launcher)},
    {"--launcher-demo", Kind::True, offsetof(Options, launcher_demo)},
    {"--launcher-start", Kind::Custom, 0, &parse_launcher_start},
    {"--third-person", Kind::True, offsetof(Options, third_person)},
    {"--skin", Kind::Str, offsetof(Options, skin)},
    {"--skin-demo", Kind::Custom, 0, &parse_skin_demo},
    {"--skin-preview", Kind::True, offsetof(Options, skin_preview)},
    {"--ui-rules-demo", Kind::True, offsetof(Options, ui_rules_demo)},
    {"--brief41-demo", Kind::True, offsetof(Options, brief41_demo)},
    {"--brief42-demo", Kind::True, offsetof(Options, brief42_demo)},
    {"--brief43-demo", Kind::True, offsetof(Options, brief43_demo)},
    {"--skin-tools-demo", Kind::True, offsetof(Options, skin_tools_demo)},
    {"--liquid-lab-demo", Kind::True, offsetof(Options, liquid_lab_demo)},
    {"--pose-tools-demo", Kind::True, offsetof(Options, pose_tools_demo)},
    {"--pose-clone", Kind::True, offsetof(Options, pose_clone)},
    {"--dummy-demo", Kind::True, offsetof(Options, dummy_demo)},
    {"--dummy", Kind::True, offsetof(Options, dummy_ahead)},
    {"--block-maker", Kind::Int32Const, offsetof(Options, maker_screen), nullptr, 1},
    {"--skin-maker", Kind::Int32Const, offsetof(Options, maker_screen), nullptr, 2},
    {"--liquid-lab", Kind::Int32Const, offsetof(Options, maker_screen), nullptr, 3},
    {"--tools-page", Kind::Int32Const, offsetof(Options, maker_screen), nullptr, 4},
    {"--skin-maker-demo", Kind::True, offsetof(Options, skin_maker_demo)},
    {"--block-painter-demo", Kind::True, offsetof(Options, block_painter_demo)},
    {"--liquid-lab-screen-demo", Kind::True, offsetof(Options, liquid_lab_screen_demo)},
    {"--clips-demo", Kind::True, offsetof(Options, clips_demo)},
    {"--texturepack", Kind::Str, offsetof(Options, texture_pack)},
    {"--biome", Kind::Custom, 0, &parse_biome},
    {"--mob-roll", Kind::FloatStrtod, offsetof(Options, mob_roll)},
    {"--mob-kill", Kind::True, offsetof(Options, mob_kill)},
    {"--mob-loot-demo", Kind::True, offsetof(Options, mob_loot_demo)},
    {"--mob-crowd", Kind::Int32, offsetof(Options, mob_crowd)},
    {"--no-mouse-capture", Kind::True, offsetof(Options, no_mouse_capture)},
    {"--measure-delay", Kind::Int32, offsetof(Options, measure_delay)},
    {"--mob-spawn", Kind::True, offsetof(Options, mob_spawn)},
    {"--debug-screen", Kind::True, offsetof(Options, debug_screen)},
    {"--chunk-borders", Kind::True, offsetof(Options, chunk_borders)},
    {"--hitboxes", Kind::True, offsetof(Options, hitboxes)},
    {"--seam-probe", Kind::True, offsetof(Options, seam_probe)},
    {"--chat-line", Kind::StrVec, offsetof(Options, chat_lines)},
    {"--chat-tab", Kind::StrVec, offsetof(Options, chat_tabs)},
    {"--chat-after", Kind::Int32, offsetof(Options, chat_after)},
    {"--nearest-biome", Kind::Str, offsetof(Options, nearest_biome)},
    {"--settings-demo", Kind::True, offsetof(Options, settings_demo)},
    {"--export-codes", Kind::True, offsetof(Options, export_codes)},
    {"--shift-demo", Kind::True, offsetof(Options, shift_demo)},
    {"--code", Kind::Str, offsetof(Options, share_code)},
    {"--mob-demo", Kind::True, offsetof(Options, mob_demo)},
    {"--kit-demo", Kind::Str, offsetof(Options, kit_item)},
    {"--liquid-demo", Kind::Str, offsetof(Options, liquid_demo)},
    {"--fill-demo", Kind::True, offsetof(Options, fill_demo)},
    {"--schematic", Kind::Str, offsetof(Options, schematic_path)},
    {"--paste", Kind::Str, offsetof(Options, paste_path)},
    {"--paste-at", Kind::Custom, 0, &parse_paste_at},
    {"--paste-dry-run", Kind::True, offsetof(Options, paste_dry_run)},
    {"--paste-undo", Kind::True, offsetof(Options, paste_undo)},
    {"--mine-demo", Kind::Custom, 0, &parse_mine_demo},
    {"--chat", Kind::True, offsetof(Options, chat)},
    {"--inventory", Kind::True, offsetof(Options, inventory)},
    {"--noise", Kind::FloatAtof, offsetof(Options, noise)},
    {"--nocull", Kind::False, offsetof(Options, cull)},
    {"--cull-fault", Kind::True, offsetof(Options, cull_fault)},
    {"--look-demo", Kind::Custom, 0, &parse_look_demo},
    {"--cam", Kind::Custom, 0, &parse_cam},
    {"--shot", Kind::CStr, offsetof(Options, shot)},
    {"--shot-alt", Kind::CStr, offsetof(Options, shot_alt)},
};

} // namespace

Options parse_options(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        // An argument that does not start with '-' is the shader directory, which is how a run
        // points at SPIR-V built somewhere else.
        if (arg[0] != '-') {
            options.shader_dir = arg;
            continue;
        }
        for (const Spec& spec : kSpecs) {
            if (std::strcmp(arg, spec.flag) != 0) {
                continue;
            }
            if (spec.kind == Kind::Custom) {
                spec.parse(options, i, argv, argc);
            } else if (spec.kind == Kind::True) {
                *field<bool>(options, spec.offset) = true;
            } else if (spec.kind == Kind::False) {
                *field<bool>(options, spec.offset) = false;
            } else if (spec.kind == Kind::Int32Const) {
                *field<int32_t>(options, spec.offset) = spec.number;
            } else if (i + 1 < argc) {
                // A valued flag at the end of argv is ignored, as the old else-if chain did.
                assign_value(options, spec, argv[++i]);
            }
            break;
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
