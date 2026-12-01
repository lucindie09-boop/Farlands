#ifndef FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_INTERNAL_HPP

// The cloud layer's pure side: the lattice, mask and greedy-mesh arithmetic that must
// produce the same bytes as the deleted GDScript original did. No node, no tree and no
// RenderingServer here -- the generation thread calls only these, and the main thread
// turns their results into ImageTextures and ArrayMeshes afterwards.

#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector3.hpp>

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

// A generated layer's geometry, in the order the script appended it: four vertices per
// quad, then six indices, and the same for every layer. Keeping it as plain vectors is
// what lets the worker build it without touching a Packed* array's engine allocation.
struct MeshData {
    std::vector<godot::Vector3> vertices;
    std::vector<godot::Color> colors;
    std::vector<godot::Vector3> normals;
    std::vector<int32_t> indices;
};

struct GeneratedLayer {
    // kMaskSize * kMaskSize bytes, one per texel.
    std::vector<uint8_t> mask;
    MeshData mesh;
};

// 512x512 values (the 256x256 tile expanded 2x2), masked by `threshold` into bytes.
std::vector<float> cloud_values(int64_t seed_value);
int count_above(const std::vector<float>& values, double threshold);
double threshold_for_count(const std::vector<float>& values, int64_t target_count);
std::vector<uint8_t> generate_mask(const std::vector<float>& values, double threshold);

// The greedy top/bottom cover and the four side walls, exactly as the script built
// them; the hash of these arrays is the port's identity check.
MeshData build_cloud_mesh(const std::vector<uint8_t>& mask);

}  // namespace CloudLayerDetail

#endif  // FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_INTERNAL_HPP
