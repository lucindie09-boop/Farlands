#ifndef FARLANDS_VK_MOBS_SKIN_HPP
#define FARLANDS_VK_MOBS_SKIN_HPP

// -----------------------------------------------------------------------------
// The mob's own picture, beside its model.
//
// `assets/models/Goblin.obj` is exported by Blockbench next to `Goblin.png`, and the game's
// importer puts that image on the model through the OBJ's `vt` coordinates. V1 reads the
// coordinates (`core/obj_model.hpp`) and this file reads the image, with the same PNG reader the
// block art uses (`decode_image_rgba8`), so a body's triangles take the model's own colours
// instead of one tint per part.
//
// What it is not: a texture mapper. The overlay's triangle path takes one colour a triangle, so
// the colour is the texel under the triangle's uv centroid -- flat shading at the model's own
// colour, not a per-pixel sample. A model with 180 triangles reads as skin, ears and eyes because
// its triangles are small; it does not read as a photograph of the PNG.
// -----------------------------------------------------------------------------

#include "core/obj_model.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

// One decoded picture, RGBA8 with the image's own row 0 at the top.
struct MobSkin {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    // False when there is no PNG beside the model or it did not decode: the caller then keeps a
    // flat tint per part, which is what V1 drew before this file existed.
    bool loaded = false;
    // The model's triangles, and how many of them name a uv for all three corners: the number a
    // run's line reports, so a body that silently lost its skin is visible.
    std::int32_t triangles = 0;
    std::int32_t uv_triangles = 0;
};

// Loads the PNG beside `model_path`: the same folder and stem, with `.png`
// (`assets/models/Goblin.obj` -> `assets/models/Goblin.png`). `model` supplies the triangle count.
[[nodiscard]] MobSkin load_mob_skin(const std::string& model_path,
                                    const VoxelEngine::obj::Model& model);

// The texel a uv names, nearest, with both axes wrapped into 0..1. OBJ's `v` is 0 at the bottom
// row and a PNG's row 0 is its top, so the row is read as `1 - v`. False when there is nothing to
// sample (no image, or a zero-sized one).
[[nodiscard]] bool skin_texel(const MobSkin& skin, float u, float v, std::uint8_t out_rgb[3]);

// One line for the run: `<file> 64x64, 180 of 180 triangles take its texel`, or the reason there is
// no picture. `model_path` names the PNG the line is about.
void print_mob_skin(const MobSkin& skin, const std::string& model_path);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOBS_SKIN_HPP
