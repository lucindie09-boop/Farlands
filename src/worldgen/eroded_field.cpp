// The bake: run the pipeline once and pack every channel into an ErodedField.
// Order matters and mirrors the reference exactly — rivers carve the base
// shape, droplets soften it, then climate is read once and glaciation and the
// water balance make their final edits to the ground.

#include "worldgen/eroded_field.hpp"

#include "worldgen/eroded_field_internal.hpp"

#include <algorithm>

namespace VoxelEngine {
namespace {

ErodedField pack_field(const eroded_detail::ErodedMap& m,
                       const eroded_detail::Climate& cl,
                       const eroded_detail::Water& wa) {
    ErodedField f;
    f.size = m.n;
    f.origin_x = m.ox;
    f.origin_z = m.oz;
    f.height = m.h;
    f.water = wa.level;
    f.flow = wa.flow;
    f.area = wa.area;
    f.salt = wa.salt;
    f.down = wa.down;
    f.temperature = cl.temp;
    f.wetness = cl.wet;
    return f;
}

} // namespace

ErodedField bake_eroded_field(uint32_t seed, int32_t size, int64_t origin_x,
                              int64_t origin_z) {
    namespace ed = eroded_detail;
    ed::ErodedMap m = ed::generate_shape(size, seed, origin_x, origin_z);
    ed::carve_rivers(m, seed);
    ed::erode_droplets(m, seed);
    ed::fix_edges(m);

    ed::Climate cl = ed::compute_climate(m, seed);
    ed::glaciate(m, cl, seed);
    ed::Water wa = ed::solve_hydrology(m, cl, seed);
    return pack_field(m, cl, wa);
}

float sample_channel(const std::vector<float>& channel, int32_t size, float fx, float fy) {
    if (size <= 1) return channel.empty() ? 0.0f : channel[0];
    fx = std::clamp(fx, 0.0f, float(size - 1));
    fy = std::clamp(fy, 0.0f, float(size - 1));
    int32_t x = int32_t(fx), y = int32_t(fy);
    float tx = fx - x, ty = fy - y;
    int32_t x1 = std::min(x + 1, size - 1), y1 = std::min(y + 1, size - 1);
    const size_t n = size_t(size);
    float a = channel[size_t(y) * n + size_t(x)];
    float b = channel[size_t(y) * n + size_t(x1)];
    float c = channel[size_t(y1) * n + size_t(x)];
    float d = channel[size_t(y1) * n + size_t(x1)];
    return eroded_detail::lerpf(eroded_detail::lerpf(a, b, tx),
                                eroded_detail::lerpf(c, d, tx), ty);
}

} // namespace VoxelEngine
