// The held block's shaped mesh: `data/block_definitions.json`'s "shape" resolved
// against `data/block_shapes.json`, exactly the path `viewmodel_item.cpp`'s
// `build_shaped_block_mesh` takes -- including its one viewmodel rule, that every
// `stair/*` is drawn as `stair/e` so the step faces the camera.
//
// The geometry is `core/viewmodel_meshes.cpp`'s build_box_mesh: the same boxes the
// game's binding flattens, centred and with each face sampling the slice of the
// texture cell its box covers. Results are cached per remapped shape key, the way
// the game's `shaped_block_meshes_` dictionary caches them.

#include "src/client/player/vk_viewmodel_rig.hpp"

#include "core/block_types.hpp"
#include "core/json_file.hpp"
#include "schematic/minimal_json.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace vk1 {
namespace detail {
namespace viewmodel_rig {
namespace {

struct ShapeTables {
    bool tried = false;
    // block name -> its "shape" string; a block without one is simply absent.
    std::unordered_map<std::string, std::string> by_block;
    // The parsed block_shapes.json root, kept for the variant lookups.
    VoxelEngine::schematic::JsonValue shapes;
    bool shapes_ok = false;
};

ShapeTables& tables() {
    static ShapeTables t;
    return t;
}

std::string read_text(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

const VoxelEngine::schematic::JsonValue* member(const VoxelEngine::schematic::JsonValue& object, const char* key) {
    return object.is_object() ? object.member(key) : nullptr;
}

void load_tables() {
    ShapeTables& t = tables();
    if (t.tried) return;
    t.tried = true;

    // block_definitions.json is an ARRAY of block entries; block_shapes.json an object.
    const std::string defs_text = read_text("data/block_definitions.json");
    VoxelEngine::schematic::JsonValue defs;
    std::string error;
    if (!defs_text.empty() &&
        VoxelEngine::json_detail::parse_document(defs_text.data(), defs_text.size(), defs,
                                                 &error) &&
        defs.is_array()) {
        for (const VoxelEngine::schematic::JsonValue& entry : defs.items()) {
            const VoxelEngine::schematic::JsonValue* name = member(entry, "name");
            const VoxelEngine::schematic::JsonValue* shape = member(entry, "shape");
            if (name != nullptr && name->is_string() && shape != nullptr &&
                shape->is_string()) {
                t.by_block[name->as_string()] = shape->as_string();
            }
        }
    } else {
        std::fprintf(stderr, "viewmodel: block_definitions.json shapes not read (%s)\n",
                     error.c_str());
    }

    const std::string shapes_text = read_text("data/block_shapes.json");
    t.shapes_ok =
        !shapes_text.empty() &&
        VoxelEngine::json_detail::parse_object_text(shapes_text, t.shapes, &error);
    if (!t.shapes_ok) {
        std::fprintf(stderr, "viewmodel: block_shapes.json not read (%s)\n", error.c_str());
    }
}

// `remap_shape_for_viewmodel`: stairs face east (towards the camera); everything
// else keeps its name.
std::string remap_shape(const std::string& shape) {
    if (shape.rfind("stair/", 0) == 0) return "stair/e";
    return shape;
}

// The variant's selection_boxes as the flat six-floats-per-box list build_box_mesh
// takes, or empty when the shape or variant is not in the file -- the game's own
// fallback is then the plain cube.
bool variant_boxes(const VoxelEngine::schematic::JsonValue& shapes, const std::string& shape_key,
                   std::vector<float>& boxes) {
    const std::size_t slash = shape_key.find('/');
    const std::string type = slash == std::string::npos ? shape_key : shape_key.substr(0, slash);
    const std::string variant = slash == std::string::npos ? "" : shape_key.substr(slash + 1);
    const VoxelEngine::schematic::JsonValue* shape_data = member(shapes, type.c_str());
    if (shape_data == nullptr) return false;
    const VoxelEngine::schematic::JsonValue* variant_data = shape_data;
    if (!variant.empty()) {
        variant_data = member(*shape_data, variant.c_str());
        if (variant_data == nullptr) return false;
    }
    const VoxelEngine::schematic::JsonValue* selection = member(*variant_data, "selection_boxes");
    if (selection == nullptr || !selection->is_array()) return false;
    for (const VoxelEngine::schematic::JsonValue& box : selection->items()) {
        if (!box.is_array() || box.items().size() < 6) continue;
        for (int c = 0; c < 6; ++c) {
            boxes.push_back(static_cast<float>(box.items()[static_cast<std::size_t>(c)]
                                                   .as_number()));
        }
    }
    return !boxes.empty();
}

std::unordered_map<std::string, std::vector<float>>& shape_cache() {
    static std::unordered_map<std::string, std::vector<float>> cache;
    return cache;
}

} // namespace

const std::vector<float>* shaped_vertices(int32_t block_id) {
    load_tables();
    const ShapeTables& t = tables();
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    if (block_id <= 0 || static_cast<std::size_t>(block_id) >= registry.get_count()) {
        return nullptr;
    }
    const VoxelEngine::BlockType& type = registry.get_block_fast(
        static_cast<VoxelEngine::BlockID>(block_id));
    const char* name = type.name;
    if (name == nullptr) return nullptr;
    const auto entry = t.by_block.find(name);
    if (entry == t.by_block.end()) return nullptr;  // no "shape": the cube

    const std::string shape_key = remap_shape(entry->second);
    auto& cache = shape_cache();
    const auto found = cache.find(shape_key);
    if (found != cache.end()) {
        return found->second.empty() ? nullptr : &found->second;
    }

    std::vector<float> built;
    if (t.shapes_ok) {
        std::vector<float> boxes;
        if (variant_boxes(t.shapes, shape_key, boxes)) {
            const VoxelEngine::MeshGeometry geometry = VoxelEngine::build_box_mesh(boxes);
            if (!geometry.indices.empty()) {
                // The game draws the shaped block with ONE texture -- the side's -- so
                // every face carries the side selector; the caller pushes the side
                // layer into all three slots anyway.
                built = pack_geometry(geometry, 2.0f);
            }
        }
    }
    const auto [it, inserted] = cache.emplace(shape_key, std::move(built));
    (void)inserted;
    return it->second.empty() ? nullptr : &it->second;
}

} // namespace viewmodel_rig
} // namespace detail
} // namespace vk1
