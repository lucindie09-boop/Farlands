// The block-texture half of V1's texture array: which layer holds which picture,
// and the pixels for it. The Vulkan side stays in vk_texture.cpp; this file never
// touches a device.

#include "src/client/base/vk_texture_sources.hpp"

#include "engine/item_drops.hpp"
#include "src/client/base/vk_item_art.hpp"

#include "core/block_types.hpp"
#include "core/json_file.hpp"
#include "core/platform.hpp"
#include "render/texture_array_names.hpp"
#include "render/texture_pack_files.hpp"
#include "render/texture_array_pixels.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace vk1 {

namespace {

// The two files the mapping and the pixels come from, resolved against the
// working directory: V1 is run from the repository root, the same assumption the
// shader directory makes in vk_scene.cpp.
constexpr const char* kBlockDefinitionsPath = "data/block_definitions.json";
constexpr const char* kTextureRootDir = "assets/textures/blocks";
// Baked models keep their PNGs beside the OBJs they were baked from.
constexpr const char* kModelTextureRootDir = "assets/models";
constexpr int kFaces = 6;

// The pack a run named, and the root it is looked for under. Function-local statics of std
// strings, not godot types, so the DLL-load rule has nothing to say about them.
std::string& pack_name() {
    static std::string name;
    return name;
}

std::string& pack_root() {
    static std::string root = "userdata/packs";
    return root;
}

// The one pack the run named, or nullptr. `announce` prints why a named pack is not used, once
// per array load rather than per face.
const VoxelEngine::texture_packs::Pack* active_pack(VoxelEngine::texture_packs::Pack& storage,
                                                    bool announce) {
    if (pack_name().empty()) return nullptr;
    const std::vector<VoxelEngine::texture_packs::Pack> packs =
        VoxelEngine::texture_packs::list(farlands::active_platform(), pack_root());
    for (const VoxelEngine::texture_packs::Pack& candidate : packs) {
        if (candidate.name != pack_name()) continue;
        if (!VoxelEngine::texture_packs::supported(candidate)) {
            if (announce) {
                std::fprintf(stderr,
                             "[v1] texturepack: %s declares schema %d; this build reads %d..%d\n",
                             candidate.name.c_str(), candidate.schema,
                             candidate.min_supported, candidate.max_supported);
            }
            return nullptr;
        }
        storage = candidate;
        return &storage;
    }
    if (announce) {
        std::fprintf(stderr, "[v1] texturepack: no pack named '%s' under %s\n",
                     pack_name().c_str(), pack_root().c_str());
    }
    return nullptr;
}

// Whether a resolved path came from the pack rather than the tree.
[[nodiscard]] bool from_pack(const VoxelEngine::texture_packs::Pack* pack,
                             const std::string& path) {
    return pack != nullptr && path.rfind(pack->root_dir, 0) == 0;
}

// The texture name per face every block entry in data/block_definitions.json
// declares, keyed by block name. Objects here are small and the file is read once.
[[nodiscard]] std::map<std::string, std::array<std::string, kFaces>> read_json_texture_names() {
    std::map<std::string, std::array<std::string, kFaces>> names;

    VoxelEngine::schematic::JsonValue document;
    std::string error;
    if (!VoxelEngine::json_detail::read_json_document(kBlockDefinitionsPath, document, &error)) {
        return names;
    }
    if (!document.is_array()) return names;

    for (const VoxelEngine::schematic::JsonValue& entry : document.items()) {
        if (!entry.is_object()) continue;
        const VoxelEngine::schematic::JsonValue* name = entry.member("name");
        const VoxelEngine::schematic::JsonValue* textures = entry.member("textures");
        if (name == nullptr || !name->is_string()) continue;
        if (textures == nullptr || !textures->is_array()) continue;

        std::array<std::string, kFaces> faces{};
        const auto& items = textures->items();
        for (int face = 0; face < kFaces && face < static_cast<int>(items.size()); ++face) {
            if (items[face].is_string()) faces[static_cast<std::size_t>(face)] = items[face].as_string();
        }
        // First entry wins: the ids are positional and a second entry of the same
        // name would be the one the game also never reaches.
        names.emplace(name->as_string(), faces);
    }
    return names;
}

// Nearest-neighbour, deliberately: block art is pixel art, and a smooth filter
// would blur the edges the game's own nearest sampler keeps sharp. Only an image
// that is not already layer_size square gets here.
void fit_nearest(const std::vector<uint8_t>& source, int width, int height, uint32_t size,
                 std::vector<uint8_t>& out) {
    const std::size_t side = size;
    if (width <= 0 || height <= 0
        || source.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u) {
        return;
    }
    for (std::size_t y = 0; y < side; ++y) {
        const std::size_t sy = y * static_cast<std::size_t>(height) / side;
        for (std::size_t x = 0; x < side; ++x) {
            const std::size_t sx = x * static_cast<std::size_t>(width) / side;
            const std::size_t from =
                (sy * static_cast<std::size_t>(width) + sx) * 4u;
            const std::size_t to = (y * side + x) * 4u;
            std::memcpy(out.data() + to, source.data() + from, 4u);
        }
    }
}

// The emissive names, per block, out of the same JSON: one array per face, empty
// where the block does not glow.
[[nodiscard]] std::map<std::string, std::array<std::string, kFaces>> read_json_emissive_names() {
    std::map<std::string, std::array<std::string, kFaces>> names;

    VoxelEngine::schematic::JsonValue document;
    std::string error;
    if (!VoxelEngine::json_detail::read_json_document(kBlockDefinitionsPath, document, &error)) {
        return names;
    }
    if (!document.is_array()) return names;

    for (const VoxelEngine::schematic::JsonValue& entry : document.items()) {
        if (!entry.is_object()) continue;
        const VoxelEngine::schematic::JsonValue* name = entry.member("name");
        const VoxelEngine::schematic::JsonValue* textures = entry.member("emissive_textures");
        if (name == nullptr || !name->is_string()) continue;
        if (textures == nullptr || !textures->is_array()) continue;

        std::array<std::string, kFaces> faces{};
        const auto& items = textures->items();
        for (int face = 0; face < kFaces && face < static_cast<int>(items.size()); ++face) {
            if (items[face].is_string()) faces[static_cast<std::size_t>(face)] = items[face].as_string();
        }
        names.emplace(name->as_string(), faces);
    }
    return names;
}

} // namespace

void set_texture_pack(std::string name, std::string root) {
    pack_name() = std::move(name);
    pack_root() = std::move(root);
}

bool load_block_textures(uint32_t layer_size, uint32_t layer_count, BlockTextures& out) {
    out = BlockTextures{};
    if (layer_size == 0 || layer_count == 0) return false;

    std::vector<uint8_t> checker;
    if (!VoxelEngine::render::checker_rgba8(static_cast<int>(layer_size),
                                            static_cast<int>(layer_size), checker)) {
        return false;
    }

    const std::size_t layer_bytes =
        static_cast<std::size_t>(layer_size) * static_cast<std::size_t>(layer_size) * 4u;
    out.layer_size = layer_size;
    out.names.assign(layer_count, std::string());
    out.layers.assign(layer_count, checker);

    VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    // Idempotent, and the driver calls it again on its own: its internal flag keeps
    // the second call a no-op, so doing it here only fixes the order -- the texture
    // mapping has to know the blocks before the array is uploaded.
    registry.initialize_default_blocks();

    // The names, block by block, by name. A block the JSON does not describe keeps
    // empty names and therefore layer 0, which is what the game's registry does for
    // an unresolved name too.
    const auto json_names = read_json_texture_names();
    const size_t block_count = registry.get_count();
    for (size_t id = 0; id < block_count; ++id) {
        VoxelEngine::BlockType* block =
            registry.get_block_mutable(static_cast<VoxelEngine::BlockID>(id));
        if (block == nullptr || block->name == nullptr) continue;
        const auto it = json_names.find(block->name);
        if (it == json_names.end()) continue;
        block->texture_names = it->second;
        ++out.named_blocks;
    }

    // Layer index = position in the sorted name set, silently skipping a name the
    // layer count cannot hold -- the same walk `generate_texture_array` makes, and
    // the reason the array is one layer per possible index byte rather than a
    // hand-made table.
    std::map<std::string, int> layer_of;
    int next_layer = 0;
    for (const std::string& name : VoxelEngine::render::unique_texture_names(registry, false)) {
        if (next_layer >= static_cast<int>(layer_count)) break;
        layer_of.emplace(name, next_layer);
        out.names[static_cast<std::size_t>(next_layer)] = name;
        ++next_layer;
    }

    // The index the mesher writes into a vertex. `populate_block_registry` in the
    // game sets 0 for an empty name and `get_texture_index` answers 0 for a name the
    // array does not hold, so both cases land on layer 0 here as well.
    for (size_t id = 0; id < block_count; ++id) {
        VoxelEngine::BlockType* block =
            registry.get_block_mutable(static_cast<VoxelEngine::BlockID>(id));
        if (block == nullptr) continue;
        for (int face = 0; face < kFaces; ++face) {
            const std::string& name = block->texture_names[static_cast<std::size_t>(face)];
            const auto it = name.empty() ? layer_of.end() : layer_of.find(name);
            if (it == layer_of.end()) {
                block->texture_indices[static_cast<std::size_t>(face)] = 0;
                ++out.unnamed_faces;
                continue;
            }
            block->texture_indices[static_cast<std::size_t>(face)] = it->second;
        }
    }

    // The pixels, one decode per named layer. A pack the run named overrides a picture name by
    // name; everything it does not carry comes from the tree. A failure keeps the checker, so a
    // file the user moved shows up as a loud layer rather than a black face.
    VoxelEngine::texture_packs::Pack selected;
    const VoxelEngine::texture_packs::Pack* pack = active_pack(selected, true);
    uint32_t packed_faces = 0;
    for (int layer = 0; layer < next_layer; ++layer) {
        const std::string& name = out.names[static_cast<std::size_t>(layer)];
        const std::string path = VoxelEngine::texture_packs::resolve_face(
            farlands::active_platform(), pack, name, kTextureRootDir);
        if (from_pack(pack, path)) ++packed_faces;
        std::vector<uint8_t> image;
        int width = 0;
        int height = 0;
        if (!decode_image_rgba8(path, width, height, image)) {
            continue;
        }

        std::vector<uint8_t>& destination = out.layers[static_cast<std::size_t>(layer)];
        if (width == static_cast<int>(layer_size) && height == static_cast<int>(layer_size)
            && image.size() == layer_bytes) {
            destination = image;
        } else {
            fit_nearest(image, width, height, layer_size, destination);
        }
        ++out.real_layers;
    }

    // The item sprites, above every block layer: the same array, so a HUD icon, a drop and
    // the first-person hand sample one texture instead of three. Nothing below this line
    // changes a block layer index.
    (void)item_art::append_item_layers(layer_size, layer_count,
                                       static_cast<uint32_t>(next_layer), out);
    // The drop sim's item body box is the sprite mesh's own bounds, which only this side can
    // decode; the engine calls back through the source it was given.
    VoxelEngine::set_item_drop_box_source(&item_art::drop_box);

    if (!pack_name().empty()) {
        std::printf("[v1] texturepack: %s, %u faces resolved\n",
                    pack != nullptr ? pack->name.c_str() : pack_name().c_str(), packed_faces);
        std::fflush(stdout);
    }

    return true;
}

bool load_block_model_textures(uint32_t layer_size, uint32_t layer_count,
                               BlockModelTextures& out) {
    out = BlockModelTextures{};
    if (layer_size == 0 || layer_count == 0) return false;

    std::vector<uint8_t> checker;
    if (!VoxelEngine::render::checker_rgba8(static_cast<int>(layer_size),
                                            static_cast<int>(layer_size), checker)) {
        return false;
    }
    const std::size_t layer_bytes =
        static_cast<std::size_t>(layer_size) * static_cast<std::size_t>(layer_size) * 4u;
    out.layer_size = layer_size;
    out.names.assign(layer_count, std::string());
    out.layers.assign(layer_count, checker);

    VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    registry.initialize_default_blocks();

    // Same walk as the block array: the sorted distinct names take layers in
    // order, and a name past the layer count keeps the checkered layer 0.
    std::vector<std::string> unique;
    for (const auto& [name, model] : registry.models()) {
        if (std::find(unique.begin(), unique.end(), model.texture) == unique.end()) {
            unique.push_back(model.texture);
        }
    }
    std::sort(unique.begin(), unique.end());

    VoxelEngine::texture_packs::Pack selected;
    const VoxelEngine::texture_packs::Pack* pack = active_pack(selected, false);
    int next_layer = 0;
    for (const std::string& name : unique) {
        if (next_layer >= static_cast<int>(layer_count)) break;
        const std::string path = VoxelEngine::texture_packs::resolve_face(
            farlands::active_platform(), pack, name, kModelTextureRootDir);
        std::vector<uint8_t> image;
        int width = 0;
        int height = 0;
        if (decode_image_rgba8(path, width, height, image)) {
            std::vector<uint8_t>& destination = out.layers[static_cast<std::size_t>(next_layer)];
            if (width == static_cast<int>(layer_size) &&
                height == static_cast<int>(layer_size) && image.size() == layer_bytes) {
                destination = image;
            } else {
                fit_nearest(image, width, height, layer_size, destination);
            }
            ++out.real_layers;
        } else {
            std::fprintf(stderr, "models: %s.png did not decode; layer %d stays the checker\n",
                         name.c_str(), next_layer);
        }
        out.names[static_cast<std::size_t>(next_layer)] = name;
        registry.set_model_texture_index(name, next_layer);
        ++next_layer;
    }
    std::printf("[v1] models: %d texture layer(s) at %u px, %u decoded\n", next_layer,
                layer_size, out.real_layers);
    return true;
}

bool load_block_emissive_textures(uint32_t layer_size, uint32_t layer_count, BlockEmissive& out) {
    out = BlockEmissive{};
    if (layer_size == 0 || layer_count == 0) return false;

    std::vector<uint8_t> black;
    if (!VoxelEngine::render::emissive_black_rgba8(static_cast<int>(layer_size),
                                                   static_cast<int>(layer_size), black)) {
        return false;
    }
    const std::size_t layer_bytes =
        static_cast<std::size_t>(layer_size) * static_cast<std::size_t>(layer_size) * 4u;
    out.layer_size = layer_size;
    out.names.assign(layer_count, std::string());
    out.layers.assign(layer_count, black);

    VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    registry.initialize_default_blocks();

    const auto json_names = read_json_emissive_names();
    const size_t block_count = registry.get_count();
    for (size_t id = 0; id < block_count; ++id) {
        VoxelEngine::BlockType* block =
            registry.get_block_mutable(static_cast<VoxelEngine::BlockID>(id));
        if (block == nullptr || block->name == nullptr) continue;
        const auto it = json_names.find(block->name);
        if (it == json_names.end()) continue;
        block->emissive_texture_names = it->second;
    }

    // Layer 0 is the black "no glow" layer, so the names start at 1 -- the same
    // numbering `generate_emissive_texture_array` gives them.
    std::map<std::string, int> layer_of;
    int next_layer = 1;
    for (const std::string& name : VoxelEngine::render::unique_texture_names(registry, true)) {
        if (next_layer >= static_cast<int>(layer_count)) break;
        layer_of.emplace(name, next_layer);
        out.names[static_cast<std::size_t>(next_layer)] = name;
        ++next_layer;
    }

    for (size_t id = 0; id < block_count; ++id) {
        VoxelEngine::BlockType* block =
            registry.get_block_mutable(static_cast<VoxelEngine::BlockID>(id));
        if (block == nullptr) continue;
        for (int face = 0; face < kFaces; ++face) {
            const std::string& name = block->emissive_texture_names[static_cast<std::size_t>(face)];
            block->emissive_texture_indices[static_cast<std::size_t>(face)] = 0;
            if (name.empty()) continue;
            const auto it = layer_of.find(name);
            if (it == layer_of.end()) continue;
            block->emissive_texture_indices[static_cast<std::size_t>(face)] = it->second;
            ++out.named_faces;
        }
    }

    VoxelEngine::texture_packs::Pack selected;
    const VoxelEngine::texture_packs::Pack* pack = active_pack(selected, false);
    for (int layer = 1; layer < next_layer; ++layer) {
        const std::string& name = out.names[static_cast<std::size_t>(layer)];
        const std::string path = VoxelEngine::texture_packs::resolve_face(
            farlands::active_platform(), pack, name, kTextureRootDir);
        std::vector<uint8_t> image;
        int width = 0;
        int height = 0;
        if (!decode_image_rgba8(path, width, height, image)) {
            // no glow, which is what the black layer already is -- and said out loud,
            // because a glow that is silently missing is a torch that looks unlit.
            std::fprintf(stderr, "emissive: %s.png did not decode; layer %d stays black\n",
                         name.c_str(), layer);
            continue;
        }
        std::vector<uint8_t>& destination = out.layers[static_cast<std::size_t>(layer)];
        if (width == static_cast<int>(layer_size) && height == static_cast<int>(layer_size)
            && image.size() == layer_bytes) {
            destination = image;
        } else {
            // A decoded image that is not the layer size would be left as black by a
            // plain assign, so the fit path is the one that keeps the glow.
            std::vector<uint8_t> fitted(layer_bytes, 0);
            fit_nearest(image, width, height, layer_size, fitted);
            destination = fitted;
        }
        ++out.real_layers;
    }
    return true;
}

} // namespace vk1
