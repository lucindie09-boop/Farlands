// The streamed triangles: the vertices the player's boxes, the drops, the chips and a held thing
// push at the pass each frame. Split out of vk_skin_pass.cpp at the line cap along the
// responsibility the split follows: that file owns the pipeline, the descriptor set and the
// upload; this one owns the calling side that fills the list.

#include "tools/vk/vk_skin_pass.hpp"

namespace vk1 {

void SkinPass::push_vertex(const farlands::Vec3& p, float u, float v, const float colour[3],
                           int32_t layer, int32_t source, const float light[4]) {
    vertices_.push_back(Vertex{p.x, p.y, p.z, u, v, colour[0], colour[1], colour[2],
                               static_cast<float>(layer), static_cast<float>(source), light[0],
                               light[1], light[2], light[3]});
}

void SkinPass::add_quad(const farlands::Vec3& a, const farlands::Vec3& b,
                        const farlands::Vec3& c, const farlands::Vec3& d,
                        const float uv[4][2], const float colour[3], int32_t layer,
                        int32_t source, const float* light_override) {
    float light[4];
    if (light_override != nullptr) {
        // The caller's own cell light -- a dropped pile is lit by the cell its middle is
        // in, eased, the game's `item_light` instance uniform, not re-read per primitive.
        for (int i = 0; i < 4; ++i) light[i] = light_override[i];
    } else {
        const farlands::Vec3 centre{(a.x + b.x + c.x + d.x) * 0.25f,
                                    (a.y + b.y + c.y + d.y) * 0.25f,
                                    (a.z + b.z + c.z + d.z) * 0.25f};
        light_at(centre, light);
    }
    push_vertex(a, uv[0][0], uv[0][1], colour, layer, source, light);
    push_vertex(b, uv[1][0], uv[1][1], colour, layer, source, light);
    push_vertex(c, uv[2][0], uv[2][1], colour, layer, source, light);
    push_vertex(a, uv[0][0], uv[0][1], colour, layer, source, light);
    push_vertex(c, uv[2][0], uv[2][1], colour, layer, source, light);
    push_vertex(d, uv[3][0], uv[3][1], colour, layer, source, light);
}

void SkinPass::add_triangle(const farlands::Vec3& a, const farlands::Vec3& b,
                            const farlands::Vec3& c, const float uv[3][2],
                            const float colour[3], int32_t layer, int32_t source,
                            const float* light_override) {
    float light[4];
    if (light_override != nullptr) {
        for (int i = 0; i < 4; ++i) light[i] = light_override[i];
    } else {
        const farlands::Vec3 centre{(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f,
                                    (a.z + b.z + c.z) / 3.0f};
        light_at(centre, light);
    }
    push_vertex(a, uv[0][0], uv[0][1], colour, layer, source, light);
    push_vertex(b, uv[1][0], uv[1][1], colour, layer, source, light);
    push_vertex(c, uv[2][0], uv[2][1], colour, layer, source, light);
}

} // namespace vk1
