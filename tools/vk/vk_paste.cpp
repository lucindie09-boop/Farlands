// Block files in V1. See vk_paste.hpp.

#include "tools/vk/vk_paste.hpp"

#include "tools/vk/vk_ghost.hpp"

#include "core/platform.hpp"
#include "schematic/mc_palette.hpp"
#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_options.hpp"
#include "tools/vk/vk_platform.hpp"
#include "tools/vk/vk_scene.hpp"
#include "world/block_editor.hpp"

#include <cstdio>
#include <unordered_map>

namespace vk1 {
namespace detail {

namespace {

// The translation table and every name it mentions, resolved once. Static because the
// table is the same for every file in a run, and loading it per paste would re-read and
// re-resolve it for a command the player may type twice.
VoxelEngine::schematic::McPalette g_palette;
std::unordered_map<std::string, VoxelEngine::BlockID> g_name_ids;
bool g_palette_loaded = false;
std::string g_palette_error;

} // namespace

bool ensure_paste_palette(std::string& error) {
    if (g_palette_loaded) return true;
    if (!g_palette_error.empty()) {
        error = g_palette_error;
        return false;
    }
    // The registry the table's names resolve against: the game's own definitions.
    load_block_table();
    std::string text;
    if (!farlands::active_platform().read_text("res://data/minecraft_blocks.json", text)) {
        g_palette_error = "cannot read data/minecraft_blocks.json (no translation table)";
        error = g_palette_error;
        return false;
    }
    std::string table_error;
    if (!g_palette.load(text, &table_error)) {
        g_palette_error = table_error;
        error = g_palette_error;
        return false;
    }
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    // By name, from the registry's own list: `get_block_id_by_name` answers AIR for an
    // unknown name, so the membership question has to be asked of the table, not the id.
    std::unordered_map<std::string, VoxelEngine::BlockID> by_name;
    for (size_t i = 0; i < registry.get_count(); ++i) {
        const VoxelEngine::BlockType& block =
            registry.get_block_fast(static_cast<VoxelEngine::BlockID>(i));
        if (block.name == nullptr) continue;
        by_name.emplace(block.name, static_cast<VoxelEngine::BlockID>(i));
    }
    std::string missing;
    for (const std::string& name : VoxelEngine::schematic::target_names(g_palette)) {
        const auto found = by_name.find(name);
        if (found == by_name.end()) {
            if (missing.empty()) missing = name;
            continue;
        }
        g_name_ids.emplace(name, found->second);
    }
    if (!missing.empty()) {
        g_palette_error = "data/minecraft_blocks.json maps a state to \"" + missing +
                          "\", which is not a block in this build";
        error = g_palette_error;
        return false;
    }
    g_palette_loaded = true;
    return true;
}

bool plan_paste_file(const std::string& path, int32_t x, int32_t y, int32_t z,
                     const VoxelEngine::schematic::PasteOptions& options, VoxelEngine::schematic::SchematicData& file,
                     VoxelEngine::schematic::PastePlan& plan, std::string& error) {
    if (!ensure_paste_palette(error)) return false;
    std::vector<uint8_t> bytes;
    if (!farlands::active_platform().read_bytes(path, bytes)) {
        error = "cannot read " + path;
        return false;
    }
    if (bytes.empty()) {
        error = path + " is empty";
        return false;
    }
    if (!VoxelEngine::schematic::load_schematic_bytes(bytes.data(), bytes.size(), file, &error)) {
        return false;
    }
    const auto resolve = [](const std::string& name, VoxelEngine::BlockID& out) {
        const auto found = g_name_ids.find(name);
        if (found == g_name_ids.end()) return false;
        out = found->second;
        return true;
    };
    if (!VoxelEngine::schematic::plan_paste(file, g_palette, x, y, z, options, resolve, plan, &error)) {
        return false;
    }
    VoxelEngine::schematic::anchor_plan_on_content(plan, x, y, z);
    return true;
}

std::string paste_preview(const std::string& path, const VoxelEngine::schematic::SchematicData& file,
                          const VoxelEngine::schematic::PastePlan& plan) {
    char line[512];
    std::snprintf(line, sizeof(line),
                  "%s: %s %dx%dx%d, %s, %zu states, %zu non-air; %zu cells planned "
                  "(%zu exact, %zu stand-in, %zu stilled, %zu skipped, %zu unknown), "
                  "%zu air ignored, box (%d,%d,%d)-(%d,%d,%d)",
                  path.c_str(), VoxelEngine::schematic::block_file_format_name(file.format), file.width,
                  file.height, file.length, VoxelEngine::schematic::container_kind_name(file.container),
                  file.palette.size(), file.non_air_cells, plan.cells.size(), plan.stats.placed,
                  plan.stats.substituted, plan.stats.stilled, plan.stats.skipped,
                  plan.stats.unknown, plan.stats.air_ignored, plan.min_x, plan.min_y,
                  plan.min_z, plan.max_x, plan.max_y, plan.max_z);
    return line;
}

bool paste_at_cell(VoxelEngine::BlockEditor& editor, int32_t x, int32_t y, int32_t z,
                   const std::string& path, const VoxelEngine::schematic::PasteOptions& options,
                   bool dry_run, PasteOutcome& out, std::string& error) {
    VoxelEngine::schematic::SchematicData file;
    VoxelEngine::schematic::PastePlan plan;
    if (!plan_paste_file(path, x, y, z, options, file, plan, error)) {
        return false;
    }
    out.preview = paste_preview(path, file, plan);
    if (!plan.empty()) {
        out.has_box = true;
        out.min[0] = plan.min_x;
        out.min[1] = plan.min_y;
        out.min[2] = plan.min_z;
        out.max[0] = plan.max_x;
        out.max[1] = plan.max_y;
        out.max[2] = plan.max_z;
    }
    if (plan.empty()) {
        out.result = "the plan is empty, so nothing was written";
        return true;
    }
    if (dry_run) {
        out.result = "dry run: nothing was written";
        return true;
    }
    const VoxelEngine::PasteWriteResult written = editor.apply_paste(plan, options);
    char line[400];
    std::snprintf(line, sizeof(line),
                  "wrote %zu cells in %zu chunks (%zu covered, %zu unchanged, %zu unloaded, "
                  "%zu out of bounds); undo holds %zu cells",
                  written.written, written.chunks_touched, written.skipped_covered,
                  written.skipped_unchanged, written.skipped_unloaded,
                  written.skipped_out_of_bounds, editor.paste_undo_cells());
    out.result = line;
    return true;
}

bool paste_into(VoxelEngine::BlockEditor& editor, const Camera& camera, const std::string& path,
                const VoxelEngine::schematic::PasteOptions& options, bool dry_run, PasteOutcome& out,
                std::string& error) {
    const AimResult aim = aim_at_blocks(editor, camera, kReach);
    if (!aim.hit) {
        error = "no block under the crosshair to paste on";
        return false;
    }
    return paste_at_cell(editor, static_cast<int32_t>(aim.position.x),
                         static_cast<int32_t>(aim.position.y),
                         static_cast<int32_t>(aim.position.z), path, options, dry_run, out, error);
}

std::string paste_undo(VoxelEngine::BlockEditor& editor) {
    if (!editor.has_paste_undo()) return "Nothing to undo: no paste has been made.";
    VoxelEngine::PasteWriteResult back;
    if (!editor.undo_paste(&back)) return "The undo could not be written back.";
    char line[300];
    std::snprintf(line, sizeof(line),
                  "Undid the paste: %zu of %zu cells put back, %zu still waiting for their "
                  "chunk; %zu cells of paste left",
                  back.restored, back.restored + back.unloaded, back.unloaded,
                  editor.paste_undo_cells());
    return line;
}

std::vector<std::string> paste_files() {
    std::vector<std::string> names;
    for (const char* folder : {"schematics", "user://pastes"}) {
        std::vector<std::string> found;
        farlands::active_platform().list_directory(folder, found);
        for (std::string& name : found) {
            const size_t dot = name.rfind('.');
            if (dot == std::string::npos) continue;
            const std::string extension = name.substr(dot);
            if (extension != ".schem" && extension != ".schematic" && extension != ".nbt") {
                continue;
            }
            names.push_back(std::string(folder) + "/" + name);
        }
    }
    return names;
}

PasteScript make_paste_script(const Options& options) {
    PasteScript script;
    script.path = options.paste_path;
    script.dry_run = options.paste_dry_run;
    script.undo_after = options.paste_undo;
    script.fixed = options.paste_at_given;
    script.x = options.paste_at[0];
    script.y = options.paste_at[1];
    script.z = options.paste_at[2];
    return script;
}

void PasteScript::step(VoxelEngine::BlockEditor& editor, const Camera& camera) {
    if (!active()) return;
    ++frames;
    if (frames == paste_frame) {
        PasteOutcome outcome;
        std::string error;
        const bool ok = fixed
                            ? paste_at_cell(editor, x, y, z, path, options, dry_run, outcome,
                                            error)
                            : paste_into(editor, camera, path, options, dry_run, outcome, error);
        if (!ok) {
            std::printf("[v1] paste: %s\n", error.c_str());
            pasted = true;
            return;
        }
        std::printf("[v1] paste preview: %s\n", outcome.preview.c_str());
        std::printf("[v1] paste: %s\n", outcome.result.c_str());
        std::fflush(stdout);
        // The ghost of the volume the plan named, from here until the undo puts it back.
        has_ghost = outcome.has_box;
        for (int i = 0; i < 3; ++i) {
            min[i] = outcome.min[i];
            max[i] = outcome.max[i];
        }
        pasted = true;
    }
    if (undo_after && pasted && frames == undo_frame) {
        std::printf("[v1] paste: %s\n", paste_undo(editor).c_str());
        std::fflush(stdout);
        has_ghost = false;
        undone = true;
    }
}

void draw_paste_ghost(Overlay& overlay, const PasteScript& script) {
    if (!script.has_ghost) return;
    const float colour[3] = {0.45f, 0.78f, 1.0f};
    draw_cell_ghost(overlay, script.min[0], script.min[1], script.min[2], script.max[0],
                    script.max[1], script.max[2], colour);
}

int run_schematic_probe(const Options& options) {
    install(options.user_dir);
    VoxelEngine::schematic::SchematicData file;
    VoxelEngine::schematic::PastePlan plan;
    std::string error;
    if (!plan_paste_file(options.schematic_path, 0, 0, 0, VoxelEngine::schematic::PasteOptions{}, file, plan,
                         error)) {
        std::fprintf(stderr, "vulkan_v1: %s\n", error.c_str());
        return 3;
    }
    std::printf("[v1] %s\n", paste_preview(options.schematic_path, file, plan).c_str());
    std::printf("[v1] schematic: plan only, no world to write into\n");
    return 0;
}

} // namespace detail
} // namespace vk1
