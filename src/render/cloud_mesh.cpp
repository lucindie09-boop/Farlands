// The cloud volume's geometry. See cloud_mesh.hpp for what this is and where it came from.

#include "render/cloud_mesh.hpp"

#include <cstddef>

namespace farlands {
namespace render {
namespace clouds {

namespace {

void add_quad(Mesh& mesh, const float p[4][3], const float normal[3], float shade, float wall) {
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    for (int corner = 0; corner < 4; ++corner) {
        Vertex vertex;
        vertex.x = p[corner][0];
        vertex.y = p[corner][1];
        vertex.z = p[corner][2];
        vertex.nx = normal[0];
        vertex.ny = normal[1];
        vertex.nz = normal[2];
        vertex.shade = shade;
        vertex.wall = wall;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.push_back(base);
    mesh.indices.push_back(base + 1);
    mesh.indices.push_back(base + 2);
    mesh.indices.push_back(base);
    mesh.indices.push_back(base + 2);
    mesh.indices.push_back(base + 3);
    ++mesh.quads;
    if (wall > 0.5f) {
        ++mesh.walls;
    }
}

} // namespace

Mesh build_mesh(const std::vector<uint8_t>& mask, int32_t side, float cell_size,
                float thickness) {
    Mesh mesh;
    if (side <= 0 || mask.size() != static_cast<size_t>(side) * static_cast<size_t>(side)) {
        return mesh;
    }
    const float half = static_cast<float>(side) * cell_size * 0.5f;

    // The top and bottom are the same binary mask, so one greedy cover serves both.
    std::vector<uint8_t> used(static_cast<size_t>(side) * static_cast<size_t>(side), 0);
    for (int32_t z = 0; z < side; ++z) {
        for (int32_t x = 0; x < side; ++x) {
            const size_t cell = static_cast<size_t>(z) * static_cast<size_t>(side) +
                                static_cast<size_t>(x);
            if (mask[cell] == 0 || used[cell] == 1) {
                continue;
            }
            int32_t width = 1;
            while (x + width < side) {
                const size_t next = cell + static_cast<size_t>(width);
                if (mask[next] == 0 || used[next] == 1) {
                    break;
                }
                ++width;
            }
            int32_t depth = 1;
            while (z + depth < side) {
                const size_t row = static_cast<size_t>(z + depth) * static_cast<size_t>(side);
                bool row_free = true;
                for (int32_t xx = x; xx < x + width; ++xx) {
                    const size_t at = row + static_cast<size_t>(xx);
                    if (mask[at] == 0 || used[at] == 1) {
                        row_free = false;
                        break;
                    }
                }
                if (!row_free) {
                    break;
                }
                ++depth;
            }
            for (int32_t zz = z; zz < z + depth; ++zz) {
                const size_t row = static_cast<size_t>(zz) * static_cast<size_t>(side);
                for (int32_t xx = x; xx < x + width; ++xx) {
                    used[row + static_cast<size_t>(xx)] = 1;
                }
            }

            const float x0 = static_cast<float>(x) * cell_size - half;
            const float x1 = static_cast<float>(x + width) * cell_size - half;
            const float z0 = static_cast<float>(z) * cell_size - half;
            const float z1 = static_cast<float>(z + depth) * cell_size - half;
            const float top[4][3] = {{x0, thickness, z0},
                                     {x0, thickness, z1},
                                     {x1, thickness, z1},
                                     {x1, thickness, z0}};
            const float up[3] = {0.0f, 1.0f, 0.0f};
            add_quad(mesh, top, up, 1.0f, 0.0f);
            const float bottom[4][3] = {{x0, 0.0f, z0}, {x0, 0.0f, z1},
                                        {x1, 0.0f, z1}, {x1, 0.0f, z0}};
            const float down[3] = {0.0f, -1.0f, 0.0f};
            add_quad(mesh, bottom, down, 0.5f, 0.0f);
        }
    }

    // A side wall where a cloud cell meets empty space. The outer edge of the tile
    // counts as empty: the volume has to close even though the mask tiles.
    for (int32_t z = 0; z < side; ++z) {
        for (int32_t x = 0; x < side; ++x) {
            const size_t cell = static_cast<size_t>(z) * static_cast<size_t>(side) +
                                static_cast<size_t>(x);
            if (mask[cell] == 0) {
                continue;
            }
            const float x0 = static_cast<float>(x) * cell_size - half;
            const float x1 = static_cast<float>(x + 1) * cell_size - half;
            const float z0 = static_cast<float>(z) * cell_size - half;
            const float z1 = static_cast<float>(z + 1) * cell_size - half;
            if (x == 0 || mask[cell - 1] == 0) {
                const float p[4][3] = {{x0, 0.0f, z0},
                                       {x0, 0.0f, z1},
                                       {x0, thickness, z1},
                                       {x0, thickness, z0}};
                const float n[3] = {-1.0f, 0.0f, 0.0f};
                add_quad(mesh, p, n, 0.6f, 1.0f);
            }
            if (x == side - 1 || mask[cell + 1] == 0) {
                const float p[4][3] = {{x1, 0.0f, z0},
                                       {x1, 0.0f, z1},
                                       {x1, thickness, z1},
                                       {x1, thickness, z0}};
                const float n[3] = {1.0f, 0.0f, 0.0f};
                add_quad(mesh, p, n, 0.6f, 1.0f);
            }
            if (z == 0 || mask[cell - static_cast<size_t>(side)] == 0) {
                const float p[4][3] = {{x0, 0.0f, z0},
                                       {x1, 0.0f, z0},
                                       {x1, thickness, z0},
                                       {x0, thickness, z0}};
                const float n[3] = {0.0f, 0.0f, -1.0f};
                add_quad(mesh, p, n, 0.8f, 1.0f);
            }
            if (z == side - 1 || mask[cell + static_cast<size_t>(side)] == 0) {
                const float p[4][3] = {{x0, 0.0f, z1},
                                       {x1, 0.0f, z1},
                                       {x1, thickness, z1},
                                       {x0, thickness, z1}};
                const float n[3] = {0.0f, 0.0f, 1.0f};
                add_quad(mesh, p, n, 0.8f, 1.0f);
            }
        }
    }
    return mesh;
}

} // namespace clouds
} // namespace render
} // namespace farlands
