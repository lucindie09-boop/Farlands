#ifndef FARLANDS_OBJ_MODEL_HPP
#define FARLANDS_OBJ_MODEL_HPP

// -----------------------------------------------------------------------------
// Wavefront OBJ, the parts this tree's models are made of.
//
// The mobs are OBJ files exported by Blockbench (`assets/models/Goblin.obj`): a list of
// vertices, then faces grouped by `o` into named parts -- `leg`, `torso`, `head`, and so on.
// The game reads them through Godot's importer; V1 has no importer, and this is the part of one
// that a body standing in the world needs: positions, part names, triangles and bounds.
//
// What it does not read, on purpose: `vt` texture coordinates, `vn` normals and `usemtl`. A face
// carries `v`, `v/vt`, `v//vn` or `v/vt/vn`, and only the vertex index in front of the first slash
// matters -- the rest is skipped rather than refused, so a file the game loads this also loads.
// A face with more than three corners becomes a fan, which is what the exporter writes for a
// quad; a negative index counts back from the newest vertex, as the format says.
//
// The coordinates come out as the file wrote them: Blockbench's units are blocks (a goblin is
// 1.4375 of them tall) with Y up, so nothing here scales or turns anything.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace VoxelEngine {
namespace obj {

// One named part: its triangles as three points each, and the box they fill.
struct Part {
    std::string name;
    // Three vertices a triangle, in the order the file gave them.
    std::vector<farlands::Vec3> triangles;
    farlands::Vec3 min{};
    farlands::Vec3 max{};

    [[nodiscard]] size_t triangle_count() const noexcept { return triangles.size() / 3; }
};

// The whole file: every part in file order, and the box around all of them.
struct Model {
    std::vector<Part> parts;
    farlands::Vec3 min{};
    farlands::Vec3 max{};

    [[nodiscard]] size_t triangle_count() const noexcept {
        size_t total = 0;
        for (const Part& part : parts) total += part.triangle_count();
        return total;
    }
    // The tallest point minus the lowest, in blocks: what a body's own height should be.
    [[nodiscard]] float height() const noexcept { return max.y - min.y; }
};

// Parses a whole document. False, with `error` naming the line, when a face points at a vertex
// that does not exist; a document with no face at all is false too, because a body with no
// geometry is a mistake rather than an empty model.
[[nodiscard]] bool parse(std::string_view text, Model& out, std::string* error = nullptr);

} // namespace obj
} // namespace VoxelEngine

#endif // FARLANDS_OBJ_MODEL_HPP
