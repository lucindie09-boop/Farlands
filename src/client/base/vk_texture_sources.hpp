#pragma once

// Where V1's block pixels come from, and in what order their layers sit.
//
// The game fills its texture array by walking the block registry, sorting the
// distinct texture names it finds and giving each the next layer; the mesher then
// records that layer index in a vertex's texture byte (`BlockType::texture_indices`
// resolved by `TextureArrayGenerator::populate_block_registry`). V1 has to
// reproduce that order exactly or every face samples the wrong picture, so this
// file does the same walk through the same engine-free helper
// (`render/texture_array_names.hpp`) instead of inventing an order of its own.
//
// The names are not in the block table V1 boots from: the seeded defaults carry no
// `texture_names`, only `data/block_definitions.json` does. So the JSON is read
// here for the names alone and copied onto the registered blocks by block name,
// leaving the block *set* exactly as the driver built it -- no id shifts, so the
// geometry the mesher produces is the same as before the textures arrived.

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

// `layer_size` square, `layer_count` layers, RGBA8: the layout vk_texture.cpp
// uploads as a `sampler2DArray` and the fragment shader reads as
// `texture(u_textures, vec3(uv, layer))`.
struct BlockTextures {
    std::vector<std::string> names;            // layer index -> name, "" when unused
    std::vector<std::vector<uint8_t>> layers;  // RGBA8, layer_size * layer_size * 4 each
    uint32_t layer_size = 0;
    uint32_t real_layers = 0;   // decoded from assets/textures/blocks
    uint32_t named_blocks = 0;  // registered blocks whose faces now carry a name
    uint32_t unnamed_faces = 0; // faces left on layer 0 because no name resolved
};

// Activates one texture pack by name, found under `root` (V1's is "userdata/packs"); an empty
// name clears it. Call it before the array is loaded: a pack's picture is preferred over the
// builtin one, name by name, and a face it does not override falls through.
void set_texture_pack(std::string name, std::string root = "userdata/packs");

// Fills `out`, keeping the checker in every layer that has no picture on disk.
// False only when the checker itself cannot be built: a missing file is what the
// checker is for, and the window must still come up.
[[nodiscard]] bool load_block_textures(uint32_t layer_size, uint32_t layer_count,
                                       BlockTextures& out);

// The second array: what a block GLOWS with, one layer per emissive name.
//
// The game builds it as `TextureArrayGenerator::generate_emissive_texture_array`
// does: layer 0 is solid black with a live alpha ("no glow"), then one layer per
// distinct emissive name in the sorted walk (`unique_texture_names(registry,
// true)`), and a name with no file on disk degrades to black rather than to the
// stone fallback the albedo array uses. The index the mesher writes is that layer,
// and it is resolved onto `BlockType::emissive_texture_indices` here.
struct BlockEmissive {
    std::vector<std::string> names;            // layer index -> name, "" when unused
    std::vector<std::vector<uint8_t>> layers;  // RGBA8, layer_size * layer_size * 4 each
    uint32_t layer_size = 0;
    uint32_t real_layers = 0;  // decoded from assets/textures/blocks
    uint32_t named_faces = 0;  // faces that now carry an emissive index
};

[[nodiscard]] bool load_block_emissive_textures(uint32_t layer_size, uint32_t layer_count,
                                                BlockEmissive& out);

// The third array: the baked block models' own art (data/block_models.json), one
// layer per distinct model texture name at the models' own resolution -- 64 px,
// not the block array's 16. A model vertex's texture byte indexes THIS array and
// its normal byte's high bit says so (mesh_streams.hpp). Layer 0 is the same
// checker the block array keeps, so an unresolved name is loud rather than black.
struct BlockModelTextures {
    std::vector<std::string> names;            // layer index -> texture name
    std::vector<std::vector<uint8_t>> layers;  // RGBA8, layer_size * layer_size * 4 each
    uint32_t layer_size = 0;
    uint32_t real_layers = 0;  // decoded from assets/models
};

[[nodiscard]] bool load_block_model_textures(uint32_t layer_size, uint32_t layer_count,
                                             BlockModelTextures& out);

// RGBA8 pixels of one image on disk, at its own size (the caller fits them to the
// layer). False for a missing, unreadable or unsupported file.
[[nodiscard]] bool decode_image_rgba8(const std::string& path, int& width, int& height,
                                      std::vector<uint8_t>& out);

} // namespace vk1
