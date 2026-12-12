#ifndef FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_INTERNAL_HPP

// The cloud layer's pure side: the lattice, mask and greedy-mesh arithmetic that must
// produce the same bytes as the deleted GDScript original did. No node, no tree and no
// RenderingServer here -- the generation thread calls only these, and the main thread
// turns their results into ImageTextures and ArrayMeshes afterwards.

#include "render/cloud_layer_generation.hpp"

#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <vector>

// The pure half -- the constants and the four mask functions -- moved to `src/render` when the
// extension was retired, so the game and V1 run one copy of it. What is left here is the half
// that speaks in Godot types.
namespace CloudLayerDetail {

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

// The greedy top/bottom cover and the four side walls, exactly as the script built
// them; the hash of these arrays is the port's identity check.
MeshData build_cloud_mesh(const std::vector<uint8_t>& mask);

}  // namespace CloudLayerDetail

#endif  // FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_INTERNAL_HPP
