#ifndef FARLANDS_VK_PASTE_HPP
#define FARLANDS_VK_PASTE_HPP

// -----------------------------------------------------------------------------
// Block files from other tools, in V1: decode, plan, write, undo.
//
// The four rules are the game's and already engine-free: `schematic/schematic_reader`
// decodes a `.schem` or `.schematic` file, `schematic/mc_palette` says what each state
// becomes, `schematic/paste_plan` counts what would change, and `world/block_editor`
// writes it in one pass and keeps the displaced blocks as its undo record. What is here
// is the wiring the driver needs -- the translation table loaded once, the plan anchored
// on the aimed cell, the answers as log lines -- and nothing that decides any of them.
//
// The plan is anchored on its CONTENT, not on its box corner: a build saved from a region
// selection carries the selection's empty margin, and planting the corner at the crosshair
// is what puts a building a hundred blocks from where it was aimed at.
//
// The preview is the plan itself: every counter and the volume it would touch, printed
// before anything is written. V1 has no ghost mesh, so the preview is numbers rather than
// a picture.
// -----------------------------------------------------------------------------

#include "schematic/paste_plan.hpp"
#include "schematic/schematic_reader.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {
class BlockEditor;
}

namespace vk1 {

class Overlay;

namespace detail {

// The driver's camera, declared in vk_scene.hpp.
struct Camera;
struct Options;

// What a paste did, as two lines: the plan (the preview) and the write.
struct PasteOutcome {
    std::string preview;  // file facts, counters and the box
    std::string result;   // what the write did, or the dry run's answer
    // The plan's box, inclusive, so the driver can draw the ghost of what it just planned.
    bool has_box = false;
    int32_t min[3] = {0, 0, 0};
    int32_t max[3] = {0, 0, 0};
};

// Loads the game's translation table (`data/minecraft_blocks.json`) and resolves every
// name it uses to a block id this build has. Once; a fault is kept and reported again.
bool ensure_paste_palette(std::string& error);

// Reads `path`, decodes it, plans it with its content anchored at (x, y, z).
bool plan_paste_file(const std::string& path, int32_t x, int32_t y, int32_t z,
                     const VoxelEngine::schematic::PasteOptions& options, VoxelEngine::schematic::SchematicData& file,
                     VoxelEngine::schematic::PastePlan& plan, std::string& error);

// The preview line: the file's own facts, then the plan's counters and its box.
std::string paste_preview(const std::string& path, const VoxelEngine::schematic::SchematicData& file,
                          const VoxelEngine::schematic::PastePlan& plan);

// Plans with its content anchored at (x, y, z) and, unless `dry_run`, writes it through
// the game's editor. False with a reason when the file cannot be read.
bool paste_at_cell(VoxelEngine::BlockEditor& editor, int32_t x, int32_t y, int32_t z,
                   const std::string& path, const VoxelEngine::schematic::PasteOptions& options,
                   bool dry_run, PasteOutcome& out, std::string& error);

// The same, anchored at the cell under the crosshair.
bool paste_into(VoxelEngine::BlockEditor& editor, const Camera& camera, const std::string& path,
                const VoxelEngine::schematic::PasteOptions& options, bool dry_run, PasteOutcome& out,
                std::string& error);

// Puts the last paste back, through the editor's own writer.
std::string paste_undo(VoxelEngine::BlockEditor& editor);

// The block files `/paste list` names: `schematics/` and `user://pastes/`.
std::vector<std::string> paste_files();

// `--paste <file>` in the frame loop: plan at start and, with `--paste-undo`, take it
// back a little later, so one run shows both halves.
struct PasteScript {
    std::string path;
    VoxelEngine::schematic::PasteOptions options;
    bool dry_run = false;
    bool undo_after = false;
    bool pasted = false;
    bool undone = false;
    // `--paste-at x,y,z`: a known cell instead of the crosshair, so a scripted run does
    // not depend on what its fixed camera happens to look at.
    bool fixed = false;
    int32_t x = 0, y = 0, z = 0;
    int32_t frames = 0;
    int32_t paste_frame = 30;
    int32_t undo_frame = 90;
    // The ghost: the last plan's box, drawn every frame from the plan to the undo. It is the
    // volume the counters name, so the picture and the line agree.
    bool has_ghost = false;
    int32_t min[3] = {0, 0, 0};
    int32_t max[3] = {0, 0, 0};

    [[nodiscard]] bool active() const { return !path.empty(); }
    void step(VoxelEngine::BlockEditor& editor, const Camera& camera);
};

// The frame loop's `--paste` script, from the command line.
[[nodiscard]] PasteScript make_paste_script(const Options& options);

// Adds the pending plan's ghost to the frame: `vk_ghost.hpp`'s cells, in the world. Nothing
// while no plan is pending, which is every frame before the paste and after its undo.
void draw_paste_ghost(Overlay& overlay, const PasteScript& script);

// `--schematic <file>`: decode and plan with no window and no GPU, then print. The exit
// code is the process's.
int run_schematic_probe(const Options& options);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PASTE_HPP
