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
// What it reads of a face corner: the vertex index and, when the corner names one, the texture
// coordinate. A face carries `v`, `v/vt`, `v//vn` or `v/vt/vn`; the first field is the vertex and
// the second, when it is not empty, the `vt`. `vn` and `usemtl` are still skipped rather than
// refused, so a file the game loads this also loads. A face with more than three corners becomes a
// fan, which is what the exporter writes for a quad; a negative index counts back from the newest
// list entry, as the format says, for both the vertex and the texture coordinate.
//
// `uvs` is parallel to `triangles` -- three entries a triangle, in the fan's order -- so a caller
// that samples a texture reads the same index for the corner's position and its uv. A corner with
// no `vt`, or one that points outside the list, writes `(0, 0)` and marks that triangle in
// `uv_missing`; `has_uvs` then stays false and the caller keeps its own colour. The array is kept
// only when at least one triangle of the part named a uv for all three corners, so a file with no
// `vt` at all leaves it empty and costs nothing.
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
    // Three texture coordinates a triangle, at the same indices as `triangles`; empty when the
    // part's faces named no `vt` at all.
    std::vector<farlands::Vec2> uvs;
    // Triangles with a corner whose `vt` was missing or out of range: their uvs read `(0, 0)`.
    size_t uv_missing = 0;
    farlands::Vec3 min{};
    farlands::Vec3 max{};

    [[nodiscard]] size_t triangle_count() const noexcept { return triangles.size() / 3; }
    // True when every triangle names a uv, so `uvs` can be read without looking for holes.
    [[nodiscard]] bool has_uvs() const noexcept {
        return !uvs.empty() && uv_missing == 0 && uvs.size() == triangles.size();
    }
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
