#ifndef FARLANDS_RENDER_CLOUD_LAYER_GENERATION_HPP
#define FARLANDS_RENDER_CLOUD_LAYER_GENERATION_HPP

// The cloud mask's pure half: a periodic lattice sampled into a 256x256 tile, the tile
// duplicated to the 512x512 mask, and the threshold that keeps the cover an upper layer is
// meant to have.
//
// It lives in `src/render` because two programs run it and neither is a node: the game's
// `CloudLayer` calls it on its generation thread, and V1 (`src/client/render/vk_clouds.cpp`) links
// this file rather than writing a second noise field, so the clouds V1 draws are the ones
// the game draws. Nothing here includes a Godot header: the hash the original took from
// `HashMapHasherDefault` is copied into the `.cpp` beside this file, arithmetic and all.
//
// The mesh half stays with the game, because it returns Godot vectors
// (`src/godot_bindings/cloud_layer_internal.hpp`); V1 has its own port of it in
// `src/render/cloud_mesh.hpp`.

#include <cstdint>
#include <vector>

namespace CloudLayerDetail {

constexpr int kTextureSize = 256;
constexpr int kMaskTiles = 2;
constexpr int kMaskSize = kTextureSize * kMaskTiles;
constexpr int64_t kMaskTexels = static_cast<int64_t>(kMaskSize) * kMaskSize;
constexpr int kBaseLattice = 28;
constexpr int kOctaves = 3;
constexpr int64_t kNoiseSeed = 20261103;
constexpr double kCloudThreshold = 0.58;
constexpr double kCellSize = 12.0;
constexpr double kCloudHeight = 408.0;
constexpr double kCloudSize = 6144.0;
constexpr double kCloudThickness = 4.0;
constexpr double kCloudSpan = 3072.0;
constexpr double kCloudTile = 3072.0;
constexpr double kWindSpeed = 1.2;
constexpr double kOpacity = 0.82;
constexpr double kLayerSpacing = 256.0;
constexpr double kNightElevation = -0.08;
constexpr double kDayElevation = 0.08;
constexpr int kLayerSeedStep = 7919;
constexpr int kLayerCount = 3;
constexpr double kOpacityScale[kLayerCount] = {1.0, 0.5, 0.25};
constexpr double kCoverageScale[kLayerCount] = {1.0, 0.5, 0.25};

// 512x512 values (the 256x256 tile expanded 2x2), masked by `threshold` into bytes.
std::vector<float> cloud_values(int64_t seed_value);
int count_above(const std::vector<float>& values, double threshold);
double threshold_for_count(const std::vector<float>& values, int64_t target_count);
std::vector<uint8_t> generate_mask(const std::vector<float>& values, double threshold);

} // namespace CloudLayerDetail

#endif // FARLANDS_RENDER_CLOUD_LAYER_GENERATION_HPP
