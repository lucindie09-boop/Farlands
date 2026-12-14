// The block painter's own half: the image, the three tools, the undo stack, and the two files a
// save writes. The rules are `render/skin_paint.hpp`'s: draw bridges its samples, fill paints the
// face, box paints between the press and the release, and an undo is one stroke.
//
// The cube the screen shows is drawn there (`vk_block_gallery.cpp`), beside the screen that owns
// its rect and its yaw; this file owns the pixels it is painted from.

#include "tools/vk/vk_block_painter.hpp"

#include "core/block_types.hpp"
#include "core/platform.hpp"
#include "tools/vk/vk_block_tools.hpp"
#include "tools/vk/vk_platform.hpp"
#include "tools/vk/vk_png_write.hpp"
#include "tools/vk/vk_texture_sources.hpp"
#include "tools/vk/vk_ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace paint = VoxelEngine::skin_paint;

// The registry's block, or nullptr for air and for an id past the end.
const VoxelEngine::BlockType* type_of(int32_t id) {
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    if (id <= 0 || id >= static_cast<int32_t>(registry.get_count())) return nullptr;
    return &registry.get_block(static_cast<VoxelEngine::BlockID>(id));
}

// The block's front face's texture name: +Z first, then whichever face it does name. An empty
// name is a block whose art the definitions file leaves out.
std::string front_texture_name(const VoxelEngine::BlockType& type) {
    static constexpr int32_t kOrder[6] = {4, 0, 2, 1, 3, 5};
    for (const int32_t face : kOrder) {
        const std::string& name = type.texture_names[static_cast<std::size_t>(face)];
        if (!name.empty()) return name;
    }
    return std::string();
}

// A flat colour for a block whose file will not decode: the name's own hash, kept in a range a
// person can still see a grid line on.
std::array<std::uint8_t, 4> seed_colour(const std::string& name) {
    std::uint32_t hash = 2166136261u;
    for (const char c : name) {
        hash ^= static_cast<std::uint8_t>(c);
        hash *= 16777619u;
    }
    return {static_cast<std::uint8_t>(70 + hash % 130u),
            static_cast<std::uint8_t>(70 + (hash >> 8) % 130u),
            static_cast<std::uint8_t>(70 + (hash >> 16) % 130u), 255};
}

void fill_image(farlands::skin::Image& image, std::array<std::uint8_t, 4> colour) {
    for (std::size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
        image.pixels[i] = colour[0];
        image.pixels[i + 1] = colour[1];
        image.pixels[i + 2] = colour[2];
        image.pixels[i + 3] = colour[3];
    }
}

// `user://` as a real path: the platform's answer when it has one, and the plain `user/` the
// headless demos use when it does not. `vk_png_write.cpp` resolves the PNG's path the same way.
std::string real_user_path(const std::string& path) {
    const std::string prefix = "user://";
    if (path.rfind(prefix, 0) != 0) return path;
    std::string resolved;
    if (const VkPlatform* platform = VkPlatform::installed(); platform != nullptr) {
        resolved = platform->resolve("user://");
    }
    if (resolved.empty() || resolved.rfind(prefix, 0) == 0) {
        resolved = "user/";
    } else if (resolved.back() != '/' && resolved.back() != '\\') {
        resolved += '/';
    }
    return resolved + path.substr(prefix.size());
}

std::string texture_png_path(const std::string& name) {
    return std::string(kBlockPackDir) + "/assets/textures/" + name + ".png";
}

std::string pack_json_path() {
    return std::string(kBlockPackDir) + "/pack.json";
}

// The pack's sidecar, in the shape `render/texture_pack_files.cpp` reads back.
std::string pack_json() {
    std::string out = "{\n";
    out += std::string("  \"name\": \"") + kBlockPackLabel + "\",\n";
    out += "  \"schema\": 1,\n";
    out += "  \"min_supported\": 1,\n";
    out += "  \"max_supported\": 1,\n";
    out += "  \"base_resolution\": 16\n";
    out += "}\n";
    return out;
}

}  // namespace

BlockPainter make_block_painter(int32_t block_id) {
    BlockPainter painter;
    painter.noise = 25.0f;
    block_painter_seed(painter, block_id);
    return painter;
}

void block_painter_seed(BlockPainter& painter, int32_t block_id) {
    painter.block_id = block_id;
    painter.history.strokes.clear();
    painter.strokes = 0;
    painter.last_texels = 0;
    painter.painting = false;
    painter.boxing = false;
    painter.stroke_open = false;
    painter.image = farlands::skin::Image{};
    painter.texture_name.clear();

    const VoxelEngine::BlockType* type = type_of(block_id);
    if (type == nullptr) return;
    painter.texture_name = front_texture_name(*type);
    if (painter.texture_name.empty()) {
        painter.texture_name = "block_" + std::to_string(block_id);
    }

    const std::string path = "assets/textures/blocks/" + painter.texture_name + ".png";
    int32_t width = 0;
    int32_t height = 0;
    std::vector<std::uint8_t> pixels;
    bool decoded = decode_image_rgba8(path, width, height, pixels);
    if (decoded) {
        painter.image.width = width;
        painter.image.height = height;
        painter.image.pixels = std::move(pixels);
    } else {
        // A block with no file (or a file this build cannot read): a flat colour seeded from
        // the name, so the canvas still has texels and a grid to paint on.
        painter.image.width = kBlockTexels;
        painter.image.height = kBlockTexels;
        painter.image.pixels.assign(static_cast<std::size_t>(kBlockTexels) * kBlockTexels * 4u, 0);
        fill_image(painter.image, seed_colour(painter.texture_name));
    }
    std::printf("[v1] block painter: block %d '%s' seeded %dx%d from %s\n", block_id,
                painter.texture_name.c_str(), painter.image.width, painter.image.height,
                decoded ? path.c_str() : "a seeded colour");
    std::fflush(stdout);
}

void block_painter_cycle_tool(BlockPainter& painter) {
    painter.tool = paint::next_tool(painter.tool);
    painter.painting = false;
    painter.boxing = false;
    painter.stroke_open = false;
}

int32_t block_painter_press(BlockPainter& painter, int32_t x, int32_t y) {
    if (painter.image.empty()) return 0;
    if (x < 0 || y < 0 || x >= painter.image.width || y >= painter.image.height) return 0;
    painter.painting = true;
    painter.last_x = x;
    painter.last_y = y;
    painter.anchor_x = x;
    painter.anchor_y = y;
    painter.box_x = x;
    painter.box_y = y;
    painter.stroke_open = false;

    std::vector<int32_t> cells;
    paint::Stroke stroke;
    int32_t changed = 0;
    switch (painter.tool) {
        case paint::Tool::kDraw:
            paint::brush_cells(x, y, painter.radius, painter.image.width, painter.image.height,
                               cells);
            changed = paint::apply(painter.image, cells, painter.colour, stroke);
            painter.stroke_open = painter.history.push(std::move(stroke));
            if (painter.stroke_open) ++painter.strokes;
            break;
        case paint::Tool::kFill:
            // The whole face: the block's canvas is one picture, so its fill is the image.
            paint::face_cells(farlands::skin::Rect{0, 0, painter.image.width, painter.image.height},
                              painter.image.width, painter.image.height, cells);
            changed = paint::apply(painter.image, cells, painter.colour, stroke);
            if (painter.history.push(std::move(stroke))) ++painter.strokes;
            painter.painting = false;
            break;
        case paint::Tool::kBox:
            // The box paints on the release as one stroke, so one undo step is what is on screen.
            painter.boxing = true;
            break;
    }
    painter.last_texels = changed;
    return changed;
}

int32_t block_painter_drag(BlockPainter& painter, int32_t x, int32_t y) {
    if (!painter.painting || painter.image.empty()) return 0;
    if (x < 0 || y < 0 || x >= painter.image.width || y >= painter.image.height) return 0;
    if (painter.tool == paint::Tool::kBox) {
        painter.box_x = x;
        painter.box_y = y;
        return 0;
    }
    if (painter.tool != paint::Tool::kDraw) return 0;
    if (x == painter.last_x && y == painter.last_y) return 0;

    std::vector<int32_t> cells;
    paint::line_cells(painter.last_x, painter.last_y, x, y, painter.radius, painter.image.width,
                      painter.image.height, cells);
    paint::Stroke stroke;
    const int32_t changed = paint::apply(painter.image, cells, painter.colour, stroke);
    painter.last_x = x;
    painter.last_y = y;
    if (!stroke.empty()) {
        if (painter.stroke_open && !painter.history.strokes.empty()) {
            paint::Stroke& open = painter.history.strokes.back();
            open.insert(open.end(), stroke.begin(), stroke.end());
        } else {
            painter.stroke_open = painter.history.push(std::move(stroke));
            if (painter.stroke_open) ++painter.strokes;
        }
    }
    painter.last_texels = changed;
    return changed;
}

int32_t block_painter_release(BlockPainter& painter, int32_t x, int32_t y) {
    if (!painter.painting) return 0;
    painter.painting = false;
    painter.stroke_open = false;
    if (!painter.boxing) {
        painter.last_x = -1;
        painter.last_y = -1;
        return 0;
    }
    painter.boxing = false;
    if (painter.image.empty()) return 0;
    x = std::clamp(x, 0, painter.image.width - 1);
    y = std::clamp(y, 0, painter.image.height - 1);
    painter.box_x = x;
    painter.box_y = y;
    std::vector<int32_t> cells;
    paint::box_cells(painter.anchor_x, painter.anchor_y, x, y, painter.image.width,
                     painter.image.height, cells);
    paint::Stroke stroke;
    const int32_t changed = paint::apply(painter.image, cells, painter.colour, stroke);
    if (painter.history.push(std::move(stroke))) ++painter.strokes;
    painter.last_texels = changed;
    return changed;
}

bool block_painter_undo(BlockPainter& painter) {
    painter.painting = false;
    painter.boxing = false;
    painter.stroke_open = false;
    if (!paint::undo(painter.image, painter.history)) return false;
    painter.last_texels = 0;
    return true;
}

bool block_painter_texel_at(const BlockPainter& painter, float px, float py, float x, float y,
                            float side, int32_t& out_x, int32_t& out_y) {
    if (painter.image.empty() || side <= 0.0f) return false;
    if (px < x || py < y || px >= x + side || py >= y + side) return false;
    const float step = side / static_cast<float>(painter.image.width);
    const float down = side / static_cast<float>(painter.image.height);
    const auto column = static_cast<int32_t>((px - x) / step);
    const auto row = static_cast<int32_t>((py - y) / down);
    out_x = std::min(column, painter.image.width - 1);
    out_y = std::min(row, painter.image.height - 1);
    return true;
}

void draw_block_canvas(UiRenderer& ui, const BlockPainter& painter, float x, float y, float side,
                       bool grid) {
    if (painter.image.empty() || side <= 0.0f) return;
    const float step = side / static_cast<float>(painter.image.width);
    const float down = side / static_cast<float>(painter.image.height);
    for (int32_t row = 0; row < painter.image.height; ++row) {
        for (int32_t column = 0; column < painter.image.width; ++column) {
            const std::array<std::uint8_t, 4> texel = painter.image.at(column, row);
            if (texel[3] == 0) continue;
            ui.add_rect(x + static_cast<float>(column) * step,
                        y + static_cast<float>(row) * down, step, down,
                        UiColour{texel[0], texel[1], texel[2], texel[3]});
        }
    }
    // The box being dragged: one pixel of white round its rectangle, so the colour under it
    // stays readable while the drag picks its ends.
    if (painter.boxing) {
        const int32_t x0 = std::min(painter.anchor_x, painter.box_x);
        const int32_t x1 = std::max(painter.anchor_x, painter.box_x);
        const int32_t y0 = std::min(painter.anchor_y, painter.box_y);
        const int32_t y1 = std::max(painter.anchor_y, painter.box_y);
        const float left = x + static_cast<float>(x0) * step;
        const float top = y + static_cast<float>(y0) * down;
        const float wide = static_cast<float>(x1 - x0 + 1) * step;
        const float tall = static_cast<float>(y1 - y0 + 1) * down;
        const UiColour outline{255, 255, 255, 200};
        ui.add_rect(left, top, wide, 1.0f, outline);
        ui.add_rect(left, top + tall - 1.0f, wide, 1.0f, outline);
        ui.add_rect(left, top, 1.0f, tall, outline);
        ui.add_rect(left + wide - 1.0f, top, 1.0f, tall, outline);
    }
    if (grid) draw_block_grid(ui, x, y, side, painter.image.width);
}

bool block_painter_save(const BlockPainter& painter, std::string* error) {
    if (painter.image.empty() || painter.texture_name.empty()) {
        if (error != nullptr) *error = "nothing painted";
        return false;
    }
    const std::string json = pack_json_path();
    const std::string real = real_user_path(json);
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(real).parent_path(), code);
    std::ofstream file(real, std::ios::binary | std::ios::trunc);
    if (!file) {
        if (error != nullptr) *error = "cannot write " + real;
        return false;
    }
    const std::string text = pack_json();
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    const std::string png = texture_png_path(painter.texture_name);
    if (!write_png_rgba(png, painter.image.pixels.data(), painter.image.width,
                        painter.image.height, error)) {
        return false;
    }
    std::printf("[v1] block painter: saved %s (W%d x H%d) and %s\n", png.c_str(),
                painter.image.width, painter.image.height, json.c_str());
    std::fflush(stdout);
    return true;
}

bool block_painter_load(BlockPainter& painter, std::string* error) {
    if (painter.texture_name.empty()) {
        if (error != nullptr) *error = "no block picked";
        return false;
    }
    const std::string png = texture_png_path(painter.texture_name);
    int32_t width = 0;
    int32_t height = 0;
    std::vector<std::uint8_t> pixels;
    if (!decode_image_rgba8(real_user_path(png), width, height, pixels)) {
        if (error != nullptr) *error = "cannot read " + png;
        return false;
    }
    painter.image.width = width;
    painter.image.height = height;
    painter.image.pixels = std::move(pixels);
    painter.history.strokes.clear();
    painter.strokes = 0;
    painter.painting = false;
    painter.boxing = false;
    painter.stroke_open = false;
    std::printf("[v1] block painter: loaded %s (W%d x H%d), undo cleared\n", png.c_str(), width,
                height);
    std::fflush(stdout);
    return true;
}

int run_block_painter_demo() {
    // An image of the painter's own, so the demo needs no registry and no block table: the same
    // strokes a person makes, and the same two files a save writes.
    BlockPainter painter;
    painter.image.width = kBlockTexels;
    painter.image.height = kBlockTexels;
    painter.image.pixels.assign(static_cast<std::size_t>(kBlockTexels) * kBlockTexels * 4u, 0);
    fill_image(painter.image, std::array<std::uint8_t, 4>{188, 152, 120, 255});
    painter.texture_name = "painter_demo";
    painter.noise = 25.0f;
    const std::array<std::uint8_t, 4> ink{196, 64, 56, 255};
    painter.colour = ink;
    std::printf("[v1] block painter: canvas %dx%d '%s', tool %s, %d swatches\n",
                painter.image.width, painter.image.height, painter.texture_name.c_str(),
                paint::tool_name(painter.tool), 8);

    // DRAW: a press and a drag of four texels, one stroke.
    const int32_t pressed = block_painter_press(painter, 3, 3);
    const int32_t dragged = block_painter_drag(painter, 7, 3);
    block_painter_release(painter, 7, 3);
    std::printf("[v1] block painter: draw painted %d texels in %d stroke, undo depth %d\n",
                pressed + dragged, painter.strokes, painter.history.depth());

    // BOX: three by two, in a second colour.
    block_painter_cycle_tool(painter);
    block_painter_cycle_tool(painter);
    painter.colour = {64, 44, 32, 255};
    block_painter_press(painter, 2, 9);
    block_painter_drag(painter, 4, 10);
    const int32_t boxed = block_painter_release(painter, 4, 10);
    std::printf("[v1] block painter: box 3x2 painted %d texels, undo depth %d\n", boxed,
                painter.history.depth());

    // FILL: the whole face, back to the first colour.
    block_painter_cycle_tool(painter);
    block_painter_cycle_tool(painter);
    painter.colour = ink;
    const int32_t filled = block_painter_press(painter, 0, 0);
    block_painter_release(painter, 0, 0);
    const std::array<std::uint8_t, 4> filled_corner = painter.image.at(0, 0);
    std::printf("[v1] block painter: fill painted %d texels, corner now %u,%u,%u,%u, depth %d\n",
                filled, filled_corner[0], filled_corner[1], filled_corner[2], filled_corner[3],
                painter.history.depth());

    const bool undone = block_painter_undo(painter);
    // After the undo the corner is what the fill found under it: the base colour, since the
    // stroke and the box never reached texel 0,0.
    const std::array<std::uint8_t, 4> corner = painter.image.at(0, 0);
    std::printf("[v1] block painter: undo %s, corner back to %u,%u,%u,%u, depth %d\n",
                undone ? "restored the fill" : "had nothing to restore", corner[0], corner[1],
                corner[2], corner[3], painter.history.depth());

    std::string error;
    if (!block_painter_save(painter, &error)) {
        std::fprintf(stderr, "vulkan_v1: %s\n", error.c_str());
        return 1;
    }
    BlockPainter loaded;
    loaded.texture_name = painter.texture_name;
    if (!block_painter_load(loaded, &error)) {
        std::fprintf(stderr, "vulkan_v1: %s\n", error.c_str());
        return 1;
    }
    const std::array<std::uint8_t, 4> same = loaded.image.at(0, 0);
    std::printf("[v1] block painter: reloaded %dx%d, corner %u,%u,%u,%u, same: %s\n",
                loaded.image.width, loaded.image.height, same[0], same[1], same[2], same[3],
                same == corner ? "yes" : "no");
    std::fflush(stdout);
    return same == corner ? 0 : 1;
}

}  // namespace detail
}  // namespace vk1
