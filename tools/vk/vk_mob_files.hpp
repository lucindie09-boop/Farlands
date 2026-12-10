#ifndef FARLANDS_VK_MOB_FILES_HPP
#define FARLANDS_VK_MOB_FILES_HPP

// The mobs' two readers of the tree's files (data and models), shared by vk_mobs.cpp and
// vk_mobs_model.cpp. A named namespace, because a helper two files share is not anonymous.

#include <fstream>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {
namespace mob_files {

// One file's bytes, or an empty string. V1 runs from the tree's root, where `data/` and
// `assets/` are.
inline std::string read_text(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::string();
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

} // namespace mob_files
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_FILES_HPP
