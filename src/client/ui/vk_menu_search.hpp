#ifndef FARLANDS_VK_MENU_SEARCH_HPP
#define FARLANDS_VK_MENU_SEARCH_HPP

// Brief 41's headless proof: the settings filter, the section rail and the Shaders page, printed
// with no window. `--brief41-demo` runs it and the process exits with its answer.
//
// The rules themselves are `src/ui/settings_search.hpp`, `src/ui/settings_jumps.hpp` and
// `src/ui/shaders_page.hpp`; this is the adapter that reads `data/shaders.json` and says what the
// page came out as.

namespace vk1 {
namespace detail {

// 0 when the file was read and the rules answered, 1 when `data/shaders.json` could not be read.
int run_brief41_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_SEARCH_HPP
