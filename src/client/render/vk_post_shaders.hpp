#ifndef FARLANDS_VK_POST_SHADERS_HPP
#define FARLANDS_VK_POST_SHADERS_HPP

namespace vk1 {
namespace detail {

// `--brief42-demo`: brief 42's numbers with no window and no GPU -- the three colour passes
// and their defaults, the sheen band and the section shadow, the world bend, and the chat's
// own answers to `/squish` and `/testicons` (the second of which writes real PNGs into
// `userdata/icons`). Returns the process exit code.
int run_brief42_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_POST_SHADERS_HPP
