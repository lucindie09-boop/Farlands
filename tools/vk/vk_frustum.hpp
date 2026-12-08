#ifndef FARLANDS_VK_FRUSTUM_HPP
#define FARLANDS_VK_FRUSTUM_HPP

// The maths itself lives in `core/frustum_planes.hpp`, where the test binary can link it;
// this is the name the tool's device uses. V1's culling was written against
// `vk1::frustum`, and keeping the alias means the device did not have to learn a
// second name for the same three functions.

#include "core/frustum_planes.hpp"

namespace vk1 {
namespace frustum {

using Aabb = farlands::frustum::Aabb;
using Planes = farlands::frustum::Planes;
using farlands::frustum::extract;
using farlands::frustum::perspective;
using farlands::frustum::visible;

} // namespace frustum
} // namespace vk1

#endif // FARLANDS_VK_FRUSTUM_HPP
