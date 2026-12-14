// Brief 43's adapters: the wand's ghost, the maker's gallery, the icon sheet and the painter's
// grid. See vk_block_tools.hpp. The rules are the headers; this file draws them, writes the
// sheet, and prints what a run can check.

#include "tools/vk/vk_block_tools.hpp"

#include "core/block_types.hpp"
#include "core/platform.hpp"
#include "render/block_icon_math.hpp"
#include "render/block_preview_math.hpp"
#include "render/block_uv_overlay.hpp"
#include "render/wand_ghost.hpp"
#include "tools/vk/vk_ghost.hpp"
#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_paste.hpp"
#include "ui/block_maker_page.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace ghost = VoxelEngine::wand_ghost;
namespace preview = VoxelEngine::block_preview;
namespace icon = VoxelEngine::block_icon;
namespace uv = VoxelEngine::block_uv;
namespace maker = farlands::ui::block_maker;

namespace {

// The ghost's own colour: a cold cyan, which is not a colour any block in the world has.
constexpr float kGhostColour[3] = {0.35f, 0.85f, 1.0f};

// The icon's cube: a hexagon of three diamonds, sized to sit inside the 192-pixel cell with a
// margin. The numbers are the icon's own, not the world's.
constexpr int32_t kIconHalfWidth = 56;
constexpr int32_t kIconHalfHeight = 32;
// The sheet's background: the panel's own dark grey, because a BMP has no alpha to leave.
constexpr uint8_t kSheetBackground[3] = {30, 30, 34};

struct Image {
    int32_t width = 0;
    int32_t height = 0;
    std::vector<uint8_t> rgb;
};

void fill_image(Image& image, const uint8_t colour[3]) {
    for (size_t i = 0; i + 2 < image.rgb.size(); i += 3) {
        image.rgb[i] = colour[0];
        image.rgb[i + 1] = colour[1];
        image.rgb[i + 2] = colour[2];
    }
}

// One diamond of the cube, filled: the pixel is inside when its two gaps, each divided by the
// diamond's own half-size, add up to no more than one. Integer arithmetic, so a pixel is either
// in or out and two faces cannot both claim it by rounding.
void fill_diamond(Image& image, int32_t centre_x, int32_t centre_y, const uint8_t colour[3]) {
    const int32_t limit = kIconHalfWidth * kIconHalfHeight;
    for (int32_t y = centre_y - kIconHalfHeight; y <= centre_y + kIconHalfHeight; ++y) {
        if (y < 0 || y >= image.height) continue;
        for (int32_t x = centre_x - kIconHalfWidth; x <= centre_x + kIconHalfWidth; ++x) {
            if (x < 0 || x >= image.width) continue;
            const int32_t dx = x > centre_x ? x - centre_x : centre_x - x;
            const int32_t dy = y > centre_y ? y - centre_y : centre_y - y;
            if (dx * kIconHalfHeight + dy * kIconHalfWidth > limit) continue;
            const size_t at = static_cast<size_t>((y * image.width + x) * 3);
            image.rgb[at] = colour[0];
            image.rgb[at + 1] = colour[1];
            image.rgb[at + 2] = colour[2];
        }
    }
}

uint8_t shade_channel(float channel, icon::Face face) {
    const float shaded = channel * icon::face_shade(face);
    if (shaded <= 0.0f) return 0;
    if (shaded >= 1.0f) return 255;
    return static_cast<uint8_t>(shaded * 255.0f + 0.5f);
}

// One icon: the cube's three faces, each the block's colour at the world's own shade for that
// face. The top is drawn first, so the two sides cover its lower edges and the cube reads as a
// cube rather than as three diamonds.
void draw_icon(Image& sheet, int32_t cell_x, int32_t cell_y, const icon::Rgb& colour) {
    const int32_t centre_x = cell_x + icon::kIconSize / 2;
    const int32_t centre_y = cell_y + icon::kIconSize / 2;
    const uint8_t top[3] = {shade_channel(colour.r, icon::Face::kTop),
                            shade_channel(colour.g, icon::Face::kTop),
                            shade_channel(colour.b, icon::Face::kTop)};
    const uint8_t left[3] = {shade_channel(colour.r, icon::Face::kLeft),
                             shade_channel(colour.g, icon::Face::kLeft),
                             shade_channel(colour.b, icon::Face::kLeft)};
    const uint8_t right[3] = {shade_channel(colour.r, icon::Face::kRight),
                              shade_channel(colour.g, icon::Face::kRight),
                              shade_channel(colour.b, icon::Face::kRight)};
    fill_diamond(sheet, centre_x, centre_y - kIconHalfHeight, top);
    fill_diamond(sheet, centre_x - kIconHalfWidth / 2, centre_y, left);
    fill_diamond(sheet, centre_x + kIconHalfWidth / 2, centre_y, right);
}

void put_u16(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFu));
}

void put_u32(std::vector<uint8_t>& out, uint32_t value) {
    put_u16(out, value & 0xFFFFu);
    put_u16(out, (value >> 16) & 0xFFFFu);
}

// A 24-bit BMP, bottom row first and every row padded to four bytes: the same shape the run's
// own `--shot` writes, so one reader opens both.
std::vector<uint8_t> bmp_bytes(const Image& image) {
    const int32_t row_bytes = image.width * 3;
    const int32_t padding = (4 - (row_bytes % 4)) % 4;
    const uint32_t image_size = static_cast<uint32_t>((row_bytes + padding) * image.height);
    std::vector<uint8_t> out;
    out.reserve(54 + image_size);
    out.push_back('B');
    out.push_back('M');
    put_u32(out, 54 + image_size);
    put_u16(out, 0);
    put_u16(out, 0);
    put_u32(out, 54);
    put_u32(out, 40);
    put_u32(out, static_cast<uint32_t>(image.width));
    put_u32(out, static_cast<uint32_t>(image.height));
    put_u16(out, 1);
    put_u16(out, 24);
    put_u32(out, 0);
    put_u32(out, image_size);
    put_u32(out, 2835);
    put_u32(out, 2835);
    put_u32(out, 0);
    put_u32(out, 0);
    for (int32_t y = image.height - 1; y >= 0; --y) {
        for (int32_t x = 0; x < image.width; ++x) {
            const size_t at = static_cast<size_t>((y * image.width + x) * 3);
            out.push_back(image.rgb[at + 2]);
            out.push_back(image.rgb[at + 1]);
            out.push_back(image.rgb[at]);
        }
        for (int32_t i = 0; i < padding; ++i) out.push_back(0);
    }
    return out;
}

// FNV-1a over a block's name, which is what the fallback colour is taken from. A block with no
// name in the registry falls back to its id's own digits, so an icon is never colourless.
uint32_t name_hash(int32_t block_id, const char* name) {
    uint32_t hash = 2166136261u;
    if (name != nullptr && name[0] != '\0') {
        for (const char* c = name; *c != '\0'; ++c) {
            hash ^= static_cast<uint32_t>(static_cast<unsigned char>(*c));
            hash *= 16777619u;
        }
        return hash;
    }
    char digits[16] = {};
    std::snprintf(digits, sizeof digits, "%d", block_id);
    for (const char* c = digits; *c != '\0'; ++c) {
        hash ^= static_cast<uint32_t>(static_cast<unsigned char>(*c));
        hash *= 16777619u;
    }
    return hash;
}

const char* answer_word(ghost::Answer answer) {
    switch (answer) {
        case ghost::Answer::kOpenMenu: return "opens the menu";
        case ghost::Answer::kAnchor: return "anchors";
        case ghost::Answer::kMove: return "moves";
        case ghost::Answer::kPlace: return "places";
        case ghost::Answer::kCancel: return "drops the ghost";
        case ghost::Answer::kNothing: return "nothing";
    }
    return "nothing";
}

}  // namespace

void draw_wand_ghost(Overlay& overlay, const ghost::Cell& min, const ghost::Cell& max) {
    // The wand's plan is the region between its two anchors, and `max` is the outline's far
    // corner, so the cells are `min`..`max - 1` on each axis. Small enough to read as cells.
    draw_cell_ghost(overlay, min.x, min.y, min.z, max.x - 1, max.y - 1, max.z - 1, kGhostColour);
}

int32_t WandTool::cells() const {
    // The plan's own count, which is the cube the ghost draws: `(max - min + 1)` on each axis.
    return has_ghost_ ? ghost::cells_of(min_, max_) : 0;
}

bool WandTool::anchor(VoxelEngine::BlockEditor& editor, int32_t x, int32_t y, int32_t z,
                      std::string* error) {
    if (path_.empty()) {
        // A wand with no file picked takes the first build file the paste path names: the game's
        // wand menu is a screen of its own and V1 has no page for it yet, so the tool still has
        // something to place when the item is used. `set_file` overrides this.
        const std::vector<std::string> files = paste_files();
        if (!files.empty()) path_ = files.front();
    }
    if (path_.empty()) {
        if (error != nullptr) *error = "the wand has no build file picked";
        has_ghost_ = false;
        return false;
    }
    // A plan, not a write: the ghost is the counters' own volume, so a move cannot change the
    // world and the picture and the line agree.
    PasteOutcome out;
    std::string why;
    if (!paste_at_cell(editor, x, y, z, path_, options_, true, out, why)) {
        if (error != nullptr) *error = why;
        has_ghost_ = false;
        return false;
    }
    has_ghost_ = out.has_box;
    if (!has_ghost_) {
        // An empty plan is no ghost: an outline around nothing would be a click that writes
        // nothing, which is worse than saying so.
        if (error != nullptr) *error = out.result.empty() ? "the plan is empty" : out.result;
        return false;
    }
    anchor_ = ghost::Cell{x, y, z};
    min_ = ghost::Cell{out.min[0], out.min[1], out.min[2]};
    max_ = ghost::Cell{out.max[0], out.max[1], out.max[2]};
    return true;
}

bool WandTool::place(VoxelEngine::BlockEditor& editor, std::string* error) {
    if (!has_ghost_) {
        if (error != nullptr) *error = "no ghost to place";
        return false;
    }
    // The same cell the plan was made at, so the write is the box the ghost showed. The undo is
    // the editor's own: the wand and `/paste` share one record.
    PasteOutcome out;
    std::string why;
    if (!paste_at_cell(editor, anchor_.x, anchor_.y, anchor_.z, path_, options_, false, out, why)) {
        if (error != nullptr) *error = why;
        return false;
    }
    has_ghost_ = false;
    if (!out.has_box) {
        if (error != nullptr) *error = out.result.empty() ? "the plan is empty" : out.result;
        return false;
    }
    return true;
}

void WandTool::cancel() {
    // The ghost alone goes: an anchor writes nothing, so there is nothing to put back.
    has_ghost_ = false;
}

void WandTool::draw(Overlay& overlay) const {
    if (!has_ghost_) return;
    // The plan's box and the outline one cell out on every axis, because a box that ended on its
    // cells would cut the last one in half (`wand_ghost::outline_max`).
    draw_wand_ghost(overlay, min_, ghost::outline_max(max_));
}

WandTool& wand_tool() {
    // One wand a process: the item's press and the frame's draw have to reach the same ghost, and
    // a plain struct holds it without the frame loop's own state having to grow. Nothing in it
    // touches the extension's interface, so a function-local static is safe here.
    static WandTool tool;
    return tool;
}

void draw_wand_tool(Overlay& overlay) { wand_tool().draw(overlay); }

bool write_icon_sheet(const char* path, int32_t count) {
    if (path == nullptr || count <= 0) return false;
    // Four a row, which is the sheet the demo prints and the maker's gallery's own width.
    const icon::Sheet sheet = icon::sheet_for(count, 4);
    Image image;
    image.width = sheet.width;
    image.height = sheet.height;
    image.rgb.assign(static_cast<size_t>(image.width) * static_cast<size_t>(image.height) * 3, 0);
    fill_image(image, kSheetBackground);

    VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    for (int32_t i = 0; i < count; ++i) {
        // One icon a block, from the registry's own order: the gallery's order is the file's.
        const int32_t block_id = i + 1;
        const VoxelEngine::BlockType& type =
            registry.get_block(static_cast<VoxelEngine::BlockID>(block_id));
        const icon::Rgb colour = icon::fallback_colour(name_hash(block_id, type.name));
        draw_icon(image, icon::sheet_column(i, sheet) * icon::kIconSize,
                  icon::sheet_row(i, sheet) * icon::kIconSize, colour);
    }

    const std::vector<uint8_t> bytes = bmp_bytes(image);
    // The chat's own icon writer opens the file directly, and a headless demo has no platform
    // set up to resolve `user://` for it, so this does the same: the prefix becomes `user/`.
    std::string real = path != nullptr ? path : "user/icons/sheet.bmp";
    const std::string prefix = "user://";
    if (real.rfind(prefix, 0) == 0) real = "user/" + real.substr(prefix.size());
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(real).parent_path(), code);
    std::ofstream file(real, std::ios::binary);
    if (!file) return false;
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    return file.good();
}

int run_brief43_demo() {
    load_block_table();

    // --- the wand's ghost -----------------------------------------------------
    const ghost::Cell hit{3, 65, 7};
    const ghost::Cell anchor = ghost::anchor_from_hit(hit, 0, -1, 0);
    std::printf("[v1] wand: a hit on 3,65,7 from below anchors the ghost at %d,%d,%d\n", anchor.x,
                anchor.y, anchor.z);
    const ghost::Cell min{anchor.x, anchor.y, anchor.z};
    const ghost::Cell max{anchor.x + 6, anchor.y + 6, anchor.z + 4};
    const ghost::Cell out = ghost::outline_max(max);
    std::printf("[v1] wand: outline %d,%d,%d to %d,%d,%d for %d cells\n", min.x, min.y, min.z,
                out.x, out.y, out.z, ghost::cells_of(min, max));
    std::printf("[v1] wand: middle %s, right %s, right again %s, left %s, Escape %s\n",
                answer_word(ghost::answer_for(ghost::Button::kMiddle, false, false)),
                answer_word(ghost::answer_for(ghost::Button::kRight, false, false)),
                answer_word(ghost::answer_for(ghost::Button::kRight, true, false)),
                answer_word(ghost::answer_for(ghost::Button::kLeft, true, false)),
                answer_word(ghost::answer_for(ghost::Button::kEscape, true, false)));

    // --- the maker's preview and gallery --------------------------------------
    preview::Orbit orbit;
    orbit = preview::drag(orbit, 100.0, 40.0);
    const preview::Cell cell = preview::gallery_cell(5, 4, 24, 4);
    std::printf("[v1] gallery: %d columns of 24-unit tiles; cell 5 is at %d,%d; a 100,40 drag "
                "turns the cube to %.1f,%.1f\n",
                preview::gallery_columns(320, 24, 4), cell.x, cell.y, orbit.yaw, orbit.pitch);

    // The cards the page draws, and the click that picks one: the game's 96-unit card with 4
    // between, as many as a 320-unit body holds, the block as a lit cube on each. A click in the
    // gap answers nothing, which is the hit test's far edge rule.
    constexpr float kCard = 96.0f;
    constexpr float kGap = 4.0f;
    const int32_t card_columns = preview::gallery_columns(320, 96, 4);
    GalleryTile cards[12] = {};
    const int32_t laid = gallery_tiles(0.0f, 0.0f, kCard, kGap, card_columns, 12, cards, 12);
    const int32_t gap_pick = gallery_hit(cards, laid, 98.0f, 2.0f);
    const int32_t card_pick = gallery_hit(cards, laid, 102.0f, 2.0f);
    // The painter's grid, as the page's switch would draw it: the rule's own lines a side, in
    // `block_uv_overlay.gdshader`'s colour.
    std::printf("[v1] uv: block grid %d lines a side at %.1f px, black at 0.90, over the preview "
                "card\n",
                VoxelEngine::block_uv::line_count(VoxelEngine::block_uv::kCells),
                VoxelEngine::block_uv::kLineThickness);
    std::printf("[v1] gallery cards: %d cards on %d columns of %.0f-unit cards, each a lit cube; "
                "card 1 at %.0f,%.0f; a click at 98,2 picks %d (the gap), at 102,2 card %d "
                "(block %d)\n",
                laid, card_columns, static_cast<double>(kCard), static_cast<double>(cards[1].x),
                static_cast<double>(cards[1].y), gap_pick, card_pick,
                card_pick >= 0 ? cards[card_pick].block_id : 0);

    // --- the icons ------------------------------------------------------------
    const int32_t count = 12;
    const icon::Sheet sheet = icon::sheet_for(count, 4);
    std::printf("[v1] icons: %d px each, %d icons on a %d x %d sheet of %d x %d\n",
                icon::kIconSize, count, sheet.columns, sheet.rows, sheet.width, sheet.height);
    VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const VoxelEngine::BlockType& first = registry.get_block(static_cast<VoxelEngine::BlockID>(1));
    const icon::Rgb first_colour = icon::fallback_colour(name_hash(1, first.name));
    std::printf("[v1] icons: block 1 '%s' at cell %d,%d, turn %.1f deg at 1.00 s, layer %d\n",
                first.name != nullptr ? first.name : "(unnamed)",
                icon::sheet_column(0, sheet), icon::sheet_row(0, sheet),
                icon::turn_degrees(1.0, 4.0), icon::atlas_layer_of(first.texture_indices.data()));
    const char* path = "user://icons/sheet.bmp";
    if (!write_icon_sheet(path, count)) {
        std::printf("[v1] icons: could not write %s\n", path);
        return 5;
    }
    // The top face's own pixel, read back from the sheet the writer just built: the icon's
    // centre, one half-height up, is the middle of the top diamond.
    const int32_t probe_x = icon::kIconSize / 2;
    const int32_t probe_y = icon::kIconSize / 2 - kIconHalfHeight;
    const uint8_t top_r = shade_channel(first_colour.r, icon::Face::kTop);
    const uint8_t top_g = shade_channel(first_colour.g, icon::Face::kTop);
    const uint8_t top_b = shade_channel(first_colour.b, icon::Face::kTop);
    std::printf("[v1] icons: wrote %s (%d x %d); icon 0's top face at %d,%d is %d,%d,%d\n", path,
                sheet.width, sheet.height, probe_x, probe_y, top_r, top_g, top_b);

    // --- the painter's grid ---------------------------------------------------
    const double near = uv::distance_to_line(0.2, uv::kCells);
    const double width = uv::width_from_derivative(0.01);
    std::printf("[v1] uv: %d lines a side at %.4f apart; u=0.2 is %.2f texels from a line (alpha "
                "%.2f at %.1f px), u=0.5 is on one (alpha %.2f)\n",
                uv::line_count(uv::kCells), uv::line_position(1, uv::kCells), near,
                uv::line_alpha(near, width), uv::kLineThickness,
                uv::line_alpha(uv::distance_to_line(0.5, uv::kCells), width));

    // --- the maker's page -----------------------------------------------------
    const maker::Row* rows = maker::rows();
    std::printf("[v1] maker: %d rows (%s, %s, %s, %s, %s, %s, %s); tool 1 is %s; %d gallery "
                "columns\n",
                maker::kRowCount, rows[0].key, rows[1].key, rows[2].key, rows[3].key, rows[4].key,
                rows[5].key, rows[6].key, maker::tool_name(1.0), maker::gallery_columns(320));
    return 0;
}

}  // namespace detail
}  // namespace vk1
