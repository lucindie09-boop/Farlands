#ifndef FARLANDS_VK_FRUSTUM_HPP
#define FARLANDS_VK_FRUSTUM_HPP

// Six clip planes and the one box test V1's culling needs.
//
// Column-major throughout, matching GLSL's mat4 and both `set_view_projection`
// and the chunk pipeline's push constant: element (row r, column c) is m[c * 4 + r].
//
// The projection is Vulkan's -- Y down, depth 0..1, written out in vk_camera.cpp
// -- which is why the near plane is row 2 on its own rather than the OpenGL
// `row3 + row2`. Using the OpenGL form here would cull every chunk in front of
// the camera and none behind it, which looks like a rendering bug rather than a
// matrix one.

namespace vk1 {
namespace frustum {

// Same shape as `render::Bounds`, and deliberately not that type: this is the
// device's own arithmetic and tools/vk includes the seam for its handles, not to
// borrow a struct into a header of its own.
struct Aabb {
    float center[3] = {0.0f, 0.0f, 0.0f};
    float half_extents[3] = {0.0f, 0.0f, 0.0f};
};

// Inside is `a*x + b*y + c*z + d >= 0`, which is the sign Gribb-Hartmann gives.
struct Planes {
    float p[6][4] = {};
};

// Extracts left, right, bottom, top, near, far from the view-projection.
void extract(const float view_projection[16], Planes& out);

// False only when the box is wholly outside one of the planes. The test uses the
// box's support point -- the corner furthest along the plane's normal -- so a box
// straddling a plane, or one behind the camera, is drawn. That is the safe
// direction to be wrong in: a false "visible" costs a draw call, a false "cull"
// costs a hole in the world.
bool visible(const Planes& planes, const Aabb& box);

} // namespace frustum
} // namespace vk1

#endif // FARLANDS_VK_FRUSTUM_HPP
