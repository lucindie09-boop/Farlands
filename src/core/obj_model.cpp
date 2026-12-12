// The OBJ reader: see obj_model.hpp for what it reads and what it leaves out.

#include "core/obj_model.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>

namespace VoxelEngine {
namespace obj {
namespace {

// The next token, or an empty view at the end. OBJ is whitespace-separated.
std::string_view next_token(std::string_view line, size_t& at) {
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
    const size_t start = at;
    while (at < line.size() && line[at] != ' ' && line[at] != '\t') ++at;
    return line.substr(start, at - start);
}

// A float, or `fallback` when the token is not one. `strtof` is used rather than `from_chars` for
// floats, which MSVC does not offer.
float number_or(std::string_view token, float fallback) {
    if (token.empty()) return fallback;
    const std::string text(token);
    char* end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    if (end == text.c_str()) return fallback;
    return value;
}

// A 1-based OBJ index into `count` entries, negatives counting back from the newest, as 0-based.
// False when it points outside the list.
bool number_index(std::string_view token, size_t count, size_t& out) {
    if (token.empty()) return false;
    const std::string text(token);
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str() || value == 0) return false;
    if (value > 0) {
        if (static_cast<size_t>(value) > count) return false;
        out = static_cast<size_t>(value) - 1;
        return true;
    }
    const long back = -value;
    if (static_cast<size_t>(back) > count) return false;
    out = count - static_cast<size_t>(back);
    return true;
}

// The vertex index of a face corner: `12/3/4` -- only the first number is the vertex.
bool resolve_index(std::string_view token, size_t count, size_t& out) {
    const size_t slash = token.find('/');
    if (slash != std::string_view::npos) token = token.substr(0, slash);
    return number_index(token, count, out);
}

// The texture coordinate of a face corner: the field between the first and second slash. `v`,
// `v//vn` and a corner pointing outside the `vt` list all answer false, which the caller reads as
// "no uv here" rather than a broken file -- the vertex index already decided that.
bool resolve_uv_index(std::string_view token, size_t count, size_t& out) {
    const size_t first = token.find('/');
    if (first == std::string_view::npos) return false;
    token.remove_prefix(first + 1);
    const size_t second = token.find('/');
    if (second != std::string_view::npos) token = token.substr(0, second);
    return number_index(token, count, out);
}

void fit_bounds(const farlands::Vec3& at, bool& first, farlands::Vec3& min, farlands::Vec3& max) {
    if (first) {
        min = at;
        max = at;
        first = false;
        return;
    }
    min.x = std::min(min.x, at.x);
    min.y = std::min(min.y, at.y);
    min.z = std::min(min.z, at.z);
    max.x = std::max(max.x, at.x);
    max.y = std::max(max.y, at.y);
    max.z = std::max(max.z, at.z);
}

} // namespace

bool parse(std::string_view text, Model& out, std::string* error) {
    out = Model{};
    std::vector<farlands::Vec3> vertices;
    vertices.reserve(256);
    std::vector<farlands::Vec2> texcoords;
    texcoords.reserve(256);
    bool model_has_geometry = false;
    bool model_bounds = true;
    bool part_bounds = true;
    size_t line_number = 0;
    size_t at = 0;

    while (at <= text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(at, end - at);
        at = end + 1;
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        size_t cursor = 0;
        const std::string_view keyword = next_token(line, cursor);
        if (keyword.empty() || keyword[0] == '#') continue;

        if (keyword == "v") {
            const float x = number_or(next_token(line, cursor), 0.0f);
            const float y = number_or(next_token(line, cursor), 0.0f);
            const float z = number_or(next_token(line, cursor), 0.0f);
            vertices.push_back(farlands::Vec3{x, y, z});
            continue;
        }
        if (keyword == "vt") {
            const float u = number_or(next_token(line, cursor), 0.0f);
            const float v = number_or(next_token(line, cursor), 0.0f);
            texcoords.push_back(farlands::Vec2{u, v});
            continue;
        }
        if (keyword == "o" || keyword == "g") {
            // A new part, and one that may repeat the name of one before it: the exporter's
            // goblin has two `leg` entries, and they are two parts, not one. A part with no
            // triangles is dropped when the file ends, so a stray `g` costs nothing.
            Part part;
            const std::string_view name = next_token(line, cursor);
            part.name = std::string(name);
            part_bounds = true;
            out.parts.push_back(std::move(part));
            continue;
        }
        if (keyword != "f") continue;

        if (out.parts.empty()) out.parts.push_back(Part{});
        Part& part = out.parts.back();
        // Gather this face's corners, then fan them: 3 corners is one triangle, 4 is two. A
        // corner's uv is kept beside its vertex, and a triangle is only given a uv when all three
        // of its corners named one.
        size_t corners[16] = {};
        farlands::Vec2 corner_uvs[16] = {};
        bool corner_has_uv[16] = {};
        size_t corner_count = 0;
        while (true) {
            const std::string_view token = next_token(line, cursor);
            if (token.empty()) break;
            size_t index = 0;
            if (!resolve_index(token, vertices.size(), index)) {
                if (error != nullptr) {
                    *error = "line " + std::to_string(line_number) + ": face points at no vertex";
                }
                out = Model{};
                return false;
            }
            size_t uv_index = 0;
            const bool has_uv = resolve_uv_index(token, texcoords.size(), uv_index);
            if (corner_count < 16) {
                corners[corner_count] = index;
                corner_has_uv[corner_count] = has_uv;
                corner_uvs[corner_count] = has_uv ? texcoords[uv_index] : farlands::Vec2{};
            }
            ++corner_count;
        }
        // A face with more than sixteen corners is not a shape this tree's exporter writes; the
        // fan is capped rather than reading past the corner arrays.
        if (corner_count > 16) corner_count = 16;
        if (corner_count < 3) continue;
        for (size_t i = 1; i + 1 < corner_count; ++i) {
            const farlands::Vec3 a = vertices[corners[0]];
            const farlands::Vec3 b = vertices[corners[i]];
            const farlands::Vec3 c = vertices[corners[i + 1]];
            part.triangles.push_back(a);
            part.triangles.push_back(b);
            part.triangles.push_back(c);
            const bool uv_here = corner_has_uv[0] && corner_has_uv[i] && corner_has_uv[i + 1];
            part.uvs.push_back(corner_uvs[0]);
            part.uvs.push_back(corner_uvs[i]);
            part.uvs.push_back(corner_uvs[i + 1]);
            if (!uv_here) ++part.uv_missing;
            for (const farlands::Vec3& point : {a, b, c}) {
                fit_bounds(point, part_bounds, part.min, part.max);
                fit_bounds(point, model_bounds, out.min, out.max);
            }
            model_has_geometry = true;
        }
    }

    if (!model_has_geometry) {
        if (error != nullptr) *error = "no face in the file";
        out = Model{};
        return false;
    }
    // A part whose faces named no uv at all keeps no placeholder array: an empty `uvs` is how a
    // caller learns there is nothing to sample, and `uv_missing` counts only the holes that sit
    // beside a uv that does exist.
    for (Part& part : out.parts) {
        if (!part.uvs.empty() && part.uv_missing == part.triangle_count()) {
            part.uvs.clear();
            part.uv_missing = 0;
        }
    }
    // A part that ended with no triangle at all -- a `g` with nothing under it -- is not a part.
    out.parts.erase(std::remove_if(out.parts.begin(), out.parts.end(),
                                   [](const Part& part) { return part.triangles.empty(); }),
                    out.parts.end());
    return true;
}

} // namespace obj
} // namespace VoxelEngine
