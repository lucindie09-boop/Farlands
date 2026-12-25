// The first-person arm's mesh: `assets/models/player.glb` node 3, the same part the
// game's `build_arm` pulls out of the PackedScene (`viewmodel_arm.cpp`, arm_index 3).
//
// The file is a Blockbench export: six nodes, one box mesh each, 24 vertices and 36
// uint16 indices per part. This reads the JSON chunk for the node->mesh->accessor
// chain and the BIN chunk for the floats, then applies the game's own UV fix --
// `_flip_arm_mesh_uvs`: side faces get V inverted against the 52/64 sleeve line and
// the top and bottom faces swap UVs by matching XZ positions, because the glb's
// Blockbench UVs do not line up with the skin atlas the way the game's expects.
//
// Positions stay in the file's own units: the node transform that turns them into
// the hand's frame is `arm_model_matrix`'s, exactly as the game's arm_node scale
// does it.

#include "src/client/player/vk_viewmodel_rig.hpp"

#include "core/json_file.hpp"
#include "schematic/minimal_json.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {
namespace viewmodel_rig {
namespace {

constexpr const char* kModelPath = "assets/models/player.glb";
constexpr int32_t kArmNode = 3;  // viewmodel.hpp's arm_index_ default, the main hand
constexpr float kFlipV = 52.0f / 64.0f;

struct Glb {
    std::string json;
    // The file's bytes, owned: `bin` points into this vector, so it must outlive the
    // parse -- a pointer into a local `bytes` in read_glb dangled the moment it returned.
    std::vector<uint8_t> bytes;
    const uint8_t* bin = nullptr;
    std::size_t bin_size = 0;
};

// GLB: 12-byte header, then chunks of (uint32 length, uint32 type, payload).
bool read_glb(Glb& out) {
    std::ifstream file(kModelPath, std::ios::binary);
    if (!file) return false;
    out.bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    const std::vector<uint8_t>& bytes = out.bytes;
    if (bytes.size() < 20) return false;
    uint32_t json_length = 0;
    uint32_t json_type = 0;
    std::memcpy(&json_length, bytes.data() + 12, 4);
    std::memcpy(&json_type, bytes.data() + 16, 4);
    if (json_type != 0x4E4F534A || 20u + json_length > bytes.size()) return false;  // 'JSON'
    out.json.assign(reinterpret_cast<const char*>(bytes.data() + 20), json_length);
    std::size_t offset = 20u + json_length;
    while (offset + 8 <= bytes.size()) {
        uint32_t length = 0;
        uint32_t type = 0;
        std::memcpy(&length, bytes.data() + offset, 4);
        std::memcpy(&type, bytes.data() + offset + 4, 4);
        offset += 8;
        if (offset + length > bytes.size()) return false;
        if (type == 0x004E4942) {  // 'BIN'
            out.bin = bytes.data() + offset;
            out.bin_size = length;
        }
        offset += length;
    }
    return out.bin != nullptr;
}

const VoxelEngine::schematic::JsonValue* member(const VoxelEngine::schematic::JsonValue& object,
                                   const char* key) {
    return object.is_object() ? object.member(key) : nullptr;
}

int32_t json_int(const VoxelEngine::schematic::JsonValue* value) {
    return value != nullptr && value->is_number()
               ? static_cast<int32_t>(value->as_integer())
               : -1;
}

// `byteOffset` is optional in glTF and defaults to 0; json_int's -1 for "absent"
// would shift every read by one byte.
int64_t json_offset(const VoxelEngine::schematic::JsonValue& object, const char* key) {
    const int64_t value = json_int(member(object, key));
    return value < 0 ? 0 : value;
}

// One accessor's floats, componentType 5126 (float) only -- the arm's POSITION,
// NORMAL and TEXCOORD_0 are all float32 VEC3/VEC2.
bool accessor_floats(const VoxelEngine::schematic::JsonValue& root, int32_t index,
                     const uint8_t* bin, std::size_t bin_size, int components,
                     std::vector<float>& out) {
    const VoxelEngine::schematic::JsonValue* accessors = member(root, "accessors");
    const VoxelEngine::schematic::JsonValue* views = member(root, "bufferViews");
    if (accessors == nullptr || views == nullptr || index < 0 ||
        static_cast<std::size_t>(index) >= accessors->items().size()) {
        return false;
    }
    const VoxelEngine::schematic::JsonValue& accessor = accessors->items()[static_cast<std::size_t>(index)];
    const int32_t view_index = json_int(member(accessor, "bufferView"));
    const int32_t count = json_int(member(accessor, "count"));
    const int32_t component = json_int(member(accessor, "componentType"));
    if (view_index < 0 || count <= 0 || component != 5126 ||
        static_cast<std::size_t>(view_index) >= views->items().size()) {
        return false;
    }
    const VoxelEngine::schematic::JsonValue& view = views->items()[static_cast<std::size_t>(view_index)];
    const int64_t offset = json_offset(accessor, "byteOffset") +
                           json_offset(view, "byteOffset");
    const std::size_t bytes = static_cast<std::size_t>(count) *
                              static_cast<std::size_t>(components) * sizeof(float);
    if (offset < 0 || static_cast<std::size_t>(offset) + bytes > bin_size) return false;
    out.resize(static_cast<std::size_t>(count) * static_cast<std::size_t>(components));
    std::memcpy(out.data(), bin + offset, bytes);
    return true;
}

// The uint16 index list (componentType 5123), expanded by the caller.
bool accessor_indices(const VoxelEngine::schematic::JsonValue& root, int32_t index, const uint8_t* bin,
                      std::size_t bin_size, std::vector<uint16_t>& out) {
    const VoxelEngine::schematic::JsonValue* accessors = member(root, "accessors");
    const VoxelEngine::schematic::JsonValue* views = member(root, "bufferViews");
    if (accessors == nullptr || views == nullptr || index < 0 ||
        static_cast<std::size_t>(index) >= accessors->items().size()) {
        return false;
    }
    const VoxelEngine::schematic::JsonValue& accessor = accessors->items()[static_cast<std::size_t>(index)];
    const int32_t view_index = json_int(member(accessor, "bufferView"));
    const int32_t count = json_int(member(accessor, "count"));
    const int32_t component = json_int(member(accessor, "componentType"));
    if (view_index < 0 || count <= 0 || component != 5123 ||
        static_cast<std::size_t>(view_index) >= views->items().size()) {
        return false;
    }
    const VoxelEngine::schematic::JsonValue& view = views->items()[static_cast<std::size_t>(view_index)];
    const int64_t offset = json_offset(accessor, "byteOffset") +
                           json_offset(view, "byteOffset");
    const std::size_t bytes = static_cast<std::size_t>(count) * sizeof(uint16_t);
    if (offset < 0 || static_cast<std::size_t>(offset) + bytes > bin_size) return false;
    out.resize(static_cast<std::size_t>(count));
    std::memcpy(out.data(), bin + offset, bytes);
    return true;
}

// `_flip_arm_mesh_uvs`, on the mesh's own vertex arrays: side faces invert V against
// 52/64, then top and bottom UVs swap by matching XZ positions.
void flip_arm_uvs(std::vector<float>& positions, std::vector<float>& normals,
                  std::vector<float>& uvs) {
    const std::size_t count = positions.size() / 3;
    std::vector<int32_t> top, bottom;
    for (std::size_t i = 0; i < count; ++i) {
        const float ny = normals[i * 3 + 1];
        if (ny > 0.5f) {
            top.push_back(static_cast<int32_t>(i));
        } else if (ny < -0.5f) {
            bottom.push_back(static_cast<int32_t>(i));
        } else {
            uvs[i * 2 + 1] = kFlipV - uvs[i * 2 + 1];
        }
    }
    for (const int32_t ti : top) {
        const float tx = positions[static_cast<std::size_t>(ti) * 3 + 0];
        const float tz = positions[static_cast<std::size_t>(ti) * 3 + 2];
        for (const int32_t bi : bottom) {
            const float bx = positions[static_cast<std::size_t>(bi) * 3 + 0];
            const float bz = positions[static_cast<std::size_t>(bi) * 3 + 2];
            if (std::fabs(tx - bx) < 1e-4 && std::fabs(tz - bz) < 1e-4) {
                const float tu = uvs[static_cast<std::size_t>(ti) * 2 + 0];
                const float tv = uvs[static_cast<std::size_t>(ti) * 2 + 1];
                uvs[static_cast<std::size_t>(ti) * 2 + 0] = uvs[static_cast<std::size_t>(bi) * 2 + 0];
                uvs[static_cast<std::size_t>(ti) * 2 + 1] = uvs[static_cast<std::size_t>(bi) * 2 + 1];
                uvs[static_cast<std::size_t>(bi) * 2 + 0] = tu;
                uvs[static_cast<std::size_t>(bi) * 2 + 1] = tv;
                break;
            }
        }
    }
}

} // namespace

bool arm_vertices(std::vector<float>& out) {
    static std::vector<float> built;
    static bool tried = false;
    if (tried) {
        if (built.empty()) return false;
        out = built;
        return true;
    }
    tried = true;

    Glb glb;
    if (!read_glb(glb)) {
        std::fprintf(stderr, "viewmodel: %s not read, the arm keeps its cube\n", kModelPath);
        return false;
    }
    VoxelEngine::schematic::JsonValue root;
    std::string error;
    if (!VoxelEngine::schematic::parse_json(glb.json.data(), glb.json.size(), root, &error)) {
        std::fprintf(stderr, "viewmodel: %s JSON chunk did not parse\n", kModelPath);
        return false;
    }
    const VoxelEngine::schematic::JsonValue* nodes = member(root, "nodes");
    const VoxelEngine::schematic::JsonValue* meshes = member(root, "meshes");
    if (nodes == nullptr || meshes == nullptr ||
        static_cast<std::size_t>(kArmNode) >= nodes->items().size()) {
        std::fprintf(stderr, "viewmodel: glb has no node %d\n", kArmNode);
        return false;
    }
    const int32_t mesh_index = json_int(member(nodes->items()[kArmNode], "mesh"));
    if (mesh_index < 0 || static_cast<std::size_t>(mesh_index) >= meshes->items().size()) {
        std::fprintf(stderr, "viewmodel: glb node %d mesh index %d\n", kArmNode, mesh_index);
        return false;
    }
    const VoxelEngine::schematic::JsonValue* primitives =
        member(meshes->items()[static_cast<std::size_t>(mesh_index)], "primitives");
    if (primitives == nullptr || primitives->items().empty()) {
        std::fprintf(stderr, "viewmodel: glb mesh %d has no primitives\n", mesh_index);
        return false;
    }
    const VoxelEngine::schematic::JsonValue& primitive = primitives->items().front();
    const VoxelEngine::schematic::JsonValue* attributes = member(primitive, "attributes");
    if (attributes == nullptr) {
        std::fprintf(stderr, "viewmodel: glb primitive has no attributes\n");
        return false;
    }

    std::vector<float> positions, normals, uvs;
    std::vector<uint16_t> indices;
    const int32_t pos_acc = json_int(member(*attributes, "POSITION"));
    const int32_t nrm_acc = json_int(member(*attributes, "NORMAL"));
    const int32_t uv_acc = json_int(member(*attributes, "TEXCOORD_0"));
    const int32_t idx_acc = json_int(member(primitive, "indices"));
    if (!accessor_floats(root, pos_acc, glb.bin, glb.bin_size, 3, positions) ||
        !accessor_floats(root, nrm_acc, glb.bin, glb.bin_size, 3, normals) ||
        !accessor_floats(root, uv_acc, glb.bin, glb.bin_size, 2, uvs) ||
        !accessor_indices(root, idx_acc, glb.bin, glb.bin_size, indices)) {
        std::fprintf(stderr,
                     "viewmodel: glb accessors pos %d nrm %d uv %d idx %d (bin %zu bytes)\n",
                     pos_acc, nrm_acc, uv_acc, idx_acc, glb.bin_size);
        return false;
    }
    flip_arm_uvs(positions, normals, uvs);

    // Indexed -> the hand's non-indexed triangle list, 9 floats a vertex. The
    // winding is swapped per triangle: glTF's front face is CCW, and this chain's
    // projection and arm basis present it to the rasterizer as the opposite of
    // what `VK_FRONT_FACE_CLOCKWISE` calls front -- the cull then kept the inside
    // of the box and dropped the sleeve.
    const std::size_t vertex_count = positions.size() / 3;
    built.reserve(indices.size() * 9);
    for (std::size_t tri = 0; tri + 2 < indices.size(); tri += 3) {
        const uint16_t order[3] = {indices[tri], indices[tri + 2], indices[tri + 1]};
        for (const uint16_t index : order) {
            if (index >= vertex_count) {
                built.clear();
                return false;
            }
            built.push_back(positions[static_cast<std::size_t>(index) * 3 + 0]);
            built.push_back(positions[static_cast<std::size_t>(index) * 3 + 1]);
            built.push_back(positions[static_cast<std::size_t>(index) * 3 + 2]);
            built.push_back(normals[static_cast<std::size_t>(index) * 3 + 0]);
            built.push_back(normals[static_cast<std::size_t>(index) * 3 + 1]);
            built.push_back(normals[static_cast<std::size_t>(index) * 3 + 2]);
            built.push_back(uvs[static_cast<std::size_t>(index) * 2 + 0]);
            built.push_back(uvs[static_cast<std::size_t>(index) * 2 + 1]);
            built.push_back(0.0f);  // the skin path ignores the face selector
        }
    }
    out = built;
    return !built.empty();
}

} // namespace viewmodel_rig
} // namespace detail
} // namespace vk1
