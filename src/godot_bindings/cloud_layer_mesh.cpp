// The cloud volume's geometry: a greedy rectangle cover for the top and the bottom,
// then a wall on every cloud-cell edge that meets empty space (the outer edge of the
// tile counts as empty, so the volume closes though the mask tiles). Every vertex,
// colour, normal and index is appended in the script's order, because the hash of the
// arrays is what proves the native builder produces the same mesh.

#include "godot_bindings/cloud_layer_internal.hpp"

using namespace godot;
using namespace CloudLayerDetail;

namespace {

void add_quad(MeshData& data, const Vector3& p0, const Vector3& p1, const Vector3& p2,
              const Vector3& p3, bool side, float shade, const Vector3& normal) {
    const int32_t base = static_cast<int32_t>(data.vertices.size());
    data.vertices.push_back(p0);
    data.vertices.push_back(p1);
    data.vertices.push_back(p2);
    data.vertices.push_back(p3);
    const Color color(side ? 1.0f : 0.0f, shade, 0.0f, 1.0f);
    for (int i = 0; i < 4; ++i) {
        data.colors.push_back(color);
        data.normals.push_back(normal);
    }
    data.indices.push_back(base);
    data.indices.push_back(base + 1);
    data.indices.push_back(base + 2);
    data.indices.push_back(base);
    data.indices.push_back(base + 2);
    data.indices.push_back(base + 3);
}

}  // namespace

MeshData CloudLayerDetail::build_cloud_mesh(const std::vector<uint8_t>& mask) {
    MeshData data;
    const double half = kCloudSize * 0.5;

    // The top and bottom are the same binary mask, so one greedy cover serves both.
    std::vector<uint8_t> used(static_cast<size_t>(kMaskSize) * kMaskSize, 0);
    for (int z = 0; z < kMaskSize; ++z) {
        for (int x = 0; x < kMaskSize; ++x) {
            const size_t cell = static_cast<size_t>(z) * kMaskSize + x;
            if (mask[cell] == 0 || used[cell] == 1) {
                continue;
            }
            int width = 1;
            while (x + width < kMaskSize) {
                const size_t next = cell + static_cast<size_t>(width);
                if (mask[next] == 0 || used[next] == 1) {
                    break;
                }
                ++width;
            }
            int depth = 1;
            while (z + depth < kMaskSize) {
                const size_t row = static_cast<size_t>(z + depth) * kMaskSize;
                bool row_free = true;
                for (int xx = x; xx < x + width; ++xx) {
                    if (mask[row + static_cast<size_t>(xx)] == 0 ||
                        used[row + static_cast<size_t>(xx)] == 1) {
                        row_free = false;
                        break;
                    }
                }
                if (!row_free) {
                    break;
                }
                ++depth;
            }
            for (int zz = z; zz < z + depth; ++zz) {
                const size_t row = static_cast<size_t>(zz) * kMaskSize;
                for (int xx = x; xx < x + width; ++xx) {
                    used[row + static_cast<size_t>(xx)] = 1;
                }
            }

            const float x0 = static_cast<float>(static_cast<double>(x) * kCellSize - half);
            const float x1 =
                static_cast<float>(static_cast<double>(x + width) * kCellSize - half);
            const float z0 = static_cast<float>(static_cast<double>(z) * kCellSize - half);
            const float z1 =
                static_cast<float>(static_cast<double>(z + depth) * kCellSize - half);
            add_quad(data, Vector3(x0, static_cast<float>(kCloudThickness), z0),
                     Vector3(x0, static_cast<float>(kCloudThickness), z1),
                     Vector3(x1, static_cast<float>(kCloudThickness), z1),
                     Vector3(x1, static_cast<float>(kCloudThickness), z0), false, 1.0f,
                     Vector3(0.0f, 1.0f, 0.0f));
            add_quad(data, Vector3(x0, 0.0f, z0), Vector3(x0, 0.0f, z1),
                     Vector3(x1, 0.0f, z1), Vector3(x1, 0.0f, z0), false, 0.5f,
                     Vector3(0.0f, -1.0f, 0.0f));
        }
    }

    // A side wall where a cloud cell meets empty space. The outer edge of the tile
    // counts as empty: the volume has to close even though the mask tiles.
    for (int z = 0; z < kMaskSize; ++z) {
        for (int x = 0; x < kMaskSize; ++x) {
            const size_t cell = static_cast<size_t>(z) * kMaskSize + x;
            if (mask[cell] == 0) {
                continue;
            }
            const float x0 = static_cast<float>(static_cast<double>(x) * kCellSize - half);
            const float x1 =
                static_cast<float>(static_cast<double>(x + 1) * kCellSize - half);
            const float z0 = static_cast<float>(static_cast<double>(z) * kCellSize - half);
            const float z1 =
                static_cast<float>(static_cast<double>(z + 1) * kCellSize - half);
            if (x == 0 || mask[cell - 1] == 0) {
                add_quad(data, Vector3(x0, 0.0f, z0), Vector3(x0, 0.0f, z1),
                         Vector3(x0, static_cast<float>(kCloudThickness), z1),
                         Vector3(x0, static_cast<float>(kCloudThickness), z0), true, 0.6f,
                         Vector3(-1.0f, 0.0f, 0.0f));
            }
            if (x == kMaskSize - 1 || mask[cell + 1] == 0) {
                add_quad(data, Vector3(x1, 0.0f, z0), Vector3(x1, 0.0f, z1),
                         Vector3(x1, static_cast<float>(kCloudThickness), z1),
                         Vector3(x1, static_cast<float>(kCloudThickness), z0), true, 0.6f,
                         Vector3(1.0f, 0.0f, 0.0f));
            }
            if (z == 0 || mask[cell - kMaskSize] == 0) {
                add_quad(data, Vector3(x0, 0.0f, z0), Vector3(x1, 0.0f, z0),
                         Vector3(x1, static_cast<float>(kCloudThickness), z0),
                         Vector3(x0, static_cast<float>(kCloudThickness), z0), true, 0.8f,
                         Vector3(0.0f, 0.0f, -1.0f));
            }
            if (z == kMaskSize - 1 || mask[cell + kMaskSize] == 0) {
                add_quad(data, Vector3(x0, 0.0f, z1), Vector3(x1, 0.0f, z1),
                         Vector3(x1, static_cast<float>(kCloudThickness), z1),
                         Vector3(x0, static_cast<float>(kCloudThickness), z1), true, 0.8f,
                         Vector3(0.0f, 0.0f, 1.0f));
            }
        }
    }
    return data;
}
