#ifndef FARLANDS_VK_LIQUID_LAB_HPP
#define FARLANDS_VK_LIQUID_LAB_HPP

// Brief 44's liquid half, headless: the Liquid Texture Lab's panel, a generated strip, the
// seam's next frame, the two files a save writes and the live push's answer, printed with no
// window. `--liquid-lab-demo` runs it and the process exits with its answer.
//
// The rules are `render/liquid_lab_state.hpp` and `ui/liquid_lab_panel.hpp`; the strip is the
// same generator `--liquid-demo` plays (`render/liquid_texture.hpp`).

namespace vk1 {
namespace detail {

// 0 when the panel and the strip answered, 1 when the settings sidecar could not be written.
int run_liquid_lab_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_LIQUID_LAB_HPP
